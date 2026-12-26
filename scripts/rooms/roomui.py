"""roomui.py <out dir> : pictures of the rooms UI from one copy in a window of 800x600 on a hidden desktop (through smoothrun.exe),
clicks through the game's own click.req: main menu -> multiplayer -> "NMTEG rooms" -> create room (fake helper) -> game options.
Exe from LOSTEXE (a test build). Takes the test lock; waits until the user is away (mousewatch)."""
import sys, os, re, glob, subprocess, time, ctypes, shutil, socket, ctypes.wintypes as w
TOOLS = r'C:\zh64\tools'
sys.path.insert(0, TOOLS)
GAME = r'C:\zh64\game'; RUNNER = TOOLS + r'\smoothrun.exe'; RUNS = r'C:\zh64\runs\lost'
W, H = 800, 600
u = ctypes.windll.user32
u.SendMessageW.argtypes = [w.HWND, w.UINT, w.WPARAM, w.LPARAM]


def log_lines(d):
    fs = sorted(glob.glob(d + r'\Logs\run_*.txt'), key=os.path.getmtime)
    return open(fs[-1], encoding='utf-8', errors='replace').read().splitlines() if fs else []


def wait_line(d, pattern, limit, t0):
    end = time.time() + limit
    while time.time() < end:
        for l in log_lines(d):
            m = re.search(pattern, l)
            if m:
                return m
        time.sleep(0.5)
    print('%.0f s: not seen within %d s: %s' % (time.time() - t0, limit, pattern), flush=True)
    return None


def inner(out):
    sys.stdout = sys.stderr = open(out + r'\inner.txt', 'w', buffering=1)
    u.SetProcessDPIAware()
    shots = out + r'\shots'; os.makedirs(shots, exist_ok=True)
    exe = os.environ['LOSTEXE']; t0 = time.time()
    py = sys.executable; me_dir = os.path.dirname(os.path.abspath(__file__))
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        s.bind(('127.0.0.1', 0)); port = s.getsockname()[1]
    hub = subprocess.Popen([py, '-I', me_dir + r'\fakeroom.py', 'hub', str(port), '--code', 'AB23CD'], stdin=subprocess.PIPE,
                           stderr=open(out + r'\hub.txt', 'w'), creationflags=0x08000000)
    time.sleep(1)
    d = RUNS + r'\RUI-0'
    shutil.rmtree(d, ignore_errors=True); os.makedirs(d + r'\Save')
    helper = '"%s" -I "%s\\fakeroom.py" helper --hub %d --id ui0' % (py, me_dir, port)
    cmd = [exe, '-useCwd', '-multiInstance', '-userDataDir', d.replace('\\', '/'), '-noaudio', '-muteOutput',
           '-skirmish', r'Maps\Golden Oasis\Golden Oasis.map', '-skirmishAI', '0', '-lanTest', '0/2/211', '-returnAsk',
           '-roomHelper', helper, '-win', '-xres', str(W), '-yres', str(H), '-novideo']
    p = subprocess.Popen(cmd, cwd=GAME, stdout=open(d + r'\out.txt', 'w'), stderr=subprocess.STDOUT)
    wnd = []
    PROC = ctypes.WINFUNCTYPE(ctypes.c_bool, w.HWND, w.LPARAM)

    def cb(h, l):
        pid = w.DWORD(); u.GetWindowThreadProcessId(h, ctypes.byref(pid)); r = w.RECT(); u.GetClientRect(h, ctypes.byref(r))
        if pid.value == p.pid and r.right >= W - 20:
            wnd.append(h)
        return True

    def wake():
        if u.IsIconic(wnd[0]):
            u.ShowWindow(wnd[0], 9)
        u.SendMessageW(wnd[0], 0x1C, 1, 0)
        time.sleep(1)

    def shot(name):
        # a minimized game does not draw, and on the hidden desktop the window gets minimized again: keep it restored and active
        was = u.IsIconic(wnd[0])
        end = time.time() + 3
        while time.time() < end:
            if u.IsIconic(wnd[0]):
                u.ShowWindow(wnd[0], 9)
            u.SendMessageW(wnd[0], 0x1C, 1, 0)
            time.sleep(0.2)
        req = d + r'\shot.req'; png = d + '\\shot_' + name + '.png'
        open(req + '.new', 'w').write(name); os.replace(req + '.new', req)
        end = time.time() + 10
        iconic_seen = 0
        while time.time() < end and not os.path.exists(png):
            if u.IsIconic(wnd[0]):
                iconic_seen += 1; u.ShowWindow(wnd[0], 9)
            u.SendMessageW(wnd[0], 0x1C, 1, 0)
            time.sleep(0.2)
        print('%.0f s: minimized before %d, minimized again %d times' % (time.time() - t0, was, iconic_seen), flush=True)
        time.sleep(1)
        ok = os.path.exists(png)
        if ok:
            shutil.copy(png, shots)
        print('%.0f s: picture %s ok=%d' % (time.time() - t0, name, ok), flush=True)

    def click(x, y, what):
        wake()
        req = d + r'\click.req'; open(req + '.new', 'w').write('%d %d' % (x, y)); os.replace(req + '.new', req)
        print('%.0f s: click %s at %d,%d' % (time.time() - t0, what, x, y), flush=True)
        time.sleep(3)

    end = time.time() + 60
    while not wnd and p.poll() is None and time.time() < end:
        time.sleep(0.5); u.EnumWindows(PROC(cb), 0)
    result = 1
    try:
        if not wnd:
            print('no window'); return 2
        time.sleep(5); u.SendMessageW(wnd[0], 0x1C, 1, 0)
        m = wait_line(d, r'ui: rooms button at (\d+),(\d+) size (\d+),(\d+)', 60, t0)
        time.sleep(15)
        shot('1_menu')
        click(644, 174, 'multiplayer')
        time.sleep(2)
        shot('2_network')
        if not m:
            return 1
        x, y, bw, bh = map(int, m.groups())
        click(x + bw // 2, y + bh // 2, 'rooms')
        time.sleep(3)
        shot('3_rooms')
        click(561, 218, 'create room')
        if wait_line(d, r'rooms: in a room as number 1', 20, t0):
            time.sleep(6)
            shot('4_options')
            result = 0
        click(561, 350, 'nothing (state after)')
        time.sleep(2)
        for l in log_lines(d):
            if re.search(r'ui:|rooms:|test:', l):
                print('  ', l[:170])
    finally:
        if p.poll() is None:
            p.kill()
        hub.kill()
    return result


def main():
    out = os.path.abspath(sys.argv[1])
    if len(sys.argv) > 2:
        sys.exit(inner(out))
    import safejob, mousewatch
    if os.path.exists(r'C:\zh64\WINDOW_RUN'):
        print('WINDOW_RUN exists, nothing started'); sys.exit(3)
    os.makedirs(out, exist_ok=True)
    mousewatch.check_exe(os.environ['LOSTEXE']); mousewatch.wait_idle()
    safejob.take_lock('roomui, 1 copy in a hidden window', 240)
    try:
        r = mousewatch.run([RUNNER, '-timeout', '200', '-jobmb', '3072', '-cwd', GAME, '--', sys.executable, '-I', os.path.abspath(__file__), out, 'inner'])
    finally:
        safejob.drop_lock()
    print(open(out + r'\inner.txt').read())
    print('exit', r.returncode)


main()
