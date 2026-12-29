"""Tests of NMTEGReport (test build) with dummy.exe. Everything stays in one folder: NMTEG_REPORTER_TEST, or "test" next to src.
   It holds NMTEGReport_test.exe, dummy.exe and deskrun.exe (build_tests.bat). The test build keeps its fallback reports there too
   (test\\local), so no test comes near %LOCALAPPDATA%\\NMTEGReport with the real reports of the player.
   EVERY start goes through deskrun.exe: own hidden desktop, the visible "Default" desktop is watched (violation = stop).
   python -I run_tests.py [one]  ->  results.md   ("one": only the av case, to prove nothing reaches "Default")"""
import os, sys, subprocess, time, shutil, glob, json, threading, http.server, zipfile
T = os.environ.get('NMTEG_REPORTER_TEST') or os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'test')
LOCAL = os.path.join(T, 'local')    # the fallback folder of the test build
STOPS = [os.path.join(T, 'STOP'), r'C:\zh64\WINDOW_RUN']
REP = os.path.join(T, 'NMTEGReport_test.exe'); DUM = os.path.join(T, 'dummy.exe')
UD = os.path.join(T, 'ud')
NOWIN = 0x08000000  # CREATE_NO_WINDOW
DESK = os.path.join(T, 'deskrun.exe')
rows = []; violations = []

def desk(cmd, opts=(), timeout=120, pid_cb=None):
    """runs cmd (list) via deskrun; returns (dummy exit, [reporter exits], output)"""
    if any(os.path.exists(s) for s in STOPS) or running('zh_nmteg64.exe'):
        sys.exit('stopping: a STOP or WINDOW_RUN file is there, or the game runs')
    line = subprocess.list2cmdline([DESK] + list(opts) + ['-timeout', str(timeout * 1000), '--'] + cmd)
    p = subprocess.Popen(line, stdout=subprocess.PIPE, text=True, creationflags=NOWIN | 0x4000)  # BELOW_NORMAL
    out = ''
    for l in p.stdout:
        out += l
        if l.startswith('deskrun: pid=') and pid_cb: pid_cb(int(l.split('=')[1]))
    p.wait()
    last = [l for l in out.splitlines() if l.startswith('deskrun: exit=')]
    if p.returncode == 90 or 'default_violations=0' not in (last[0] if last else ''):
        violations.append(out); open(os.path.join(T, 'VIOLATION.txt'), 'a').write(out + '\n')
        sys.exit('window on Default or deskrun failure: ' + out)
    f = dict(x.split('=', 1) for x in last[0].split()[1:4])
    reps = [int(x) for x in f['reporter_exit'].split(',')] if f['reporter_exit'] != '-' else []
    return int(f['exit']), reps, out

def running(exe):
    out = subprocess.run(['tasklist', '/FI', 'IMAGENAME eq ' + exe, '/FO', 'CSV', '/NH'], capture_output=True, text=True, errors='replace', creationflags=NOWIN).stdout
    return out.lower().count(exe.lower())

def reporters_running():
    return running('NMTEGReport_test.exe')

def fallback_reports():
    return [a for a in glob.glob(os.path.join(LOCAL, 'Report-*')) if os.path.isdir(a)]

def clear_fallback():
    """the reports in the test folder only"""
    for a in glob.glob(os.path.join(LOCAL, 'Report-*')): (shutil.rmtree if os.path.isdir(a) else os.remove)(a)

def wait_reporters(limit=40):
    t0 = time.time()
    while reporters_running() and time.time() - t0 < limit:
        time.sleep(0.5)
    return time.time() - t0

def fresh(name):
    d = os.path.join(UD, name) + '\\'
    if os.path.isdir(d):
        subprocess.run(['icacls', d, '/reset', '/T', '/Q'], capture_output=True, creationflags=NOWIN)
        shutil.rmtree(d, ignore_errors=True)
    os.makedirs(d + 'CrashDumps', exist_ok=True)
    return d

def reports(d):
    return sorted(glob.glob(d + 'CrashDumps\\Report-*\\report.txt'))

def code_line(p):
    for l in open(p, encoding='utf-8-sig'):
        if l.startswith('Код выхода') or l.startswith('Exit code'):
            return l.split(':', 1)[1].strip()[:60]
    return '?'

def run_dummy(d, mode, extra=(), kill_after=None, ui=False, opts=()):
    o = list(opts) + (['-killroot', str(int(kill_after * 1000))] if kill_after else [])
    rc, reps, out = desk([DUM, mode, '-userdata', d, '-rep', REP] + ([] if ui else ['-noui']) + list(extra), o)
    run_dummy.last = (reps, out)
    return rc

def case(name, mode, expect_report, kill_after=None, extra=(), note=''):
    d = fresh(name); t0 = time.time()
    rc = run_dummy(d, mode, extra, kill_after)
    r = reports(d)
    zips = glob.glob(d + 'CrashDumps\\Report-*.zip')
    ok = (len(r) == 1 and len(zips) == 1) if expect_report else (len(r) == 0)
    rows.append((name, mode, '0x%08X' % (rc & 0xFFFFFFFF), code_line(r[0]) if r else '-', 'да' if r else 'нет', 'OK' if ok else 'ОШИБКА', note))
    return d, r

class H(http.server.BaseHTTPRequestHandler):
    got = []
    def log_message(self, *a): pass
    def do_POST(self):
        n = int(self.headers.get('Content-Length', 0)); body = self.rfile.read(n)
        try:
            j = json.loads(body); H.got.append({k: (len(v) if k == 'zip' else v[:80] if isinstance(v, str) else v) for k, v in j.items()})
        except Exception as e:
            H.got.append({'error': str(e)})
        self.send_response(302); self.send_header('Location', '/echo' + ('?err=1' if 'limit' in self.path else '?ok=1')); self.end_headers()
    def do_GET(self):
        self.send_response(200); self.send_header('Content-Type', 'text/plain'); self.end_headers()
        self.wfile.write(b'ERROR limit' if 'err' in self.path else b'OK')

def ui_cases():
    # window on the hidden desktop: picture, close by X = do not send
    d = fresh('ui_close')
    rc = run_dummy(d, 'av', ui=True, extra=['-norule'], opts=['-shot', os.path.join(T, 'shot_ui.bmp'), '-click', 'close'])
    reps, out = run_dummy.last
    rows.append(('ui_close', 'av', '0x%08X' % (rc & 0xFFFFFFFF), 'окно ' + out.split('window=')[1].split()[0], 'да' if reports(d) else 'нет',
                 'OK' if reps == [0xC0000005 and 10 or 10] or reps == [10] else 'ОШИБКА %s' % reps, 'окно на скрытом столе, снимок, закрыто крестиком'))
    # second crash within 2 minutes: quiet (41), no second window
    d = fresh('ui_quiet')
    rc = run_dummy(d, 'av', ui=True); reps, out = run_dummy.last
    rows.append(('ui_quiet', 'av', '0x%08X' % (rc & 0xFFFFFFFF), 'окно ' + out.split('window=')[1].split()[0], 'да' if reports(d) else 'нет',
                 'OK' if reps == [41] and 'window=none' in out else 'ОШИБКА %s' % reps, 'второй вылет за 2 минуты: отчёт молча, без окна'))
    # two at once with windows: one window, the other quiet
    d = fresh('ui_two'); res = []
    def one(m):
        rc, reps, out = desk([DUM, m, '-userdata', d, '-rep', REP, '-norule'], ['-click', 'close', '-wait', '3000'])
        res.append(reps)
    ts = [threading.Thread(target=one, args=(m,)) for m in ('av', 'heap')]
    for t in ts: t.start(); time.sleep(1.0)
    for t in ts: t.join()
    flat = sorted(sum([x if isinstance(x, list) else [] for x in res], []))
    rows.append(('ui_two', 'av+heap', '', 'коды %s' % flat, '%d отчёта' % len(reports(d)), 'OK' if 41 in flat and len(reports(d)) == 2 else 'ОШИБКА', 'два вылета сразу: одно окно, второй отчёт молча'))
    # local server, through the window: Send pressed by message
    srv = http.server.ThreadingHTTPServer(('127.0.0.1', 8765), H); threading.Thread(target=srv.serve_forever, daemon=True).start()
    d = fresh('ui_send')
    run_dummy(d, 'av', ui=True, extra=['-norule', '-url', 'http://127.0.0.1:8765/macros/s/x/exec'],
              opts=['-comment', 'Test, no real crash', '-click', 'sendshot', '-shot', os.path.join(T, 'shot_sent.bmp')])
    srv.shutdown()
    rows.append(('ui_send', 'av', '', 'сервер получил %d' % len(H.got), '', 'OK' if H.got and H.got[-1].get('app') == 'NMTEG' else 'ОШИБКА', 'кнопка «Отправить» в окне, 127.0.0.1, 302 -> OK'))

def deny(d):
    subprocess.run(['icacls', d + 'CrashDumps', '/deny', '*S-1-1-0:(OI)(CI)(WD,AD,WEA,WA)', '/Q'], capture_output=True, creationflags=NOWIN, check=True)

def allow(d):
    subprocess.run(['icacls', d + 'CrashDumps', '/remove:d', '*S-1-1-0', '/Q'], capture_output=True, creationflags=NOWIN, check=True)

def noperm_cases():
    """Windows refuses writing into CrashDumps: the mark of the normal end is missing"""
    for name, mode, window, note in [('noperm_clean', 'clean', False, 'нет прав, обычный выход: ни окна, ни отчёта'),
                                     ('noperm_exit1', 'exit1', True, 'нет прав, код 1: окно и отчёт'),
                                     ('noperm_av', 'av', True, 'нет прав, вылет: окно и отчёт')]:
        d = fresh(name); clear_fallback(); deny(d)
        rc = run_dummy(d, mode, ui=True, extra=['-norule'], opts=['-click', 'close']); reps, out = run_dummy.last
        allow(d)
        fb = fallback_reports(); shown = 'window=none' not in out
        rows.append((name, mode, '0x%08X' % (rc & 0xFFFFFFFF), 'окно: %s, код репортёра %s' % ('да' if shown else 'нет', reps), 'да' if fb else 'нет',
                     'OK' if shown == window and len(fb) == window and reps == ([11] if window else [0]) and not os.listdir(d + 'CrashDumps') else 'ОШИБКА', note))
        clear_fallback()
    # a record from before the refusal, without the mark
    d = fresh('noperm_later'); clear_fallback()
    rc = [0]
    t = threading.Thread(target=lambda: rc.__setitem__(0, run_dummy(d, 'exit0', ui=True, extra=['-norule'], opts=['-click', 'close'])))
    t.start(); t0 = time.time()
    while not glob.glob(d + 'CrashDumps\\lastrun_*') and time.time() - t0 < 20: time.sleep(0.05)
    deny(d); t.join(); reps, out = run_dummy.last; allow(d); fb = fallback_reports()
    rows.append(('noperm_later', 'exit0', '0x%08X' % rc[0], 'код репортёра %s' % reps, 'да' if fb else 'нет', 'OK' if len(fb) == 1 and 'window=none' not in out else 'ОШИБКА',
                 'запись без отметки, потом прав не стало: окно и отчёт'))
    clear_fallback()

class Slow(H):
    delay = 6
    def do_GET(self):
        time.sleep(Slow.delay); H.do_GET(self)

def close_during_send():
    """window closed while "Sending..." runs: hidden, send finishes in the background (limit 30 s), zip stays"""
    srv = http.server.ThreadingHTTPServer(('127.0.0.1', 8766), Slow); threading.Thread(target=srv.serve_forever, daemon=True).start()
    for name, delay, want in [('ui_close_sending', 6, 'OK'), ('ui_close_sending_limit', 45, None)]:
        Slow.delay = delay; n0 = len(H.got); d = fresh(name); t0 = time.time()
        rc, reps, out = desk([DUM, 'av', '-userdata', d, '-rep', REP, '-norule', '-url', 'http://127.0.0.1:8766/macros/s/x/exec'],
                             ['-comment', 'Test, no real crash', '-click', 'sendclose'], timeout=90)
        took = time.time() - t0
        st = glob.glob(d + 'CrashDumps\\Report-*\\send_result.txt'); txt = open(st[0], encoding='utf-8-sig').read().strip() if st else 'нет'
        zips = glob.glob(d + 'CrashDumps\\Report-*.zip'); hid = 'hidden_after_close=1' in out
        if want: ok = txt == 'OK' and len(H.got) > n0 and hid and zips
        else: ok = txt == 'нет' and hid and zips and took < 45
        rows.append((name, 'av', '', 'ответ сервера через %d с; итог отправки: %s; %.0f с' % (delay, txt, took), 'zip на диске' if zips else 'нет zip',
                     'OK' if ok else 'ОШИБКА', 'закрыто во время «Отправка…»: окно скрыто, отправка доделывается в фоне' + ('' if want else ', предел 30 с')))
    srv.shutdown()

def write_results():
    with open(os.path.join(T, 'results.md'), 'w', encoding='utf-8') as f:
        f.write('| тест | способ | код игры | в отчёте | отчёт | итог | что проверяется |\n|---|---|---|---|---|---|---|\n')
        for x in rows: f.write('| ' + ' | '.join(str(v).replace('|', '/') for v in x) + ' |\n')
    print(open(os.path.join(T, 'results.md'), encoding='utf-8').read())

def main():
    os.makedirs(UD, exist_ok=True)
    if 'one' in sys.argv:
        d, r = case('av', 'av', True, note='один случай; deskrun: ' + run_dummy.__name__)
        print(run_dummy.last[1]); write_results(); return
    if 'slow' in sys.argv:
        close_during_send(); write_results(); return
    if 'launch' in sys.argv:
        d = fresh('launch')
        rc, reps, out = desk([REP, '-userdata', d, '-noui', '-launch', DUM, 'cookie']); r = reports(d)
        print(out)
        rows.append(('launch', 'cookie', '', code_line(r[0]) if r else '-', 'да' if r else 'нет', 'OK' if len(r) == 1 else 'ОШИБКА', 'запуск игры через NMTEGReport -launch'))
        write_results(); return
    if 'fix' in sys.argv:
        d = fresh('twice'); res = {}
        def second(pid):
            def go(): res['q'] = [desk([REP, '-watch', '-pid', str(pid), '-userdata', d, '-noui'])[0]]
            time.sleep(0.4); t = threading.Thread(target=go); t.start(); res['t'] = t
        first = desk([DUM, 'wait1', '-userdata', d, '-rep', REP, '-noui'], pid_cb=lambda pid: second(pid))[1]
        res['t'].join(); r = reports(d); q = sorted(first + res.get('q', []))
        rows.append(('twice', 'av', '', 'коды двух наблюдателей %s' % q, '%d отчёт' % len(r), 'OK' if 23 in q and len(r) == 1 else 'ОШИБКА', 'два наблюдателя за одной игрой: один отчёт, второй выходит с кодом 23'))
        d = fresh('ui_two'); res2 = []
        def one(m):
            rc, reps, out = desk([DUM, m, '-userdata', d, '-rep', REP, '-norule'], ['-click', 'close', '-wait', '3000'])
            res2.append((reps, out.split('window=')[1].split()[0]))
        ts = [threading.Thread(target=one, args=(m,)) for m in ('av', 'heap')]
        for t in ts: t.start(); time.sleep(1.0)
        for t in ts: t.join()
        flat = sorted(sum([x[0] for x in res2], []))
        rows.append(('ui_two', 'av+heap', '', 'коды %s, окна %s' % (flat, [x[1] for x in res2]), '%d отчёта' % len(reports(d)), 'OK' if 41 in flat and len(reports(d)) == 2 else 'ОШИБКА', 'два вылета сразу: одно окно, второй отчёт молча'))
        write_results(); return
    if 'noperm' in sys.argv:
        for name, mode in (('nomark', 'exit0'), ('norecord', 'norecord')): case(name, mode, True)
        noperm_cases(); write_results(); return
    if 'ui' in sys.argv:
        ui_cases(); write_results(); return
    # 1. ways to end
    for name, mode, exp, kill, note in [
        ('av', 'av', True, None, 'нарушение доступа'),
        ('dumpav', 'dumpav', True, None, 'с малым дампом и lastrun state=fatal, как игра'),
        ('heap', 'heap', True, None, 'повреждение кучи'),
        ('cookie', 'cookie', True, None, 'защита стека /GS'),
        ('stackov', 'stackov', True, None, 'переполнение стека'),
        ('abort', 'abort', True, None, 'abort()'),
        ('purecall', 'purecall', True, None, 'чистый виртуальный вызов'),
        ('terminate', 'wait', True, 2.0, 'TerminateProcess извне'),
        ('hang', 'wait', True, 6.0, 'зависание, потом снят'),
        ('exit1', 'exit1', True, None, '_exit(1)'),
        ('exitprocess', 'exitprocess', True, None, 'ExitProcess(7)'),
        ('clean', 'clean', False, None, 'чистый выход: отметка и код 0'),
        ('clean3', 'clean3', True, None, 'отметка есть, но код 3: отчёт'),
        ('nomark', 'exit0', True, None, 'код 0, запись есть, отметки нет: отчёт'),
        ('norecord', 'norecord', True, None, 'код 0, записи нет, папка доступна: отчёт'),
    ]:
        case(name, mode, exp, kill, note=note)
    noperm_cases()
    # 2. reporter's own problems
    d = fresh('noperm')   # CrashDumps without write permission -> fallback folder
    deny(d); clear_fallback()
    rc = run_dummy(d, 'av'); wait_reporters()
    allow(d)
    fb = fallback_reports()
    rows.append(('noperm', 'av', '0x%08X' % (rc & 0xFFFFFFFF), code_line(os.path.join(fb[0], 'report.txt')) if fb else '-', 'да' if fb else 'нет', 'OK' if fb else 'ОШИБКА', 'нет прав на CrashDumps: отчёт в запасной папке'))
    clear_fallback()
    d, r = case('diskfull1', 'av', False, extra=['-simdiskfull', '1'], note='')
    rows.pop()
    fb = fallback_reports()
    rows.append(('diskfull1', 'av', '', code_line(os.path.join(fb[0], 'report.txt')) if fb else '-', 'да' if fb else 'нет', 'OK' if fb and not r else 'ОШИБКА', 'диск с CrashDumps полон (имитация): запасная папка'))
    clear_fallback()
    # disk full everywhere: launcher mode gives the reporter exit code (12 = report in memory only, window would still show it)
    d = fresh('diskfull2')
    rc = desk([REP, '-userdata', d, '-noui', '-simdiskfull', '2', '-launch', DUM, 'av'])[0]
    rows.append(('diskfull2', 'av', '', '-', 'в памяти', 'OK' if rc == 12 and not reports(d) else 'ОШИБКА', 'весь диск полон (имитация): код %d, отчёт только в памяти/окне' % rc))
    # local server: redirect like Apps Script, then OK / ERROR
    srv = http.server.ThreadingHTTPServer(('127.0.0.1', 8765), H); threading.Thread(target=srv.serve_forever, daemon=True).start()
    for name, url, want in [('send_ok', 'http://127.0.0.1:8765/macros/s/x/exec', 'OK'), ('send_err', 'http://127.0.0.1:8765/limit', 'FAIL'),
                            ('send_noinet', 'http://127.0.0.1:1/exec', 'FAIL'), ('send_https_only', 'http://example.invalid/exec', 'FAIL')]:
        d, r = case(name, 'av', True, extra=['-sendtest', '-url', url])
        rows.pop()
        st = glob.glob(d + 'CrashDumps\\Report-*\\sendtest.txt')
        txt = open(st[0], encoding='utf-8-sig').read().strip() if st else 'нет файла (url не принят)'
        good = txt.startswith(want) or (name == 'send_https_only' and not st)
        rows.append((name, 'av', '', url, txt[:70], 'OK' if good else 'ОШИБКА', 'отправка: ' + {'send_ok': '302 -> GET -> OK', 'send_err': 'сервер ответил ERROR', 'send_noinet': 'нет соединения', 'send_https_only': 'не https и не 127.0.0.1: не принимается'}[name]))
    srv.shutdown()
    json.dump(H.got, open(os.path.join(T, 'server_got.json'), 'w'), ensure_ascii=False, indent=1)
    # started twice for the same game
    d = fresh('twice')
    res = {}
    def second(pid):
        def go(): res['q'] = [desk([REP, '-watch', '-pid', str(pid), '-userdata', d, '-noui'])[0]]
        time.sleep(0.4); t = threading.Thread(target=go); t.start(); res['t'] = t
    desk([DUM, 'wait1', '-userdata', d, '-rep', REP, '-noui'], pid_cb=lambda pid: second(pid))
    res['t'].join(); r = reports(d); q = res.get('q', [None])
    rows.append(('twice', 'av', '', 'второй: код %s' % q, '%d отчёт' % len(r), 'OK' if q == [23] and len(r) == 1 else 'ОШИБКА', 'второй наблюдатель за той же игрой сразу выходит'))
    # two games at once (-multiInstance), same user data
    d = fresh('two_games')
    ts = [threading.Thread(target=desk, args=([DUM, m, '-userdata', d, '-rep', REP, '-noui'],)) for m in ('av', 'heap')]
    for t in ts: t.start()
    for t in ts: t.join()
    r = reports(d)
    rows.append(('two_games', 'av+heap', '', ', '.join(code_line(x)[:10] for x in r), '%d отчёта' % len(r), 'OK' if len(r) == 2 else 'ОШИБКА', 'две игры одновременно'))
    # crash and restart at once
    d = fresh('restart')
    t1 = threading.Thread(target=desk, args=([DUM, 'av', '-userdata', d, '-rep', REP, '-noui'],)); t1.start(); time.sleep(0.3)
    desk([DUM, 'clean', '-userdata', d, '-rep', REP, '-noui']); t1.join()
    r = reports(d)
    rows.append(('restart', 'av, затем clean', '', code_line(r[0]) if r else '-', '%d отчёт' % len(r), 'OK' if len(r) == 1 else 'ОШИБКА', 'вылет и сразу новый запуск'))
    # launcher mode
    d = fresh('launch')
    desk([REP, '-userdata', d, '-noui', '-launch', DUM, 'cookie']); r = reports(d)
    rows.append(('launch', 'cookie', '', code_line(r[0]) if r else '-', 'да' if r else 'нет', 'OK' if len(r) == 1 else 'ОШИБКА', 'запуск игры через NMTEGReport -launch'))
    # by hand (b), written to a file instead of opening Explorer
    d = fresh('hand')
    desk([REP, '-userdata', d, '-noui', '-handtest', d + 'hand.txt', '-launch', DUM, 'av'])
    m = open(d + 'hand.txt', encoding='utf-8-sig').read() if os.path.exists(d + 'hand.txt') else ''
    ok = 't.me/nmteg' in m and '.zip' in m and '0xC0000005' in m and 'mailto' not in m and '@' not in m.splitlines()[0]
    rows.append(('byhand', 'av', '', 'длина %d' % len(m), 'да' if m else 'нет', 'OK' if ok else 'ОШИБКА', 'запасной путь: передать файл вручную, без почты'))
    ui_cases()
    close_during_send()
    write_results()

if __name__ == '__main__':
    main()
