"""Windowless test of NMTEGRooms.exe: plays the game's side of the protocol (standard library only).

    python test_rooms.py --exe <NMTEGRooms.exe> --config <epic config> --out <folder> [--only main|offline]

Uses the test transport (--test-transport): data between helpers goes over 127.0.0.1, no EOS P2P,
so no network port is opened. Several helpers on one PC get different identities with --identity new;
the last one made stays stored, so it is the one that comes back with its default identity.
"""
import argparse, os, queue, random, re, socket, subprocess, sys, threading, time

CREATE_NO_WINDOW = 0x08000000
VERSION = "NMTEG 2.2.0 test"
RESULTS = []
CODES = []


def check(name, ok, detail=""):
    RESULTS.append((name, bool(ok)))
    print(("PASS " if ok else "FAIL ") + name + (": " + detail if detail else ""), flush=True)
    return ok


class Helper:
    """One game: a loopback UDP socket and the helper process with its two pipes."""

    def __init__(self, name, args, out, env=None):
        self.name = name
        self.udp = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.udp.bind(("127.0.0.1", 0))
        self.udp.settimeout(0.2)
        self.port = self.udp.getsockname()[1]
        self.lines = queue.Queue()
        self.all = []
        self.helper_port = None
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
    payload = bytes(random.getrandbits(8) for _ in range(size))
    a.dgram(b_num, payload)
    d = b.recv(3)
    return check(label, d == bytes([a_num]) + payload, "got %s bytes" % (None if d is None else len(d)))


def test_offline(out):
    """No internet at start: a proxy that does not exist for the helper's HTTP traffic."""
    env = dict(os.environ)
    for k in ("HTTP_PROXY", "HTTPS_PROXY", "ALL_PROXY", "http_proxy", "https_proxy", "all_proxy"):
        env[k] = "http://127.0.0.1:9"
    h = Helper("offline", ["--test-transport", "--identity", "new"], out, env)
    try:
        check("offline: ready", h.hello())
        t = time.time()
        h.send("create")
        m = h.expect(r"(error \w+.*|room .*)$", 40)
        check("offline: clear error, no hang", m and m.group(1).startswith("error network"),
              "%s after %.1f s" % (m.group(1) if m else "nothing", time.time() - t))
    finally:
        h.stop()


def test_main(out):
    tt = ["--test-transport"]
    A = Helper("A", tt + ["--identity", "new", "--max", "3"], out)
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
        ns = subprocess.run(["netstat", "-ano", "-p", "UDP"], capture_output=True, text=True,
                            creationflags=CREATE_NO_WINDOW).stdout
        open_ports = [l for l in ns.splitlines() if l.split()[-1:] == [str(A.p.pid)] and "127.0.0.1:" not in l]
        check("helper opens no network port (test transport)", not open_ports, "%d" % len(open_ports))

        D = Helper("D", tt + ["--identity", "new"], out); hs.append(D)
        check("D ready", D.hello("another version"))
        D.send("join " + code)
        check("version check", D.expect(r"error version", 30))
        D.send("join ZZZZZZ")
        check("wrong code", D.expect(r"error notfound", 30))
        D.send("join 0O1IL5")
        check("bad code", D.expect(r"error notfound", 5))

        C = Helper("C", tt + ["--identity", "new"], out); hs.append(C)
        check("C ready", C.hello())
        time.sleep(3)
        B = Helper("B", tt + ["--identity", "new"], out); hs.append(B)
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
        A.dgram(2, b"x" * 1101)
        check("1101 bytes dropped", B.recv(1) is None)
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

        # killed helper of B, then B comes back with its stored identity
        t = time.time()
        B.kill()
        check("B game sees the helper end", B.expect(r"$^", 5) is None and B.ended(2))
        m = A.expect(r"peer 2 left", 90)
        check("A sees killed B leave", m, "%.1f s" % (time.time() - t) if m else "not within 90 s")
        B.stop(); hs.remove(B)
        B2 = Helper("B2", tt, out); hs.append(B2)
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


def logs_clean(out):
    bad = re.compile(r"[0-9a-f]{32}|\b\d+\.\d+\.\d+\.\d+\b", re.I)
    for f in os.listdir(out):
        if f.endswith(".log"):
            text = open(os.path.join(out, f), encoding="utf-8", errors="replace").read()
            m = bad.search(text)
            check("log %s has no ids or addresses" % f, not m, m.group(0)[:8] + "..." if m else "")
            for c in CODES:
                check("log %s has no room code" % f, c not in text)


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--exe", required=True)
    ap.add_argument("--config", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--only", default="")
    ARGS = ap.parse_args()
    os.makedirs(ARGS.out, exist_ok=True)
    if ARGS.only in ("", "main"):
        test_main(ARGS.out)
    if ARGS.only in ("", "offline"):
        test_offline(ARGS.out)
    logs_clean(ARGS.out)
    failed = [n for n, ok in RESULTS if not ok]
    print("RESULT %d passed, %d failed%s" % (len(RESULTS) - len(failed), len(failed),
                                            (": " + ", ".join(failed)) if failed else ""))
    sys.exit(1 if failed else 0)
