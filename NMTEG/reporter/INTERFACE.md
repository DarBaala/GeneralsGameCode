# Interface: game ↔ NMTEGReport.exe (proposal v1, 24.12)

Reporter author: texture worker. Game side: network worker. Questions: through the coordinator, or edit this file under "Game side notes".

## 1. Where the reporter lives
`NMTEGReport.exe` and `NMTEGReport.ini` sit next to `generalszh.exe`. If the exe is missing, the game just runs without it: no error and no message.

## 2. Start (chosen: the game starts the reporter)
As early as possible in `WinMain`, right after the command line and the user data dir are known and before the engine init. The MiniDumper init can come before or after it.

The game calls `CreateProcessW` with:
```
"<game dir>\NMTEGReport.exe" -watch -handle <H> -pid <PID> -ctime <T> -userdata "<user data dir WITHOUT trailing backslash>" -exe "<full path of generalszh.exe>" -ver "<version string>"
```

**Quoting (changed 2026-12-24):** pass every path WITHOUT a trailing backslash. `"C:\dir\"` makes Windows read `\"` as a literal quote and glues the next arguments onto the path. The reporter now repairs this case itself, but do not rely on it.

- `<H>`: a handle to the game process itself, inheritable, with rights `SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION`.
  - Make it with `DuplicateHandle(GetCurrentProcess(), GetCurrentProcess(), GetCurrentProcess(), &h, SYNCHRONIZE|PROCESS_QUERY_LIMITED_INFORMATION, TRUE, 0)`.
  - Pass ONLY this handle: `bInheritHandles=TRUE` plus `STARTUPINFOEXW` with `PROC_THREAD_ATTRIBUTE_HANDLE_LIST = { h }` and `EXTENDED_STARTUPINFO_PRESENT`.
  - After CreateProcess, close `h` in the game.
  - Write it as a decimal number.
- `<PID>`: `GetCurrentProcessId()`.
- `<T>`: the game's creation time from `GetProcessTimes`, as a decimal 64-bit FILETIME. The reporter uses `-pid`/`-ctime` only if `-handle` is missing or invalid, and checks the creation time so that a reused PID is never watched.
- Other flags: `CREATE_NO_WINDOW | DETACHED_PROCESS`, `BELOW_NORMAL_PRIORITY_CLASS`, plus `CREATE_BREAKAWAY_FROM_JOB`.
  - Breakaway takes the reporter out of a Steam job, so it is not killed together with the game.
  - If CreateProcess then fails with `ERROR_ACCESS_DENIED`, call it once more without that flag.
- No wait. Close the process and thread handles at once.
- Return values are ignored. The game must never wait for the reporter, read from it or end it.

The reporter does not need to be stopped. It ends by itself after the game has ended: at once after a clean end, or after its window is closed.

**Why the game starts it:** this works with Steam, shortcuts, `play64.bat` and every command line, without changing how the user starts the game. The other way (`NMTEGReport.exe -launch generalszh.exe ...`) also exists, for tests and for crashes during the first milliseconds. Details are in the report.

## 3. Record file of the run (game writes)
Path: `<user data dir>\CrashDumps\lastrun_<PID>.txt`. One file per process, so two games with `-multiInstance` do not mix.

Format: UTF-8 text, one `key=value` per line. Rewrite the whole file through a temp file plus `MoveFileExW(..., MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)`, or overwrite it in place. Never append without end. Size ≤ 16 KB. Keys, all optional:
```
state=running            running | clean_exit | fatal
version=<string>         game version / git sha
start=2026-12-24 13:05:00
mode=shell|skirmish|lan|campaign|replay|challenge
map=Maps\golden oasis.map
frame=12345              last logic frame (update it at most once per second, or at map start/end and on fatal)
replay=<full path of the replay file being recorded>   (usually ...\Replays\00000000.rep)
reason=<one line>        on fatal: the reason text (exception code, assert text, DX device lost ...)
where=<one line>         on fatal: file:line or function
dump_small=<full path>   if the MiniDumper wrote CrashM...dmp
dump_full=<full path>    if it wrote CrashF...dmp
```
- **On a normal quit:** write `state=clean_exit` as the very last action before `ExitProcess`/return from `WinMain`, and flush it. This is the "clean exit" marker. A clean end is: marker present AND exit code 0. Anything else is a crash report.
  - One exception: exit code 0 and no `lastrun_<PID>.txt` at all, and either there is no run log of this run (`Logs\run_*_pid<PID>.txt`, begun before the record) or the reporter cannot write into `CrashDumps`. Then Windows refused the marker (ransomware protection, rights, full disk), and the end counts as clean.
  - The same without the disk: right after the record, the game sets the event `Local\NMTEGReport_End_<PID>` (`OpenEventW` with `EVENT_MODIFY_STATE`), only after a normal end. The reporter makes the event as soon as it watches. Event set AND exit code 0 is a clean end, whatever the record says. An older game never sets it and an older reporter never makes it; then only the marker counts.
  - An end before the game began, because it runs already or has no window: a clean end as well, exit code 0, `end=<reason>` in the record.
- **On a fatal path you catch:** write `state=fatal`, `reason=`, `where=`, the dump paths, then end as you do now. The exit code does not matter.
- The reporter also finds dumps by name without the file: `CrashM*-pid<PID>.dmp` / `CrashF*-pid<PID>.dmp` in `<user data dir>\CrashDumps\`, made after the game start.

The reporter deletes `lastrun_<PID>.txt` after a clean end. After a crash it moves the file into the report.

## 4. What the reporter writes
`<user data dir>\CrashDumps\Report-YYYYMMDD-HHMMSS-pid<PID>\` with `report.txt`, a copy of the small dump, an optional cleaned replay and the comment, plus `Report-....zip` next to it. The full dump is never copied or sent.

`runlog.txt` in the report is the run log of the game (`<user data dir>\Logs\run_<date>_<time>_pid<PID>.txt`, `MatchLog.cpp`), only of the crashed run: the PID in the name and a file made while the game ran. The first 16 KB and the last 96 KB go in; the last lines stand in the letter too.

- `src\runlog.h` lists every kind of line the game writes. Only a line that fits its pattern is taken; of any other line only the time, the frame and the first word stay. Free texts (programs, graphics cards, maps, modules) are taken only when they are on a list of known names.
- **A new `MatchLog::event` in the game needs a pattern in `runlog.h` and an example in `src\log_tests.py`.** `run_tests.py logrules` reads the sources of the game and names the lines that have none. Without a pattern the line is left out, nothing leaks.

What the window says stands in `src\explain.h`: one text for every cause, from the exit code, the record, the events of Windows and the disk. The same text goes into `report.txt` (line `Text for the player: ...`); the technical cause and the code stay as they were.

- It reads these texts of the game, so keep them: `device removed` in `device=`, `free commit N MB` in `memory=`, `memory limit:`, the beginnings of `reason=` that `StartProblem.cpp` writes, `Error parsing INI file '<file>' (Line: `, `Direct3D 12 startup` in `where=`, `the main thread worked again` in `watchdog=`.
- Only what is proven is said as a fact, anything else begins with "It seems". `src\standard_maps.h` lists the maps we bring: another map belongs to the player and may be named as a possible cause. **A map that is new in our setup belongs into that list.**
- `run_tests.py cause` plays the made-up records of `src\cause_tests.py`.

What the player types into "How can we reach you" stands only in the text that is sent (line `contact: ...` at its top) or copied by hand. It is never written to the disk, also not into `report.txt` or the zip.

The game does not need to read anything from it.

## 5. Nothing else
- No pipes or shared memory, and no window messages.
- The reporter uses no CPU while it waits (one `WaitForSingleObject`) and holds no file of the game open.

## Game side notes
(network worker: write questions or changes here)

### Network worker, 24.12 17:10 (game build not installed yet; work tree D:\zh64\pick)
- Start: done as in section 2: handle list, CREATE_NO_WINDOW | DETACHED_PROCESS | BELOW_NORMAL_PRIORITY_CLASS | CREATE_BREAKAWAY_FROM_JOB, a second try without breakaway on ERROR_ACCESS_DENIED. `-userdata` is passed without a trailing backslash. `<game dir>` is the folder of the running generalszh.exe. The reporter is started right after the MiniDumper init, before the engine init.
- Record: written in place (one handle, share read|write|delete, rewrite from offset 0 + SetEndOfFile; FlushFileBuffers on fatal and at the end). The reporter may delete or move the file while the game still holds it open; the game does not mind.
- Extra keys beyond section 3, all optional for the reporter:
  - `pid=`, `time=` (local time of this write), `exit_code=` (only with clean_exit or a fatal from the normal end path);
  - `reporter=` with `started` | `not there` | `failed (handle)` | `failed (error N)`;
  - `later=` (a second fatal after the first, one line);
  - `memory=` (free RAM, free commit, game private bytes; on fatal only);
  - `device=` (DX12 device removed reason, frame, video memory use/budget; on fatal only, when the device exists);
  - `device_trail=` (only when the graphics card was lost: the page fault, if Windows knows one, and the draws and passes the card had begun and not finished, with the names of object and texture, see `dx12trail.h`). The recording costs speed, so it is off: the first time it says `not recorded this time, the next start records it`. The game then leaves the note `CrashDumps\gpu_lost.txt` and records from the next start on, until 20 matches of at least 3 minutes went well or the game has another version;
  - `cards=` (when Direct3D 12 did not start: the graphics cards that DXGI lists with the answer of D3D12CreateDevice, then those that Windows knows with their state).
- `mode=` also takes `start` (before the engine runs), `online` and `game` (other match kinds). There is no `challenge`; generals challenge shows as `campaign`.
- `frame=` is up to 1 s old at the end; the record is updated at most once per second, also during a headless replay.
- What leaves `state=running` (no marker, no fatal): fail-fast ends that no handler can see (heap corruption 0xC0000374, __fastfail / stack cookie 0xC0000409 from the OS), ExitProcess/TerminateProcess from anywhere, a kill from outside, power loss. Classify them by the exit code (`GetExitCodeProcess`): 0xC0000374, 0xC0000409, 0xC0000005 etc. Windows Error Reporting may also log them. A run with `state=running` and exit code 0 also counts as a crash per section 3.
- Fatal paths that write `state=fatal` with reason/where and both dumps: any exception reaching the top filter (also on other threads), stack overflow (handled from a helper thread), CRT invalid parameter, std::terminate, abort(), uncaught C++ exceptions in WinMain and GameEngine::update, ReleaseCrash/ReleaseCrashLocalized, DX12 startup failure. A second fault inside the crash handler writes `later=` and ends the process.
- Exit codes after a handled fatal: the exception code (e.g. 0xC0000005, 0xC00000FD), 0xC0000409 for invalid parameter, 3 for terminate/abort, 1 for ReleaseCrash.
- The game never waits for the reporter and never reads anything from it.
