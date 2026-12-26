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
| `--identity new` | test only: a new device identity (the stored one is replaced). |
| `--test-transport` | test only: data between helpers goes over 127.0.0.1 instead of EOS P2P; no network port is opened. |
| `--relay` | test only: EOS P2P always through Epic's relay. |
| `--max <n>` | test only: room size 2..8 (default 8). |

Extra switches can also come from the environment variable `NMTEGROOMS_ARGS` (added after the command
line; quotes for paths with spaces), so tests need no change in the game.

## Using it from the game before P2P is allowed (test transport)

The real EOS P2P part opens a UDP port and Windows shows a firewall window for a new exe, so until the user
allowed it, game tests use the test transport: data between helpers goes over 127.0.0.1, rooms, numbers,
lock and owner still go through Epic. Only copies on the same PC can play then.

1. Build or take `C:\zh64\exe\rooms\NMTEGRooms.exe` (keep this path, the firewall window comes once per path).
2. Before starting each game copy set, for example:
   `NMTEGROOMS_ARGS=--test-transport --config C:\zh64\secrets\epic.txt --log C:\zh64\runs\<run>\rooms1.log`
   and for every copy after the first one add `--identity new` (one identity per copy; the last one made
   stays stored on the PC, so only that copy can come back with the same number after a restart).
3. Start the copies one after another, a few seconds apart, so that two do not make an identity at once.
4. The game must read the helper's stdout all the time: a full pipe stops the helper.

## Control lines (UTF-8, `\n`; unknown lines are ignored)

Game → helper: `hello 1 <gamePort> <versionText>`, `create`, `join <CODE>`, `lock`, `unlock`, `leave`,
`myport <gamePort>`, `quit`.

Helper → game: `ready <helperPort>`, `room <CODE> <myNumber> <ownerNumber>`,
`peer <n> joined|connected direct|connected relay|interrupted|left`, `owner <n>`, `closed left|lost|kicked`,
`error <login|notfound|full|version|locked|network|internal> <text>`.

## Data

Loopback UDP between `127.0.0.1:gamePort` and `127.0.0.1:helperPort`. Each datagram is one byte player
number plus the game packet unchanged (at most 1100 bytes). Game → helper: number of the receiver, 255 = all
others. Helper → game: number of the sender. Datagrams from any other address or port are dropped. Over EOS:
unreliable unordered, delayed delivery allowed, socket name `NMTEG`, channel 0 data, channel 1 keepalive.
Per sender at most 2000 packets and 2 MB per second reach the game.

## Room

- Code: 6 characters from `23456789ABCDEFGHJKMNPQRSTUVWXYZ` (no 0 O 1 I L), it is the lobby id; a new
  code is tried when it exists already.
- Bucket `nm`. Lobby attributes: `ver` (a hash of the version text of `hello`; no name of the game goes to Epic), `lock` (`1` while a match runs), `n1`..`n8`
  (number table, user id or `-`). Only the owner writes them; the owner gives a newcomer the lowest free
  number (an empty one first, then the one of a player who is not in the room).
- The table outlives a player's absence and an owner change, so a returning player (same identity on the
  PC) gets the same number. While locked only players in the table may enter; the owner removes others.
- Host migration is on. If this helper loses the room it tries to get back every 5 s (search by code,
  join, or make the room again with the cached table); after 5 minutes it says `closed lost` but keeps the
  data path until `leave`.
- The sign-in (device id) is renewed on `AuthExpiration`.

## Test

`python test_rooms.py --exe <exe> --config <config> --out <folder>` (standard library, no window). It plays
four games on one PC with the test transport: create, wrong code, version, full, lock, killed helper and
return with the same number, killed game, owner change, datagrams incl. 1100 bytes and 255, garbage on
both channels, a flood, and a start without internet.
