# NMTEGRooms

Small helper for the "Комнаты NMTEG" item of the multiplayer menu. It holds the closed Epic Online Services
library, so the game itself never links it. The game starts it hidden (`CREATE_NO_WINDOW`) with redirected
stdin and stdout; the helper ends when stdin closes, so it never outlives a crashed game.

Build: `build.cmd <EOS SDK folder> [output folder]` (or the SDK folder in `EOS_SDK`). 64-bit, static runtime.
`EOSSDK-Win64-Shipping.dll` is copied next to the exe.

## Command line

| switch | meaning |
| --- | --- |
| `--config <path>` | product settings (`key=value`: ProductId, SandboxId, DeploymentId, ClientId, ClientSecret). Default: `NMTEGRooms.ini` next to the exe. Never logged, never in git. |
| `--log <path>` | log file. Without it nothing is written. No addresses, user ids or room codes in it. |
| `--identity new` | test only: a new device identity for this run, kept in memory only. |
| `--identity-file <path>` | test only: one identity per copy. A missing file makes a new identity and saves it there, an existing one is used. Copies may start together; a copy that restarts with the same file gets the same number. The file holds sign-in material: keep it in the run folder, delete it afterwards, never commit it. |
| | Both `--identity` switches redirect the credential calls of the Epic library to the helper's own memory: the Windows store with the player's own identity is neither read nor written. If that fails the helper ends. Test scripts look for `NMTEG own identity store 1` in the exe and refuse an older helper, which replaced the player's identity. |
| `--test-transport` | test only: data between helpers goes over 127.0.0.1 instead of EOS P2P; no network port is opened. |
| `--relay` | test only: EOS P2P always through Epic's relay. |
| `--max <n>` | test only: room size 2..8 (default 8). |
| `--allow-env-args` | read extra switches from `NMTEGROOMS_ARGS` (see below). The game gives it only in its test mode. |
| `--test-miss-join` | test only: this helper ignores the join notice of one member until that member leaves (planted fault). |
| `--test-drop-first-try` | test only: the first link try of one pair gets no keepalives (planted fault). |
| `--test-room <me>:<port1>,<port2>...` | test only: a room of up to 8 helpers on these loopback ports, without Epic: the library is not started, no settings are read, nobody signs in. `create` and `join` enter it. |
| `--test-lose-epic A:S` | test only, in a test room: A s after the first link Epic's services do not answer for S s; the links between the players work on. |
| `--test-lost-limit N` | test only: N s instead of 300 s without the room before `closed lost`. |
| `--test-mark` | test only: open rooms go into the bucket `nmo-test`, so players never see them. Every test identity, the test transport and `--test-search` turn it on by themselves. |
| `--test-list <n>` | test only: `list` answers with n made up rooms, some with texts nobody should send, without Epic. |
| `--open-relay` | test only: the open rooms of this owner link only over Epic's relay, for all members. |
| `--test-search` | test only: command `testsearch <code>` answers `testsearch bucket <count> <result>` and `testsearch id <count> <result>`. |

With `--allow-env-args` on the command line, extra switches also come from the environment variable
`NMTEGROOMS_ARGS` (added after the command line; quotes for paths with spaces), so tests need no change in
the game. Without that switch the variable is ignored, so a stray variable cannot change a player's helper.

## Using it from the game before P2P is allowed (test transport)

The real EOS P2P part opens a UDP port and Windows shows a firewall window for a new exe, so until the user
allowed it, game tests use the test transport: data between helpers goes over 127.0.0.1, rooms, numbers,
lock and owner still go through Epic. Only copies on the same PC can play then.

1. Build or take `C:\zh64\exe\rooms\NMTEGRooms.exe` (keep this path, the firewall window comes once per path).
2. The game starts the helper with `--allow-env-args` only in its test mode (`-lanTest`, which every
   `-roomTest` run has). Before starting each game copy set, for example:
   `NMTEGROOMS_ARGS=--test-transport --config C:\zh64\secrets\epic.txt --log C:\zh64\runs\<run>\rooms1.log --identity-file C:\zh64\runs\<run>\id1.txt`
   with its own identity file per copy (k = 1..4). A restarted copy uses the same file again.
   For real P2P leave out `--test-transport`; `--relay` forces Epic's relay for that copy.
3. Do not mix `--identity new` with `--identity-file` in one run.
4. The game must read the helper's stdout all the time: a full pipe stops the helper.

## Control lines (UTF-8, `\n`; unknown lines are ignored)

Game → helper: `hello 1 <gamePort> <versionText> [release]`, `create`, `join <CODE>`, `lock`, `unlock`, `leave`,
`myport <gamePort>`, `quit`.

Open rooms, game → helper: `create open`, `list <1|2>` (the game this copy runs: 1 Zero Hour, 2 Contra), `kick <n>` (owner of
an open room only), and with tabs between the words `info <players> <places> <1|2> <map CRC, 8 hex> <map> <player name> <title>`.

Helper → game: `kind open` (before `room`, only for an open room), with tabs `list room <code> <state> <release> <players>
<places> <1|2> <map CRC> <map> <owner> <title>` for each room (state 0: can be joined, 1: the other game of the same release,
2: another version; `-` is an empty text), then `list end <count>` or `list error network`; and
`ready <helperPort>`, `room <CODE> <myNumber> <ownerNumber>`,
`peer <n> joined|connected direct|connected relay|interrupted|left`, `owner <n>`, `closed left|lost|kicked`,
`error <login|notfound|full|version|locked|removed|network|internal> <text>` (`version`: the text is the release of the room, `-` when unknown),
`mesh ok` / `mesh wait A-B C-D ...`.

`mesh`: sent by every helper in a room on every change and at least every 5 s. Each `A-B` (A lower than B)
is a pair of players in the room that is not linked both ways; a pair counts as linked only when keepalives
were heard in both directions. One player alone: `mesh ok`. The game uses the owner's line: the match may
start only after `mesh ok`.

## Data

Loopback UDP between `127.0.0.1:gamePort` and `127.0.0.1:helperPort`. Each datagram is one byte player
number plus the game packet unchanged (at most 1101 bytes; the game puts the low byte of the port in front, lobby or match). Game → helper: number of the receiver, 255 = all
others. Helper → game: number of the sender. Datagrams from any other address or port are dropped. Over EOS:
unreliable unordered, delayed delivery allowed, socket name `NMTEG`, channel 0 data, channel 1 keepalive
(every 0.5 s: `p`, own number, 2 bytes mask of the numbers it hears).

Links: only the lower number of a pair opens a link (`EOS_P2P_AcceptConnection` also asks the other side);
the higher one accepts when the request comes, and sends never open a link by themselves
(`bDisableAutoAcceptConnection`). When both sides opened at once their signals crossed and EOS waited
45 s before it tried again. An attempt without keepalives both ways within 10 s is closed and made again
after 2 s. Each helper writes whom it hears both ways as member attribute `m`, so every helper can tell
which pairs are missing.
Per sender at most 2000 packets and 2 MB per second reach the game. Towards a player reached through Epic's
relay the helper paces at 600 KB/s (burst 64 KB, queue up to 2 MB): the relay drops most of a burst sent
back to back. A player whose helper was restarted (new member attribute `s`) gets its P2P link renewed,
at once when the link is older than 5 s, else if it stays silent for 4 s: the old link would block the new one for about 35 s.

## Room

- Code: 6 characters from `23456789ABCDEFGHJKMNPQRSTUVWXYZ` (no 0 O 1 I L), it is the lobby id; a new
  code is tried when it exists already.
- Closed rooms (`create`) are not advertised (join via presence, join by id allowed): a search does not list them, only who
  has the code can join (`EOS_Lobby_JoinLobbyById`). Version and lock are checked right after the join;
  a wrong version or a locked room for someone not in the table means leaving with `error version` /
  `error locked`. A code made a moment ago may answer NotFound: tried 3 times, 1.5 s apart.
- Open rooms (`create open`) are advertised in the bucket `nmo`, see below.
- Bucket `nm`. Lobby attributes: `ver` (a hash of the version text of `hello`; no name of the game goes to Epic), `rel` (the release number, for the message when versions differ), `lock` (`1` while a match runs), `n1`..`n8`
  (number table, user id or `-`), `pm` (numbers the owner sees in the room). Only the owner writes them; the owner gives a newcomer the lowest free
  number (an empty one first, then the one of a player who is not in the room).
- The table outlives a player's absence and an owner change, so a returning player (same identity on the
  PC) gets the same number. While locked only players in the table may enter; the owner removes others.
- Host migration is on. If this helper loses the room it tries to get back every 5 s (join by code, or
  make the room again with the cached table); after 5 minutes it says `closed lost` and forgets the room,
  so the next `create` / `join` starts clean. While the own match runs (`lock`) and at least one player is
  linked, the room is kept: closing it would close the links and end a healthy match when only Epic's
  services are out. It then tries every 20 s after the first minute, and the 5 minutes count from the last
  moment with a link. The SDK itself sends and receives only while signed in: an outage that outlasts the
  sign-in (renewed after about an hour) can still end the links.
- Epic's local copy of a lobby can miss a join. Repairs: other helpers add the players in the owner's `pm`
  list; keepalives carry whom the sender hears both ways (used for the mesh line); a joiner that gets no
  number in 8 s (the owner missed it) leaves and joins once more.
- The sign-in (device id) is renewed on `AuthExpiration`.

## Open rooms

Everybody finds them with `list`: a search for the bucket and `lock` = 0, at most 100 rooms, at least 2.5 s apart (Epic allows
30 searches per minute and user). A room is listed only after the game of its owner sent `info`; while a match runs it is not.
More attributes, written by the owner: `op` (`d` direct where possible, `r` only the relay), `pl` `sl` (players, places), `gm`, `mc`, `mp` (map), `hn`
(typed player name of the owner), `tt` (title), `bn` (marks of the removed players: 8 hex digits of a hash, not their id).

- Strangers meet here. The only texts are the typed player name, the title and the name of the map. They are cut (12, 28, 40
  letters) and cleaned both when sent and when received: no control characters, no marks that turn the direction of the text
  or pile up over a letter.
- Links as in a closed room: direct where possible, over Epic's relay only when no direct link comes up. So the PCs of the
  players learn each other's IP address, as with every direct link; the game shows it nowhere. `op` = `r` makes all members use
  only the relay (a guest reads it before its first link); only tests set it.
- `kick` removes a player from the lobby and closes the link; while the room exists this player does not see it in the list and
  gets `error removed` with the code. Someone who makes a new identity on the PC is a new player to Epic, so this is no lock
  against determined people.

## Test

`python test_rooms.py --exe <exe> --config <config> --out <folder>` (standard library, no window). It plays
four games on one PC with the test transport: create, wrong code, version, full, lock, killed helper and
return with the same number, killed game, owner change, datagrams incl. 1100 bytes and 255, garbage on
both channels, a flood, and a start without internet. `--only open` checks the open rooms
with real lobbies in the bucket for tests. `--only epicout` checks a match whose room is lost
while the links work; it needs neither Epic nor `--config`.
