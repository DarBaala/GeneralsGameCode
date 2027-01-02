"""The run log in the report: every kind of line the game writes, with invented private data in every place that takes a text.
   Used by run_tests.py (logrules, log)."""
import os, re, glob, getpass, socket

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..'))
OWN = [getpass.getuser(), socket.gethostname()]     # real names of this computer: tested, never printed
SECRETS = ['KapitanZelenyy', 'Петрович', '203.0.113.77', '26.11.22.33', '25.44.55.66', '10.147.20.5:8088', '2001:db8::77:1', 'fe80::1ff:fe23:4567:890a', 'K7QX9M',
           '0002f3a1b2c3d4e5f60718293a4b5c6d', 'privet vsem v chate', 'ivan.petrov@example.org', 'https://script.example.com/macros/s/TAYNA/exec'] + OWN
SECRET_PATHS = ['C:\\Users\\%s\\Documents\\Command and Conquer Generals Zero Hour Data\\Maps\\%s protiv vseh\\%s.map' % (OWN[0], s, s) for s in SECRETS]
MAPS = ['Maps\\Golden Oasis\\Golden Oasis.map', 'Maps\\[RANK] x\\x.map', 'C:\\Users\\me\\Documents\\Data\\Save\\Flooded Plains\\Flooded Plains.map', 'NOMAP', 'Maps\\ShellMapMD\\ShellMapMD.map']
CARD = ['NVIDIA GeForce RTX 3080', 'AMD Radeon(TM) Graphics', 'Intel(R) UHD Graphics 630', 'Microsoft Basic Render Driver', '']

# format in the source -> the texts for its %s, one list for each example
SAMPLES = {
    'run starts: version %s (%s), %s, pid %lu, %04u-%02u-%02u': [['106eb134b', '3.2.1', 'Zero Hour'], ['106eb134b', '3.2.1', 'Contra']],
    'sound: muted, reason %s': [['MuteAudioReason_WindowFocus']],
    'sound: output %s, %s, music %.2f, effects %.2f, 3D %.2f, voices %.2f': [['opened', 'Miles Sound System'], ['opened', 'miniaudio (WASAPI backend)'], ['not opened', 'miniaudio (no device)'], ['opened', 'No audio device'], ['opened', 'miniaudio']],
    'sound: output %s': [[x] for x in ('lost', 'rerouted', 'null_fallback', 'restored', 'retry_failed', 'no_output')],
    'switch: %s did not start, error %u': [['Contra']],
    'switch: %s waits as process %u, this game ends': [['Zero Hour']],
    'switch: %s %s, exit code %u': [['Contra', 'did not answer'], ['Contra', 'ended at once']],
    'an earlier run %s': [['pid 123 did not end cleanly, last written 2026-12-29 10:11:12, kept as unfinished_..._pid123.txt']],
    '%s, the game ends': [['memory limit: the game uses 6200 MB of its own memory, the limit is 6144 MB']],
    'watchdog: %s; main thread: %s': [['the main thread made no progress for 20 s; the window was taken out of topmost and minimized', 'ntdll.dll+0x9d5f4 < KERNELBASE.dll+0x1234 < zh_nmteg64.exe+0x77aa'],
                                      ['the main thread made no progress for 180 s while loading; the window was taken out of topmost and minimized', '0x00007FF612345678 (no module)']],
    'display: %ux%u to %ux%u %s, display mode: %s': [['done', 'a window'], ['done', 'that of the desktop'], ['FAILED', '2560x1600 at 165 Hz, result -2'], ['done', '800x600 at 60 Hz, result 0']],
    'focus: display mode of the game: %s, %u ms': [['2560x1600 at 165 Hz, result 0']],
    'focus: %s is in front, the game takes the front back, try %d%s': [['explorer.exe', ''], ['unknown', ', refused by Windows']],
    'focus: lost to %s, %s, the game is in the task bar': [['Discord.exe', x] for x in ('the player switched', 'taken too often', 'a program of Windows', 'the front did not come back', 'the window was minimized', '?')],
    'focus: start, desktop %ux%u at %u Hz, %s is in front%s, show command %d%s': [['zh_nmteg64.exe', ' (the game)', ''], ['none', '', ', the window is minimized']],
    'focus: the game is in front again after %u ms%s': [[''], [', by itself']],
    'focus: lost to %s without the player, %u ms after the game came to the front, %u ms after the display mode%s%s': [['steam.exe', '', ''], ['none', ' (never set)', ', caused by its change']],
    'ui: esc -> %s': [['MainMenu.wnd:ButtonExit']],
    'support: the page is opened, %ls': [['https://boosty.to/nmteg'], ['https://t.me/generals_nmteg']],
    'support: the player is asked about %ls': [['https://boosty.to/nmteg'], ['https://t.me/generals_nmteg']],
    'update: the %s setup of %s was started%s, the game ends': [['light', '3.2.2', ''], ['full', '3.2.2', ' as administrator']],
    'update: %s, this is %s, latest %s, error %u, light setup: %s': [['up to date', '3.2.1', '3.2.1', 'yes'], ['no network', '3.2.1', '', ''], ['newer version', '3.2.1', '3.2.2', 'there is none'],
        ['newer version', '3.2.1', '3.2.2', 'missing: NMTEG64\\Contra\\Contra1_Data.ctr'], ['damaged', '3.2.1', '3.2.2', 'other content: !ZH_HD_Textures.big'], ['the full setup is needed', '3.2.1', '3.2.2', 'the download was damaged or missing']],
    'update: the player asks for a newer version%s': [[''], [', one is known']],
    'update: the player is asked about %s, %s setup (%s)': [['3.2.2', 'light', 'only what changed'], ['3.2.2', 'full', 'it did not suit before']],
    'update: not let in, this is %s, the host has %s': [['3.2.1', '3.2.0'], ['3.2.1', 'an older one']],
    'player %d %s (stall %d ms)': [['is busy: alive, its game does not come round'], ['is no longer busy']],
    'this computer leaves the match: %s': [['lost: no link to the others in time'], ['return: the match was not found'], ['return refused for good'], ['hard limit: frame 4711 stood for 90 s']],
    'this computer is no longer lost: %s': [['the match goes on'], ['the games of all others were started again']],
    'stall: %s': [['frame 100 stands for 7 s; slot 1: last packet 3.4 s ago, commands missing, timed out, busy for 6 s; slot 2: last packet nothing yet, commands there; this computer hears no other player'], ['frame 100 stands for 7 s']],
    'lan: a player with another version was not let in (%s)': [['3.1.2'], ['older']],
    'return: not started from the return file: %s': [['too old'], ['address not there yet'], ['other']],
    'repair given up after %u ms: %s': [['the player pressed the leave button'], ['hard limit']],
    'return of slot %d at frame %u as %s': [['packet router'], ['player']],
    'return of slot %d %s after %u ms (save %s, %d bytes, transfer %u ms, wait %u ms)': [['done', 'sent'], ['failed', 'not sent'], ['failed', '-']],
    'return %s after %u ms (transfer %u ms, load %u ms)': [['done'], ['failed']],
    'repair %u begins at frame %u (%s)': [['spot repair first'], ['full resync']],
    'spot repair %s after %u ms': [['done'], ['failed']],
    'resync %s after %u ms (transfer %u ms, %d bytes, load %u ms)': [['done'], ['without the host'], ['failed']],
    'rooms: the room is %s': [['open'], ['closed']],
    'rooms: player %d %s %s': [['joined', ''], ['connected', 'direct'], ['connected', 'relay'], ['interrupted', ''], ['left', '']],
    'rooms: mesh %s, %d pairs without a link%s': [['ok', ''], ['wait', ': 1-2, 2-4']],
    'rooms: a code of %d characters is tried%s': [[''], [', the same as before']],
    'rooms: the room was closed (%s)': [['kicked'], ['left'], ['lost'], ['']],
    'rooms: error %s': [[x] for x in ('login', 'notfound', 'full', 'locked', 'network', 'removed', 'version', 'internal')],
    'rooms: %s': [['lock'], ['unlock']],
    'rooms: %ls': None,     # a text for the player in his language: always left out
    'Graphics card %s': [["0 '%s', vendor 0x10de, device 0x2206, 10053 MB, flags 0, Direct3D 12: %s" % (c, r)] for c in CARD for r in ('works', 'not asked, software', '0x887a0004')],
    'Windows knows the graphics card %s': [["'%s', vendor 0x10de, device 0x2206: %s, problem code 0" % (c, r)] for c in CARD for r in ('works', 'fault', 'switched off', 'not present')],
    "Direct3D 12 did not start on '%s': %s": [[CARD[0], '%s (%s)' % (r, p)] for p in ('device creation', 'setting up the display mode') for r in ('d3d12.dll could not be loaded', 'd3d12.dll, dxgi.dll or d3dcompiler_47.dll lacks a required function',
        'CreateCommittedResource (depth buffer) failed (0x8007000e)', 'CommandAllocator::Reset failed (0x887a0005)', 'no graphics card with a driver was found', 'Direct3D 12 at feature level 11_0 was refused, 0x887a0004', 'there is no game window', 'unknown reason')] +
        [[CARD[0], '%s (%s), device lost 0x887a0006, driver %s' % (r, p, d)] for p in ('setting up the display mode', 'before the main menu') for r in ('Present failed (0x887a0005)', 'unknown reason') for d in ('20.19.15.5171', '32.0.15.9159', 'unknown')],
    'Message to the player: %s': None,      # only in the test build of the game
    'cursor: %d files could not be loaded, the arrow of Windows is shown instead, first %s, error %u': [['data\\cursors\\SCCPointer.ANI'], ['data\\cursors\\SCCScroll3.ANI']],
    'the replay of an unfinished match was kept as %s': [['C:\\Users\\me\\Documents\\Data\\Replays\\Unfinished_20261229_101112.rep']],
    'replay closed: %s': [['00000000.rep']],
    'ui: main menu return button %s at %d,%d size %d,%d': [['on'], ['off']],
    'settings: %s could not be written': [['C:\\Users\\me\\Documents\\Data\\Options.ini'], ['C:\\Users\\me\\Documents\\Data\\Network.ini']],
    'map loads: %s%s': [[m, s] for m in MAPS for s in ('', ' (from a save)')],
    "maps: '%s' is not in the list: %s": [[m, r] for m in ('Tri bogatyrya\\x.map', 'map.ini', 'Folder') for r in ('Windows has no name for this folder that the game can use', 'this link leads to no other folder',
        'this folder lies too deep', 'there are too many folders', 'several maps lie beside it without a folder, it is not used', 'Windows has no name for this file that the game can use', 'the path is too long',
        'a map with this file name is there already', 'the file cannot be opened', 'the file is damaged or cannot be opened', 'it has no start places for two players')],
    "map transfer: '%s' starts, %d bytes to send, players without the map %02X": [['tbig.tga'], ['map.ini'], ['Tri bogatyrya.map']],
    "map transfer: '%s' starts, players without the map %02X": [['map.str'], ['solo.ini'], ['assetusage.txt'], ['readme.txt'], ['Tri bogatyrya.map']],
    "map transfer: '%s' after %u s: %s": [['tbig.map', 'player 2 45%, player 3 cancelled, player 4 refused'], ['tbig.map', 'player 2 0%'], ['map.ini', '']],
    'map transfer: this player %s': [['closes the game'], ['pressed Cancel']],
    "map transfer: '%s' %s%s after %u ms: %s": [['tbig.map', '', 'done', 'player 2 100%']] + [['tbig.map', 'GIVEN UP, ', x, 'player 2 45%, player 3 cancelled'] for x in
        ('the host cancelled', 'a player cancelled', 'no progress', 'a player refused the file', 'the host is silent')],
    'lan: no free place: %d players, %d computers, %d closed%s': [[''], [', the countdown runs']],
    'lan: known game %ls': [['Sosed']],
    'lan: let into game %ls, which is not one of the %d known ones': [['Sosed']],
    'language: game %s; texts %s, voices %s': [['English, its files are there, registry: English', 'Russian', 'Russian'], ['German2, found in the archives, registry: English', 'of the game', 'German2'],
        ['English, NO FILES of any language found, registry: no value', 'of the game', 'English']],
    'supporters: %s, error %u': [['no answer'], ['the answer is no list']],
    'supporters: current list, %d names, %s': [['changed'], ['the same']],
    'wait of %d ms%s%s': [['; slot 1: 812 ms (direct, no packet for 640 ms, fps 29, latency 120 ms)', ''], ['; slot 1: 812 ms (direct, no packet for 640 ms); slot 3: 20 ms (through slot 0, fps 30, latency 95 ms, its game stood)', '; this computer itself stood 300 ms'],
        ['; no commands were missing, a lost player is looked after', '']],
    'waits for the others in the last minute: %d, together %d ms, longest %d ms; run-ahead %d%s': [[''], ['; slot 1: 12, 800 ms, longest 90; slot 2: 1, 10 ms, longest 10; slot 0 fps 30, latency 0 ms; slot 1 fps 29, latency 120 ms'], ['; slot 0 fps 30, latency 0 ms']],
    'test: left click at %d,%d%s': [[''], [', dragged']],
    'test: first picture of the main menu after %d ms, the card is %s': [['there'], ['away']],
    'rooms: router type: no answer (%s)': [['EOS_NoConnection'], ['EOS_TimedOut']],
    'rooms: router type: %s': [['open'], ['moderate'], ['strict'], ['unknown']],
    'map files: %s': [['map 730131 bytes 7A86E0C3, map.ini 275 bytes F6C694B5, solo.ini none, map.str none'], ['map 730131 bytes 7A86E0C3, map.ini none, solo.ini 1 bytes 00000001, map.str 20 bytes 0A0B0C0D']],
    "map transfer: '%s' of an older map %s": [['map.ini', 'is put away'], ['solo.ini', 'could not be put away']],
    'mismatch: the checksums of frame %u differ, %d of %d are there%s': [['; slot 0: 1A2B3C4D; slot 1: 0F0E0D0C'], ['; slot 0: 1A2B3C4D; slot 2: 1A2B3C4D; slot 3: 00000000'], ['']],
    # texts that are put together before: the whole line
    '%s': [['repair waits 5 s'], ['repair waits 5 s; slot 1 silent for 6.2 s; slot 3 silent for -1.0 s']] +
          [['match start: map %s, network; slot 0: human (this computer), side 3, team -1, color 2, start 0; slot 1: computer, side -1, team 0, color -1, start -1' % m] for m in MAPS] + [['match start: map %s, skirmish' % MAPS[0]]],
    'every 10 s: private %llu MB, free RAM %llu MB, free commit %llu MB, handles %lu, GDI %lu, USER %lu, %.1f fps, longest frame %.0f ms, disk: %ld of %ld events flushed, %lld bytes in %ld flushes, replay %lld bytes in %ld flushes, %ld records, longest disk write %ld ms, longest wait of a line for the disk %ld ms%s%s':
        [['', ''], ['; ', 'frame limit 30 (set 30)'], ['; ', 'frame limit 30 (set 30), waiting for players; this computer slot 0, router 1, slot 1: last packet 0.1 s ago, latency 0.035, slot 2 (quitting): no packet yet'], ['; ', 'frame limit 30 (set 30); ']],
}
SPEC = re.compile(r'%[-0-9.]*(?:ll|l)?[a-zA-Z]')
HEAD = '12:34:56.789 f123 '

def first_argument(s, i):
    """the text literals of the first argument that begins at i, joined; two for a ?: """
    parts, depth, cond = [[]], 0, False
    while True:
        c = s[i]
        if c == '"':
            j = i + 1; t = ''
            while s[j] != '"':
                if s[j] == '\\': t += {'n': '\n', '\\': '\\', '"': '"'}.get(s[j + 1], s[j + 1]); j += 2
                else: t += s[j]; j += 1
            parts[-1].append(t); i = j + 1; continue
        if c in '([': depth += 1
        elif c in ')]':
            if depth == 0: break
            depth -= 1
        elif c == ',' and depth == 0: break
        elif c == '?' and depth == 0: parts = [[]]; cond = True
        elif c == ':' and depth == 0 and cond: parts.append([])
        i += 1
    return [''.join(p) for p in parts]

def formats_of_the_game():
    """{format: where}: every line the game can write into the run log"""
    found = {}
    files = [f for d in ('Core', 'GeneralsMD', 'NMTEG') for f in glob.glob(os.path.join(ROOT, d, '**', '*.cpp'), recursive=True)]
    for f in files:
        s = open(f, encoding='utf-8', errors='replace').read()
        name = os.path.basename(f)
        calls = [m.end() for m in re.finditer(r'(?<!void )MatchLog::event\(\s*', s)]    # not a definition of it, as in the tests of the game
        if name == 'MatchLog.cpp': calls += [m.end() for m in re.finditer(r'\b(?:periodicLine|(?<!::)event)\((?=\s*")', s)]
        for i in calls:
            for t in first_argument(s, i): found.setdefault(t, name)
        if name == 'rooms.cpp':
            for m in re.finditer(r'\bsay\((?="note )', s):
                for t in first_argument(s, m.end()): found.setdefault('rooms: ' + t[5:], name)
    return found

def fill(fmt, texts):
    texts = list(texts); n = [40]
    def one(m):
        k = m.group(0)[-1]
        if k == 's': return texts.pop(0)
        n[0] += 1
        return {'f': '%d.5' % n[0], 'x': '%x' % n[0], 'X': '%X' % n[0], 'p': '00007FF6%08X' % n[0]}.get(k, '%d' % n[0])
    return SPEC.sub(one, fmt)

def build():
    """(formats, unknown formats, good lines, private lines [(line, position of the secret, secret)])"""
    formats = formats_of_the_game(); unknown, good, private = [], [], []
    for f in formats:
        n = len([m for m in SPEC.finditer(f) if m.group(0).endswith('s')])
        samples = SAMPLES[f] if f in SAMPLES else ([[]] if n == 0 else 'unknown')
        if samples == 'unknown': unknown.append('%s: %s' % (formats[f], f)); continue
        for a in samples or []: good.append(HEAD + fill(f, a))
        example = (samples or [['text']])[0]
        def add(line, secret): private.append((line, line.index(secret), secret))
        for s in SECRETS:
            for k in range(n):
                for around in ('%s', '%s.exe', '%s.rep', 'Maps\\%s\\x.map', 'C:\\Users\\%s\\x.ini', "x '%s' x", 'data\\cursors\\%s.ani', '%s.dll+0x12 < a.dll+0x1', 'missing: %s.big'):
                    a = list(example); a[k] = around % s; add(HEAD + fill(f, a), s)
            line = fill(f, example)
            add(HEAD + line + ' ' + s, s); add(HEAD + s + ' ' + line, s); add(s + ' ' + line, s)
            for m in list(re.finditer(r'\d+(\.\d+)?', line))[:3]: add(HEAD + line[:m.start()] + s + line[m.end():], s)
        for p, s in zip(SECRET_PATHS, SECRETS):
            for k in range(n):
                a = list(example); a[k] = p; add(HEAD + fill(f, a), s)
    for s, p in zip(SECRETS, SECRET_PATHS):     # places inside a text that is put together before
        for line in ['match start: map %s, network; slot 0: human (this computer), side 3, team -1, color 2' % p, 'match start: map Maps\\%s\\%s.map, skirmish' % (s, s),
                     "Graphics card 0 '%s', vendor 0x10de, device 0x2206, 10053 MB, flags 0, Direct3D 12: works" % s, 'a kind of line that nobody knows: %s' % s, '[chat] %s: %s' % (s, s),
                     'rooms: list room %s' % s, 'watchdog: the main thread made no progress for 20 s; the window was taken out of topmost and minimized; main thread: %s.dll+0x1 < a.dll+0x2' % s]:
            private.append((HEAD + line, len(HEAD) + line.index(s), s))
    return formats, unknown, good, private

def leaks(text, secret, least=4):
    """a piece of the secret in the text"""
    t = text.lower(); s = secret.lower()
    return any(s[i:i + least] in t for i in range(0, max(1, len(s) - least + 1)))
