# Setup and crash reporter of the NMTEG version

- `installer/`: Inno Setup 6 script of `NMTEG-ZH64-Setup`. Not included here: the compiled game, the pictures (`!ZH_HD_Textures.big`), the Russian localisation by Siberian Studio, the Visual C++ runtime the Epic Online Services library and `LICENSE.txt` (a copy of `LICENSE.md` of this repository). Their paths are parameters at the top of the script.
- `reporter/`: `NMTEGReport.exe`, which writes a report after a crash and sends it only when the player presses "Send". The address of the receiving script is a setting in `NMTEGReport.ini` and is not part of the source.
- `rooms/`: `NMTEGRooms.exe`, a separate program for "NMTEG rooms" (play over the internet with a room code). It uses the Epic Online Services SDK, which is closed and not included here; the game itself does not link it. The product keys are settings in `NMTEGRooms.ini` and are not part of the source.
- `installer/THIRD_PARTY.txt`: everything that is used, with authors and licenses.

Every release needs `update.txt` beside the setup: the game reads it from the newest release to offer the update. `installer/build.cmd` writes it, together with the full setup and, when big files are the same as in the last published release, a light setup `NMTEG-ZH64-Update-<version>.exe` without them. A game takes the light one only if its own copies of those files are right (size and SHA-256), otherwise the full one. After publishing, copy `installer/out/released-files.txt` to `installer/` and commit it: the next light setup is made against that list. The version is `NMTEG_VERSION` in `Core/GameEngine/Include/Common/NmtegVersion.h`, the tag `nmteg-<version>`. `tests/update_logic.cpp` tests how `update.txt` is read and the text of the progress box.

Game build used for the setup: CMake preset `win64` with `-DRTS_BUILD_OPTION_RETAIL_COMPATIBLE_GAME=OFF -DRTS_AUDIO_BACKEND=miniaudio -DRTS_BUILD_GENERALS=OFF`, configuration Release, target `z_generals`.

License: GNU GPL v3 with the additional terms of Electronic Arts, see [LICENSE.md](../LICENSE.md).
