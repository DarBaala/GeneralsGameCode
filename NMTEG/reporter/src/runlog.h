// The run log of the game (MatchLog.cpp: <user data>\Logs\run_<date>_<time>_pid<pid>.txt) for the crash report.
// Included by reporter.cpp only.
//
// The game writes no names and no addresses into this log, but it does write paths, file names and names of programs. So the
// log is not searched for private things: every kind of line the game writes stands in LOG_LINES, and only what fits its
// pattern gets into the report. A line that is not listed is left out, only its time, its frame and its first word stay.
// run_tests.py (logrules) reads the sources of the game and names every line that has no pattern here.
//
// Patterns: {name} a value, see logValue; {=a|b} one of these texts; [...] may be missing; [*...] any number of times.
#pragma once

static const wchar_t *const LOG_LINES[] = {
    // MatchLog.cpp
    L"run starts: version {sha} ({ver}), {=Contra|Zero Hour}, pid {n}, {n}-{n}-{n}",
    L"every 10 s: private {n} MB, free RAM {n} MB, free commit {n} MB, handles {n}, GDI {n}, USER {n}, {n} fps, longest frame {n} ms, "
        L"disk: {n} of {n} events flushed, {n} bytes in {n} flushes, replay {n} bytes in {n} flushes, {n} records, longest disk write {n} ms, "
        L"longest wait of a line for the disk {n} ms[; frame limit {n} (set {n})[, waiting for players][; [this computer slot {n}, router {n}"
        L"[*, slot {n}[ (quitting)]: {=no packet yet|last packet}[ {n} s ago, latency {n}]]]]]",
    L"side file not {=deleted|written}: error {n}",
    L"the start ends here: {=the game runs already|no window for the game}",
    // sound
    L"sound: muted, reason {=MuteAudioReason_WindowFocus}",
    L"sound: on again, music {n}, effects {n}, 3D {n}, voices {n}",
    L"sound: output {=opened|not opened}, {=No audio device|Miles Sound System|miniaudio}[ ({=WASAPI|DirectSound|WinMM|Null|no} {=backend|device}[, fallback])], music {n}, effects {n}, 3D {n}, voices {n}",
    L"sound: output {=lost|rerouted|null_fallback|restored|retry_failed|no_output}",
    // start, focus, cursor, settings
    L"switch: {=Contra|Zero Hour} did not start, error {n}",
    L"switch: {=Contra|Zero Hour} waits as process {n}, this game ends",
    L"switch: {=Contra|Zero Hour} {=did not answer|ended at once}, exit code {n}",
    L"an earlier run pid {n} did not end cleanly, last written {n}-{n}-{n} {n}:{n}:{n}, kept as unfinished_..._pid{n}.txt",
    L"memory limit: the game uses {n} MB of its own memory, the limit is {n} MB, the game ends",
    L"watchdog: the main thread works again",
    L"watchdog: the main thread made no progress for {n} s[ while loading]; the window was taken out of topmost and minimized; main thread: "
        L"[{at}[* < {at}]]",
    L"focus: display mode of the game: {n}x{n} at {n} Hz, result {n}, {n} ms",
    L"The screen cannot show {n}x{n}, the game uses {n}x{n}",
    L"No usable resolution in the options, the game uses {n}x{n} of the desktop",
    L"resolution: the player keeps {n}x{n}",
    L"resolution: {n}x{n} is not kept, {n}x{n} returns",
    L"resolution: no answer for {n} s",
    L"resolution: refused by Windows at the return to the game",
    L"display: {n}x{n} to {n}x{n} {=done|FAILED}, display mode: {=a window|that of the desktop}",
    L"display: {n}x{n} to {n}x{n} {=done|FAILED}, display mode: {n}x{n} at {n} Hz, result {n}",
    L"focus: {program} is in front, the game takes the front back, try {n}[, refused by Windows]",
    L"focus: lost to {program}, {=the player switched|taken too often|a program of Windows|the front did not come back|the window was minimized|?}, the game is in the task bar",
    L"focus: start, desktop {n}x{n} at {n} Hz, {program} is in front[ (the game)], show command {n}[, the window is minimized]",
    L"focus: the game is in front again after {n} ms[, by itself]",
    L"focus: the game comes to the front",
    L"focus: the window is active, but Windows did not say so",
    L"focus: lost to {program} without the player, {n} ms after the game came to the front, {n} ms after the display mode[ (never set)][, caused by its change]",
    L"maps: the list of the maps in the documents folder is damaged, all of them are read again",
    L"maps: the list of the maps could not be written, error {n}",
    L"maps: more files and folders are not in the list, they are not named here",
    L"maps: '{mapfile}' is not in the list: {=Windows has no name for this folder that the game can use|this link leads to no other folder|this folder lies too deep|"
        L"there are too many folders|several maps lie beside it without a folder, it is not used|Windows has no name for this file that the game can use|the path is too long|"
        L"a map with this file name is there already|the file cannot be opened|the file is damaged or cannot be opened|it has no start places for two players}",
    L"cursor: the game is in front without the keyboard focus, the cursor is shown all the same",
    L"cursor: {n} files could not be loaded, the arrow of Windows is shown instead, first {cursor}, error {n}",
    L"settings: {settings} could not be written",
    L"vertical sync: on, the screen has {n} Hz",
    L"the graphics card was lost on this computer before: every drawing step is recorded for the crash report ({n} clean matches since)",
    L"vertical sync: off (screen {n} Hz, the game needs {n} updates per second)",
    L"vertical sync: no waiting for the screen for now, only {n} updates per second",
    L"vertical sync: the pictures wait for the screen again, {n} updates per second",
    L"language: game {lang}, {=found in the archives|its files are there|NO FILES of any language found}, registry: {=no value}; texts {=Russian|of the game}, voices {lang}",
    L"language: game {lang}, {=found in the archives|its files are there|NO FILES of any language found}, registry: {lang}; texts {=Russian|of the game}, voices {lang}",
    L"Direct3D lists no graphics card",
    L"Graphics card {n} '{card}', vendor {n}, device {n}, {n} MB, flags {n}, Direct3D 12: {=not asked, software|works}",
    L"Graphics card {n} '{card}', vendor {n}, device {n}, {n} MB, flags {n}, Direct3D 12: {n}",
    L"Windows knows the graphics card '{card}', vendor {n}, device {n}: {=works|fault|switched off|not present}, problem code {n}",
    L"Direct3D 12 did not start on '{card}': {step} failed ({n}) ({=device creation|setting up the display mode})",
    L"Direct3D 12 did not start on '{card}': {=d3d12.dll|dxgi.dll|d3dcompiler_47.dll} could not be loaded ({=device creation|setting up the display mode})",
    L"Direct3D 12 did not start on '{card}': Direct3D 12 at feature level 11_0 was refused, {n} ({=device creation|setting up the display mode})",
    L"Direct3D 12 did not start on '{card}': {=d3d12.dll, dxgi.dll or d3dcompiler_47.dll lacks a required function|no graphics card with a driver was found|"
        L"there is no game window|unknown reason} ({=device creation|setting up the display mode})",
    L"Direct3D 12 did not start on '{card}': {step} failed ({n}) ({=device creation|setting up the display mode|before the main menu}), device lost {n}, driver {driver}",
    L"Direct3D 12 did not start on '{card}': unknown reason ({=device creation|setting up the display mode|before the main menu}), device lost {n}, driver {driver}",
    L"The first picture was finished after {n} ms more",
    // menus
    L"ui: esc -> {control}",
    L"ui: leave button of the waiting strip at {n},{n} size {n},{n}",
    L"ui: no LAN game any more, the game options screen is left at once",
    L"ui: return button placed {n} window level(s) above Direct Connect, it lies outside its frame",
    L"ui: {=return button|rooms button|switch button|return question Yes|rooms message OK|main menu return button on|main menu return button off} at {n},{n} size {n},{n}",
    L"ui: {=return button|rooms button|main menu switch button|main menu return button} pressed",
    L"ui: cancel button of the map transfer at {n},{n} size {n},{n}",
    L"ui: open room button of the empty list {=pressed|at {n},{n} size {n},{n}}",
    L"ui: the main menu asks about the {=match in the other game|running match}",
    L"support: the page is opened, {=https://boosty.to/nmteg|https://t.me/generals_nmteg}",
    L"support: the browser did not start, error {n}",
    L"support: the player is asked about {=the page|https://boosty.to/nmteg|https://t.me/generals_nmteg}",
    L"test: left click at {n},{n}[, dragged]",
    L"test: wheel {n} at {n},{n}",
    L"test: first picture of the main menu after {n} ms, the card is {=there|away}",
    L"supporters: {=no answer|the answer is no list}, error {n}",
    L"supporters: current list, {n} names, {=changed|the same}",
    // update
    L"update: cancelled by the player",
    L"update: the player does not wait for the answer",
    L"update: the mark of the light setup could not be written, error {n}",
    L"update: the {=light|full} setup of {ver} was started[ as administrator], the game ends",
    L"update: the setup did not start, error {n}",
    L"update: {=none|up to date|newer version|downloaded|no network|no disk|damaged|cancelled|the full setup is needed}, this is {ver}, latest {ver}, error {n}, light setup: {light}",
    L"update: no answer in time",
    L"update: the player asks for a newer version[, one is known]",
    L"update: the player is asked about {ver}, {=light|full} setup ({light})",
    L"update: the download starts",
    L"update: not let in, this is {ver}, the host has {=an older one}",
    L"update: not let in, this is {ver}, the host has {ver}",
    // maps and replays
    L"map loads: {map}[ (from a save)]",
    L"map rules: {n} blocks of {=map.ini|solo.ini} left out, this game does not know them",
    L"match start: map {map}, {=network|skirmish|online|other}[*; slot {n}: {=human|computer}[ (this computer)], side {n}, team {n}, color {n}[, start {n}]]",
    L"map files: map {n} bytes {crc}, map.ini {=none|{n} bytes {crc}}, solo.ini {=none|{n} bytes {crc}}, map.str {=none|{n} bytes {crc}}",
    L"map transfer: '{mapfile}' of an older map {=is put away|could not be put away}",
    L"game speed of this match: {n} frames per second",
    L"the replay of an unfinished match was kept as {replay}",
    L"replay closed: {replay}",
    // the map for the players without it, FileTransfer.cpp
    L"map transfer: '{mapfile}' starts, {n} bytes to send, players without the map {hex}",
    L"map transfer: '{mapfile}' starts, players without the map {hex}",
    L"map transfer: '{mapfile}' after {n} s: [player {n} {=cancelled|refused|{n}%}[*, player {n} {=cancelled|refused|{n}%}]]",
    L"map transfer: this player {=closes the game|pressed Cancel}",
    L"map transfer: '{mapfile}' {=done|GIVEN UP, {=the host cancelled|a player cancelled|no progress|a player refused the file|the host is silent}} after {n} ms: "
        L"[player {n} {=cancelled|refused|{n}%}[*, player {n} {=cancelled|refused|{n}%}]]",
    L"map transfer: the map is missing after it was received, this player leaves",
    L"map transfer: back in the room, reason {n}, player {n}",
    L"received file refused: its content is not valid, {n} bytes",
    L"received file could not be written, {n} bytes",
    // the network of a match: slots and numbers
    L"mismatch: the checksums of frame {n} differ, {n} of {n} are there[*; slot {n}: {crc}]",
    L"mismatch: it cannot be repaired, the match ends with the message on the screen",
    L"received map refused: packed with LZHL",
    L"command of slot {n} for frame {n} dropped: more than {n} frames ahead of frame {n}",
    L"slot {n} asks for the commands from frame {n} again (this computer is at {n})",
    L"match token taken from the return file",
    L"match token made",
    L"no random source: this computer cannot come back into the match",
    L"match token of slot {n} known",
    L"slot {n} has the match token of this computer",
    L"return: {n} commands and {n} frame counts from frame {n} sent to slot {n}",
    L"the commands of frames {n} to {n} are sent again to slot {n}",
    L"frame {n}: the commands are asked again from slot {n}",
    L"vote of slot {n} to remove slot {n}, {n} votes",
    L"stall ends: the match goes on after {n} ms",
    L"slot {n} is removed from the match",
    L"removal of slot {n} sent to the others on frame {n}",
    L"player {n} {=is busy: alive, its game does not come round|is no longer busy} (stall {n} ms)",
    L"this computer leaves the match: {=lost: no link to the others in time|return: the match was not found|return refused for good}",
    L"this computer leaves the match: hard limit: frame {n} stood for {n} s",
    L"this computer is lost: it stays in the match and waits for the link",
    L"slot {n} is in the match again",
    L"this computer is back in the match",
    L"slot {n} did not load the match: it is removed again",
    L"slot {n} asks from a game started again: its old copy is gone, it times out now",
    L"this computer is no longer lost: {=the match goes on|the games of all others were started again}",
    L"stall: frame {n} stands for {n} s[*; slot {n}: last packet {=nothing yet|{n} s ago}, commands {=missing|there}[, timed out][, busy][ for {n} s]][; this computer hears no other player]",
    L"this computer hears no other player",
    L"frame {n}: {n} commands of a player, {n} expected: cleared for a resend",
    L"own network: Windows {=has the internet again|lost the internet on this computer|sees no internet on this computer}",
    L"lan: a player with another version was not let in ({=older})",
    L"lan: a player with another version was not let in ({ver})",
    L"lan: the player of slot {n} asks again, its old place is given back",
    L"lan: player {address} is not let in, reason {n}",
    L"lan: no free place: {n} players, {n} computers, {n} closed[, the countdown runs]",
    L"lan: the start was cancelled, {n} places are open again",
    L"lan: known game {game}",
    L"lan: let into game {game}, which is not one of the {n} known ones",
    L"return: the room of the match is not entered (number {n})",
    L"return: the address of the match is not on this computer yet",
    L"return: the match is started from the return file, slot {n}",
    L"return: the match could not be started from the return file",
    L"return: not started from the return file: {=button|no file|too old|other build|no map|other address|damaged|not found|refused|question|address not there yet|room not entered|other}",
    L"wrapper command of slot {n} refused: {n} commands with {n} bytes are open",
    L"resync file refused: compression type {n}",
    L"repair given up after {n} ms: {=the player pressed the leave button|hard limit}",
    L"repair waits {n} s[*; slot {n} silent for {n} s]",
    L"Reconnect: this computer is not lost",
    L"Reconnect: this match has no token, no return possible",
    L"Reconnect: this computer asks to be taken back into the match",
    L"Reconnect: slot {n} takes this computer back at frame {n}",
    L"Reconnect: slot {n} still has the old copy in the match, asking on",
    L"Reconnect: refused by slot {n}, reason {n}",
    L"Reconnect: no answer after {n} ms",
    L"return of slot {n}: the command was not executed in time",
    L"slot {n} asks to come back: refused, reason {n}",
    L"slot {n} asks to come back: accepted, it returns at frame {n}",
    L"return of slot {n} at frame {n} is void: {=not absent or another return|a resync goes first|a resync of the same frame goes first}",
    L"slot {n} comes back: the match holds after frame {n}",
    L"return of slot {n} at frame {n} as {=packet router|player}",
    L"return of slot {n}: the save could not be written",
    L"return of slot {n} {=done|failed} after {n} ms (save {=sent|not sent|-}, {n} bytes, transfer {n} ms, wait {n} ms)",
    L"return into the match at frame {n}, save from slot {n}",
    L"return {=done|failed} after {n} ms (transfer {n} ms, load {n} ms)",
    L"slot {n}: absent too long, its units go as before (frame {n})",
    L"back to the menu: {=the repair was given up|the match was left by the lost player flow}",
    L"repair {n} begins at frame {n} ({=spot repair first|full resync})",
    L"spot repair {=failed|done} after {n} ms",
    L"spot repair asks for a full resync",
    L"resync {=done|without the host|failed} after {n} ms (transfer {n} ms, {n} bytes, load {n} ms)",
    L"waits for the others in the last minute: {n}, together {n} ms, longest {n} ms; run-ahead {n}"
        L"[*; slot {n}: {n}, {n} ms, longest {n}][*; slot {n} fps {n}, latency {n} ms]",
    L"wait of {n} ms[*; slot {n}: {n} ms ({=direct, no packet for {n} ms|through slot {n}}[, fps {n}, latency {n} ms][, its game stood])]"
        L"[; no commands were missing, a lost player is looked after][; this computer itself stood {n} ms]",
    L"slot {n} is absent from frame {n}: its units wait up to {n} s for its return",
    L"network thread: the game was busy for {n} ms, {n} busy notes and {n} resends sent, {n} received packets dropped so far",
    // rooms: the numbers of the players in the room, never the code. A text for the player ("rooms: %ls") is left out.
    L"rooms: the room is lost during the match, entering it again",
    L"rooms: the helper {=is ready|was started|was ended|could not be started}",
    L"rooms: back in the room of the match",
    L"rooms: in a room as number {n}, owner {n}",
    L"rooms: the room is {=open|closed}",
    L"rooms: player {n} {=joined|connected|interrupted|left} [{=direct|relay}]",
    L"rooms: mesh {=ok|wait}, {n} pairs without a link[: {n}-{n}[*, {n}-{n}]]",
    L"rooms: a code of {n} characters is tried[, the same as before]",
    L"rooms: the owner is now {n}",
    L"rooms: the room was closed ({=kicked|left|lost|})",
    L"rooms: error {=login|notfound|full|locked|network|removed|version|internal}",
    L"rooms: the room of the match was not entered again",
    L"rooms: {=lock|unlock}",
    L"rooms: player {n} is removed from the open room",
    L"rooms: the start waits, pairs without a link among players {n}",
    L"rooms: the name is taken in the open room, trying number {n}",
    L"rooms: the open room did not take this player ({n})",
    L"rooms: the LAN game of the room is created (number {n})",
    L"rooms: the LAN of the room is ready, the game of number {n} is asked for (number {n})",
    L"rooms: the owner left after the match, the room goes on with this player as the owner",
    L"rooms: the owner left before this player was in the game",
    L"rooms: the code is shown in the game options, clipboard {n}",
    L"rooms: the host has a new game, it is asked for again",
    L"rooms: the host does not let this player in yet, reason {n}",
    L"rooms: the name is taken in the room, trying number {n}",
    L"rooms: the room did not take this player ({n})",
    L"rooms: the host of the setup screen is gone, the owner is now {n}",
    L"rooms: the owner left, the room goes on with this player as the owner",
    L"rooms: player {n} is out of the room, its place in the game is free",
    L"rooms: {n} in the room, not in the game 0x{hex}, of these without a link 0x{hex}; lines: {n} open, {n} closed, {n} computers",
    L"rooms: joining an open room from the list",
    L"rooms: the host left the setup screen, the guest is told",
    // the notes of the helper, NMTEG\rooms\rooms.cpp
    L"rooms: the network of this computer is back, {n} links are opened again",
    L"rooms: router type: no answer ({epic})",
    L"rooms: router type: {=open|moderate|strict|unknown}",
    L"rooms: the room is lost for {n} s, the match goes on over the links",
    L"rooms: no link to player {n} in {n} s, try {n}",
};
// Lines of the writer itself, without time and frame.
static const wchar_t *const LOG_NOTES[] = {
    L"-- {n} lines did not fit into the queue of the writer",
    L"-- the log is full, nothing more is written",
};
// First words that stay when the rest of a line is left out.
static const wchar_t *const LOG_WORDS[] = {L"run starts:", L"every 10 s:", L"side file", L"sound:", L"switch:", L"an earlier run", L"memory limit:", L"watchdog:",
    L"focus:", L"cursor:", L"settings:", L"Direct3D", L"Graphics card", L"Windows knows the graphics card", L"ui:", L"support:", L"test:", L"update:", L"maps:", L"map loads:",
    L"match start:", L"replay closed:", L"stall:", L"lan:", L"return:", L"return of slot", L"Reconnect:", L"repair", L"spot repair", L"resync", L"own network:",
    L"network thread:", L"vertical sync:", L"language:", L"supporters:", L"map transfer:", L"map files:", L"mismatch:", L"wait of", L"this computer leaves the match:", L"rooms:"};

// Programs that may stand in the report by name. Another one may be named after its player: it is only called "other program".
static const wchar_t *const LOG_PROGRAMS = L"|none|unknown|generals.exe|generalszh.exe|zh_nmteg64.exe|nmtegreport.exe|nmtegrooms.exe|genlauncher.exe|worldbuilder.exe|"
    L"explorer.exe|taskmgr.exe|startmenuexperiencehost.exe|searchhost.exe|searchapp.exe|searchui.exe|lockapp.exe|logonui.exe|consent.exe|snippingtool.exe|screenclippinghost.exe|"
    L"shellexperiencehost.exe|shellhost.exe|textinputhost.exe|applicationframehost.exe|systemsettings.exe|systemsettingsadminflows.exe|dwm.exe|csrss.exe|conhost.exe|openconsole.exe|"
    L"windowsterminal.exe|cmd.exe|powershell.exe|pwsh.exe|notepad.exe|mspaint.exe|werfault.exe|rundll32.exe|svchost.exe|runtimebroker.exe|dllhost.exe|taskhostw.exe|sihost.exe|"
    L"securityhealthsystray.exe|smartscreen.exe|msiexec.exe|musnotification.exe|musnotificationux.exe|mousocoreworker.exe|onedrive.exe|osk.exe|magnify.exe|gamebar.exe|gamebarftserver.exe|"
    L"gamebarpresencewriter.exe|xboxpcapp.exe|widgets.exe|phoneexperiencehost.exe|steam.exe|steamwebhelper.exe|gameoverlayui.exe|gameoverlayui64.exe|epicgameslauncher.exe|epicwebhelper.exe|"
    L"eadesktop.exe|eabackgroundservice.exe|origin.exe|upc.exe|battle.net.exe|galaxyclient.exe|discord.exe|telegram.exe|viber.exe|whatsapp.exe|skype.exe|zoom.exe|ms-teams.exe|teams.exe|"
    L"ts3client_win64.exe|chrome.exe|msedge.exe|msedgewebview2.exe|firefox.exe|opera.exe|browser.exe|brave.exe|vivaldi.exe|obs64.exe|obs32.exe|nvcontainer.exe|nvidia share.exe|nvidia overlay.exe|"
    L"nvidia app.exe|nvsphelper64.exe|nvcplui.exe|radeonsoftware.exe|amdow.exe|amdrsserv.exe|cncmd.exe|igcc.exe|rtss.exe|msiafterburner.exe|encoderserver.exe|bandicam.exe|fraps.exe|"
    L"rvrvpngui.exe|hamachi-2-ui.exe|anydesk.exe|teamviewer.exe|parsecd.exe|spotify.exe|vlc.exe|qbittorrent.exe|utorrent.exe|wallpaper32.exe|wallpaper64.exe|lghub.exe|lghub_agent.exe|"
    L"razer synapse 3.exe|steelseriesgg.exe|icue.exe|cheatengine-x86_64.exe|cheatengine-i386.exe|impulse.exe|avp.exe|avpui.exe|avastui.exe|avgui.exe|mbam.exe|code.exe|";

// The same for the modules in the stack of the main thread; the small dump names the others too.
static const wchar_t *const LOG_MODULES = L"|generalszh.exe|zh_nmteg64.exe|ntdll.dll|kernelbase.dll|kernel32.dll|user32.dll|win32u.dll|gdi32.dll|gdi32full.dll|ucrtbase.dll|msvcrt.dll|msvcp140.dll|"
    L"msvcp140_atomic_wait.dll|vcruntime140.dll|vcruntime140_1.dll|combase.dll|ole32.dll|oleaut32.dll|rpcrt4.dll|advapi32.dll|sechost.dll|shell32.dll|shlwapi.dll|shcore.dll|windows.storage.dll|"
    L"imm32.dll|msctf.dll|uxtheme.dll|dwmapi.dll|dcomp.dll|coremessaging.dll|coreuicomponents.dll|textinputframework.dll|inputhost.dll|comctl32.dll|windowscodecs.dll|propsys.dll|apphelp.dll|"
    L"version.dll|dbghelp.dll|bcrypt.dll|bcryptprimitives.dll|crypt32.dll|cryptbase.dll|winhttp.dll|wininet.dll|ws2_32.dll|mswsock.dll|iphlpapi.dll|nsi.dll|dnsapi.dll|setupapi.dll|cfgmgr32.dll|"
    L"devobj.dll|powrprof.dll|winmm.dll|mmdevapi.dll|audioses.dll|dsound.dll|avrt.dll|dinput8.dll|xinput1_4.dll|hid.dll|d3d8.dll|d3d9.dll|d3d11.dll|d3d12.dll|d3d12core.dll|d3d12sdklayers.dll|dxgi.dll|"
    L"dxcore.dll|d3dcompiler_47.dll|directxdatabasehelper.dll|nvwgf2umx.dll|nvldumdx.dll|nvd3dumx.dll|nvgpucomp64.dll|nvmessagebus.dll|nvapi64.dll|nvcamera64.dll|nvspcap64.dll|nvppex.dll|amdxc64.dll|"
    L"amdxcffx64.dll|amdxx64.dll|amdxn64.dll|amdihk64.dll|amdenc64.dll|atidxx64.dll|aticfx64.dll|atiuxp64.dll|igd12umd64.dll|igd12um64xel.dll|igd12um64xehp.dll|igdgmm64.dll|igc64.dll|igdusc64.dll|"
    L"igdext64.dll|intelcontrollib.dll|gameoverlayrenderer64.dll|discordhook64.dll|rtsshooks64.dll|graphics-hook64.dll|overlay64.dll|eossdk-win64-shipping.dll|mss64.dll|binkw64.dll|";
// The words of the names of graphics cards. The numbers of vendor and device stand in the line in any case.
static const wchar_t *const LOG_CARD_WORDS = L"|nvidia|geforce|rtx|gtx|gt|gts|mx|ti|super|laptop|gpu|quadro|tesla|titan|max-q|with|design|amd|ati|radeon|(tm)|radeon(tm)|rx|pro|vega|xt|xtx|gre|hd|series|mobile|mobility|"
    L"firepro|graphics|w|r2|r3|r4|r5|r7|r9|m|x|v|d|intel(r)|intel|uhd|hd|iris(r)|iris|xe|plus|arc(tm)|arc|family|core|processor|microsoft|basic|render|display|driver|adapter|remote|virtual|/|";

// The maps in MapsZH.big and Maps.big and the two of NMTEG. The name of any other map comes from a player.
static const wchar_t *const LOG_MAPS =
    L"|alpine assault|armored fury|barrenbadlands|bear town beatdown|bitter winter|bombardment beach|bridge busters|cairo commandos|chi01|chi02|chi03|chi04|chi05|"
    L"chi06|chi07|chi08|chifinal|cliff|dark mountain|dark night|death valley|defcon6|desert fury|destruction station|dogsofwar|dust devil|eastern everglades|"
    L"el scorcho|fallen empire|final crusade|flash fire|floodedplains|forgottenforestzh|fortress avalanche|free fire zone|gc_airgeneral|gc_chemgeneral|gc_chinaboss|"
    L"gc_demolitiongeneral|gc_lasergeneral|gc_nukegeneral|gc_stealth|gc_superweaponsgeneral|gc_tankgeneral|gla01|gla02|gla04|gla05|gla06|gla07|gla08|golden oasis|"
    L"green pastures|heartland shield|homeland alliance|hostile dawn|iron dragon|killing fields|last stand_8|leipzig lowlands|lights out|lone eagle|manic aggression|md_chi01|"
    L"md_chi02|md_chi03|md_chi04|md_chi05|md_chi05_end|md_chi05_intro|md_gla01|md_gla02|md_gla02_cine|md_gla03|md_gla03_cine|md_gla03_end|md_gla04|md_gla04_intro|"
    L"md_gla04_sound|md_gla05|md_gla05_end|md_gla05_intro|md_shellmap|md_usa01|md_usa01_cine|md_usa02|md_usa02_intro|md_usa02_intro_ns|md_usa03|md_usa03_cine|"
    L"md_usa03_end|md_usa03_end1|md_usa03_intro|md_usa03_mid_cine|md_usa04|md_usa04_cine|md_usa04_intro|md_usa05|md_usa06_intro|mountain fox|mountain guns|mountainfox|"
    L"northamerica|overland|red rock|rocky rampage|rogue agent|sand serpent|scorched earth|seaside mutiny|shellmap1|shellmap1low|shellmapmd|silent river|swissmp|"
    L"thefrontline|tournament city|tournament continent|tournament desert|tournament island|tournament lake|tournament plains|tournament tundra|tournament urban|"
    L"tournamenta|tournamentb|training01|twilight flame|twilight flame classic|usa01|usa02|usa03|usa04|usa05|usa05_endsconflict|usa05_endsconflict_intro|usa05_endsconflict_intro_n|"
    L"usa06|usa07|usa07-taskforces|usa08|victory valley|wasteland warlords|whiteout|winding river|winter wolf|woodcrest circle|";
// What failed when Direct3D 12 did not start: Log_Failure in dx12device.cpp and its neighbours.
static const wchar_t *const LOG_STEPS = L"|close|commandallocator::reset|commandlist::close|commandlist::reset|createcommandallocator|createcommandlist|createcommandqueue|createcommittedresource|"
    L"createdescriptorheap|createdxgifactory2|createfence|creategraphicspipelinestate|createrootsignature|createswapchainforhwnd|d3d12createdevice|d3d12serializerootsignature|getbuffer|map|present|"
    L"queryinterface|resizebuffers|signal|wait_for_fence|"
    L"(readback)|(upload list)|(white texture)|(flush)|(uploads)|(depth buffer)|(gamma)|(look depth)|(look)|(readback buffer)|(upload buffer)|(frame memory)|(idxgiswapchain3)|";

static bool onlyChars(const ws &s, const wchar_t *more, size_t most) {   // letters and digits of ASCII and these
    if (s.empty() || s.size() > most) return false;
    for (wchar_t c : s) if (!((c >= L'0' && c <= L'9') || (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z')) && (!c || !wcschr(more, c))) return false;
    return true;
}
static bool listed(const wchar_t *list, const ws &v) { return !v.empty() && v.find(L'|') == ws::npos && ws(list).find(L"|" + lower(v) + L"|") != ws::npos; }
static bool isCardName(const ws &v) {   // known words and model numbers: 3080, 550M, A770, RX480
    for (size_t a = 0; a < v.size(); ) {
        size_t b = std::min(v.find(L' ', a), v.size()); const ws w = v.substr(a, b - a); a = b + 1;
        if (w.empty() || listed(LOG_CARD_WORDS, w)) continue;
        size_t p = 0, n = 0, e = 0; while (p < w.size() && iswalpha(w[p])) p++; while (p + n < w.size() && iswdigit(w[p + n])) n++; e = w.size() - p - n;
        if (p > 2 || n < 3 || n > 5 || e > 2 || !onlyChars(w, L"", 9) || w.find_first_of(L"0123456789", p + n) != ws::npos) return false;
    }
    return true;
}
static bool startsWith(const ws &s, const wchar_t *what) { return s.compare(0, wcslen(what), what) == 0; }
static bool endsWith(const ws &s, const wchar_t *what) { size_t n = wcslen(what); return s.size() >= n && s.compare(s.size() - n, n, what) == 0; }
// names of this computer, addresses and long identifiers; the allowed characters already keep out @ and :
static bool looksPrivate(const ws &v) {
    if (privacy(v, true) != v) return true;
    int hex = 0;
    for (wchar_t c : v) { hex = iswxdigit(c) ? hex + 1 : 0; if (hex >= 16) return true; }
    return false;
}
static ws plain(const ws &v, bool good, const wchar_t *instead) { return good && !looksPrivate(v) ? v : ws(instead); }

// The text for a value of a kind; false: it cannot be this kind. "cut": the line ends inside the value.
static bool logValue(const ws &kind, const ws &v, bool cut, ws &out) {
    const ws l = lower(v);
    if (kind == L"sha") { out = v; return onlyChars(v, L"", 12) && v.find_first_not_of(L"0123456789abcdefABCDEF") == ws::npos; }
    if (kind == L"ver") {   // at most three numbers, so never an address; empty: not known
        int dots = 0; for (wchar_t c : v) { if (c == L'.') dots++; else if (c < L'0' || c > L'9') return false; }
        out = v; return dots <= 2 && v.size() <= 14;
    }
    if (kind == L"epic") { out = v; return startsWith(v, L"EOS_") && onlyChars(v, L"_", 60) && !looksPrivate(v); }
    if (kind == L"step") { const size_t p = v.find(L' '); out = v; return listed(LOG_STEPS, v.substr(0, p)) && (p == ws::npos || (v[p + 1] == L'(' && listed(LOG_STEPS, v.substr(p + 1)))); }
    if (kind == L"control") { out = v; return onlyChars(v, L"_.:", 100) && v.find(L".wnd:") != ws::npos && !looksPrivate(v); }
    if (kind == L"cursor") { out = plain(v, !cut && startsWith(l, L"data\\cursors\\scc") && endsWith(l, L".ani") && onlyChars(v, L"\\_.", 60), L"<file>"); return true; }    // SCCPointer.ANI ...
    if (kind == L"at") {    // module+0x123, 0x123 (no module)
        size_t p = v.rfind(L"+0x"); ws module = p == ws::npos ? ws() : v.substr(0, p), number = p == ws::npos ? v : v.substr(p + 1);
        if (p == ws::npos && endsWith(number, L" (no module)")) number.resize(number.size() - 12);
        else if (p == ws::npos && !cut) return false;
        if (cut && p == ws::npos) { out.clear(); return true; }
        if (startsWith(number, L"0x")) number.erase(0, 2);
        if (number.empty() ? !cut : !onlyChars(number, L"", 16) || number.find_first_not_of(L"0123456789abcdefABCDEF") != ws::npos) return false;
        // cut off: half a number says nothing, and it could be the start of an address
        out = p == ws::npos ? v : plain(module, listed(LOG_MODULES, module), L"<module>") + (cut ? ws(L"+0x") : v.substr(p));
        return true;
    }
    if (kind == L"game") { out = L"<game>"; return true; }    // a room in the network has the name of its host
    if (kind == L"address") { out = L"<address>"; return !v.empty() && v.find_first_not_of(L"0123456789.") == ws::npos; }    // the end of an address
    if (kind == L"hex") { out = v; return (v.size() == 1 || v.size() == 2) && v.find_first_not_of(L"0123456789ABCDEF") == ws::npos; }    // one bit for each player
    if (kind == L"crc") { out = v; return v.size() == 8 && v.find_first_not_of(L"0123456789ABCDEF") == ws::npos; }    // a checksum
    if (kind == L"lang") {
        static const wchar_t *const KNOWN = L"|english|russian|german|germanzh|german2|french|spanish|italian|korean|chinese|brazilian|polish|ukrainian|";
        out = plain(v, !cut && listed(KNOWN, v), L"<language>"); return true;
    }
    if (kind == L"mapfile") {    // the map and its picture have the name of the map, which can have the name of its author
        static const wchar_t *const KNOWN = L"|map.ini|map.str|solo.ini|assetusage.txt|readme.txt|";
        out = !cut && listed(KNOWN, v) ? v : !cut && endsWith(l, L".map") ? L"<map>.map" : !cut && endsWith(l, L".tga") ? L"<map>.tga" : L"<file>"; return true;
    }
    if (kind == L"program") { out = plain(v, !cut && listed(LOG_PROGRAMS, v), L"<other program>"); return true; }
    if (kind == L"card") { out = plain(v, !cut && isCardName(v), L"<card>"); return true; }
    if (kind == L"settings") {
        static const wchar_t *const KNOWN = L"|options.ini|skirmish.ini|skirmishstats.ini|network.ini|gamespylogin.ini|";
        out = !cut && listed(KNOWN, baseName(v)) ? baseName(v) : L"<file>"; return true;
    }
    if (kind == L"light") {
        static const wchar_t *const FIXED = L"|yes|only what changed|there is none|it did not suit before|it was started once and this is still the old version|no game folder|the download was damaged or missing|";
        if (v.empty() || listed(FIXED, v)) { out = v; return true; }
        for (const wchar_t *r : {L"missing: ", L"other size: ", L"cannot be read: ", L"other content: "}) if (startsWith(v, r)) {   // a big file of the release
            const ws f = v.substr(wcslen(r)); const wchar_t *const CONTRA = L"nmteg64\\contra\\contra"; const size_t n = wcslen(CONTRA);
            const bool contra = startsWith(lower(f), CONTRA) && f.size() > n + 2 && iswdigit(f[n]) && f[n + 1] == L'_' && endsWith(f, L".ctr") && onlyChars(f, L"\\_.", 60);
            out = r + plain(f, !cut && (contra || f == L"!ZH_HD_Textures.big"), L"<file>"); return true;
        }
        return false;
    }
    if (kind == L"map") {   // Maps\name\name.map is a map of the game itself; the maps and saves of the player have full paths
        const ws name = baseName(l), stem = endsWith(name, L".map") ? name.substr(0, name.size() - 4) : ws();
        if (l == L"nomap" || v.empty()) out = v;
        else if (!cut && listed(LOG_MAPS, stem) && l == L"maps\\" + stem + L"\\" + name) out = v;
        else out = l.find(L"\\save\\") != ws::npos ? L"<map of a save>" : l.find(L':') != ws::npos ? L"<own map>" : L"<other map>";
        return true;
    }
    if (kind == L"driver") {    // 32.0.15.9159; four numbers that could be an address are not taken
        if (v == L"unknown") { out = v; return true; }
        const bool number = !v.empty() && v.find_first_not_of(L"0123456789.") == ws::npos; if (!number && !cut) return false;
        out = plain(v, !cut && number && v.size() <= 23 && std::count(v.begin(), v.end(), L'.') == 3, L"<driver>"); return true;
    }
    if (kind == L"replay") {
        const ws name = baseName(v), n = lower(name); const bool rep = endsWith(n, L".rep"); const ws stem = rep ? n.substr(0, n.size() - 4) : n;
        const ws rest = startsWith(stem, L"unfinished_") ? stem.substr(11) : stem;
        out = !cut && rep && !rest.empty() && rest.size() <= 24 && rest.find_first_not_of(L"0123456789_") == ws::npos ? name : L"<replay>"; return true;
    }
    return false;
}

typedef std::function<bool(size_t, const ws &, bool)> LogNext;   // where the text stands, what goes into the report, the line was cut off here
static const wchar_t *closing(const wchar_t *p) {   // the bracket that belongs to *p
    int n = 0; for (;; p++) { if (*p == L'[' || *p == L'{') n++; else if ((*p == L']' || *p == L'}') && --n == 0) return p; }
}
// "cut": the line was too long for the game or the crash came while it was written, so it may end anywhere in the pattern
static bool matchLog(const wchar_t *p, const wchar_t *e, const ws &s, size_t i, bool cut, const ws &out, const LogNext &next) {
    if (p == e) return next(i, out, false);
    if (cut && i == s.size()) return next(i, out, true);
    if (*p == L'[') {
        const wchar_t *q = closing(p); const bool many = p[1] == L'*';
        if (matchLog(p + (many ? 2 : 1), q, s, i, cut, out, [&](size_t j, const ws &o, bool ended) {
                if (ended) return next(j, o, true);
                if (j == i) return false;
                return many ? matchLog(p, e, s, j, cut, o, next) : matchLog(q + 1, e, s, j, cut, o, next); })) return true;
        return matchLog(q + 1, e, s, i, cut, out, next);
    }
    if (*p == L'{') {
        const wchar_t *q = closing(p); const ws kind(p + 1, q);
        if (kind[0] == L'=') {
            for (const wchar_t *a = p + 2;; ) {
                const wchar_t *b = a; while (b < q && *b != L'|') b = *b == L'{' ? closing(b) + 1 : b + 1;
                if (matchLog(a, b, s, i, cut, out, [&](size_t j, const ws &o, bool ended) { return ended ? next(j, o, true) : matchLog(q + 1, e, s, j, cut, o, next); })) return true;
                if (b >= q) return false;
                a = b + 1;
            }
        }
        if (kind == L"n") {     // 12, -1, 0.5, 0x1a2b, nan
            size_t j = i;
            if (s.compare(i, 2, L"0x") == 0) { j += 2; while (j < s.size() && iswxdigit(s[j])) j++; if (j == i + 2 && !(cut && j == s.size())) return false; }
            else {
                if (s[j] == L'-' || s[j] == L'+') j++;
                for (const wchar_t *w : {L"nan(ind)", L"nan", L"inf"}) if (s.compare(j, wcslen(w), w) == 0) return matchLog(q + 1, e, s, j + wcslen(w), cut, out + s.substr(i, j - i) + w, next);
                const size_t d = j; while (j < s.size() && s[j] >= L'0' && s[j] <= L'9') j++;
                if (j == d && !(cut && j == s.size())) return false;
                if (j + 1 < s.size() && s[j] == L'.' && s[j + 1] >= L'0' && s[j + 1] <= L'9') { j++; while (j < s.size() && s[j] >= L'0' && s[j] <= L'9') j++; }
            }
            if (j - i > 22) return false;
            if (cut && j == s.size()) return next(j, out, true);    // half a number says nothing, and it could be the start of an address
            return matchLog(q + 1, e, s, j, cut, out + s.substr(i, j - i), next);
        }
        for (size_t j = i; j <= s.size(); j++) {    // the shortest value the rest of the line allows
            ws v; const bool atEnd = cut && j == s.size();
            if (!atEnd && q + 1 < e && *(q + 1) != L'[' && *(q + 1) != L'{' && (j == s.size() || s[j] != *(q + 1))) continue;
            if (atEnd && (kind == L"ver" || kind == L"sha" || kind == L"step" || kind == L"epic" || kind == L"control")) return next(j, out, true);
            if (!logValue(kind, s.substr(i, j - i), atEnd, v)) continue;
            if (atEnd ? next(j, out + v, true) : matchLog(q + 1, e, s, j, cut, out + v, next)) return true;
        }
        return false;
    }
    size_t j = i;
    for (; p < e && *p != L'[' && *p != L'{'; p++, j++) {
        if (j == s.size()) return cut && next(j, out + s.substr(i), true);
        if (s[j] != *p) return false;
    }
    return matchLog(p, e, s, j, cut, out + s.substr(i, j - i), next);
}
static bool fits(const wchar_t *pattern, const ws &s, bool cut, ws &out) {
    return matchLog(pattern, pattern + wcslen(pattern), s, 0, cut, L"", [&](size_t j, const ws &o, bool ended) {
        if (!ended && j != s.size()) return false;
        out = ended ? o + L"..." : o; return true; });
}

static const wchar_t *const LEFT_OUT = L"(left out)";
/// One line for the report. "leftOut" counts the lines that are not there as the game wrote them.
static ws cleanLogLine(const bs &raw, bool cut, int &leftOut) {
    int n = raw.empty() ? 0 : MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, raw.data(), (int)raw.size(), nullptr, 0);
    const UINT page = n > 0 ? CP_UTF8 : CP_ACP;     // graphics cards come in UTF-8, paths in the code page of Windows
    if (!n && !raw.empty()) n = MultiByteToWideChar(page, 0, raw.data(), (int)raw.size(), nullptr, 0);
    ws s(n, 0), out; if (n) MultiByteToWideChar(page, 0, raw.data(), (int)raw.size(), &s[0], n);
    while (!s.empty() && s.back() == L'\r') s.pop_back();
    if (s.empty()) return s;
    for (const wchar_t *p : LOG_NOTES) if (fits(p, s, cut, out)) return out;
    // 12:34:56.789 f123 text
    static const wchar_t *const CLOCK = L"00:00:00.000 f"; size_t at = 0;
    for (; CLOCK[at]; at++) if (at >= s.size() || (CLOCK[at] == L'0' ? s[at] < L'0' || s[at] > L'9' : s[at] != CLOCK[at])) { leftOut++; return LEFT_OUT; }
    const size_t frame = at; if (at < s.size() && s[at] == L'-') at++;
    while (at < s.size() && s[at] >= L'0' && s[at] <= L'9') at++;
    if (at == frame || at - frame > 11 || at >= s.size() || s[at] != L' ') { leftOut++; return LEFT_OUT; }
    const ws head = s.substr(0, at + 1), text = s.substr(at + 1);
    for (const wchar_t *p : LOG_LINES) if (fits(p, text, cut, out)) return head + out;
    leftOut++;
    for (const wchar_t *w : LOG_WORDS) if (startsWith(text, w)) return head + w + L" " + LEFT_OUT;
    return head + LEFT_OUT;
}

static const size_t LOG_LINE_CUT = 470;                     // MatchLog.cpp cuts a line at 476 bytes
static const size_t LOG_START = 16 * 1024, LOG_END = 96 * 1024;     // this much of the start and of the end goes into the report
static const size_t LOG_READ_START = 128 * 1024, LOG_READ_END = 512 * 1024;

/// The log of this run: the pid in the name, and made while the game ran, because Windows uses a pid again.
static ws findRunLog(const ws &userdata, DWORD pid, ULONGLONG createT, ULONGLONG exitT) {
    const ws dir = addSlash(userdata) + L"Logs\\"; WIN32_FIND_DATAW fd; ws best; ULONGLONG bt = 0; const ULONGLONG slack = 2 * 10000000ULL;
    HANDLE h = FindFirstFileW((dir + fmt(L"run_*_pid%u.txt", pid)).c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return ws();
    do {
        const ULONGLONG t = ft64(fd.ftCreationTime);
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && t + slack >= createT && t <= exitT + slack && t >= bt) { bt = t; best = dir + fd.cFileName; }
    } while (FindNextFileW(h, &fd));
    FindClose(h); return best;
}
static bool g_logCut = false;    // test build: every line may be cut off, not only the longest and the last
struct RunLog { ws text; int leftOut = 0; ULONGLONG size = 0; bool skipped = false; };
static RunLog readRunLog(const ws &path) {
    RunLog r; HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return r;
    LARGE_INTEGER sz = {}; GetFileSizeEx(h, &sz); r.size = (ULONGLONG)sz.QuadPart;
    auto part = [&](ULONGLONG from, size_t n) {
        bs b(n, 0); LARGE_INTEGER p; p.QuadPart = (LONGLONG)from; DWORD got = 0;
        if (!n || !SetFilePointerEx(h, p, nullptr, FILE_BEGIN) || !ReadFile(h, &b[0], (DWORD)n, &got, nullptr)) got = 0;
        b.resize(got); return b;
    };
    struct Out { ws text; bool isOut; };
    auto lines = [&](const bs &b, bool atStart, bool atEnd) {   // whole lines only, except the last one of the file
        std::vector<Out> v; size_t a = 0;
        if (!atStart) { a = b.find('\n'); a = a == bs::npos ? b.size() : a + 1; }
        while (a < b.size()) {
            size_t e = b.find('\n', a); const bool open = e == bs::npos; if (open) { if (!atEnd) break; e = b.size(); }
            int n = 0; bs raw = b.substr(a, e - a); while (!raw.empty() && raw.back() == '\r') raw.pop_back();
            const ws t = cleanLogLine(raw, open || raw.size() >= LOG_LINE_CUT || g_logCut, n); if (!t.empty()) v.push_back({t, n > 0});
            a = e + 1;
        }
        return v;
    };
    std::vector<Out> first, last;
    if (r.size <= LOG_READ_START + LOG_READ_END) last = lines(part(0, (size_t)r.size), true, true);
    else { first = lines(part(0, LOG_READ_START), true, false); last = lines(part(r.size - LOG_READ_END, LOG_READ_END), false, true); r.skipped = true; }
    CloseHandle(h);
    size_t total = 0; for (auto &l : last) total += l.text.size() + 2;
    if (!r.skipped && total <= LOG_START + LOG_END) first.clear();
    else {
        size_t from = last.size(), sum = 0; while (from > 0 && sum + last[from - 1].text.size() + 2 <= LOG_END) sum += last[--from].text.size() + 2;
        if (!r.skipped) first.assign(last.begin(), last.begin() + from);
        last.erase(last.begin(), last.begin() + from);
        size_t n = 0; sum = 0; while (n < first.size() && sum + first[n].text.size() + 2 <= LOG_START) sum += first[n++].text.size() + 2;
        first.resize(n); r.skipped = true;
    }
    for (auto &l : first) { r.text += l.text + L"\r\n"; r.leftOut += l.isOut; }
    if (r.skipped) r.text += L"-- (the middle of the log is not in the report)\r\n";
    for (auto &l : last) { r.text += l.text + L"\r\n"; r.leftOut += l.isOut; }
    return r;
}
