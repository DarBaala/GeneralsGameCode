Generals NMTEG - unofficial 64-bit version of Zero Hour
https://t.me/generals_nmteg

This is a modified version of the game, not the original. It is not affiliated
with or endorsed by Electronic Arts. A bought and installed Zero Hour is needed
(Steam, EA App, Origin, The First Decade or disc). The setup holds no original
game files.

Windows 10 or 11 (64-bit) and a graphics card with DirectX 12 are needed: NVIDIA
GeForce GTX 600 or newer, AMD Radeon HD 7700 or newer, Intel HD Graphics 5500
or newer.

What is installed:
- into the NMTEG64 folder inside the game folder: zh_nmteg64.exe (the 64-bit
  game), Shaders.dat (ready shaders, so that effects appear without a hitch),
  NMTEG_Maps.ctr (maps of players for both games, authors in THIRD_PARTY.txt),
  the Visual C++ libraries it needs (msvcp140*.dll, vcruntime140*.dll)
  and NMTEGReport.exe with NMTEGReport.ini - crash reports. After a crash the
  game offers to send a report to the author. Nothing is sent unless you press
  "Send";
- there too: NMTEGRooms.exe with NMTEGRooms.ini and EOSSDK-Win64-Shipping.dll -
  a separate program for "Play online". The game starts it only when you
  open this menu item;
- into the game folder: !ZH_HD_Textures.big - light HD textures, and StartScreen_ZeroHour.jpg - the start picture;
- into NMTEG64\Contra: the big mod Contra 009 Final (Patch 3), about 1.8 GB;
- the Siberian Studio Russian localisation if it is not there yet (an existing
  one is neither replaced nor removed).

If one of these files was already in the game folder, the setup keeps a copy and
puts it back on uninstall. Saves, replays and game settings (Options.ini) are
not changed, except the line CameraWASD (tick box "camera with W, A, S, D") and,
on the first install, the line Resolution (the game gets the resolution of the
screen) and the lines TextLanguage and VoiceLanguage. An update does not change
them. If there is no Options.ini yet, one with
high graphics and the screen resolution is created.

The original generalszh.exe is not changed. If the old 32-bit NMTEG Patch is
found, the setup offers to remove it with its own uninstaller.

Start: the "Generals NMTEG" shortcut on the desktop or in the Start menu.
The "Play" button in Steam starts the original game, not this version.

Zero Hour or Contra: a button in the main menu changes between them. The game
starts with the one played last. Rooms, the local network, the return to a match
and the repair of a mismatch work in both.
Only players who chose the same game can play together. Contra has its own
saves, replays and maps (folder Contra beside the usual ones); the options are
common. Author of the mod: Andrey [Creator] Pestryakov and the Contra team,
https://www.moddb.com/mods/contra

The setup has no digital signature, so Windows may warn about an "unknown
publisher". That does not mean the file is harmful, but whether to trust it
is your decision.
Uninstall: Windows Settings - Apps - Generals NMTEG.

Language: the setup asks for the language of the texts (English or Russian) and
of the voices on the first install. To change it later: in the game, Settings,
"Language". Only voices that are in your game are offered. Players with
different languages can play together.

Camera with W, A, S and D: a tick box in the setup. The arrow keys work too.
Orders on these letters then need Alt, for example stop = Alt+S. To change it
later: in the game, Settings, "WASD camera".

Camera on the mouse wheel: in the game, Settings, "Mouse wheel camera"
(off at first). Hold the wheel button and move the mouse: the map follows
the cursor. When off, the held button rotates the camera as before. When on,
rotate with 4 and 6 on the number pad. A click of the wheel button resets the view.

Play online: over the internet without Radmin or Hamachi. In the network
menu choose "Play online": one player creates a room and sends the code of 6
characters to the friends, the others type or paste it. If Windows asks about network
access of NMTEGRooms.exe, allow it. No account is needed. The rooms work through
Epic Online Services: Epic receives a random number of your computer, the room
code and your internet address; the player name is not sent there. Friends in a
room connect directly, so they may see each other's addresses.

Updates: at the start the game looks on GitHub for a newer version and asks
whether to install it. Nothing is downloaded or changed unless you press "Yes".
From there the game also reads the list of the people who supported the project,
which the main menu shows. GitHub only sees your internet address, as with any web page.
When the versions of two players differ, the game says who has to update.

Return to a match: after a crash or a lost connection start the game again,
the main menu offers to go back. After No, the button for the return stays at the
bottom of the main menu. The army waits for the player for 5 minutes.

To play together, everybody needs the same version of this patch.

Based on GeneralsGameCode by TheSuperHackers and contributors, and on
GeneralsCollectionX64 (64-bit build). Modified by NMTEG in December 2026.
https://github.com/TheSuperHackers/GeneralsGameCode
https://github.com/Muhammadbori/GeneralsCollectionX64
Source code of this version: https://github.com/DarBaala/generals-nmteg
License: GNU GPL v3 with additional terms from Electronic Arts, full text in
LICENSE.txt beside this file. There is no warranty.
Everything that is used (libraries, localisation, pictures) and the licences
are listed in THIRD_PARTY.txt.
NMTEGRooms.exe uses the Epic Online Services SDK, (c) Epic Games, Inc. This
library is closed and NOT covered by the GPL. Epic Games is not connected with
this version of the game, does not endorse it and is not responsible for it.
The Russian localisation (00RussianZH.big and Russian_VS_small.bik) is made by
Siberian Studio, who own its rights. Thanks to Siberian Studio for it.
