"""Fake room service for tests of the NMTEG rooms without Epic: same protocol as NMTEGRooms.exe (see RoomLink.h).

  fakeroom.py hub <port> [--loss PCT] [--delay MS] [--code CODE] [--relay] [--mesh-delay S]
      Sends "mesh ok" / "mesh wait A-B ..." to every member each second; --mesh-delay: a pair is linked only S seconds
      after the later of its two players joined (to test the start check of the game). Standard input: "mesh <line>" sends
      exactly that mesh line ("mesh auto" ends it), "ghost" adds a member without a game to the first room.
      --relay: as the measured EOS relay: 115 ms one way, and what a sender sends to one receiver beyond 256 KB per 0.3 s is lost.
      The rooms: numbers, owner, lock, version, and the relay of all data (UDP and TCP on 127.0.0.1:<port>).
      Lines on its standard input steer a test: "cut <id> <seconds>" (that player's data is lost, the others see
      "interrupted"), "quit".
  fakeroom.py helper --hub <port> --id <identity>
      What the game starts (-roomHelper): talks to the game on standard input/output and loopback UDP, to the hub over TCP/UDP.
      Ends when its standard input closes.
      --list-file <file>: what the list of open rooms answers: "none", "error", "silent" (no answer), or a number of rooms.
      What the game asks for goes to <file>.asked.
  fakeroom.py run <tag> <copies> <seconds> <map> [lostrun arguments]
      Starts a hub and C:/zh64/tools/lostrun.py with -roomTest and a helper for every copy (identity = copy number).
      real:<NMTEGRooms.exe>|<config path>[|p2p] uses the real helper instead (test transport, or real P2P with one
      identity file per copy, deleted after the run); hN:arg|arg adds helper arguments for copy N (h3:--relay).
      Reports helpers that outlive their game by more than 3 s.

The hub and the fake helper bind to 127.0.0.1 only.
"""
import os
import socket
import subprocess
import sys
import threading
import time
import random
import re

MAX_NUMBER = 8
ABSENT_LIMIT = 5 * 60  # an absent player keeps its place this long


def log(*args):
    sys.stderr.write('fakeroom %s: %s\n' % (time.strftime('%H:%M:%S'), ' '.join(str(a) for a in args)))
    sys.stderr.flush()


# ------------------------------------------------------------------------------------------------------------------ hub

class Member:
    def __init__(self, ident, conn):
        self.ident = ident
        self.conn = conn
        self.udp = None          # address of its helper's data socket
        self.version = ''
        self.release = '-'
        self.room = None
        self.number = 0
        self.present = True
        self.absent_since = 0.0
        self.cut_until = 0.0
        self.joined_at = 0.0

    def send(self, line):
        if self.conn is None:
            return
        try:
            self.conn.sendall((line + '\n').encode('utf-8'))
        except OSError:
            pass


class Room:
    def __init__(self, code, version):
        self.code = code
        self.version = version
        self.locked = False
        self.owner = 1
        self.members = {}        # number -> Member
        self.known = {}          # identity -> number (a player who comes back gets the same number)


class Hub:
    def __init__(self, port, loss, delay, code):
        self.lock = threading.RLock()
        self.port = port
        self.loss = loss
        self.delay = delay
        self.first_code = code
        self.rooms = {}
        self.members = {}        # identity -> Member
        self.by_udp = {}
        self.udp = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.udp.bind(('127.0.0.1', port))
        self.tcp = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        self.tcp.bind(('127.0.0.1', port))
        self.tcp.listen(16)
        self.queue = []          # (due, data, address) for --delay
        self.queue_cv = threading.Condition()
        self.sent = 0
        self.lost = 0
        self.relay = False
        self.buckets = {}        # (from, to) -> [window start, bytes] for --relay
        self.relay_lost = 0
        self.mesh_delay = 0.0
        self.mesh_override = None

    def link_word(self):
        return 'connected relay' if self.relay else 'connected direct'

    def new_code(self):
        if self.first_code not in self.rooms:
            return self.first_code
        while True:
            code = ''.join(random.choice('ABCDEFGHJKLMNPQRSTUVWXYZ23456789') for _ in range(6))
            if code not in self.rooms:
                return code

    def room_lines_for(self, room, member):
        member.send('room %s %d %d' % (room.code, member.number, room.owner))
        for n, other in sorted(room.members.items()):
            if other is member:
                continue
            member.send('peer %d joined' % n)
            member.send('peer %d %s' % (n, self.link_word() if other.present else 'interrupted'))

    def tell_others(self, room, member, line):
        for other in room.members.values():
            if other is not member and other.present:
                other.send(line)

    def remove(self, member, why):
        room = member.room
        if room is None:
            return
        del room.members[member.number]
        member.room = None
        self.tell_others(room, member, 'peer %d left' % member.number)
        log('player', member.ident, 'number', member.number, 'left room', room.code, '(%s)' % why)
        if not room.members:
            del self.rooms[room.code]
            log('room', room.code, 'closed')
            return
        if room.owner == member.number:
            present = [n for n, m in room.members.items() if m.present] or list(room.members)
            room.owner = min(present)
            for other in room.members.values():
                other.send('owner %d' % room.owner)
            log('room', room.code, 'owner is now', room.owner)

    def command(self, member, line):
        words = line.split()
        if not words:
            return
        w = words[0]
        if w == 'hello' and len(words) >= 4:
            member.version = words[3]
            member.release = words[4] if len(words) > 4 else '-'
        elif w == 'create':
            if member.room is not None:
                member.send('error internal already in a room')
                return
            room = Room(self.new_code(), member.version)
            room.release = member.release
            self.rooms[room.code] = room
            member.room = room
            member.number = 1
            room.owner = 1
            room.members[1] = member
            room.known[member.ident] = 1
            log('room', room.code, 'created by', member.ident)
            self.room_lines_for(room, member)
        elif w == 'join' and len(words) >= 2:
            room = self.rooms.get(words[1].upper())
            if member.room is not None:
                member.send('error internal already in a room')
            elif room is None:
                member.send('error notfound no room with this code')
            elif room.version != member.version:
                member.send('error version ' + room.release)
            elif room.locked and member.ident not in room.known:
                member.send('error locked a match runs')
            else:
                number = room.known.get(member.ident)
                if number is None or number in room.members:
                    free = [n for n in range(1, MAX_NUMBER + 1) if n not in room.members and n not in room.known.values()]
                    if not free:
                        member.send('error full the room is full')
                        return
                    number = free[0]
                member.room = room
                member.number = number
                member.joined_at = time.time()
                room.members[number] = member
                room.known[member.ident] = number
                log('player', member.ident, 'joined room', room.code, 'as', number)
                self.room_lines_for(room, member)
                self.tell_others(room, member, 'peer %d joined' % number)
                self.tell_others(room, member, 'peer %d %s' % (number, self.link_word()))
        elif w == 'leave':
            self.remove(member, 'leave')
        elif w in ('lock', 'unlock') and member.room is not None:
            member.room.locked = (w == 'lock')
            log('room', member.room.code, w)

    def serve_member(self, conn):
        f = conn.makefile('r', encoding='utf-8', newline='\n')
        member = None
        try:
            first = f.readline().split()
            if len(first) < 3 or first[0] != 'ident':
                return
            ident = first[1]
            with self.lock:
                member = self.members.get(ident)
                if member is not None and member.room is not None:
                    # the same identity again (the game was restarted): it is still in its room until it joins again
                    self.remove(member, 'came back')
                member = Member(ident, conn)
                member.udp = ('127.0.0.1', int(first[2]))
                self.members[ident] = member
                self.by_udp[member.udp] = member
            log('helper', ident, 'connected')
            for line in f:
                with self.lock:
                    self.command(member, line.strip())
        except OSError:
            pass
        finally:
            if member is not None:
                with self.lock:
                    # the game or its helper ended without leave: the others see a lost connection first
                    if member.room is not None and self.members.get(member.ident) is member:
                        member.present = False
                        member.absent_since = time.time()
                        member.conn = None
                        self.tell_others(member.room, member, 'peer %d interrupted' % member.number)
                        log('player', member.ident, 'interrupted')
                    self.by_udp.pop(member.udp, None)
            conn.close()

    def accept_loop(self):
        while True:
            conn, _ = self.tcp.accept()
            threading.Thread(target=self.serve_member, args=(conn,), daemon=True).start()

    def send_data(self, data, address, source=None):
        if self.loss > 0 and random.random() * 100 < self.loss:
            self.lost += 1
            return
        if self.relay:
            now = time.time()
            bucket = self.buckets.setdefault((source, address), [now, 0])
            if now - bucket[0] >= 0.3:
                bucket[0] = now
                bucket[1] = 0
            if bucket[1] + len(data) > 256 * 1024:
                self.relay_lost += 1
                return
            bucket[1] += len(data)
        if self.delay > 0:
            with self.queue_cv:
                self.queue.append((time.time() + self.delay / 1000.0, data, address))
                self.queue_cv.notify()
            return
        self.sent += 1
        try:
            self.udp.sendto(data, address)
        except OSError:
            pass

    def delay_loop(self):
        while True:
            with self.queue_cv:
                while not self.queue:
                    self.queue_cv.wait()
                due, data, address = self.queue[0]
                wait = due - time.time()
                if wait > 0:
                    self.queue_cv.wait(wait)
                    continue
                self.queue.pop(0)
            self.sent += 1
            try:
                self.udp.sendto(data, address)
            except OSError:
                pass

    def data_loop(self):
        while True:
            try:
                data, address = self.udp.recvfrom(4096)
            except OSError:
                continue
            if len(data) < 2:
                continue
            now = time.time()
            with self.lock:
                member = self.by_udp.get(address)
                if member is None or member.room is None or member.cut_until > now:
                    continue
                room = member.room
                if data[0] == 255:
                    targets = [m for n, m in room.members.items() if m is not member]
                else:
                    target = room.members.get(data[0])
                    targets = [target] if target is not None and target is not member else []
                out = bytes([member.number]) + data[1:]
                targets = [(m.udp, m) for m in targets if m.present and m.udp is not None and m.cut_until <= now]
            for address_, _ in targets:
                self.send_data(out, address_, address)

    def housekeeping(self):
        cut_state = {}
        while True:
            time.sleep(1)
            now = time.time()
            with self.lock:
                for member in list(self.members.values()):
                    room = member.room
                    if room is None:
                        continue
                    if not member.present and now - member.absent_since > ABSENT_LIMIT:
                        self.remove(member, 'absent too long')
                    was_cut = cut_state.get(member.ident, False)
                    is_cut = member.cut_until > now
                    if is_cut != was_cut:
                        cut_state[member.ident] = is_cut
                        self.tell_others(room, member, 'peer %d %s' % (member.number, 'interrupted' if is_cut else 'connected relay'))
            with self.lock:
                for room in self.rooms.values():
                    present = sorted(n for n, m in room.members.items() if m.present)
                    wait = ['%d-%d' % (a, b) for i, a in enumerate(present) for b in present[i + 1:]
                            if now - max(room.members[a].joined_at, room.members[b].joined_at) < self.mesh_delay]
                    line = 'mesh wait ' + ' '.join(wait) if wait else 'mesh ok'
                    if self.mesh_override:
                        line = self.mesh_override
                    for m in room.members.values():
                        m.send(line)
            if int(now) % 30 == 0:
                log('%d rooms, %d sent, %d lost, %d lost by the relay limit' % (len(self.rooms), self.sent, self.lost, self.relay_lost))

    def control_loop(self):
        for line in sys.stdin:
            words = line.split()
            if not words:
                continue
            if words[0] == 'quit':
                os._exit(0)
            if words[0] == 'mesh':
                # mesh <line>: send exactly this mesh line from now on; mesh auto: back to the computed one
                with self.lock:
                    self.mesh_override = None if words[1:] == ['auto'] else ' '.join(words)
                    log('mesh line set to', self.mesh_override or 'auto')
            if words[0] == 'ghost':
                # ghost: a member without a game joins the first room (it takes the next free number, has no links)
                with self.lock:
                    room = next(iter(self.rooms.values()), None)
                    if room is not None:
                        ghost = Member('ghost', None)
                        number = next(n for n in range(1, MAX_NUMBER + 1) if n not in room.members)
                        ghost.room, ghost.number, ghost.joined_at, ghost.present = room, number, time.time(), True
                        room.members[number] = ghost
                        room.known['ghost'] = number
                        self.tell_others(room, ghost, 'peer %d joined' % number)
                        log('ghost joined room', room.code, 'as', number)
            if words[0] == 'cut' and len(words) >= 3:
                with self.lock:
                    member = self.members.get(words[1])
                    if member is not None:
                        member.cut_until = time.time() + float(words[2])
                        log('cut', words[1], words[2], 's')
        # standard input closed: keep running until killed

    def run(self):
        for target in (self.accept_loop, self.data_loop, self.delay_loop, self.housekeeping, self.control_loop):
            threading.Thread(target=target, daemon=True).start()
        log('hub on 127.0.0.1:%d, loss %.1f%%, delay %d ms' % (self.port, self.loss, self.delay))
        while True:
            time.sleep(3600)


# ------------------------------------------------------------------------------------------------------------------ helper

def helper(hub_port, ident, list_file=None):
    out = sys.stdout
    out_lock = threading.Lock()

    def say(line):
        with out_lock:
            out.write(line + '\n')
            out.flush()

    data = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    data.bind(('127.0.0.1', 0))
    my_port = data.getsockname()[1]
    hub_data = ('127.0.0.1', hub_port)
    game = [None]                # ('127.0.0.1', gamePort)

    ctl = socket.create_connection(('127.0.0.1', hub_port), timeout=10)
    ctl.settimeout(None)
    ctl.sendall(('ident %s %d\n' % (ident, my_port)).encode('utf-8'))

    def from_hub():
        f = ctl.makefile('r', encoding='utf-8', newline='\n')
        for line in f:
            say(line.rstrip('\n'))
        say('error network the room service is gone')
        os._exit(3)

    def relay():
        while True:
            try:
                payload, address = data.recvfrom(4096)
            except OSError:
                continue
            if address == hub_data:
                if game[0] is not None:
                    data.sendto(payload, game[0])
            elif address == game[0]:
                data.sendto(payload, hub_data)
            # anything else is dropped

    threading.Thread(target=from_hub, daemon=True).start()
    threading.Thread(target=relay, daemon=True).start()

    for line in sys.stdin:
        words = line.split()
        if not words:
            continue
        if list_file:
            with open(list_file + '.asked', 'a') as f:
                f.write(line)
        if words[0] == 'hello' and len(words) >= 3:
            game[0] = ('127.0.0.1', int(words[2]))
            ctl.sendall(line.encode('utf-8') if line.endswith('\n') else (line + '\n').encode('utf-8'))
            say('ready %d' % my_port)
        elif words[0] == 'myport' and len(words) >= 2:
            game[0] = ('127.0.0.1', int(words[1]))
        elif words[0] == 'list' and list_file:
            with open(list_file) as f:
                what = f.read().strip()
            if what == 'error':
                say('list\terror\tnetwork')
            elif what != 'silent':
                rooms = 0 if what == 'none' else int(what)
                for i in range(rooms):
                    say('list\troom\tTEST%s\t0\t-\t1\t4\t%s\t0\tMap %d\tPlayer %d\t-' % ('ABCDEFGH'[i % 8] * 2, words[1], i + 1, i + 1))
                say('list\tend\t%d' % rooms)
        elif words[0] == 'quit':
            break
        else:
            ctl.sendall((line.rstrip('\n') + '\n').encode('utf-8'))
    try:
        ctl.sendall(b'leave\n')
    except OSError:
        pass
    os._exit(0)


# ------------------------------------------------------------------------------------------------------------------ run

def helper_processes():
    """(pid, parent pid) of every NMTEGRooms.exe, from a Toolhelp snapshot."""
    import ctypes, ctypes.wintypes as w

    class PE(ctypes.Structure):
        _fields_ = [('dwSize', w.DWORD), ('cntUsage', w.DWORD), ('th32ProcessID', w.DWORD), ('th32DefaultHeapID', ctypes.c_size_t),
                    ('th32ModuleID', w.DWORD), ('cntThreads', w.DWORD), ('th32ParentProcessID', w.DWORD), ('pcPriClassBase', w.LONG),
                    ('dwFlags', w.DWORD), ('szExeFile', ctypes.c_wchar * 260)]
    k = ctypes.windll.kernel32
    k.CreateToolhelp32Snapshot.restype = w.HANDLE
    snap = k.CreateToolhelp32Snapshot(2, 0)
    e = PE(); e.dwSize = ctypes.sizeof(PE)
    alive, helpers = set(), []
    ok = k.Process32FirstW(snap, ctypes.byref(e))
    while ok:
        alive.add(e.th32ProcessID)
        if e.szExeFile.lower() == 'nmtegrooms.exe':
            helpers.append((e.th32ProcessID, e.th32ParentProcessID))
        ok = k.Process32NextW(snap, ctypes.byref(e))
    k.CloseHandle(snap)
    return [(pid, parent, parent in alive) for pid, parent in helpers]


def watch_orphans(stop, out):
    """Every 0.5 s: a helper whose game is gone for more than 3 s is reported (it should end within 1 s)."""
    since = {}
    reported = set()
    most = 0
    while not stop.is_set():
        now = time.time()
        found = helper_processes()
        most = max(most, len(found))
        for pid, parent, parent_alive in found:
            if parent_alive:
                since.pop(pid, None)
                continue
            since.setdefault(pid, now)
            if now - since[pid] > 3 and pid not in reported:
                reported.add(pid)
                out.append('ORPHAN: helper %d still runs %.0f s after its game %d ended' % (pid, now - since[pid], parent))
        for pid in list(since):
            if pid not in [f[0] for f in found]:
                out.append('helper %d ended %.1f s after its game' % (pid, now - since.pop(pid)))
        stop.wait(0.5)
    out.append('helpers at most %d at once; %d left at the end' % (most, len(helper_processes())))


def run(args):
    tag, copies, seconds, map_name = args[0], int(args[1]), args[2], args[3]
    rest = args[4:]
    me = os.path.abspath(__file__)
    py = sys.executable
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        s.bind(('127.0.0.1', 0))
        port = s.getsockname()[1]
    hub_args = []
    lost_args = []
    real = None          # real:<NMTEGRooms.exe>|<config path>[|p2p]: the real helper (test transport, or real P2P with p2p)
    helper_extra = {}    # hN:arg|arg: more helper arguments for copy N (for example h3:--relay)
    for a in rest:
        m = re.match(r'^h(\d+):(.*)$', a)
        if m:
            helper_extra[int(m.group(1))] = ' '.join(m.group(2).split('|'))
        elif a.startswith('hub:'):
            hub_args += a[4:].split('|')
        elif a.startswith('real:'):
            real = a[5:].split('|')
        else:
            lost_args.append(a)
    hub = None
    id_files = []
    per_copy = []
    room_test = ['-roomTest']
    if real is None:
        hub = subprocess.Popen([py, '-I', me, 'hub', str(port)] + hub_args, stdin=subprocess.PIPE, creationflags=0x08000000)
        time.sleep(1.0)
        for i in range(copies):
            command = '"%s" -I "%s" helper --hub %d --id copy%d' % (py, me, port, i)
            per_copy.append('c%d:-roomHelper|%s' % (i, command))
    else:
        log_dir = r'C:\zh64\runs\lost'
        p2p = len(real) > 2 and real[2] == 'p2p'
        for i in range(copies):
            if p2p:
                # one identity file per copy: all copies may start together, a restarted copy gets its number back
                id_file = '%s\\%s-id%d.txt' % (log_dir, tag, i)
                id_files.append(id_file)
                if os.path.exists(id_file):
                    os.remove(id_file)
                command = '"%s" --identity-file "%s" --log "%s\\%s-helper%d.log"' % (real[0], id_file, log_dir, tag, i)
            else:
                command = '"%s" --test-transport --identity new --log "%s\\%s-helper%d.log"' % (real[0], log_dir, tag, i)
            if i in helper_extra:
                command += ' ' + helper_extra[i]
            per_copy.append('c%d:-roomHelper|%s' % (i, command))
        lost_args += ['-roomConfig', real[1]]
        code_file = log_dir + '\\%s-code.txt' % tag
        if os.path.exists(code_file):
            os.remove(code_file)
        room_test = ['-roomTest', code_file]
    lostrun = r'C:\zh64\tools\lostrun.py'
    stop = threading.Event()
    orphan_lines = []
    watcher = threading.Thread(target=watch_orphans, args=(stop, orphan_lines), daemon=True)
    watcher.start()
    try:
        return subprocess.call([py, '-I', lostrun, tag, str(copies), seconds, map_name] + room_test + lost_args + per_copy)
    finally:
        if hub is not None:
            hub.kill()
        stop.set(); watcher.join(5)
        print('=== helper processes:', flush=True)
        for line in orphan_lines:
            print('   ', line, flush=True)
        for f in id_files:
            # they hold sign-in material: never kept after a run
            if os.path.exists(f):
                os.remove(f)


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    mode = sys.argv[1]
    if mode == 'hub':
        port = int(sys.argv[2])
        loss, delay, code = 0.0, 0, 'TEST23'
        a = sys.argv[3:]
        relay = '--relay' in a
        a = [x for x in a if x != '--relay']
        if relay:
            delay = 115
        for i in range(0, len(a) - 1, 2):
            if a[i] == '--loss':
                loss = float(a[i + 1])
            elif a[i] == '--delay':
                delay = int(a[i + 1])
            elif a[i] == '--code':
                code = a[i + 1]
        hub = Hub(port, loss, delay, code)
        hub.relay = relay
        if '--mesh-delay' in a:
            hub.mesh_delay = float(a[a.index('--mesh-delay') + 1])
        hub.run()
    elif mode == 'helper':
        a = sys.argv[2:]
        opts = dict(zip(a[0::2], a[1::2]))
        helper(int(opts['--hub']), opts.get('--id', str(os.getpid())), opts.get('--list-file'))
    elif mode == 'run':
        return run(sys.argv[2:])
    else:
        print(__doc__)
        return 2


if __name__ == '__main__':
    sys.exit(main() or 0)
