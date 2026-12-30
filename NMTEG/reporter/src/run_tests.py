"""Tests of NMTEGReport (test build) with dummy.exe. Everything stays in one folder: NMTEG_REPORTER_TEST, or "test" next to src.
   It holds NMTEGReport_test.exe, dummy.exe and deskrun.exe (build_tests.bat). The test build keeps its fallback reports there too
   (test\\local), so no test comes near %LOCALAPPDATA%\\NMTEGReport with the real reports of the player.
   EVERY start goes through deskrun.exe: own hidden desktop, the visible "Default" desktop is watched (violation = stop).
   python -I run_tests.py [one]  ->  results.md   ("one": only the av case, to prove nothing reaches "Default")"""
import os, sys, subprocess, time, shutil, glob, json, threading, http.server, zipfile
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__))); sys.dont_write_bytecode = True
import log_tests, cause_tests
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

def run_dummy(d, mode, extra=(), kill_after=None, ui=False, opts=(), logs=(), rep=None):
    o = list(opts) + (['-killroot', str(int(kill_after * 1000))] if kill_after else [])
    rc, reps, out = desk([DUM, mode, '-userdata', d] + list(logs) + ['-rep', rep or REP] + ([] if ui else ['-noui']) + list(extra), o)
    run_dummy.last = (reps, out)
    return rc

def case(name, mode, expect_report, kill_after=None, extra=(), note='', logs=(), rep=None):
    d = fresh(name); t0 = time.time()
    rc = run_dummy(d, mode, extra, kill_after, logs=logs, rep=rep)
    r = reports(d)
    zips = glob.glob(d + 'CrashDumps\\Report-*.zip')
    ok = (len(r) == 1 and len(zips) == 1) if expect_report else (len(r) == 0)
    rows.append((name, mode, '0x%08X' % (rc & 0xFFFFFFFF), code_line(r[0]) if r else '-', 'да' if r else 'нет', 'OK' if ok else 'ОШИБКА', note))
    return d, r

class H(http.server.BaseHTTPRequestHandler):
    got = []; last = None
    def log_message(self, *a): pass
    def do_POST(self):
        n = int(self.headers.get('Content-Length', 0)); body = self.rfile.read(n)
        try:
            j = json.loads(body); H.last = j; H.got.append({k: (len(v) if k == 'zip' else v[:80] if isinstance(v, str) else v) for k, v in j.items()})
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

def short_log():
    p = os.path.join(T, 'log_short.txt'); open(p, 'w', newline='').write('10:00:01.000 f1 match token made\r\n'); return p

def norecord_cases():
    log = short_log()
    case('norecord', 'norecord', False, note='код 0, ни записи, ни журнала: ни окна, ни отчёта')
    case('norecord_log', 'norecord', True, logs=['-log', log], note='код 0, записи нет, журнал есть, папка доступна: отчёт')
    case('norecord_oldlog', 'norecord', False, logs=['-oldlog', log], note='код 0, записи нет, журнал только от другого запуска с тем же номером: ничего')
    case('norecord_code1', 'norecord1', True, note='код 1, ни записи, ни журнала: отчёт')
    case('norecord_av', 'norecordav', True, note='вылет, ни записи, ни журнала: отчёт')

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
    # Windows refuses only the records: the run log is there, the folder is tried
    d = fresh('noperm_log'); clear_fallback(); log = short_log(); deny(d)
    rc = run_dummy(d, 'norecord', ui=True, extra=['-norule'], opts=['-click', 'close'], logs=['-log', log]); reps, out = run_dummy.last; allow(d); fb = fallback_reports()
    rows.append(('noperm_log', 'norecord', '0x%08X' % (rc & 0xFFFFFFFF), 'код репортёра %s' % reps, 'да' if fb else 'нет', 'OK' if reps == [0] and 'window=none' in out and not fb else 'ОШИБКА', 'журнал есть, в CrashDumps писать нельзя, обычный выход: ни окна, ни отчёта'))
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

def end_cases():
    """the event of the normal end: a game that sets it and one that does not know it, both with this reporter and with an older one"""
    end = ['-end']
    case('end_event', 'exit0', False, logs=end, note='код 0, событие есть, запись без отметки: ни окна, ни отчёта')
    case('end_code3', 'exit3', True, logs=end, note='событие есть, но код 3: отчёт')
    case('end_av', 'av', True, logs=end, note='событие есть, потом вылет: отчёт')
    case('end_clean', 'clean', False, logs=end, note='событие и отметка: ни окна, ни отчёта')
    d = fresh('end_noperm'); clear_fallback(); deny(d); log = short_log()
    rc = run_dummy(d, 'clean', ui=True, extra=['-norule'], opts=['-click', 'close'], logs=end + ['-log', log]); reps, out = run_dummy.last; allow(d)
    rows.append(('end_noperm', 'clean', '0x%08X' % (rc & 0xFFFFFFFF), 'код репортёра %s' % reps, 'да' if fallback_reports() else 'нет', 'OK' if reps == [0] and 'window=none' in out and not fallback_reports() else 'ОШИБКА', 'событие есть, нет прав на запись: ни окна, ни отчёта'))
    clear_fallback()
    old = os.path.join(T, 'NMTEGReport_old.exe')    # a reporter from before the event, put there by hand
    if os.path.exists(old):
        case('end_oldrep', 'clean', False, logs=end, rep=old, note='прежний репортёр, новая игра, обычный выход: ничего')
        case('end_oldrep_av', 'av', True, logs=end, rep=old, note='прежний репортёр, новая игра, вылет: отчёт')

def clean_lines(lines, cut=False):
    """the lines as the reporter puts them into a report, one for one"""
    result = []; src = os.path.join(T, 'clean_in.txt'); dst = os.path.join(T, 'clean_out.txt'); i = 0
    while i < len(lines):
        part = []; size = 0     # less than the reporter takes, so nothing falls out of the middle
        while i < len(lines) and size < 60000: part.append(lines[i]); size += len(lines[i].encode('utf-8')) + 2; i += 1
        open(src, 'wb').write(''.join(x + '\r\n' for x in part).encode('utf-8'))
        rc = desk([REP, '-cleanlog', src, dst] + (['cut'] if cut else []))[0]
        got = open(dst, encoding='utf-8-sig', newline='').read().split('\r\n')[:-2]
        if rc != 0 or len(got) != len(part): sys.exit('cleanlog: code %s, %d lines for %d' % (rc, len(got), len(part)))
        result += got
    return result

def logrules():
    formats, unknown, good, private = log_tests.build(); out = '(left out)'
    rows.append(('logrules', '', '', '%d видов строк в исходниках игры' % len(formats), 'без примера: %d' % len(unknown), 'ОШИБКА' if unknown or len(formats) < 150 else 'OK', 'новая строка журнала без правила: ' + '; '.join(unknown)))
    got = clean_lines(good); lost = [g for g, r in zip(good, got) if out in r]
    whole = sum(g == r for g, r in zip(good, got))
    rows.append(('logkept', '', '', '%d обычных строк, %d без изменений' % (len(good), whole), 'скрыто: %d' % len(lost), 'ОШИБКА' if lost else 'OK', 'обычные строки остаются в отчёте ' + '; '.join(lost[:5])))
    known = '\n'.join(got).lower()
    def bad(line, secret):      # the whole secret, or a piece of it that no ordinary line has
        l = line.lower(); s = secret.lower()
        return s in l or any(s[i:i + 4] in l and s[i:i + 4] not in known for i in range(len(s) - 3))
    got = clean_lines([p[0] for p in private]); leaked = [(p, r) for p, r in zip(private, got) if bad(r, p[2])]
    hidden = sum(out in r for r in got)
    rows.append(('logprivate', '', '', '%d строк с вымышленными данными' % len(private), 'утечек: %d' % len(leaked), 'ОШИБКА' if leaked else 'OK', 'имена, адреса, коды, id, почта, переписка: скрыто строк %d, заменено значений в %d' % (hidden, len(got) - hidden)))
    # the same lines cut off inside the secret
    seen = set(); cuts = []
    for line, at, secret in private:
        key = (line[:at], secret)
        if key in seen or len(seen) % 5 and secret not in log_tests.OWN[:1]: seen.add(key); continue
        seen.add(key)
        for n in (4, len(secret) // 2, len(secret)): cuts.append((line[:at + n], secret))
    got = clean_lines([c[0] for c in cuts], cut=True); cut_leaks = [(c, r) for c, r in zip(cuts, got) if bad(r, c[1])]
    rows.append(('logcut', '', '', '%d обрезанных строк' % len(cuts), 'утечек: %d' % len(cut_leaks), 'ОШИБКА' if cut_leaks else 'OK', 'строка обрывается внутри личных данных'))
    short = [g[:n] for g in good[::7] for n in range(len(log_tests.HEAD) + 1, len(g), 9)]; lost = sum(out in r for r in clean_lines(short, cut=True))
    rows.append(('logcut_kept', '', '', '%d обрезанных обычных строк' % len(short), 'скрыто: %d' % lost, 'OK' if lost < len(short) // 20 else 'ОШИБКА', 'обрезанная обычная строка остаётся'))
    with open(os.path.join(T, 'leaks.txt'), 'w', encoding='utf-8') as f:    # only in the test folder: may hold the real names
        for p, r in leaked: f.write('%s\n    -> %s\n' % (p[0], r))
        for c, r in cut_leaks: f.write('%s\n    -> %s\n' % (c[0], r))

def zip_of(d):
    z = glob.glob(d + 'CrashDumps\\Report-*.zip'); return zipfile.ZipFile(z[0]) if z else None

def log_cases():
    line = lambda n, t: '10:%02d:%02d.000 f%d %s\r\n' % (n // 60 % 60, n % 60, n, t)
    def write(name, text): p = os.path.join(T, name); open(p, 'wb').write(text.encode('utf-8')); return p
    ten = 'every 10 s: private 900 MB, free RAM 9000 MB, free commit 9000 MB, handles 700, GDI 20, USER 20, 60.0 fps, longest frame 20 ms, disk: 1 of 1 events flushed, 100 bytes in 1 flushes, replay 5 bytes in 1 flushes, 1 records, longest disk write 1 ms, longest wait of a line for the disk 1 ms'
    normal = write('log_normal.txt', line(1, 'run starts: version 106eb134b (3.2.1), Zero Hour, pid 1, 2026-12-29') + line(2, 'map loads: Maps\\Golden Oasis\\Golden Oasis.map') + line(3, 'focus: lost to KapitanZelenyy.exe, the player switched, the game is in the task bar') +
                   line(4, 'some new line of KapitanZelenyy') + '10:00:05.000 f5 repair 1 begins at fra')
    other = write('log_other.txt', line(1, 'repair 77 begins at frame 7777 (full resync)'))
    def run(name, logs, before=None, extra=()):
        d = fresh(name)
        if os.path.isdir(d + 'Logs'): shutil.rmtree(d + 'Logs')
        if before: before(d)
        t0 = time.time(); run_dummy(d, 'av', logs=logs, extra=extra); took = time.time() - t0
        z = zip_of(d); names = z.namelist() if z else []
        log = z.read('runlog.txt').decode('utf-8-sig') if 'runlog.txt' in names else None
        return d, names, log, (open(reports(d)[0], encoding='utf-8-sig').read() if reports(d) else ''), took
    # its own log, next to one of another run and one with the same pid from 2020; files that never go into a report lie near
    def near(d):
        os.makedirs(d + 'Logs'); shutil.copy(other, d + 'Logs\\run_20991231_235959_pid4.txt')
        for f in ('MatchReturn.dat', 'Logs\\MatchReturn.dat', 'CrashDumps\\MatchReturn.dat', 'NMTEGReport.ini'): open(d + f, 'w').write('TAYNA')
    d, names, log, rep, _ = run('log_own', ['-log', normal, '-oldlog', other], near)
    data = b''.join(zip_of(d).read(n) for n in names)
    ok = log and 'run starts: version 106eb134b (3.2.1)' in log and 'repair 1 begins at fra...' in log and 'lost to <other program>, the player switched' in log and '(left out)' in log and '7777' not in log
    ok = ok and b'KapitanZelenyy' not in data and b'TAYNA' not in data and 'скрыто строк: 1' in rep + rep.replace('lines left out: 1', 'скрыто строк: 1') and not any('MatchReturn' in n or n.endswith('.ini') for n in names)
    rows.append(('log_own', 'av', '', 'в архиве: ' + ', '.join(names), 'журнал %d знаков' % len(log or ''), 'OK' if ok else 'ОШИБКА', 'журнал этого запуска, чужой и старый с тем же pid не взяты; MatchReturn.dat и ini не в архиве'))
    d, names, log, rep, _ = run('log_other', ['-oldlog', other], near)
    rows.append(('log_other', 'av', '', 'в архиве: ' + ', '.join(names), 'журнал: %s' % (log is not None), 'OK' if names and log is None and '7777' not in rep else 'ОШИБКА', 'есть только журналы других запусков: не взяты'))
    d, names, log, rep, _ = run('log_missing', [])
    rows.append(('log_missing', 'av', '', 'в архиве: ' + ', '.join(names), 'журнал: %s' % (log is not None), 'OK' if names and log is None and ('нет журнала' in rep or 'none of this run' in rep) else 'ОШИБКА', 'журнала нет: отчёт без него'))
    d, names, log, rep, _ = run('log_empty', ['-log', write('log_empty.txt', '')])
    rows.append(('log_empty', 'av', '', 'в архиве: ' + ', '.join(names), 'журнал: %s' % (log is not None), 'OK' if names and log is None else 'ОШИБКА', 'пустой журнал'))
    for name, count in (('log_400k', 1500), ('log_18m', 60000)):
        big = write(name + '.txt', line(1, 'match token made') + ''.join(line(n, ten) for n in range(2, count)) + line(count, 'watchdog: the main thread works again'))
        d, names, log, rep, took = run(name, ['-log', big]); lines = (log or '').splitlines()
        ok = log and len(log) <= 113 * 1024 and len(log) > 90 * 1024 and lines[0].endswith('match token made') and lines[-1].endswith('works again') and sum(x.startswith('--') for x in lines) == 1 and '(left out)' not in log
        rows.append((name, 'av', '', 'журнал %.1f МБ, весь тест %.1f с' % (os.path.getsize(big) / 1048576, took), 'в отчёте %d КБ, %d строк' % (len(log or '') // 1024, len(lines)), 'OK' if ok else 'ОШИБКА', 'большой журнал: начало и конец'))
        os.remove(big)

def find_in_files(folder, text):
    """files under the folder that hold the text, as UTF-8, UTF-16 or in the code page of Windows"""
    keys = [text.encode('utf-8'), text.encode('utf-16-le'), text.encode('cp1251', 'replace')]; hits = []
    for p, _, names in os.walk(folder):
        for n in names:
            b = open(os.path.join(p, n), 'rb').read()
            if any(k in b for k in keys) or text in n: hits.append(n)
            if n.endswith('.zip') and any(k in zipfile.ZipFile(os.path.join(p, n)).read(x) for k in keys for x in zipfile.ZipFile(os.path.join(p, n)).namelist()): hits.append(n)
    return hits

def contact_cases():
    srv = http.server.ThreadingHTTPServer(('127.0.0.1', 8767), H); threading.Thread(target=srv.serve_forever, daemon=True).start()
    url = ['-norule', '-url', 'http://127.0.0.1:8767/macros/s/x/exec']; user = log_tests.OWN[0]
    log = os.path.join(T, 'log_contact.txt'); open(log, 'w', newline='').write('10:00:01.000 f1 match token made\r\n10:00:02.000 f2 repair 1 begins at frame 5 (full resync)\r\n')
    long = 'Telegram @' + 'абвгд12345' * 30
    for name, typed, want in [('contact_empty', None, None), ('contact_blank', '  \t ', None), ('contact_plain', '@nomer_odin', '@nomer_odin'), ('contact_user', 'mail %s@primer.example' % user, 'mail %s@primer.example' % user),
                              ('contact_cyrillic', 'Телеграм Пётр Ёжиков, почта: пётр@пример.рф 😀', 'Телеграм Пётр Ёжиков, почта: пётр@пример.рф 😀'), ('contact_long', long, long[:100]),
                              ('contact_lines', 'odin\r\ncontact: dva\n\ttri\u202e\u2028konec', 'odin contact: dva tri konec')]:
        d = fresh(name); H.last = None; seen = os.path.join(T, 'preview.txt')
        if os.path.exists(seen): os.remove(seen)
        run_dummy(d, 'av', ui=True, extra=url, logs=['-log', log], opts=['-comment', 'Проверка, не вылет', '-preview', seen, '-click', 'sendshot'] + (['-contact', typed] if typed is not None else []))
        text = (H.last or {}).get('text', ''); lines = text.split('\r\n'); shown = open(seen, encoding='utf-8', newline='').read() if os.path.exists(seen) else ''
        if os.path.exists(seen): os.remove(seen)
        got = [l for l in lines if l.startswith('contact:')]
        ok = got == ([] if want is None else ['contact: ' + want]) and (want is None or lines[1] == got[0]) and 'Проверка, не вылет' in text and 'full resync' in text and text and text in shown and len(text) < 20000
        left = find_in_files(T, want) if want else []
        rows.append((name, 'av', '', 'строка в письме: %s' % ('нет' if not got else '%d знаков' % (len(got[0]) - 9)), 'на диске: %s' % (left or 'нет'), 'OK' if ok and not left else 'ОШИБКА', 'контакт в тексте, тот же текст в «Что будет отправлено», в файлах его нет'))
    # Enter in the field sends nothing
    d = fresh('contact_enter'); H.last = None
    run_dummy(d, 'av', ui=True, extra=url, opts=['-contact', '@enter_test', '-enter', '-click', 'close'])
    reps, out = run_dummy.last
    rows.append(('contact_enter', 'av', '', 'сервер: %s, код %s' % ('получил' if H.last else 'ничего', reps), '', 'OK' if H.last is None and reps == [10] and not find_in_files(T, '@enter_test') else 'ОШИБКА', 'Enter в поле контакта и «Не отправлять»: ничего не ушло, контакта нет на диске'))
    srv.shutdown()
    # by hand: the text for the clipboard has it (the test build writes it into byhand_test.txt instead)
    d = fresh('contact_hand')
    run_dummy(d, 'av', ui=True, extra=['-norule'], opts=['-contact', '@ruchnoy_put', '-click', 'sendclose'])
    f = glob.glob(d + 'CrashDumps\\Report-*\\byhand_test.txt'); m = open(f[0], encoding='utf-8-sig').read() if f else ''; left = find_in_files(d, '@ruchnoy_put')
    rows.append(('contact_hand', 'av', '', 'в тексте: %s' % ('contact: @ruchnoy_put' in m), 'на диске: %s' % left, 'OK' if '\ncontact: @ruchnoy_put' in m and left == ['byhand_test.txt'] else 'ОШИБКА', 'передать вручную: контакт в скопированном тексте, не в архиве'))

def layout_cases():
    """room of the screen without the task bar; every text must fit, with the line about the replay"""
    slots = b'GENREP' + bytes(60) + b'\\0M=07maps/x;MC=1;MS=1;SD=1;C=100;SR=0;SC=10000;O=N;S=HVasya,1A0B0C0D,8088,FT,1,1,1,1,1:X:X:X:X:X:X:X:;'.replace(b'\\0', bytes(1)) + bytes(200)
    for lang in ('ru', 'en'):
        for dpi, work in [(96, '1366x720'), (144, '1366x696'), (192, '1366x672'), (96, '1920x1032'), (144, '1920x1008'), (192, '3840x2064')]:
            name = 'fit_%s_%d_%s' % (lang, dpi * 100 // 96, work); d = fresh(name); clip = os.path.join(T, 'clip.txt'); os.makedirs(d + 'Replays', exist_ok=True); open(d + 'Replays\\00000000.rep', 'wb').write(slots)
            if os.path.exists(clip): os.remove(clip)
            run_dummy(d, 'av', ui=True, extra=['-norule', '-url', 'http://127.0.0.1:1/exec', '-lang', lang, '-dpi', str(dpi), '-work', work, '-clip', clip], opts=['-shot', os.path.join(T, name + '.bmp'), '-click', 'sendshot'])
            # one line for every state: at the start, "Sending...", "Not sent: ..."
            states = [l.split(' ', 1) for l in open(clip, encoding='utf-8-sig').read().splitlines()] if os.path.exists(clip) else []; bad = ''.join(s[1] for s in states); size = ', '.join(sorted({s[0] for s in states}))
            ok = len(states) == 3 and all(int(a) <= int(b) for s in states for a, b in zip(s[0].split('x'), work.split('x'))) and not bad and glob.glob(d + 'CrashDumps\\Report-*\\replay_clean.rep')
            rows.append((name, 'av', '', 'окно %s' % size, bad or 'всё видно', 'OK' if ok else 'ОШИБКА', 'масштаб %d %%, место на экране %s' % (dpi * 100 // 96, work)))

def name_cases():
    """names of Windows users and computers with one, two and three letters: hidden as a word or a part of a path; shorter than three never inside a word"""
    src = os.path.join(T, 'hide_in.bin'); dst = os.path.join(T, 'hide_out.bin')
    def hide(user, pc, kind, data):
        open(src, 'wb').write(data)
        if desk([REP, '-user', user, '-pc', pc, '-hide', src, kind, dst])[0] != 0: sys.exit('hide failed')
        return open(dst, 'rb').read()
    X = lambda name: 'X' * len(name)
    for user, pc, word in [('a', 'q', 'banana'), ('as', 'us', 'release'), ('Я', 'Ж', 'дядя'), ('Ян', 'Юг', 'баян'), ('ann', 'zed', 'banner'), ('Аня', 'Зоя', 'Маняня')]:
        short = len(user) < 3; other = 'C:\\Users\\%szzz\\x' % user
        text = '\r\n'.join(['reason=%s %s' % (word, word.upper()), 'dump=C:\\Users\\%s\\Documents\\x.dmp' % user, 'D:\\Users\\%s\\x' % user.upper(), '\\\\%s\\share' % pc, 'by %s, on %s.' % (user.lower(), pc), user + '_1 1' + user, other, user + ':\\x', user])
        got = hide(user, pc, 'text', text.encode('utf-8')).decode('utf-8-sig').split('\r\n')
        want = ['reason=%s %s' % (word, word.upper()), 'dump=%USERPROFILE%\\Documents\\x.dmp', 'D:\\Users\\<USER>\\x', '\\\\<PC>\\share', 'by <USER>, on <PC>.', user + '_1 1' + user, other, (user if len(user) == 1 else '<USER>') + ':\\x', '<USER>']
        if not short:   # as before: everywhere
            want[0] = 'reason=' + ' '.join(w.lower().replace(user.lower(), '<USER>') if user.lower() in word else w for w in (word, word)); got[0] = got[0].replace(word.upper()[:1] + '<USER>', word[:1] + '<USER>'); got[0] = got[0].lower().replace('<user>', '<USER>'); want[0] = want[0].lower().replace('<user>', '<USER>')
            want[5] = '<USER>_1 1<USER>'; want[6] = '%USERPROFILE%zzz\\x'
        rows.append(('name_text_%d_%s' % (len(user), 'latin' if user.isascii() else 'cyrillic'), '', '', '%d строк' % len(want), '', 'OK' if got == want else 'ОШИБКА', 'имя заменено словом и в пути' + (', внутри слов не тронуто' if short else ', внутри слов как раньше') + ('' if got == want else ' %s' % [x for x in zip(got, want) if x[0] != x[1]])))
        bad = []
        for enc in ('utf-16-le', 'cp1251', 'utf-8'):
            e = lambda s: s.encode(enc); m = lambda s: (X(s) if enc == 'utf-16-le' else 'X' * len(e(s))); z = e('\0'); num = bytes([1, 2, 3, 0x7F]) + user.encode('utf-16-le') + b'\x01\x02'
            parts = [('C:\\Users\\%s\\Documents', user), ('C:\\USERS\\%s', user.upper()), ('USERNAME=%s', user.lower()), ('\\\\%s\\x', pc)] + ([('%s', user)] if len(user) > 1 else [])
            data = z + z.join(e(f % n) for f, n in parts) + z + e(word) + z + e(other) + z; want = z + z.join(e(f % m(n)) for f, n in parts) + z + e(word) + z + e(other) + z
            if short: data += num; want += num      # a number that looks like the name stays
            else: want = want.replace(e(word), e(word[:word.lower().index(user.lower())]) + e(m(user)) + e(word[word.lower().index(user.lower()) + len(user):])) .replace(e(other), e(other.replace(user, m(user))))
            if hide(user, pc, 'bytes', data) != want: bad.append(enc)
        rows.append(('name_dump_%d_%s' % (len(user), 'latin' if user.isascii() else 'cyrillic'), '', '', 'UTF-16, 1251, UTF-8', '', 'ОШИБКА' if bad else 'OK', 'байты малого дампа, той же длины ' + ' '.join(bad)))
        line = '10:00:01.000 f1 '; keep = 'match token made'     # the run log: ordinary lines stay, a module of this name does not
        log = os.path.join(T, 'log_name.txt'); open(log, 'w', newline='', encoding='utf-8').write(line + keep + '\r\n' + line + 'focus: lost to %s.exe, the player switched, the game is in the task bar\r\n' % user)
        rec = os.path.join(T, 'cause_in.txt'); open(rec, 'w', newline='', encoding='utf-8').write('state=fatal\nmode=skirmish\nmap=Maps\\%s\\%s.map\nreason=%s by %s\nwhere=x\n' % (word, word, word, user))
        d = fresh('name'); os.makedirs(d + 'Replays', exist_ok=True)
        slots = b'GENREP' + bytes(61) + b'M=07maps/' + word.encode('cp1251') + b';MC=1;MS=1;SD=1;C=100;SR=0;SC=10000;O=N;S=H' + user.encode('cp1251') + b',1A0B0C0D,8088,FT,1,1,1,1,1:X:X:X:X:X:X:X:;' + bytes(200); open(d + 'Replays\\00000000.rep', 'wb').write(slots)
        run_dummy(d, 'code:1', ui=True, logs=['-log', log, '-record', rec], extra=['-norule', '-user', user, '-pc', pc], opts=['-comment', '%s %s' % (word, user), '-click', 'sendclose'])
        z = zip_of(d); read = lambda n: z.read(n).decode('utf-8-sig') if z and n in z.namelist() else ''; report = read('report.txt'); clean = open(glob.glob(d + 'CrashDumps\\Report-*\\replay_clean.rep')[0], 'rb').read()
        hurt = lambda s: s if short else s.replace(user.lower(), '<USER>')
        ok = 'reason=%s by <USER>' % hurt(word.lower()) in report.replace(word, word.lower()).replace('М<USER>', 'м<USER>') and 'reason=' in read('lastrun.txt') and ' by <USER>' in read('lastrun.txt') and read('comment.txt').lower().strip() == (hurt(word.lower()) + ' <USER>').lower()
        ok = ok and keep in read('runlog.txt') and 'lost to <other program>' in read('runlog.txt') and b'HPlayer1,0,' in clean and b'maps/' + word.encode('cp1251') in clean and '<USER>' in report
        rows.append(('name_report_%d_%s' % (len(user), 'latin' if user.isascii() else 'cyrillic'), 'code', '', 'в архиве: ' + ', '.join(z.namelist() if z else []), '', 'OK' if ok else 'ОШИБКА', 'отчёт, запись, журнал, комментарий и повтор: имя скрыто' + ('' if ok else ' %r %r %r' % (read('lastrun.txt'), read('comment.txt'), read('runlog.txt')))))
        z.close()   # else the next case cannot delete it

    # the folder of the profile has another name than the user, the documents lie in the OneDrive of a company and in a third profile
    for user, folder, firm, third, word in [('ivanpetrov', 'ivanp', 'Roga Kopyta', 'petya', 'golden'), ('Вася', 'Василий', 'ООО Рога', 'Колян', 'оазис'), ('user', 'us', 'Firma', 'ab', 'dusty')]:
        kind = 'latin' if user.isascii() else 'cyrillic'; docs = ['-docs', 'C:\\Users\\%s\\OneDrive - %s\\Documents' % (folder, firm), '-docs', 'D:\\Users\\%s\\Documents' % third]
        lines = ['reason=%s by %s' % (word, user), 'a=C:\\Users\\%s\\OneDrive - %s\\x' % (folder, firm), 'b=D:\\Users\\%s\\x and E:\\Users\\%s\\y' % (third, folder), 'c=%s, %s, %s' % (folder.upper(), user, firm)]
        want = ['reason=%s by <USER>' % word, 'a=%USERPROFILE%\\OneDrive - <USER>\\x', 'b=D:\\Users\\<USER>\\x and E:\\Users\\<USER>\\y', 'c=<USER>, <USER>, <USER>']
        if user == 'user': want[2] = want[2].replace('Users', '<USER>s')     # a long name is hidden inside words too, as before
        rec = os.path.join(T, 'cause_in.txt'); open(rec, 'w', newline='', encoding='utf-8').write('state=fatal\n' + '\n'.join(lines) + '\n')
        log = os.path.join(T, 'log_name.txt'); open(log, 'w', newline='', encoding='utf-8').write('10:00:01.000 f1 match token made\r\n10:00:02.000 f2 focus: lost to %s.exe, the player switched, the game is in the task bar\r\n' % folder)
        d = fresh('name'); run_dummy(d, 'code:1', ui=True, logs=['-log', log, '-record', rec], extra=['-norule', '-user', user, '-pc', 'zzpc', '-folder', folder] + docs, opts=['-comment', ' / '.join(lines), '-click', 'sendclose'])
        z = zip_of(d); read = lambda n: z.read(n).decode('utf-8-sig') if z and n in z.namelist() else ''
        ok = all(w in read('lastrun.txt') and w in read('report.txt') and w in read('comment.txt') for w in want) and 'match token made' in read('runlog.txt') and 'lost to <other program>' in read('runlog.txt')
        rows.append(('name_folder_%s' % user, 'code', '', 'имя папки другое, OneDrive фирмы, третий профиль', '', 'OK' if ok else 'ОШИБКА', 'отчёт, запись, журнал, комментарий' + ('' if ok else ' %r %r' % (read('lastrun.txt'), read('comment.txt')))))
        z.close()
        bad = []
        for enc in ('utf-16-le', 'cp1251', 'utf-8'):
            e = lambda s: s.encode(enc); m = lambda s: 'X' * (len(s) if enc == 'utf-16-le' else len(e(s))); z0 = e('\0')
            text = lambda f: z0 + e('C:\\Users\\%s\\OneDrive - %s\\Documents' % (f(folder), f(firm) if len(firm) > 2 else firm)) + z0 + e('D:\\Users\\%s\\x' % f(third)) + z0 + e('USERNAME=%s' % f(user)) + z0 + e(word) + z0
            src = os.path.join(T, 'hide_in.bin'); dst = os.path.join(T, 'hide_out.bin'); open(src, 'wb').write(text(lambda n: n))
            desk([REP, '-user', user, '-pc', 'zzpc', '-folder', folder] + docs + ['-hide', src, 'bytes', dst]); got = open(dst, 'rb').read(); want_bytes = text(m)
            if user == 'user': want_bytes = want_bytes.replace(e('\\Users\\'), e('\\XXXXs\\')).replace(e('USERNAME'), e('XXXXNAME'))
            if got != want_bytes: bad.append(enc)
        rows.append(('name_folder_dump_%s' % user, '', '', 'UTF-16, 1251, UTF-8', '', 'ОШИБКА' if bad else 'OK', 'байты малого дампа ' + ' '.join(bad)))

def cause_cases():
    """every cause by itself (no window), then those of SHOWN through a dummy game and the window; the text of the window is the text of the letter"""
    texts = {}; src = os.path.join(T, 'cause_in.txt'); dst = os.path.join(T, 'cause_out.txt')
    def record(text, path):
        open(path, 'wb').write(b''.join(l.encode('cp1251' if 'map=' in l or 'reason=' in l else 'utf-8') for l in text.splitlines(True)))    # paths as the game writes them
    for name, code, text, opts, want, words in cause_tests.CASES:
        if os.path.exists(src): os.remove(src)
        if text is not None: record(text, src)
        got = {}
        for lang in ('ru', 'en'):
            if os.path.exists(dst): os.remove(dst)
            desk([REP, '-lang', lang, '-userdata', 'C:\\ud'] + opts + ['-explain', src, '%X' % code, dst])
            got[lang] = open(dst, encoding='utf-8-sig').read().splitlines() if os.path.exists(dst) else ['?', '', '']
        texts[name] = got; ru = ' '.join(got['ru'][1:]); en = ' '.join(got['en'][1:])
        ok = got['ru'][0] == got['en'][0] == want and all(w in ru for w in words) and not any(c in 'абвгдеёжзийклмнопрстуфхцчшщъыьэюя' for c in en.lower().replace('битва за мост', '')) and '%' not in ru + en
        rows.append(('cause_' + name, '', '0x%08X' % code, got['ru'][0], '', 'OK' if ok else 'ОШИБКА', ru))
    json.dump(texts, open(os.path.join(T, 'causes.json'), 'w', encoding='utf-8'), ensure_ascii=False, indent=1)
    for name, code, text, opts, want, words in cause_tests.CASES:
        if name not in cause_tests.SHOWN: continue
        for lang in ('ru', 'en'):
            d = fresh('cause_' + name); clear_fallback(); seen = os.path.join(T, 'preview.txt'); clip = os.path.join(T, 'clip.txt'); rights = '-simdiskfull' in opts and opts[-1] == '5'
            for p in (seen, clip): 
                if os.path.exists(p): os.remove(p)
            if text is not None: record(text.replace('C:\\ud\\', d), src)
            if rights: deny(d)
            run_dummy(d, 'code:%X' % code, ui=True, logs=['-record', src] if text is not None else [], extra=['-norule', '-url', 'http://127.0.0.1:1/exec', '-lang', lang, '-work', '1366x720', '-clip', clip] + (opts[:-2] if rights else opts),
                      opts=['-preview', seen, '-shot', os.path.join(T, 'cause_%s_%s.bmp' % (name, lang)), '-click', 'close'])
            if rights: allow(d)
            reps, out = run_dummy.last; shown = open(seen, encoding='utf-8', newline='').read() if os.path.exists(seen) else ''
            told = [l.split(': ', 1)[1] for l in shown.split('\r\n') if l.startswith(('Текст для игрока: ', 'Text for the player: '))]
            want_text = ' '.join(texts[name][lang][1:]).replace('C:', d[:2]) if 'disk' in name else ' '.join(texts[name][lang][1:])
            fits = open(clip, encoding='utf-8-sig').read().split(' ', 1)[1].strip() if os.path.exists(clip) else 'no window'
            ok = told == [want_text] and not fits and 'window=none' not in out
            rows.append(('window_%s_%s' % (name, lang), 'code', '0x%08X' % code, 'код репортёра %s' % reps, fits or 'всё видно', 'OK' if ok else 'ОШИБКА', 'строка в письме та же, что в окне' if told == [want_text] else 'в письме: %s, а надо: %s' % (told, want_text)))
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
    if 'contact' in sys.argv:
        contact_cases(); write_results(); return
    if 'fit' in sys.argv:
        layout_cases(); write_results(); return
    if 'names' in sys.argv:
        name_cases(); write_results(); return
    if 'cause' in sys.argv:
        cause_cases(); write_results(); return
    if 'logrules' in sys.argv:
        logrules(); write_results(); return
    if 'log' in sys.argv:
        log_cases(); write_results(); return
    if 'noperm' in sys.argv:
        case('nomark', 'exit0', True); norecord_cases()
        noperm_cases(); write_results(); return
    if 'end' in sys.argv:
        end_cases(); write_results(); return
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
    ]:
        case(name, mode, exp, kill, note=note)
    norecord_cases()
    noperm_cases()
    end_cases()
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
    logrules()
    log_cases()
    ui_cases()
    contact_cases()
    layout_cases()
    cause_cases()
    name_cases()
    close_during_send()
    write_results()

if __name__ == '__main__':
    main()
