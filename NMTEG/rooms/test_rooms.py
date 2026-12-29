"""Windowless test of NMTEGRooms.exe: plays the game's side of the protocol (standard library only).

    python test_rooms.py --exe <NMTEGRooms.exe> --config <epic config> --out <folder> [--only main|offline]

Uses the test transport (--test-transport): data between helpers goes over 127.0.0.1, no EOS P2P,
so no network port is opened. Every helper gets its own identity file; the identity of the player of this PC,
kept in the Windows credential store, is never used, read or replaced. A helper older than that is refused.
"""
import argparse, os, queue, random, re, socket, subprocess, sys, threading, time

CREATE_NO_WINDOW = 0x08000000
VERSION = "testversion 2.7.0"  # version text and release
RESULTS = []
CODES = []
IDENTITY_MARK = b"NMTEG own identity store 1"  # in the exe: test identities stay out of the Windows store


def ident(out, name):
    """The switches for the own identity of a helper; a helper that comes back takes the same name."""
    return ["--identity-file", os.path.join(out, name + ".id")]


def remove_idents(out):
    for f in os.listdir(out):  # they hold sign-in material
        if f.endswith(".id"):
            os.remove(os.path.join(out, f))


def protected(exe):
    """A helper without this mark would replace the player's own sign-in in the Windows store: never start one, not even once."""
    with open(exe, "rb") as f:
        return IDENTITY_MARK in f.read()


def check(name, ok, detail=""):
    RESULTS.append((name, bool(ok)))
    print(("PASS " if ok else "FAIL ") + name + (": " + detail if detail else ""), flush=True)
    return ok


class Helper:
    """One game: a loopback UDP socket and the helper process with its two pipes."""

    def __init__(self, name, args, out, env=None):
        if not protected(ARGS.exe):  # here, so that no script that uses this class can start such a helper
            sys.exit("refused: this helper would replace the player's own sign-in in the Windows store; build a newer one")
        self.name = name
        self.udp = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.udp.bind(("127.0.0.1", 0))
        self.udp.settimeout(0.2)
        self.port = self.udp.getsockname()[1]
        self.lines = queue.Queue()
        self.all = []
        self.helper_port = None
        assert "--identity-file" in args or "--test-room" in args, "a helper of a test needs its own identity"
        cmd = [ARGS.exe, "--config", ARGS.config, "--log", os.path.join(out, name + ".log")] + args
        self.p = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                                  creationflags=CREATE_NO_WINDOW, env=env)
        threading.Thread(target=self._read, daemon=True).start()

    def _read(self):
        for raw in self.p.stdout:
            line = raw.decode("utf-8", "replace").rstrip("\r\n")
            self.all.append((time.time(), line))
            self.lines.put(line)
        self.lines.put(None)

    def send(self, line):
        self.raw((line + "\n").encode("utf-8"))

    def raw(self, data):
        try:
            self.p.stdin.write(data)
            self.p.stdin.flush()
        except (OSError, ValueError):
            pass

    def expect(self, pattern, timeout=30):
        """Waits for a line matching pattern; all lines are kept in self.all. Returns the match or None."""
        end = time.time() + timeout
        rx = re.compile(pattern)
        while time.time() < end:
            try:
                line = self.lines.get(timeout=max(0.01, end - time.time()))
            except queue.Empty:
                break
            if line is None:
                self.lines.put(None)
                return None
            m = rx.match(line)
            if m:
                return m
        return None

    def seen(self, pattern):
        rx = re.compile(pattern)
        return any(rx.match(l) for _, l in self.all)

    def hello(self, version=VERSION):
        self.send("hello 1 %d %s" % (self.port, version))
        m = self.expect(r"ready (\d+)$", 10)
        if m:
            self.helper_port = int(m.group(1))
        return m

    def dgram(self, to, payload):
        self.udp.sendto(bytes([to]) + payload, ("127.0.0.1", self.helper_port))

    def recv(self, timeout=2.0):
        end = time.time() + timeout
        while time.time() < end:
            try:
                d, a = self.udp.recvfrom(4096)
            except (socket.timeout, OSError):
                continue
            if a == ("127.0.0.1", self.helper_port):
                return d
        return None

    def drain(self):
        n = 0
        self.udp.settimeout(0.05)
        while True:
            try:
                self.udp.recvfrom(4096)
                n += 1
            except (socket.timeout, OSError):
                break
        self.udp.settimeout(0.2)
        return n

    def close_stdin(self):
        try:
            self.p.stdin.close()
        except OSError:
            pass

    def kill(self):
        self.p.kill()

    def ended(self, timeout):
        try:
            self.p.wait(timeout)
            return True
        except subprocess.TimeoutExpired:
            return False

    def stop(self):
        if self.p.poll() is None:
            self.send("quit")
            if not self.ended(5):
                self.p.kill()
        self.udp.close()


def echo(a, b, a_num, b_num, size, label):
    time.sleep(0.5)
    a.drain(); b.drain()  # leftovers such as knocks
    payload = bytes(random.getrandbits(8) for _ in range(size))
    a.dgram(b_num, payload)
    want, end, d, stray = bytes([a_num]) + payload, time.time() + 3, None, 0
    while time.time() < end:  # late knocks may still come: skip them
        d = b.recv(max(0.05, end - time.time()))
        if d is None or d == want:
            break
        stray += 1
    return check(label, d == want, "got %s bytes%s" % (None if d is None else len(d), ", %d stray skipped" % stray if stray else ""))


def test_offline(out):
    """No internet at start: a proxy that does not exist for the helper's HTTP traffic."""
    env = dict(os.environ)
    for k in ("HTTP_PROXY", "HTTPS_PROXY", "ALL_PROXY", "http_proxy", "https_proxy", "all_proxy"):
        env[k] = "http://127.0.0.1:9"
    h = Helper("offline", ["--test-transport"] + ident(out, "offline"), out, env)
    try:
        check("offline: ready", h.hello())
        t = time.time()
        h.send("create")
        m = h.expect(r"(error \w+.*|room .*)$", 40)
        check("offline: clear error, no hang", m and m.group(1).startswith("error network"),
              "%s after %.1f s" % (m.group(1) if m else "nothing", time.time() - t))
    finally:
        h.stop()
    # NMTEGROOMS_ARGS counts only with --allow-env-args (the game gives it in its test mode)
    for allow in (False, True):
        f = os.path.join(out, "envargs-%d.log" % allow)
        e = dict(env); e["NMTEGROOMS_ARGS"] = '--log "%s"' % f
        h = Helper("envargs", ["--test-transport"] + ident(out, "offline") + (["--allow-env-args"] if allow else []), out, e)
        h.hello(); h.stop()
        check("NMTEGROOMS_ARGS %s" % ("used with --allow-env-args" if allow else "ignored without --allow-env-args"),
              os.path.exists(f) == allow)


def test_main(out):
    tt = ["--test-transport"]
    A = Helper("A", tt + ident(out, "A") + ["--max", "3"], out)
    hs = [A]
    try:
        check("A ready", A.hello())
        t = time.time()
        A.send("create")
        m = A.expect(r"room ([A-Z0-9]{6}) 1 1$", 40)
        if not check("A create", m, "%.1f s" % (time.time() - t)):
            return
        code = m.group(1)
        CODES.append(code)
        check("code alphabet", all(c in "23456789ABCDEFGHJKMNPQRSTUVWXYZ" for c in code))
        ns = subprocess.run(["netstat", "-ano", "-p", "UDP"], capture_output=True, text=True, errors="replace",
                            creationflags=CREATE_NO_WINDOW).stdout
        open_ports = [l for l in ns.splitlines() if l.split()[-1:] == [str(A.p.pid)] and "127.0.0.1:" not in l]
        check("helper opens no network port (test transport)", not open_ports, "%d" % len(open_ports))

        D = Helper("D", tt + ident(out, "D") + ["--test-search"], out); hs.append(D)
        check("D ready", D.hello("another 2.8.0"))
        time.sleep(4)  # signed in
        D.send("testsearch " + code)
        got = {}
        for _ in range(2):
            m2 = D.expect(r"testsearch (bucket|id) (\d+) (\S+)", 20)
            if m2:
                got[m2.group(1)] = m2
        mb, mi = got.get("bucket"), got.get("id")
        check("room not listed in a bucket search", mb and mb.group(2) == "0", mb.group(0) if mb else "no answer")
        print("   (search by id from outside: %s)" % (mi.group(0) if mi else "no answer"))
        D.send("join " + code)
        check("version check", D.expect(r"error version 2\.7\.0$", 30))
        D.send("join ZZZZZZ")
        check("wrong code", D.expect(r"error notfound", 30))
        D.send("join 0O1IL5")
        check("bad code", D.expect(r"error notfound", 5))

        C = Helper("C", tt + ident(out, "C"), out); hs.append(C)
        check("C ready", C.hello())
        time.sleep(3)
        B = Helper("B", tt + ident(out, "B"), out); hs.append(B)
        check("B ready", B.hello())
        t = time.time()
        B.send("join " + code.lower())
        check("B join", B.expect(r"room %s 2 1$" % code, 40), "%.1f s" % (time.time() - t))
        check("A sees B", A.expect(r"peer 2 joined", 15))
        check("B sees A", B.expect(r"peer 1 joined", 15) or B.seen(r"peer 1 joined"))
        check("A: B connected", A.expect(r"peer 2 connected direct", 15))

        echo(A, B, 1, 2, 300, "data A->B")
        echo(B, A, 2, 1, 300, "data B->A")
        echo(A, B, 1, 2, 1100, "data 1100 bytes")
        A.dgram(2, b"x" * 1102)
        check("1102 bytes dropped", B.recv(1) is None)
        payload = b"broadcast"
        B.dgram(255, payload)
        check("255 = everybody else", A.recv(3) == bytes([2]) + payload)
        A.dgram(1, b"self")
        A.dgram(7, b"nobody")
        check("own and empty numbers dropped", B.recv(1) is None and A.recv(0.5) is None)

        # latency through two helpers, there and back
        rtt = []
        for i in range(200):
            t0 = time.perf_counter()
            A.dgram(2, i.to_bytes(4, "little") + b"r" * 200)
            d = B.recv(1)
            if d:
                B.dgram(1, d[1:])
                e = A.recv(1)
                if e:
                    rtt.append((time.perf_counter() - t0) * 1000)
            time.sleep(0.005)
        rtt.sort()
        check("round trip game->game->game", len(rtt) >= 198 and rtt[len(rtt) // 2] < 6,
              "%d of 200, median %.2f ms, 95%% %.2f ms" % (len(rtt), rtt[len(rtt) // 2] if rtt else -1,
                                                        rtt[len(rtt) * 95 // 100] if rtt else -1))

        # garbage on both channels of A, then A must still work
        g = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        g.bind(("127.0.0.1", 0))
        for _ in range(200):
            g.sendto(os.urandom(random.randint(0, 1500)), ("127.0.0.1", A.helper_port))
        g.close()
        A.raw(os.urandom(3000).replace(b"\n", b"") + b"\n")
        A.raw(b"y" * 20000 + b"\n")
        A.send("bogus command 1 2 3")
        A.send("join")
        A.send("hello 9 1 x")
        A.raw(b"\xff\xfe\x00\n")
        d = B.recv(0.5)
        check("garbage not forwarded", d is None, "B got %d bytes" % len(d) if d else "")
        echo(A, B, 1, 2, 500, "A works after garbage")

        A.send("lock")
        time.sleep(2)
        C.send("join " + code)
        check("locked room refuses a new player", C.expect(r"error locked", 30))

        # killed helper of B, then B comes back with its identity
        t = time.time()
        B.kill()
        check("B game sees the helper end", B.expect(r"$^", 5) is None and B.ended(2))
        m = A.expect(r"peer 2 left", 90)
        check("A sees killed B leave", m, "%.1f s" % (time.time() - t) if m else "not within 90 s")
        B.stop(); hs.remove(B)
        B2 = Helper("B2", tt + ident(out, "B"), out); hs.append(B2)
        check("B2 ready", B2.hello())
        t = time.time()
        B2.send("join " + code)
        check("B returns with the same number while locked", B2.expect(r"room %s 2 1$" % code, 40),
              "%.1f s" % (time.time() - t))
        check("A sees B back", A.expect(r"peer 2 joined", 15))
        time.sleep(1.5)
        echo(B2, A, 2, 1, 200, "data after return")

        A.send("unlock")
        time.sleep(2)
        C.send("join " + code)
        check("C joins after unlock", C.expect(r"room %s 3 1$" % code, 40))
        check("D ready again", D.hello())
        D.send("join " + code)
        check("full room", D.expect(r"error full", 30))

        # flood from A's game to C: C forwards at most its limit and stays alive
        time.sleep(1.5)
        C.drain()
        t0 = time.time(); sent = 0
        while time.time() - t0 < 1.0:
            for _ in range(50):
                A.dgram(3, b"f" * 100)
                sent += 1
        got = C.drain()
        check("flood limited", got <= 4500, "sent %d, forwarded %d" % (sent, got))
        time.sleep(1.2)
        echo(A, C, 1, 3, 100, "C works after flood")

        # killed game of B2 (stdin closed): helper ends, A sees it at once
        t = time.time()
        B2.close_stdin()
        check("helper ends when the game dies", B2.ended(5), "%.1f s" % (time.time() - t))
        m = A.expect(r"peer 2 left", 20)
        check("A sees B2 leave", m, "%.1f s" % (time.time() - t) if m else "")
        hs.remove(B2); B2.udp.close()

        # owner leaves: C becomes owner, A comes back with number 1
        A.send("leave")
        check("A left", A.expect(r"closed left", 10))
        m = C.expect(r"owner (\d)", 30)
        check("owner moves to C", m and m.group(1) == "3", m.group(0) if m else "")
        A.send("join " + code)
        check("old owner returns with number 1", A.expect(r"room %s 1 3$" % code, 40))
        time.sleep(1.5)
        echo(C, A, 3, 1, 100, "data with the new owner")
    finally:
        for h in hs:
            h.stop()


def rooms_of(h, wait=20):
    """Asks for the list of open rooms. Returns {code: fields} or None on an error."""
    while not h.lines.empty():
        h.lines.get()
    h.send("list 1")
    found, end = {}, time.time() + wait
    while time.time() < end:
        try:
            line = h.lines.get(timeout=max(0.01, end - time.time()))
        except queue.Empty:
            return None
        if line is None:
            return None
        t = line.split("\t")
        if t[:2] == ["list", "room"]:
            found[t[2]] = t[3:]
        elif t[:2] == ["list", "end"]:
            return found
        elif t[:2] == ["list", "error"]:
            return None
    return None


def until(h, code, want, wait):
    """Asks until the room is in the list (or gone). Returns the seconds, None when it never came to that."""
    t = time.time()
    while time.time() - t < wait:
        r = rooms_of(h)
        if r is not None and (code in r) == want:
            return time.time() - t
        time.sleep(1)
    return None


def test_links(out, repeats, p2p=False):
    """After "joined" the game must hear "connected". Counted apart: the first join after the start of the helper, and joining again
    soon after leaving, with one helper that keeps running. p2p: real links, as players have them."""
    tt = [] if p2p else ["--test-transport"]
    A = Helper("lA", tt + ident(out, "lA"), out); hs = [A]

    def join(B, code):
        n = len(A.all)
        B.send("join " + code)
        t = time.time()
        m = B.expect(r"room %s (\d) 1$" % code, 40)  # another number for each new identity: the table remembers the ones that left
        if not m:
            return "no room"
        guest = B.expect(r"peer 1 connected (\w+)", 20)
        waited = time.time() - t
        time.sleep(1.5)
        owner = any(l.startswith("peer %s connected" % m.group(1)) for _, l in A.all[n:])
        kinds.append((guest.group(1) if guest else "none", round(waited, 1)))
        return "ok" if guest and owner else "guest not told" if owner else "owner not told" if guest else "neither told"
    try:
        A.hello(); A.send("create"); m = A.expect(r"room (\w{6}) 1 1$", 40); code = m.group(1) if m else ""; CODES.append(code)
        for case in ("first join after the start", "again soon after leaving"):
            kinds, got, B = [], {}, None
            for i in range(repeats + (1 if case.startswith("again") else 0)):
                if B is None or case.startswith("first"):
                    # One identity for all of them: Epic locks a computer out that makes many new ones in a short time.
                    B = Helper("lB%s%d" % (case[0], i), tt + ident(out, "lB"), out); hs.append(B); B.hello()
                w = join(B, code)
                if case.startswith("first") or i:  # the first join of the second case only opens it
                    got[w] = got.get(w, 0) + 1
                if w == "no room":
                    print("  ", [l for _, l in B.all][-4:]); break
                B.send("leave"); B.expect(r"closed left$", 10); time.sleep(2.5)  # soon enough to leave while an update of the room is on its way
                if case.startswith("first"):
                    B.stop(); hs.remove(B)
            check("links %s: %s" % ("real" if p2p else "test transport", case), got == {"ok": repeats}, "%s of %d; %s" % (got, repeats, kinds))
            if B in hs:
                B.stop(); hs.remove(B)
    finally:
        for h in hs:
            h.stop()


def test_open(out):
    """Open rooms with real Epic lobbies; every test helper marks its rooms, so players never see them."""
    tt = ["--test-transport"]
    A, B, C = (Helper(n, tt + ident(out, n), out) for n in ("oA", "oB", "oC"))
    D = Helper("oD", tt + ident(out, "oD"), out)
    E = Helper("oE", tt + ident(out, "oE"), out)
    hs = [A, B, C, D, E]
    info = "info\t1\t4\t1\t0123ABCD\tTwilight Flame\tSergey\tBez rasha"
    try:
        for h in (A, B, C):
            h.hello()
        D.hello("otherversion 2.6.0")
        E.hello("othergame 2.7.0")
        A.send("create open"); m = A.expect(r"room (\w{6}) 1 1$"); code = m.group(1) if m else ""
        check("open: room created", m)
        C.send("create"); m = C.expect(r"room (\w{6}) 1 1$"); closed = m.group(1) if m else ""
        r = rooms_of(B)
        check("open: not listed before the game told what it plays", r is not None and code not in r, str(r))
        A.send(info)
        t = until(B, code, True, 20)
        check("open: the room is in the list of another player", t is not None, "after %.1f s" % (t or -1))
        r = rooms_of(B) or {}
        check("open: what the list tells", r.get(code) == ["0", "2.7.0", "1", "4", "1", "0123ABCD", "Twilight Flame", "Sergey", "Bez rasha"], str(r.get(code)))
        check("open: the closed room is not in the list", closed and closed not in r)
        r = rooms_of(D) or {}
        check("open: another version is marked", r.get(code, [""])[0] == "2", str(r.get(code)))
        D.send("join " + code); m = D.expect(r"error (.*)$", 30)
        check("open: another version does not get in with the code either", m and m.group(1) == "version 2.7.0", m.group(1) if m else "nothing")
        E.send("list 2"); E.expect("list\tend", 20)
        lines = [l for _, l in E.all if l.startswith("list\troom\t" + code)]
        check("open: the other game of the same release is marked", lines and lines[-1].split("\t")[3] == "1", str(lines[-1:]))
        B.send("join " + code)
        check("open: joined from the list", B.expect(r"room %s 2 1$" % code))
        check("open: the game is told that the room is open", B.seen("kind open$") and A.seen("kind open$") and not C.seen("kind open$"))
        A.expect(r"mesh ok", 10)
        echo(B, A, 2, 1, 900, "open: data works")
        A.send(info.replace("info\t1", "info\t2"))
        time.sleep(3); r = rooms_of(E) or {}
        check("open: the number of players follows", r.get(code, ["", "", ""])[2] == "2", str(r.get(code)))
        A.send("kick 2")
        check("open: the removed player is told", B.expect(r"closed kicked$", 15))
        check("open: the owner sees it", A.expect(r"peer 2 left$", 5) or A.seen(r"peer 2 left$"))
        time.sleep(2); r = rooms_of(B)
        check("open: the removed player does not see the room any more", r is not None and code not in r)
        B.send("join " + code)
        m = B.expect(r"error (\w+)", 30)
        check("open: and cannot come back by the code", m and m.group(1) == "removed", m.group(1) if m else "nothing")
        C.send("leave"); C.expect(r"closed left$", 10)
        C.send("join " + code)
        check("open: another player gets the free number", C.expect(r"room %s 2 1$" % code))
        A.send("lock"); t = until(B, code, False, 15)
        E_ = until(E, code, False, 15)
        check("open: not listed while a match runs", E_ is not None, "%.1f s" % (E_ or -1))
        A.send("unlock"); t = until(E, code, True, 15)
        check("open: listed again after the match", t is not None, "%.1f s" % (t or -1))
        A.send("leave"); A.expect(r"closed left$", 10); m = C.expect(r"owner 2$", 20); t = until(E, code, False, 20)
        time.sleep(6); r = rooms_of(E)
        check("open: not listed with the game of the owner who left", m and t is not None and r is not None and code not in r, "%.1f s" % (t or -1))
        C.send(info.replace("Sergey", "Oleg")); t = until(E, code, True, 20); r = rooms_of(E) or {}
        check("open: listed again with the game of the new owner", r.get(code, [""] * 9)[7] == "Oleg", str(r.get(code)))
        C.send("leave"); C.expect(r"closed left$", 10); t = until(E, code, False, 20)
        check("open: gone after the last player left", t is not None, "%.1f s" % (t or -1))
        A.send("create open"); m = A.expect(r"room (\w{6}) 1 1$"); code = m.group(1) if m else ""
        A.send(info); until(E, code, True, 20)
        A.kill(); t = until(E, code, False, 150)
        check("open: gone after the owner crashed", t is not None, "%.1f s" % (t or -1))
        C.send("create"); m = C.expect(r"room (\w{6}) 1 1$"); closed = m.group(1) if m else ""
        C.send(info); C.send("kick 2"); time.sleep(2); r = rooms_of(E)
        check("open: a closed room with info stays closed", m and r is not None and closed not in r)
    finally:
        for h in hs:
            h.stop()
    L = Helper("oL", ["--test-list", "60"] + tt + ident(out, "oL"), out)
    try:
        L.hello(); r = rooms_of(L) or {}
        bad = [v for v in r.values() if any(ord(c) < 32 or 0x202A <= ord(c) <= 0x202E or 0x300 <= ord(c) < 0x370 or len(f) > 40 for f in v for c in f)]
        check("open: 60 made up rooms, no harmful text", len(r) == 60 and not bad, "%d, %s" % (len(r), bad[:2]))
    finally:
        L.stop()


def test_texts(out):
    """The longest texts of an open room reach the list of the others whole; emoji, which the game cannot draw, are left out."""
    A, B = (Helper(n, ["--test-transport"] + ident(out, n), out) for n in ("tA", "tB"))
    try:
        A.hello(); B.hello()
        A.send("create open"); m = A.expect(r"room (\w{6}) 1 1$", 40); code = m.group(1) if m else ""
        for name, a, b, c in (("Cyrillic", "\u0416" * 40, "\u0429" * 12, "\u042e" * 28), ("3 bytes", "\u4e2d" * 40, "\u6587" * 12, "\u5b57" * 28), ("emoji", "map" + "\U0001F600" * 20, "me" + "\U0001F680" * 6, "\U0001F3AE" * 14),
                ("too long", "\u0416" * 90, "\u0429" * 50, "\u042e" * 90)):
            A.send("info\t8\t8\t2\tFFFFFFFF\t%s\t%s\t%s" % (a, b, c)); time.sleep(4)
            v = (rooms_of(B) or {}).get(code)
            check("texts: %s" % name, v and v[6:9] == (["map", "me", "-"] if name == "emoji" else [a[:40], b[:12], c[:28]]), "%s letters" % [len(x) for x in v[6:9]] if v else "not listed")
        A.send("leave"); A.expect(r"closed left$", 10)
    finally:
        A.stop(); B.stop()


def suspend(pid, on):
    import ctypes
    k32, nt = ctypes.windll.kernel32, ctypes.windll.ntdll
    h = k32.OpenProcess(0x0800, False, pid)  # PROCESS_SUSPEND_RESUME
    (nt.NtSuspendProcess if on else nt.NtResumeProcess)(h)
    k32.CloseHandle(h)


def watch(h, seconds, t0):
    """Collects all lines of h for some seconds, with the time since t0."""
    got = []
    end = time.time() + seconds
    while time.time() < end:
        try:
            line = h.lines.get(timeout=0.5)
        except queue.Empty:
            continue
        if line is None:
            break
        got.append("%6.1f %s" % (time.time() - t0, line))
    return got


def test_owner_lost(out):
    """What Epic does with a room whose owner is silent for 5.5 minutes (process suspended, as without internet)."""
    tt = ["--test-transport"]
    A = Helper("A", tt + ident(out, "A"), out)
    hs = [A]
    try:
        check("A ready", A.hello())
        A.send("create")
        m = A.expect(r"room ([A-Z0-9]{6}) 1 1$", 40)
        if not check("A create", m):
            return
        code = m.group(1); CODES.append(code)
        time.sleep(3)
        B = Helper("B", tt + ident(out, "B"), out); hs.append(B)
        B.hello()
        B.send("join " + code)
        if not check("B join", B.expect(r"room %s 2 1$" % code, 40)):
            return
        A.send("lock"); B.send("lock")
        time.sleep(3)
        t0 = time.time()
        suspend(A.p.pid, True)
        seen = watch(B, 330, t0)
        print("B while the owner is silent:\n  " + "\n  ".join(seen), flush=True)
        check("B gets the room", any(re.search(r"owner 2$", l) for l in seen))
        suspend(A.p.pid, False)
        t1 = time.time()
        seenA = watch(A, 60, t1)
        seenB = watch(B, 1, t1)
        print("A after it is back:\n  " + "\n  ".join(seenA), flush=True)
        print("B after A is back:\n  " + "\n  ".join(seenB), flush=True)
        A.drain(); B.drain()
        echo(A, B, 1, 2, 200, "data A->B after the owner is back")
        echo(B, A, 2, 1, 200, "data B->A after the owner is back")
        B.send("leave"); B.expect(r"closed left", 10)
        time.sleep(5)
        C = Helper("C", tt + ident(out, "C"), out); hs.append(C)
        C.hello()
        C.send("join " + code)
        m = C.expect(r"(room|error) .*", 40)
        check("room still locked for strangers", m and m.group(0).startswith("error locked"), m.group(0) if m else "")
    finally:
        for h in hs:
            h.stop()


def epic_out(out, tag, outage, lock, limit=15):
    """Two helpers in a test room (no Epic, no sign-in); 8 s after their link Epic "is out" for <outage> s. Returns helpers and the start of the outage."""
    socks = [socket.socket(socket.AF_INET, socket.SOCK_DGRAM) for _ in range(2)]
    for s in socks:
        s.bind(("127.0.0.1", 0))
    ports = ",".join(str(s.getsockname()[1]) for s in socks)
    for s in socks:
        s.close()
    for k in range(2):  # the logs are read below: no lines of an earlier run
        f = os.path.join(out, "%s-%s.log" % (tag, "AB"[k]))
        if os.path.exists(f):
            os.remove(f)
    hs = [Helper("%s-%s" % (tag, "AB"[k]), ["--test-room", "%d:%s" % (k + 1, ports), "--test-lose-epic", "8:%d" % outage,
                                          "--test-lost-limit", str(limit)], out) for k in range(2)]
    for k, h in enumerate(hs):
        h.hello()
        h.send("create")
        if not check("%s: %s in the room" % (tag, "AB"[k]), h.expect(r"room TESTAA %d 1$" % (k + 1), 10)):
            return hs, 0
        if lock:
            h.send("lock")
    out_now = all(h.expect(r"peer \d connected", 10) for h in hs) and wait_log(hs, "test: Epic is out", 15) is not None
    check(tag + ": outage starts", out_now)
    return hs, time.time() if out_now else 0


def log_text(h, out):
    return open(os.path.join(out, h.name + ".log"), encoding="utf-8", errors="replace").read()


def wait_log(hs, pattern, timeout):
    """Waits until the logs of all helpers hold the pattern; returns the seconds it took or None."""
    t = time.time()
    while time.time() - t < timeout:
        if all(re.search(pattern, log_text(h, ARGS.out)) for h in hs):
            return time.time() - t
        time.sleep(0.2)
    return None


def closed_at(h, t0):
    return [round(t - t0, 1) for t, l in h.all if l.startswith("closed lost")]


def test_epicout(out):
    """Epic's services are out while the players still reach each other, in a room without Epic (limit without the room: 15 s instead of 300)."""
    def end(hs):
        for h in hs:
            h.stop()

    if ARGS.case in ("", "match"):  # a match with a link outlives the limit, then everybody is back in the room
        hs, t0 = epic_out(out, "match", 100, True)
        try:
            if t0:
                A, B = hs
                for at in (25, 95):
                    time.sleep(max(0, t0 + at - time.time()))
                    echo(A, B, 1, 2, 300, "match: data A->B %d s after the loss" % at)
                    echo(B, A, 2, 1, 1100, "match: data B->A %d s after the loss" % at)
                check("match: not closed", not closed_at(A, t0) and not closed_at(B, t0), "%s %s" % (closed_at(A, t0), closed_at(B, t0)))
                tries = [log_text(h, out).count("test: rejoin") for h in hs]
                check("match: calm tries", all(12 <= n <= 16 for n in tries), "%s in 100 s" % tries)
                back = wait_log(hs, r"test: back in the room", 60)
                check("match: both back in the room", back is not None, "%.0f s after the loss" % (time.time() - t0))
                time.sleep(6)
                check("match: numbers and links stay", not any(re.match(r"closed|room|peer \d interrupted", l) for h in hs for t, l in h.all if t > t0))
                echo(A, B, 1, 2, 300, "match: data after the return")
        finally:
            end(hs)
    if ARGS.case in ("", "nolink"):  # the last link dies during the outage: the limit counts from then
        hs, t0 = epic_out(out, "nolink", 80, True)
        try:
            if t0:
                time.sleep(max(0, t0 + 25 - time.time()))
                check("nolink: open while linked", not closed_at(hs[0], t0))
                hs[1].kill()
                hs[0].expect(r"closed lost", 30)
                c = closed_at(hs[0], t0)
                check("nolink: closed 15 s after the last link", c and 25 + 14 <= c[0] <= 25 + 21, str(c))
        finally:
            end(hs)
    if ARGS.case in ("", "nomatch"):  # outside a match nothing changes
        hs, t0 = epic_out(out, "nomatch", 60, False)
        try:
            if t0:
                for h in hs:
                    h.expect(r"closed lost", 30)
                c = [closed_at(h, t0) for h in hs]
                check("nomatch: closed at the limit", all(x and 13 <= x[0] <= 18 for x in c), str(c))
        finally:
            end(hs)


def test_long(out, minutes):
    """A room open for more than an hour: the sign-in has to be renewed, then the room still works."""
    tt = ["--test-transport"]
    A = Helper("long", tt + ident(out, "long"), out)
    hs = [A]
    try:
        check("long: ready", A.hello())
        A.send("create")
        m = A.expect(r"room ([A-Z0-9]{6}) 1 1$", 40)
        if not check("long: create", m):
            return
        code = m.group(1); CODES.append(code)
        A.send("lock")
        t0 = time.time()
        log = os.path.join(out, "long.log")
        while time.time() - t0 < minutes * 60:
            if A.p.poll() is not None:
                break
            time.sleep(30)
        text = open(log, encoding="utf-8", errors="replace").read()
        check("long: helper alive", A.p.poll() is None)
        check("long: sign-in renewed", "renewing" in text and text.count("signed in") >= 2)
        A.send("unlock")
        time.sleep(5)
        B = Helper("longB", tt + ident(out, "longB"), out); hs.append(B)
        B.hello()
        B.send("join " + code)
        check("long: join after %d minutes" % minutes, B.expect(r"room %s 2 1$" % code, 40))
        time.sleep(1.5)
        echo(A, B, 1, 2, 300, "long: data")
        text = open(log, encoding="utf-8", errors="replace").read()
        check("long: no failed room update", "room update:" not in text)
    finally:
        for h in hs:
            h.stop()


def stats(v):
    v = sorted(v)
    if not v:
        return "none"
    return "median %.1f, 95%% %.1f, worst %.1f ms" % (v[len(v) // 2], v[len(v) * 95 // 100], v[-1])


def stream(a, b, a_num, b_num, rate, size, secs):
    """a's game sends rate packets per second to b; b's game sends each back. Returns sent and round trips (ms)."""
    import select, struct
    a.udp.setblocking(False); b.udp.setblocking(False)
    sent, rtts = 0, []
    t0 = time.perf_counter(); nxt = t0; end = t0 + secs
    while time.perf_counter() < end + 3:
        now = time.perf_counter()
        if nxt <= now < end:
            a.udp.sendto(bytes([b_num]) + struct.pack("<Id", sent, now) + b"s" * (size - 12), ("127.0.0.1", a.helper_port))
            sent += 1; nxt += 1.0 / rate
        r, _, _ = select.select([a.udp, b.udp], [], [], 0.001)
        for s in r:
            try:
                d, addr = s.recvfrom(4096)
            except OSError:
                continue
            if s is b.udp and addr == ("127.0.0.1", b.helper_port) and d[0] == a_num:
                b.udp.sendto(bytes([a_num]) + d[1:], ("127.0.0.1", b.helper_port))
            elif s is a.udp and addr == ("127.0.0.1", a.helper_port) and d[0] == b_num and len(d) >= 13:
                rtts.append((time.perf_counter() - struct.unpack("<Id", d[1:13])[1]) * 1000)
    a.udp.settimeout(0.2); b.udp.settimeout(0.2)
    return sent, rtts


def burst(a, b, b_num, total, size, spread):
    """750 KB from a's game to b's game, back to back (spread 0) or spread over some seconds."""
    import select, struct
    n = total // size + 1
    b.udp.setblocking(False)
    t0 = time.perf_counter()
    got, last = set(), t0
    for i in range(n):
        a.udp.sendto(bytes([b_num]) + struct.pack("<I", i) + b"b" * (size - 4), ("127.0.0.1", a.helper_port))
        if spread:
            while time.perf_counter() < t0 + spread * (i + 1) / n:
                pass
        while True:
            try:
                d, addr = b.udp.recvfrom(4096)
            except OSError:
                break
            got.add(struct.unpack("<I", d[1:5])[0]); last = time.perf_counter()
    while time.perf_counter() < t0 + spread + 10 and len(got) < n:
        r, _, _ = select.select([b.udp], [], [], 0.01)
        if r:
            try:
                d, addr = b.udp.recvfrom(4096)
                got.add(struct.unpack("<I", d[1:5])[0]); last = time.perf_counter()
            except OSError:
                pass
    b.udp.settimeout(0.2)
    return n, len(got), last - t0


def wait_connected(a, b, a_num, b_num, timeout=60, since=0):
    t = time.time()
    while time.time() - t < timeout:
        b.dgram(a_num, b"knock")
        if any(re.match(r"peer %d connected" % b_num, l) for ts, l in a.all if ts >= since) and \
           any(re.match(r"peer %d connected" % a_num, l) for _, l in b.all):
            return True
        time.sleep(0.1)
    return False


def test_p2p(out, relay, open_room=False):
    """Real EOS P2P between two helpers on this PC: connect time, delay, loss, bursts, a killed helper."""
    tag = ("open " if open_room else "") + ("relay" if relay else "direct")
    extra = ["--open-relay" if open_room else "--relay"] if relay else []
    A = Helper("p2p-%s-A" % tag, ident(out, "p2p-A") + extra, out)
    hs = [A]
    try:
        A.hello()
        A.send("create open" if open_room else "create")
        m = A.expect(r"room ([A-Z0-9]{6}) 1 1$", 40)
        if not check(tag + ": create", m):
            return
        code = m.group(1); CODES.append(code)
        time.sleep(3)
        B = Helper("p2p-%s-B" % tag, ident(out, "p2p-B") + extra, out); hs.append(B)
        for h in (A, B):
            h.udp.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 4 << 20)
        B.hello()
        t = time.time()
        B.send("join " + code)
        ok = B.expect(r"room %s 2 1$" % code, 40)
        tj = time.time() - t
        con = ok and wait_connected(A, B, 1, 2)
        kind = [l for _, l in A.all if l.startswith("peer 2 connected")]
        check(tag + ": connected", con, "join %.1f s, connected %.1f s after the join command (%s)" % (tj, time.time() - t, kind[:1]))
        if not con:
            return
        if relay:
            check(tag + ": only over the relay", A.seen("peer 2 connected relay$") and B.seen("peer 1 connected relay$")
                  and not A.seen("peer 2 connected direct") and not B.seen("peer 1 connected direct"))
        time.sleep(2); A.drain(); B.drain()
        sent, r = stream(A, B, 1, 2, 30, 250, 30)
        check(tag + ": 30/s x 250 B for 30 s", len(r) >= sent * 0.99, "sent %d, back %d, loss %.2f %%, there and back %s" % (sent, len(r), 100.0 * (sent - len(r)) / max(1, sent), stats(r)))
        sent, r = stream(A, B, 1, 2, 30, 1100, 10)
        check(tag + ": 30/s x 1100 B for 10 s", len(r) >= sent * 0.99, "sent %d, back %d, loss %.2f %%, there and back %s" % (sent, len(r), 100.0 * (sent - len(r)) / max(1, sent), stats(r)))
        A.drain(); B.drain()
        n, got, dur = burst(A, B, 2, 750000, 1100, 0)
        check(tag + ": 750 KB back to back", got >= n * 0.99, "%d of %d packets, last after %.2f s" % (got, n, dur))
        time.sleep(2); A.drain(); B.drain()
        n, got, dur = burst(A, B, 2, 750000, 1100, 1.0)
        check(tag + ": 750 KB over 1 s", got >= n * 0.99, "%d of %d packets, last after %.2f s" % (got, n, dur))
        # B's helper is killed and comes back (with its identity)
        time.sleep(2)
        t = time.time()
        B.kill(); B.ended(5)
        B.stop(); hs.remove(B)
        B2 = Helper("p2p-%s-B2" % tag, ident(out, "p2p-B") + extra, out); hs.append(B2)
        B2.udp.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 4 << 20)
        B2.hello()
        B2.send("join " + code)
        ok = B2.expect(r"room %s 2 1$" % code, 40)
        con = ok and B2.expect(r"peer 1 connected", 60)  # A may keep its old link if it still works
        check(tag + ": killed helper comes back with number 2 and data", con and echo(B2, A, 2, 1, 300, tag + ": data after return"),
              "connected %.1f s after the kill" % (time.time() - t))
        print("  A saw: " + ", ".join("%s" % l for _, l in A.all if l.startswith("peer")), flush=True)
        time.sleep(1); A.drain(); B2.drain()
        sent, r = stream(A, B2, 1, 2, 30, 250, 10)
        check(tag + ": after return 30/s x 250 B", len(r) >= sent * 0.99, "sent %d, back %d, there and back %s" % (sent, len(r), stats(r)))
    finally:
        for h in hs:
            h.stop()


def test_back(out, repeats):
    """Relay: the helper of a player is killed and comes back; the loss in each 10 s after that."""
    A = Helper("bkA", ident(out, "bkA") + ["--relay"], out); hs = [A]
    try:
        A.hello(); A.send("create"); m = A.expect(r"room (\w{6}) 1 1$", 40); code = m.group(1) if m else ""; CODES.append(code)
        B = Helper("bkB0", ident(out, "bkB") + ["--relay"], out); hs.append(B)
        B.hello(); B.send("join " + code); check("back: joined", B.expect(r"room %s 2 1$" % code, 40) and wait_connected(A, B, 1, 2)); time.sleep(2)
        sent, r = stream(A, B, 1, 2, 30, 250, 10); print("  before: sent %d, back %d, %s" % (sent, len(r), stats(r)), flush=True)
        for i in range(1, repeats + 1):
            B.kill(); B.ended(5); B.stop(); hs.remove(B); t = time.time()
            B = Helper("bkB%d" % i, ident(out, "bkB") + ["--relay"], out); hs.append(B)
            B.hello(); B.send("join " + code)
            con = B.expect(r"room %s 2 1$" % code, 40) and B.expect(r"peer 1 connected", 60)
            row = []; dt = time.time() - t
            for k in range(6):
                A.drain(); B.drain(); sent, r = stream(A, B, 1, 2, 30, 250, 10); row.append("%d/%d" % (len(r), sent))
            check("back %d: linked again" % i, con, "%.1f s after the kill; back/sent for each 10 s: %s; last %s" % (dt, " ".join(row), stats(r)))
    finally:
        for h in hs:
            h.stop()


def test_mixed(out):
    """An open room with one guest who gets a direct link and one who gets only the relay."""
    A, B, C = Helper("mixA", ident(out, "mixA"), out), Helper("mixB", ident(out, "mixB"), out), Helper("mixC", ident(out, "mixC") + ["--relay"], out)
    try:
        for h in (A, B, C):
            h.hello()
        A.send("create open"); m = A.expect(r"room (\w{6}) 1 1$", 40); code = m.group(1) if m else ""; CODES.append(code)
        B.send("join " + code); check("mixed: second player", B.expect(r"room %s 2 1$" % code, 40))
        C.send("join " + code); check("mixed: third player", C.expect(r"room %s 3 1$" % code, 40))
        end = time.time() + 40
        want = [(A, "peer 2 connected direct"), (A, "peer 3 connected relay"), (B, "peer 1 connected direct"), (B, "peer 3 connected relay"),
                (C, "peer 1 connected relay"), (C, "peer 2 connected relay")]
        while time.time() < end and not all(h.seen(p + "$") for h, p in want):
            time.sleep(0.5)
        check("mixed: one direct, one over the relay", all(h.seen(p + "$") for h, p in want), "; ".join(h.name + " " + l for h in (A, B, C) for _, l in h.all if "connected" in l))
        time.sleep(3)
        check("mixed: everybody is linked", all([l for _, l in h.all if l.startswith("mesh")][-1:] == ["mesh ok"] for h in (A, B, C)))
        for a, b, x, y in ((A, B, 1, 2), (A, C, 1, 3), (B, C, 2, 3)):
            a.drain(); b.drain(); sent, r = stream(a, b, x, y, 30, 250, 10)
            check("mixed: %d with %d" % (x, y), len(r) >= sent * 0.98, "sent %d, back %d, there and back %s" % (sent, len(r), stats(r)))
    finally:
        for h in (A, B, C):
            h.stop()


def test_idfile(out):
    """--identity-file: 4 helpers start in the same second, each with its own identity; a killed one returns."""
    tt = ["--test-transport"]
    ids = [os.path.join(out, "id%d.txt" % k) for k in range(4)]
    for f in ids:
        if os.path.exists(f):
            os.remove(f)
    hs = [Helper("idf%d" % k, tt + ["--identity-file", ids[k]], out) for k in range(4)]
    try:
        for h in hs:
            h.hello()
        hs[0].send("create")
        m = hs[0].expect(r"room ([A-Z0-9]{6}) 1 1$", 40)
        if not check("idfile: create", m):
            return
        code = m.group(1); CODES.append(code)
        for h in hs[1:]:
            h.send("join " + code)
        nums = []
        for h in hs[1:]:
            m = h.expect(r"room %s (\d) 1$" % code, 40)
            nums.append(int(m.group(1)) if m else 0)
        check("idfile: 4 copies started together get numbers 2, 3, 4", sorted(nums) == [2, 3, 4], str(nums))
        check("idfile: 4 identity files", all(os.path.exists(f) for f in ids))
        k = nums.index(3) + 1 if 3 in nums else 2
        hs[0].send("lock")
        time.sleep(2)
        hs[k].kill(); hs[k].ended(5); hs[k].stop()
        hs[k] = Helper("idf%dr" % k, tt + ["--identity-file", ids[k]], out)
        hs[k].hello()
        hs[k].send("join " + code)
        check("idfile: killed copy returns with its number while locked", hs[k].expect(r"room %s 3 1$" % code, 40))
        echo(hs[k], hs[0], 3, 1, 200, "idfile: data after return")
    finally:
        for h in hs:
            h.stop()
        for f in ids:  # they hold sign-in material
            if os.path.exists(f):
                os.remove(f)


def mesh_start(out, tag, relay_flags, ids, limit=20.0, extra=None, hold=0):
    """One start of 4 helpers at once with real P2P. Returns (ok, detail)."""
    import select
    hs = []
    try:
        extra = extra or [[], [], [], []]
        hs = [Helper("%s-%d" % (tag, k), ["--identity-file", ids[k]] + (["--relay"] if relay_flags[k] else []) + extra[k], out) for k in range(4)]
        for h in hs:
            if not h.hello():
                return False, "no ready"
        hs[0].send("create")
        m = hs[0].expect(r"room ([A-Z0-9]{6}) 1 1$", 40)
        if not m:
            return False, "no room"
        code = m.group(1); CODES.append(code)
        for h in hs[1:]:
            h.send("join " + code)
        num = {0: 1}
        for k in (1, 2, 3):
            m = hs[k].expect(r"room %s (\d) 1$" % code, 40)
            if not m:
                return False, "copy %d did not join" % k
            num[k] = int(m.group(1))
        t0 = time.time()
        first = {}
        mesh_ok = {}
        nxt = 0
        for h in hs:
            h.udp.setblocking(False)
        while time.time() - t0 < 40 and (len(first) < 12 or len(mesh_ok) < 4):
            now_ = time.time()
            if now_ >= nxt:
                nxt = now_ + 0.1
                for k, h in enumerate(hs):
                    for j in range(4):
                        if j != k:
                            h.udp.sendto(bytes([num[j], num[k]]) + b"mesh", ("127.0.0.1", h.helper_port))
            r, _, _ = select.select([h.udp for h in hs], [], [], 0.01)
            for k, h in enumerate(hs):
                if h.udp in r:
                    while True:
                        try:
                            d, a = h.udp.recvfrom(4096)
                        except OSError:
                            break
                        if len(d) >= 2 and d[1:2] == bytes([d[0]]):
                            first.setdefault((d[0], num[k]), now_ - t0)
                while True:
                    try:
                        line = h.lines.get_nowait()
                    except queue.Empty:
                        break
                    if line == "mesh ok":
                        mesh_ok.setdefault(k, time.time() - t0)
        worst = max(first.values()) if len(first) == 12 else None
        mworst = max(mesh_ok.values()) if len(mesh_ok) == 4 else None
        missing = sorted(set((num[j], num[k]) for j in range(4) for k in range(4) if j != k) - set(first))
        ok = worst is not None and worst <= limit and mworst is not None and mworst <= limit + 2
        detail = "data all 12 directions after %s s, mesh ok at all 4 after %s s%s" % (
            "%.1f" % worst if worst is not None else "never", "%.1f" % mworst if mworst is not None else "never",
            ", missing " + " ".join("%d>%d" % p for p in missing) if missing else "")
        if hold:
            time.sleep(hold)
        return ok, detail
    finally:
        for h in hs:
            h.stop()


def test_repairs(out, repeats):
    """Planted faults: one helper ignores a join (repairs: the owner's list "pm", or a second join when the
    owner missed it), the owner drops the
    keepalives of its first link try (repair: new try after 10 s). Real Epic, 4 helpers at once."""
    ids = [os.path.join(out, "rid%d.txt" % k) for k in range(4)]
    cases = (("missjoin", [[], [], ["--test-miss-join"], []], "added from the owner's list"),
             ("missjoin-owner", [["--test-miss-join"], [], [], []], "no number after 8 s"),
             ("droptry", [["--test-drop-first-try"], [], [], []], "trying again"))
    try:
        for case, extra, mark in cases:
            if ARGS.case and case != ARGS.case:
                continue
            for i in range(repeats):
                tag = "rep-%s-%02d" % (case, i)
                ok, detail = mesh_start(out, tag, [False] * 4, ids, limit=25.0, extra=extra, hold=45 if i == 0 else 0)
                text = "".join(open(os.path.join(out, "%s-%d.log" % (tag, k)), encoding="utf-8", errors="replace").read() for k in range(4))
                fired = mark in text
                check("repair %s start %d" % (case, i + 1), ok and fired, detail + ("; repair fired" if fired else "; repair NOT fired"))
                time.sleep(4)
    finally:
        for f in ids:
            if os.path.exists(f):
                os.remove(f)


def test_mesh(out, repeats):
    ids = [os.path.join(out, "mid%d.txt" % k) for k in range(4)]
    try:
        for case, flags in (("mixed", [False, False, True, False]), ("relay", [True] * 4)):
            good = 0
            for i in range(repeats):
                ok, detail = mesh_start(out, "mesh-%s-%02d" % (case, i), flags, ids)
                good += ok
                check("mesh %s start %d" % (case, i + 1), ok, detail)
                time.sleep(4)
            print("MESH %s: %d of %d starts linked within 20 s" % (case, good, repeats), flush=True)
    finally:
        for f in ids:
            if os.path.exists(f):
                os.remove(f)


def logs_clean(out):
    bad = re.compile(r"[0-9a-f]{32}|\b\d+\.\d+\.\d+\.\d+\b", re.I)
    for f in os.listdir(out):
        if f.endswith(".log"):
            text = open(os.path.join(out, f), encoding="utf-8", errors="replace").read()
            m = bad.search(text)
            check("log %s has no ids or addresses" % f, not m, m.group(0)[:8] + "..." if m else "")
            check("log %s has no room code" % f, not any(c in text for c in CODES))


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--exe", required=True)
    ap.add_argument("--config", default="")  # not needed for epicout
    ap.add_argument("--out", required=True)
    ap.add_argument("--only", default="", help="main, offline, open (list of open rooms), links (--repeats), owner (6 min), epicout (4 min, --case), idfile, mesh (--repeats), repairs (--repeats), p2p (real EOS P2P: direct, relay, open rooms, both mixed), linksp2p (--repeats), back (--repeats), long (--minutes)")
    ap.add_argument("--minutes", type=int, default=75)
    ap.add_argument("--repeats", type=int, default=10)
    ap.add_argument("--case", default="", help="repairs: only missjoin, missjoin-owner or droptry; epicout: only match, nolink or nomatch")
    ARGS = ap.parse_args()
    if not protected(ARGS.exe):
        sys.exit("refused: this helper would replace the player's own sign-in in the Windows store; build a newer one")
    os.makedirs(ARGS.out, exist_ok=True)
    remove_idents(ARGS.out)
    if ARGS.only in ("", "main"):
        test_main(ARGS.out)
    if ARGS.only in ("", "offline"):
        test_offline(ARGS.out)
    if ARGS.only == "links":
        test_links(ARGS.out, ARGS.repeats)
    if ARGS.only == "linksp2p":
        test_links(ARGS.out, ARGS.repeats, True)
    if ARGS.only == "back":
        test_back(ARGS.out, ARGS.repeats)
    if ARGS.only == "open":
        test_open(ARGS.out)
        test_texts(ARGS.out)
    if ARGS.only == "owner":
        test_owner_lost(ARGS.out)
    if ARGS.only == "epicout":
        test_epicout(ARGS.out)
    if ARGS.only == "repairs":
        test_repairs(ARGS.out, ARGS.repeats)
    if ARGS.only == "mesh":
        test_mesh(ARGS.out, ARGS.repeats)
    if ARGS.only == "idfile":
        test_idfile(ARGS.out)
    if ARGS.only == "p2p":
        test_p2p(ARGS.out, False)
        test_p2p(ARGS.out, True)
        test_p2p(ARGS.out, False, True)
        test_p2p(ARGS.out, True, True)
        test_mixed(ARGS.out)
    if ARGS.only == "long":
        test_long(ARGS.out, ARGS.minutes)
    remove_idents(ARGS.out)
    logs_clean(ARGS.out)
    failed = [n for n, ok in RESULTS if not ok]
    print("RESULT %d passed, %d failed%s" % (len(RESULTS) - len(failed), len(failed),
                                            (": " + ", ".join(failed)) if failed else ""))
    sys.exit(1 if failed else 0)
