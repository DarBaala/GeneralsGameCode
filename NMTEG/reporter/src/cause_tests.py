"""What the window of the reporter says for every cause: made-up records of the game and the exit code, the wanted cause (explain.h) and words
   that must stand in the Russian text. SHOWN are also played through the window."""
MEM = 'memory=free RAM 9000 of 16000 MB (load 42%), free commit 9000 MB, game private 900 MB (peak 900 MB)\n'
OK = 'device=Direct3D 12 frame 5000, device ok (0x00000000), video memory 500 of 7000 MB\n'
LOST = 'device=Direct3D 12 frame 1, device removed (0x887a0006), video memory 129 of 2048 MB, first failure: Present failed (0x887a0005)\n'
AV = 'reason=exception 0xC0000005, access violation reading address 0x0000000000000010\n'
IN_GAME = 'where=zh_nmteg64.exe+0x626f6 (0x00007FF6CD7226F6), thread 6480\n'
OWN, OURS, SHELL = 'mode=skirmish\nmap=Maps\\Super Bitva\\Super Bitva.map\n', 'mode=skirmish\nmap=Maps\\Golden Oasis\\Golden Oasis.map\n', 'mode=start\n'
OWN_RU = 'mode=lan\nmap=C:\\ud\\Maps\\Битва за мост\\Битва за мост.map\n'
OLD, NEW, BOTH = ['-cards', '8086:0412'], ['-cards', '10de:2484'], ['-cards', '8086:0412,10de:2484']
def fatal(reason, more='', where='where=ReleaseCrash\n'): return 'state=fatal\n' + (reason if reason.startswith('reason=') else 'reason=' + reason + '\n') + where + more
def ini(f, line='Object X'): return "Error parsing INI file '%s' (Line: '%s ')" % (f, line)
START = 'Error parsing INI file'
# name, exit code, record (None: the game could write none), options, cause, words
CASES = [
 ('card_menu', 0xC0000005, fatal(AV, SHELL + MEM + LOST, IN_GAME), NEW, 'card', ['перестала отвечать', 'драйвер']),
 ('card_match', 1, fatal('The graphics driver was restarted or the graphics card was lost; the game cannot draw any more', OURS + MEM + LOST), BOTH, 'card', ['перестала отвечать']),
 ('card_old', 0xC0000005, fatal(AV, SHELL + MEM + LOST, IN_GAME), OLD, 'card_old', ['слишком старая', 'GTX 600', 'HD 7700', 'HD Graphics 5500']),
 ('card_old_fine', 0xC0000005, fatal(AV, SHELL + MEM + OK, IN_GAME), OLD, 'game', ['ошибка в самой игре']),
 ('card_start', 4, fatal('CreateDescriptorHeap failed (device creation)', SHELL + MEM, 'where=Direct3D 12 startup\n'), NEW, 'card_start', ['DirectX 12', 'драйвер']),
 ('card_driver', 0xC0000005, fatal(AV, OURS + MEM + OK, 'where=nvwgf2umx.dll+0x1234 (0x00007FF6CD7226F6), thread 1\n'), NEW, 'card_likely', ['Похоже']),
 ('memory_code', 0xC0000017, fatal('exception 0xC0000017', OURS + MEM, IN_GAME), NEW, 'memory', ['не хватило памяти', 'Закройте другие программы']),
 ('memory_own', 0xC0000017, fatal('exception 0xC0000017', OWN + MEM, IN_GAME), NEW, 'memory', ['Закройте другие программы', '«Super Bitva»', 'Возможно']),
 ('memory_alloc', 3, fatal('bad allocation', OURS + MEM, 'where=uncaught C++ exception in WinMain\n'), NEW, 'memory', ['не хватило памяти']),
 ('memory_watch', 0xE0000010, fatal('memory limit: the game uses 8108 MB of its own memory, the limit is 6144 MB', OURS + MEM + OK, 'where=memory watch\n'), NEW, 'memory_game', ['слишком много памяти', 'Похоже, это ошибка в самой игре']),
 ('memory_map', 0xE0000010, fatal('memory limit: the game uses 8108 MB of its own memory, the limit is 6144 MB', OWN + MEM + OK, 'where=memory watch\n'), NEW, 'memory_map', ['слишком много памяти', 'Похоже, дело в карте «Super Bitva»']),
 ('memory_low', 0xC0000005, fatal(AV, OURS + MEM.replace('commit 9000', 'commit 120'), IN_GAME), NEW, 'memory_likely', ['Похоже, игре не хватило памяти']),
 ('file_missing', 1, fatal('missing game file INIZH.big, perhaps renamed to INIZH.big.bak, not found: Data\\INI\\Object (Uncaught Exception during initialization.)', SHELL), NEW, 'file_missing', ['Не хватает файла игры: INIZH.big.', 'чистую Zero Hour']),
 ('file_damaged', 1, fatal('damaged or changed file in the game file INIZH.big: Data\\INI\\Weapon.ini, foreign rules: 000Mod.big (%s)' % ini('Data\\INI\\Weapon.ini'), SHELL), NEW, 'file_damaged', ['изменён: INIZH.big.']),
 ('file_ours', 1, fatal('damaged file of our own archive Contra1_Data.ctr: Data\\INI\\Weapon.ini (%s)' % ini('Data\\INI\\Weapon.ini'), SHELL), NEW, 'file_damaged', ['Contra1_Data.ctr.', 'установщик нашего патча']),
 ('file_foreign', 1, fatal('foreign archive 000Mod.big: Data\\INI\\Weapon.ini (%s)' % ini('Data\\INI\\Weapon.ini'), SHELL), NEW, 'file_foreign', ['посторонний файл: 000Mod.big.', 'Похоже, он от другого мода']),
 ('file_unreadable', 1, fatal('unreadable game file INIZH.big (Uncaught Exception during initialization.)', SHELL), NEW, 'file_unreadable', ['прочитать свой файл INIZH.big.']),
 ('file_ini', 1, fatal(ini('Data\\INI\\Object\\littlebird.ini'), SHELL + MEM), NEW, 'file_damaged', ['изменён: littlebird.ini.']),
 ('file_unknown', 1, fatal('Uncaught Exception during initialization.', SHELL + MEM), NEW, 'file_likely', ['Похоже', 'установщик']),
 ('file_dll', 0xC0000135, None, NEW, 'file_dll', ['Не хватает файлов игры', 'установщик']),
 ('map_ini', 1, fatal(ini("Maps\\Tyrant's Hill (2)\\map.ini"), 'mode=shell\n' + MEM + OK), NEW, 'map', ["В карте «Tyrant's Hill (2)» ошибка"]),
 ('map_start', 1, fatal('damaged file in the documents: <documents>\\Maps\\Super Bitva\\map.ini (%s)' % ini('<documents>\\Maps\\Super Bitva\\map.ini'), SHELL), NEW, 'map', ['«Super Bitva»']),
 ('map_cyrillic', 1, fatal(ini('C:\\ud\\Maps\\Битва за мост\\map.ini'), 'mode=shell\n'), NEW, 'map', ['«Битва за мост»']),
 ('map_ours', 1, fatal(ini('Maps\\Golden Oasis\\map.ini'), 'mode=shell\n'), NEW, 'file_damaged', ['Golden Oasis\\map.ini']),
 ('map_next', 1, fatal(ini('Maps\\Twilight Flame Classic\\map.ini'), 'mode=shell\n'), NEW, 'file_damaged', []),
 ('file_user', 1, fatal('damaged file in the documents: <documents>\\Options.ini (Uncaught Exception during initialization.)', SHELL), NEW, 'file_user', ['папке документов: Options.ini.']),
 ('disk_full', 0xC0000005, fatal(AV, OURS + MEM, IN_GAME), NEW + ['-freemb', '3'], 'disk_full', ['закончилось место', 'Похоже']),
 ('disk_write', 0xC0000005, None, NEW + ['-simdiskfull', '1'], 'disk_full', ['закончилось место']),
 ('disk_rights', 1, None, NEW + ['-simdiskfull', '5'], 'disk_rights', ['не даёт игре сохранять', 'Похоже']),
 ('outside', 1, 'state=running\n' + OURS, NEW, 'outside', ['Похоже, игру закрыли извне', 'не ошибка самой игры']),
 ('outside_norecord', 1, None, NEW, 'outside', ['Похоже']),
 ('outside_hung', 1, 'state=running\nwatchdog=the main thread made no progress for 35 s; the window was taken out of topmost and minimized\n' + OURS, NEW, 'hang', ['зависла', 'Похоже']),
 ('outside_woke', 1, 'state=running\nwatchdog=the main thread made no progress for 35 s; the window was taken out of topmost and minimized, the main thread worked again\n' + OURS, NEW, 'outside', []),
 ('hang_windows', 0xCFFFFFFF, 'state=running\n' + OURS, NEW, 'hang', ['зависла']),
 ('game', 0xC0000005, fatal(AV, OURS + MEM + OK, IN_GAME), NEW, 'game', ['Это ошибка в самой игре, компьютер ни при чём. Нажмите «Отправить», и мы найдём причину.']),
 ('game_own', 0xC0000005, fatal(AV, OWN + MEM + OK, IN_GAME), NEW, 'game', []),
 ('game_heap', 0xC0000374, 'state=running\n' + OURS, NEW, 'game', []),
 ('game_index', 1, fatal('fatal error! sleepy update module illegal index.', OURS + MEM + OK), NEW, 'game', []),
 ('game_module', 0xC0000005, fatal(AV, OURS + MEM + OK, 'where=overlay64.dll+0x1234 (0x00007FF6CD7226F6), thread 1\n'), NEW, 'game_likely', ['Похоже, это ошибка в самой игре']),
 ('game_nomark', 0, 'state=running\n' + OURS, NEW, 'game_likely', ['неожиданно закрылась', 'Похоже']),
]
SHOWN = ['card_menu', 'card_old', 'card_start', 'memory_own', 'memory_map', 'file_missing', 'file_dll', 'map_ini', 'map_cyrillic', 'file_user', 'disk_full', 'disk_write', 'disk_rights', 'outside', 'outside_hung', 'game']
