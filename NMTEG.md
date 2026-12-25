# NMTEG Patch (64-bit)

Unofficial modified version of Command & Conquer Generals Zero Hour for playing with friends. Contact: https://t.me/nmteg

This is not a product of Electronic Arts and has no connection with Electronic Arts Inc. The original game is required: this repository holds only source code, no game files.

## Origin

Modified from:

- [GeneralsGameCode](https://github.com/TheSuperHackers/GeneralsGameCode) by The Super Hackers
- [GeneralsCollectionX64](https://github.com/Muhammadbori/GeneralsCollectionX64) (64-bit build, Direct3D 12)
- the source code released by Electronic Arts

## Changes (December 2026)

- Network matches: spot repair and full resynchronization from the host after a mismatch, fixes for stalls and lost players
- LAN address: Radmin VPN, then Hamachi, then the home network when no address is chosen
- Network: lost packets are repeated before they are missed, one packet per logic frame, input delay follows the measured latency
- The match goes on when a player or the host loses the connection
- Models, textures and archives are loaded before the match instead of during it; the game thread writes no files in a match
- Every end of the game leaves a record of its cause
- Camera movement with W, A, S and D (check box in the options menu, `CameraWASD` in Options.ini)
- The desktop keeps its resolution when the game is in the background
- Performance work and fixes, see the commit history

## License

GNU GPL v3 with the additional terms of Electronic Arts, see [LICENSE.md](LICENSE.md). There is no warranty. Libraries, localisation and pictures used by the setup are listed with their licenses in [THIRD_PARTY.txt](NMTEG/installer/THIRD_PARTY.txt).

The source of the setup and of the crash reporter is in [NMTEG](NMTEG/README.md).
