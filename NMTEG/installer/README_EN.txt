NMTEG Zero Hour 64 - unofficial 64-bit version of Zero Hour
https://t.me/nmteg

This is a modified version of the game, not the original. It is not affiliated
with or endorsed by Electronic Arts. A bought and installed Zero Hour is needed
(Steam, EA App, Origin, The First Decade or disc). The setup holds no original
game files.

What is installed:
- into the NMTEG64 folder inside the game folder: zh_nmteg64.exe (the 64-bit
  game), the Visual C++ libraries it needs (msvcp140*.dll, vcruntime140*.dll)
  and NMTEGReport.exe with NMTEGReport.ini - crash reports. After a crash the
  game offers to send a report to the author. Nothing is sent unless you press
  "Send";
- into the game folder: !ZH_HD_Textures.big - light HD textures;
- the Siberian Studio Russian localisation if it is not there yet (an existing
  one is neither replaced nor removed).

If one of these files was already in the game folder, the setup keeps a copy and
puts it back on uninstall. Saves, replays and game settings (Options.ini) are
not changed, except the line CameraWASD (tick box "camera with W, A, S, D"). If there is no Options.ini yet, one with high graphics and the
screen resolution is created.

The original generalszh.exe is not changed. If the old 32-bit NMTEG Patch is
found, the setup offers to remove it with its own uninstaller.

Start: the "Zero Hour 64 (NMTEG)" shortcut on the desktop or in the Start menu.
The "Play" button in Steam starts the original game, not this version.

The setup has no digital signature, so Windows may warn about an "unknown
publisher". That does not mean the file is harmful, but whether to trust it
is your decision.
Uninstall: Windows Settings - Apps - NMTEG Zero Hour 64.

Camera with W, A, S and D: a tick box in the setup. The arrow keys work too.
Orders on these letters then need Alt, for example stop = Alt+S. To change it
later: in the game, Options, check box "Camera on WASD".

Return to a match: after a crash or a lost connection start the game again,
the main menu offers to go back. The army waits for the player for 5 minutes.

To play together, everybody needs the same version of this patch.

Based on GeneralsGameCode by TheSuperHackers and contributors, and on
GeneralsCollectionX64 (64-bit build). Modified by NMTEG in December 2026.
https://github.com/TheSuperHackers/GeneralsGameCode
https://github.com/Muhammadbori/GeneralsCollectionX64
Source code of this version: https://github.com/DarBaala/GeneralsGameCode/tree/nmteg-64bit
License: GNU GPL v3 with additional terms from Electronic Arts, full text in
LICENSE.txt beside this file. There is no warranty.
Everything that is used (libraries, localisation, pictures) and the licences
are listed in THIRD_PARTY.txt.
The Russian localisation (00RussianZH.big and Russian_VS_small.bik) is made by
Siberian Studio, who own its rights. Thanks to Siberian Studio for it.
