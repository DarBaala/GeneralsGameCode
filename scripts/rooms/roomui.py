"""roomui.py <out dir> : pictures of the rooms UI from one copy in one small VISIBLE window (800x600, -win) on the normal desktop.
Clicks go through the game's own click.req: main menu -> multiplayer -> "NMTEG rooms" -> join a wrong code (error box) -> OK ->
create room (fake helper) -> game options. Exe from LOSTEXE (a test build). Waits until the user is away (mousewatch), takes the
test lock, ends the copy after at most 110 s and copies the pictures to C:\\zh64\\pics\\rooms_*.png."""
import sys, os, re, glob, subprocess, time, shutil, socket, ctypes, ctypes.wintypes as w
TOOLS = r'C:\zh64\tools'
sys.path.insert(0, TOOLS)
GAME = r'C:\zh64\game'; RUNS = r'C:\zh64\runs\lost'; PICS = r'C:\zh64\pics'
W, H = 800, 600
LIMIT = 110
WRONG = 'ZZ99ZZ'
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
    open(out + r'\port.txt', 'w').write(str(port))
    hub = subprocess.Popen([py, '-I', me_dir + r'\fakeroom.py', 'hub', str(port), '--code', 'AB23CD'], stdin=subprocess.PIPE,
                           stderr=open(out + r'\hub.txt', 'w'), creationflags=0x08000000)
    time.sleep(1)
    d = RUNS + r'\RUI-0'
    shutil.rmtree(d, ignore_errors=True); os.makedirs(d + r'\Save')
    helper = '"%s" -I "%s\\fakeroom.py" helper --hub %d --id ui0' % (py, me_dir, port)
    cmd = [exe, '-useCwd', '-multiInstance', '-userDataDir', d.replace('\\', '/'), '-noaudio', '-muteOutput',
           '-skirmish', r'Maps\Golden Oasis\Golden Oasis.map', '-skirmishAI', '0', '-lanTest', '0/2/211', '-returnAsk',
           '-roomHelper', helper, '-roomCodeField', WRONG, '-win', '-xres', str(W), '-yres', str(H), '-novideo']
    p = subprocess.Popen(cmd, cwd=GAME, stdout=open(d + r'\out.txt', 'w'), stderr=subprocess.STDOUT)
    got = []
    wnd = []
    PROC = ctypes.WINFUNCTYPE(ctypes.c_bool, w.HWND, w.LPARAM)

    def cb(h, l):
        pid = w.DWORD(); u.GetWindowThreadProcessId(h, ctypes.byref(pid)); r = w.RECT(); u.GetClientRect(h, ctypes.byref(r))
        if pid.value == p.pid and r.right >= 300 and u.IsWindowVisible(h):
            wnd.append(h)
        return True

    def wake():
        # a window started from a background process does not get the focus; the game only draws and takes clicks while it
        # believes it is active, so tell it so (no real focus change, the user's input stays where it is)
        if wnd:
            u.SendMessageW(wnd[0], 0x1C, 1, 0)

    def left():
        return LIMIT - (time.time() - t0)

    def shot(name):
        wake()
        if left() < 8:
            print('%.0f s: no time left for %s' % (time.time() - t0, name), flush=True); return False
        req = d + r'\shot.req'; png = d + '\\shot_' + name + '.png'
        open(req + '.new', 'w').write(name); os.replace(req + '.new', req)
        end = time.time() + 6
        while time.time() < end and not os.path.exists(png):
            time.sleep(0.2); wake()
        time.sleep(0.5)
        ok = os.path.exists(png)
        if ok:
            shutil.copy(png, shots); got.append(name)
        print('%.0f s: picture %s ok=%d' % (time.time() - t0, name, ok), flush=True)
        return ok

    def click(x, y, what, wait=2):
        wake()
        req = d + r'\click.req'; open(req + '.new', 'w').write('%d %d' % (x, y)); os.replace(req + '.new', req)
        print('%.0f s: click %s at %d,%d' % (time.time() - t0, what, x, y), flush=True)
        time.sleep(wait)

    result = 1
    try:
        m = wait_line(d, r'ui: rooms button at (\d+),(\d+) size (\d+),(\d+)', 50, t0)
        end = time.time() + 20
        while not wnd and time.time() < end:
            u.EnumWindows(PROC(cb), 0); time.sleep(0.3)
        print('%.0f s: window found %d' % (time.time() - t0, len(wnd)), flush=True)
        if not m or not wnd:
            return 2
        for i in range(30):
            wake(); time.sleep(0.3)
        click(644, 174, 'multiplayer', 3)
        shot('1_network')
        x, y, bw, bh = map(int, m.groups())
        click(x + bw // 2, y + bh // 2, 'rooms', 2)
        wait_line(d, r'rooms: the helper is ready', 8, t0)
        time.sleep(1)
        shot('2_screen')
        click(561, 266, 'join with the wrong code', 1)
        ok = wait_line(d, r'ui: rooms message OK at (\d+),(\d+) size (\d+),(\d+)', 8, t0)
        time.sleep(1.5)
        shot('3_wrong_code')
        if ok:
            ox, oy, ow, oh = map(int, ok.groups())
            click(ox + ow // 2, oy + oh // 2, 'OK of the message', 1.5)
        click(561, 218, 'create room', 0)
        if wait_line(d, r'rooms: the code is shown', 15, t0):
            time.sleep(1.5)
            shot('4_created')
            time.sleep(3)
            if shot('5_options'):
                result = 0
        for l in log_lines(d):
            if re.search(r'ui:|rooms:|test:', l):
                print('  ', l[:170])
    finally:
        if p.poll() is None:
            p.kill()
        p.wait()
        hub.kill()
        print('%.0f s: window closed, pictures %s' % (time.time() - t0, ' '.join(got)), flush=True)
    return result


def cleanup(out):
    """Ends what a stopped run may leave: the copy of LOSTEXE and the fake hub of this run (matched by its port)."""
    exe = os.environ['LOSTEXE'].replace("'", "''")
    port = open(out + r'\port.txt').read().strip() if os.path.exists(out + r'\port.txt') else 'none'
    ps = ("Get-CimInstance Win32_Process | Where-Object { $_.ExecutablePath -eq '%s' -or ($_.CommandLine -like '*fakeroom.py*' "
          "-and $_.CommandLine -like '* %s*') } | ForEach-Object { Stop-Process -Id $_.ProcessId -Force }" % (exe, port))
    subprocess.run(['powershell', '-NoProfile', '-Command', ps], capture_output=True)


def main():
    out = os.path.abspath(sys.argv[1])
    if len(sys.argv) > 2:
        sys.exit(inner(out))
    import safejob, mousewatch
    if os.path.exists(r'C:\zh64\WINDOW_RUN'):
        print('WINDOW_RUN exists, nothing started'); sys.exit(3)
    os.makedirs(out, exist_ok=True)
    mousewatch.check_exe(os.environ['LOSTEXE']); mousewatch.wait_idle()
    safejob.take_lock('roomui, 1 copy in a small visible window', 180)
    try:
        r = mousewatch.run([sys.executable, '-I', os.path.abspath(__file__), out, 'inner'], creationflags=0x08000000)
    finally:
        cleanup(out)
        safejob.drop_lock()
    print(open(out + r'\inner.txt').read())
    os.makedirs(PICS, exist_ok=True)
    for f in sorted(glob.glob(out + r'\shots\shot_*.png')):
        dst = PICS + '\\rooms_' + os.path.basename(f)[5:]
        shutil.copy(f, dst); print('saved', dst)
    print('exit', r.returncode)


main()
