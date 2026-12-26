"""roomui.py <out dir> [screens|way|mesh|hd] [fake|real] [WxH]
Pictures and clicks of the rooms UI. Clicks and pictures go through the game's own click.req and shot.req (test builds, -lanTest).
  screens: one copy in one small VISIBLE window (800x600, -win): network menu -> rooms screen -> wrong code (message) -> OK ->
           create room -> game options with the code.
  way:     copy A in the visible window, copy B on a hidden desktop (smoothrun.exe): A creates a room, B joins by code, A presses
           PLAY before every pair is linked (the fake hub holds the mesh for 25 s), B leaves, B joins again, the host A leaves
           in the setup screen, then A is killed and no process started by A may stay behind.
  mesh:    (fake only) A hosts, two members without a game take numbers 2 and 3, B (number 4) joins the game; the hub says
           "mesh wait 1-2 2-3 2-4 1-4": PLAY must wait (the fourth pair); then "mesh wait 1-2 2-3 2-4": PLAY may go on.
  hd:      both copies on hidden desktops: network menu, rooms screen, setup screen with the code, and the guest's message
           after the host left (pictures hd_1..4), for checks in larger resolutions.
  fake: the fake helper and hub of fakeroom.py (default); real: C:\\zh64\\exe\\rooms\\NMTEGRooms.exe with real P2P, one identity
        file per copy (deleted afterwards).
Exe from LOSTEXE (a test build). Waits until the user is away (mousewatch), takes the test lock, ends the visible copy after at
most LIMIT s and copies the pictures to C:\\zh64\\pics\\rooms_*.png."""
import sys, os, re, glob, subprocess, time, shutil, socket, ctypes, ctypes.wintypes as w
TOOLS = r'C:\zh64\tools'
sys.path.insert(0, TOOLS)
GAME = r'C:\zh64\game'; RUNS = r'C:\zh64\runs\lost'; PICS = r'C:\zh64\pics'; RUNNER = TOOLS + r'\smoothrun.exe'
HELPER = r'C:\zh64\exe\rooms\NMTEGRooms.exe'; CONFIG = r'C:\zh64\secrets\epic.txt'
W, H = 800, 600   # changed by the optional 4th argument, e.g. 1920x1080
LIMIT = 115
WRONG = 'ZZ99ZZ'
# 800x600 positions: main menu, rooms screen and game options screen (scaled to the resolution by at())
MULTIPLAYER, CREATE, JOIN, PLAY, BACK_OPTIONS = (644, 174), (561, 218), (561, 266), (164, 534), (627, 534)


def at(xy):
    return (xy[0] * W // 800, xy[1] * H // 600)
u = ctypes.windll.user32
u.SendMessageW.argtypes = [w.HWND, w.UINT, w.WPARAM, w.LPARAM]


def processes():
    """{pid: (parent pid, exe name)} from a Toolhelp snapshot."""
    class PE(ctypes.Structure):
        _fields_ = [('dwSize', w.DWORD), ('cntUsage', w.DWORD), ('th32ProcessID', w.DWORD), ('th32DefaultHeapID', ctypes.c_size_t),
                    ('th32ModuleID', w.DWORD), ('cntThreads', w.DWORD), ('th32ParentProcessID', w.DWORD), ('pcPriClassBase', w.LONG),
                    ('dwFlags', w.DWORD), ('szExeFile', ctypes.c_wchar * 260)]
    k = ctypes.windll.kernel32
    k.CreateToolhelp32Snapshot.restype = w.HANDLE
    snap = k.CreateToolhelp32Snapshot(2, 0)
    e = PE(); e.dwSize = ctypes.sizeof(PE); found = {}
    ok = k.Process32FirstW(snap, ctypes.byref(e))
    while ok:
        found[e.th32ProcessID] = (e.th32ParentProcessID, e.szExeFile)
        ok = k.Process32NextW(snap, ctypes.byref(e))
    k.CloseHandle(snap)
    return found


class Copy:
    """One game copy with its user data folder, log, pictures and clicks."""

    def __init__(self, name, out, t0):
        self.name, self.out, self.t0 = name, out, t0
        self.d = RUNS + '\\RUI-' + name
        shutil.rmtree(self.d, ignore_errors=True); os.makedirs(self.d + r'\Save')
        self.p = None; self.wnd = None; self.got = []

    def say(self, text):
        print('%3.0f s %s: %s' % (time.time() - self.t0, self.name, text), flush=True)

    def start(self, args, hidden=False, seconds=200):
        cmd = [os.environ['LOSTEXE'], '-useCwd', '-multiInstance', '-userDataDir', self.d.replace('\\', '/'), '-noaudio', '-muteOutput',
               '-skirmish', r'Maps\Golden Oasis\Golden Oasis.map', '-skirmishAI', '0', '-returnAsk',
               '-win', '-xres', str(W), '-yres', str(H), '-novideo'] + args
        if hidden:
            cmd = [RUNNER, '-timeout', str(seconds), '-jobmb', '3072', '-cwd', GAME, '--'] + cmd
        self.p = subprocess.Popen(cmd, cwd=GAME, stdout=open(self.d + r'\out.txt', 'w'), stderr=subprocess.STDOUT,
                                  creationflags=0x08000000 if hidden else 0)
        self.hidden = hidden

    def game_pid(self):
        if not self.hidden:
            return self.p.pid
        for pid, (parent, exe) in processes().items():
            if parent == self.p.pid and exe.lower() == 'generalszh.exe':
                return pid
        return 0

    def find_window(self, limit=20):
        PROC = ctypes.WINFUNCTYPE(ctypes.c_bool, w.HWND, w.LPARAM)
        found = []

        def cb(h, l):
            pid = w.DWORD(); u.GetWindowThreadProcessId(h, ctypes.byref(pid)); r = w.RECT(); u.GetClientRect(h, ctypes.byref(r))
            if pid.value == self.p.pid and r.right >= 300 and u.IsWindowVisible(h):
                found.append(h)
            return True
        end = time.time() + limit
        while not found and time.time() < end:
            u.EnumWindows(PROC(cb), 0); time.sleep(0.3)
        self.wnd = found[0] if found else None
        return self.wnd

    def wake(self):
        # a window started from a background process does not get the focus; the game only takes clicks and draws while it
        # believes it is active, so tell it so (no real focus change, the user's input stays where it is)
        if self.wnd:
            if u.IsIconic(self.wnd):
                u.ShowWindow(self.wnd, 4)  # SW_SHOWNOACTIVATE: a minimized game does not draw
            u.SendMessageW(self.wnd, 0x1C, 1, 0)

    def lines(self):
        fs = sorted(glob.glob(self.d + r'\Logs\run_*.txt'), key=os.path.getmtime)
        return open(fs[-1], encoding='utf-8', errors='replace').read().splitlines() if fs else []

    def wait(self, pattern, limit, nth=1):
        """Waits until the log holds the pattern nth times; returns the match or None."""
        end = time.time() + limit
        while time.time() < end:
            ms = [m for m in (re.search(pattern, l) for l in self.lines()) if m]
            if len(ms) >= nth:
                return ms[nth - 1]
            self.wake(); time.sleep(0.4)
        self.say('not seen within %d s: %s (%d)' % (limit, pattern, nth))
        return None

    def shot(self, name):
        self.wake()
        req = self.d + r'\shot.req'; png = self.d + '\\shot_' + name + '.png'
        open(req + '.new', 'w').write(name); os.replace(req + '.new', req)
        end = time.time() + 6
        while time.time() < end and not os.path.exists(png):
            time.sleep(0.2); self.wake()
        time.sleep(0.5)
        ok = os.path.exists(png)
        if ok:
            shutil.copy(png, self.out + r'\shots'); self.got.append(name)
        self.say('picture %s ok=%d' % (name, ok))
        return ok

    def click(self, xy, what, wait=1.5, scaled=True):
        self.wake()
        x, y = at(xy) if scaled else xy
        req = self.d + r'\click.req'; open(req + '.new', 'w').write('%d %d' % (x, y)); os.replace(req + '.new', req)
        self.say('click %s at %d,%d' % (what, x, y))
        time.sleep(wait)

    def open_rooms(self, network_shot=None):
        m = self.wait(r'ui: rooms button at (\d+),(\d+) size (\d+),(\d+)', 50)
        if not m:
            return False
        end = time.time() + 9  # the main menu slides in first
        while time.time() < end:
            self.wake(); time.sleep(0.3)
        self.click(MULTIPLAYER, 'multiplayer', 3)
        if network_shot:
            self.shot(network_shot)
        x, y, bw, bh = map(int, m.groups())
        self.click((x + bw // 2, y + bh // 2), 'rooms', 1, scaled=False)
        return self.wait(r'rooms: the helper is ready', 15) is not None

    def kill(self):
        if self.p is not None and self.p.poll() is None:
            self.p.kill()
            self.p.wait()

    def log_summary(self):
        for l in self.lines():
            if re.search(r'ui:|rooms:|test:|LAN|lan:', l):
                print('   %s %s' % (self.name, l[:170]))


def helper_args(mode, copy, port, me_dir, out):
    if mode == 'real':
        id_file = out + '\\id_' + copy.name + '.txt'
        return ['-roomHelper', '"%s" --identity-file "%s" --log "%s\\helper_%s.log"' % (HELPER, id_file, out, copy.name),
                '-roomConfig', CONFIG]
    return ['-roomHelper', '"%s" -I "%s\\fakeroom.py" helper --hub %d --id ui%s' % (sys.executable, me_dir, port, copy.name)]


def screens(out, mode, t0, port, me_dir, hub):
    a = Copy('A', out, t0)
    a.start(['-lanTest', '0/2/211', '-roomCodeField', WRONG] + helper_args(mode, a, port, me_dir, out))
    copies = [a]
    if not a.find_window() or not a.open_rooms('1_network'):
        return copies, 2
    time.sleep(1)
    a.shot('2_screen')
    a.click(JOIN, 'join with the wrong code', 1)
    ok = a.wait(r'ui: rooms message OK at (\d+),(\d+) size (\d+),(\d+)', 8)
    time.sleep(1.5)
    a.shot('3_wrong_code')
    if ok:
        ox, oy, ow, oh = map(int, ok.groups())
        a.click((ox + ow // 2, oy + oh // 2), 'OK of the message', 1.5, scaled=False)
    a.click(CREATE, 'create room', 0)
    if not a.wait(r'rooms: the code is shown', 20):
        return copies, 1
    time.sleep(1.5)
    a.shot('4_created')
    time.sleep(3)
    return copies, 0 if a.shot('5_options') else 1


def way(out, mode, t0, port, me_dir, hub):
    a = Copy('A', out, t0); b = Copy('B', out, t0)
    copies = [a, b]
    a.start(['-lanTest', '0/2/211'] + helper_args(mode, a, port, me_dir, out))
    if not a.find_window() or not a.open_rooms():
        return copies, 2
    a.click(CREATE, 'create room', 0)
    if not a.wait(r'rooms: the code is shown', 20):
        return copies, 2
    code = open(a.d + r'\roomcode.txt').read().strip()
    a.say('room code %s' % ('read' if code else 'missing'))
    b.start(['-lanTest', '1/2/211', '-roomCodeField', code] + helper_args(mode, b, port, me_dir, out), hidden=True, seconds=150)
    time.sleep(2)
    if not b.open_rooms():
        return copies, 2
    b.click(JOIN, 'join by code', 0)
    if not b.wait(r'rooms: in a room as number 2', 20) or not a.wait(r'rooms: player 2 joined', 10):
        return copies, 1
    if mode == 'fake':
        # the fake hub holds the mesh for 25 s: PLAY must wait and say who is still connecting
        time.sleep(3)
        a.click(PLAY, 'PLAY before the links stand', 1.5)
        waited = a.wait(r'rooms: the start waits', 5) is not None
    else:
        # real links stand within seconds, and PLAY would then really start: only the time until the mesh is ready is measured
        joined = time.time(); waited = False
        while time.time() - joined < 30 and not waited:
            ls = a.lines()
            first = max(i for i, l in enumerate(ls) if 'rooms: player 2 joined' in l)
            mesh = [l for l in ls[first:] if 'rooms: mesh ' in l]
            # ready when the last mesh line after the join says ok (a helper may skip "wait" when the link stands at once)
            waited = bool(mesh) and 'mesh ok' in mesh[-1] or (not mesh and any('mesh ok' in l for l in ls[:first]) and time.time() - joined > 8)
            time.sleep(0.3)
        a.say('mesh ready=%d %.1f s after the join' % (waited, time.time() - joined))
        time.sleep(1)
    a.shot('6_two_players_wait')
    b.shot('7_guest')
    b.click(BACK_OPTIONS, 'guest leaves (back)', 0)
    if not a.wait(r'rooms: player \d left', 15):
        return copies, 1
    time.sleep(2)
    a.shot('8_guest_left')
    b.click(JOIN, 'guest joins again', 0)
    if not a.wait(r'rooms: player \d joined', 20, nth=2):
        return copies, 1
    time.sleep(5)
    a.click(BACK_OPTIONS, 'host leaves in the setup screen', 0)
    b.wait(r'rooms: the owner is now|rooms: the room was closed|rooms: player 1 left', 20)
    time.sleep(4)
    b.shot('9_guest_after_host_left')
    # A is killed like a crash: nothing it started may stay behind
    pid = a.game_pid()
    children = [c for c, (parent, exe) in processes().items() if parent == pid]
    a.kill()
    time.sleep(3)
    left = [c for c in children if c in processes()]
    a.say('killed; it had %d child processes, %d still run 3 s later%s' % (len(children), len(left), ' ORPHAN' if left else ''))
    return copies, 0 if waited and not left else 1


def meshcheck(out, mode, t0, port, me_dir, hub):
    """Review fault 2: the mesh line was cut after two pairs. Numbers 2 and 3 are in the room but not in the game (members
    without a game), B is number 4 in the game of A. "mesh wait 1-2 2-3 2-4 1-4": the start must wait for the fourth pair 1-4
    (the old parser kept only 1-2 and 2-3, which the member filter drops). Then "mesh wait 1-2 2-3 2-4": the start may go on."""
    def tell(line):
        hub.stdin.write((line + '\n').encode()); hub.stdin.flush()
    a = Copy('A', out, t0); b = Copy('B', out, t0)
    copies = [a, b]
    a.start(['-lanTest', '0/2/211'] + helper_args(mode, a, port, me_dir, out))
    if not a.find_window() or not a.open_rooms():
        return copies, 2
    a.click(CREATE, 'create room', 0)
    if not a.wait(r'rooms: the code is shown', 20):
        return copies, 2
    code = open(a.d + r'\roomcode.txt').read().strip()
    tell('ghost'); tell('ghost')
    if not a.wait(r'rooms: player 3 joined', 5):
        return copies, 1
    b.start(['-lanTest', '1/2/211', '-roomCodeField', code] + helper_args(mode, b, port, me_dir, out), hidden=True, seconds=120)
    time.sleep(2)
    if not b.open_rooms():
        return copies, 2
    b.click(JOIN, 'join by code', 0)
    if not a.wait(r'rooms: player 4 joined', 20):
        return copies, 1
    time.sleep(4)  # B gets into the game of A
    tell('mesh wait 1-2 2-3 2-4 1-4')
    time.sleep(2)
    a.click(PLAY, 'PLAY with 1-4 not linked (fourth pair)', 1.5)
    refused = a.wait(r'rooms: the start waits, pairs without a link among players 0x12', 5) is not None
    a.shot('10_mesh_fourth_pair_missing')
    tell('mesh wait 1-2 2-3 2-4')
    time.sleep(2)
    before = sum('rooms: the start waits' in l for l in a.lines())
    a.click(PLAY, 'PLAY with only pairs of players outside the game missing', 3)
    after = sum('rooms: the start waits' in l for l in a.lines())
    a.shot('11_mesh_outside_only')
    a.say('start refused with 1-4 missing: %d; refused again with only outside pairs: %d' % (refused, after > before))
    return copies, 0 if refused and after == before else 1


def hd(out, mode, t0, port, me_dir, hub):
    """Both copies on hidden desktops (no window for the user): network menu, rooms screen, setup screen with the code (A),
    and the message of the guest whose host left (B), in the resolution of the 4th argument."""
    a = Copy('A', out, t0); b = Copy('B', out, t0)
    copies = [a, b]
    a.start(['-lanTest', '0/2/211'] + helper_args(mode, a, port, me_dir, out), hidden=True, seconds=150)
    if not a.open_rooms('hd_1'):
        return copies, 2
    time.sleep(1)
    a.shot('hd_2')
    a.click(CREATE, 'create room', 0)
    if not a.wait(r'rooms: the code is shown', 20):
        return copies, 2
    time.sleep(1.5)
    a.shot('hd_4')
    code = open(a.d + r'\roomcode.txt').read().strip()
    b.start(['-lanTest', '1/2/211', '-roomCodeField', code] + helper_args(mode, b, port, me_dir, out), hidden=True, seconds=120)
    time.sleep(2)
    if not b.open_rooms():
        return copies, 2
    b.click(JOIN, 'join by code', 0)
    if not a.wait(r'rooms: player \d joined', 20):
        return copies, 1
    time.sleep(5)
    a.click(BACK_OPTIONS, 'host leaves in the setup screen', 0)
    if not b.wait(r'rooms: the host left the setup screen', 20):
        return copies, 1
    time.sleep(2)
    b.shot('hd_3')
    return copies, 0


def inner(out, scene, mode):
    sys.stdout = sys.stderr = open(out + r'\inner.txt', 'w', buffering=1)
    u.SetProcessDPIAware()
    os.makedirs(out + r'\shots', exist_ok=True)
    t0 = time.time(); me_dir = os.path.dirname(os.path.abspath(__file__))
    port = 0; hub = None
    if mode == 'fake':
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
            s.bind(('127.0.0.1', 0)); port = s.getsockname()[1]
        open(out + r'\port.txt', 'w').write(str(port))
        hub = subprocess.Popen([sys.executable, '-I', me_dir + r'\fakeroom.py', 'hub', str(port), '--code', 'AB23CD', '--mesh-delay', '25'],
                               stdin=subprocess.PIPE, stderr=open(out + r'\hub.txt', 'w'), creationflags=0x08000000)
        time.sleep(1)
    copies, result = [], 1
    try:
        copies, result = {'way': way, 'mesh': meshcheck, 'hd': hd}.get(scene, screens)(out, mode, t0, port, me_dir, hub)
        for c in copies:
            c.log_summary()
    finally:
        for c in copies:
            c.kill()
        if hub is not None:
            hub.kill()
        for f in glob.glob(out + r'\id_*.txt'):
            os.remove(f)  # sign-in material: never kept
        print('%.0f s: windows closed, pictures %s' % (time.time() - t0, ' '.join(n for c in copies for n in c.got)), flush=True)
    return result


def cleanup(out):
    """Ends what a stopped run may leave: copies of LOSTEXE and the fake hub of this run (matched by its port)."""
    exe = os.environ['LOSTEXE'].replace("'", "''")
    port = open(out + r'\port.txt').read().strip() if os.path.exists(out + r'\port.txt') else 'none'
    ps = ("Get-CimInstance Win32_Process | Where-Object { $_.ExecutablePath -eq '%s' -or ($_.CommandLine -like '*fakeroom.py*' "
          "-and $_.CommandLine -like '* %s*') } | ForEach-Object { Stop-Process -Id $_.ProcessId -Force }" % (exe, port))
    subprocess.run(['powershell', '-NoProfile', '-Command', ps], capture_output=True)
    for f in glob.glob(out + r'\id_*.txt'):
        os.remove(f)


def main():
    out = os.path.abspath(sys.argv[1])
    scene = sys.argv[2] if len(sys.argv) > 2 else 'screens'
    mode = sys.argv[3] if len(sys.argv) > 3 else 'fake'
    global W, H
    res = sys.argv[4] if len(sys.argv) > 4 else '800x600'
    W, H = map(int, res.split('x'))
    if len(sys.argv) > 5 and sys.argv[5] == 'inner':
        sys.exit(inner(out, scene, mode))
    import safejob, mousewatch
    if os.path.exists(r'C:\zh64\WINDOW_RUN'):
        print('WINDOW_RUN exists, nothing started'); sys.exit(3)
    os.makedirs(out, exist_ok=True)
    mousewatch.check_exe(os.environ['LOSTEXE']); mousewatch.wait_idle()
    safejob.take_lock('roomui %s %s, 1 small visible window%s' % (scene, mode, ' + 1 hidden copy' if scene == 'way' else ''), 240)
    try:
        # the visible copy ends after LIMIT s at the latest (the inner script is ended, then everything of this run)
        mousewatch.wait_idle()
        p = subprocess.Popen([sys.executable, '-I', os.path.abspath(__file__), out, scene, mode, res, 'inner'], creationflags=0x08000000)
        mousewatch_run_until(p, LIMIT + 20)
    finally:
        cleanup(out)
        safejob.drop_lock()
    print(open(out + r'\inner.txt').read())
    os.makedirs(PICS, exist_ok=True)
    for f in sorted(glob.glob(out + r'\shots\shot_*.png')):
        dst = PICS + '\\rooms_' + os.path.basename(f)[5:]
        shutil.copy(f, dst); print('saved', dst)
    print('exit', p.returncode)


def mousewatch_run_until(p, seconds):
    """mousewatch.run for a process that is already started, with a time limit: ends it at once if the mouse gets confined or
    the user comes back (any input), or after seconds."""
    import mousewatch
    u.SetProcessDPIAware()
    before = mousewatch.confined(); start = time.time()
    while p.poll() is None:
        time.sleep(0.5)
        if not before and mousewatch.confined():
            p.kill(); u.ClipCursor(None); print('STOPPED: the mouse was confined'); break
        if mousewatch.idle_s() < 1.0:
            p.kill(); print('STOPPED: the user came back'); break
        if time.time() - start > seconds:
            p.kill(); print('STOPPED: time limit'); break
    p.wait()


main()
