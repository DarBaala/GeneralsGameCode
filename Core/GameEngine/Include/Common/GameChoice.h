/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2026 TheSuperHackers
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

// TheSuperHackers @feature DarBaala 27/12/2026 One program, two games: the original Zero Hour and the mod Contra.
// A start opens the game played last (at first the original one), the main menu changes to the other one. A small window asks
// only when the last start did not reach the main menu, so that a game that does not start never locks the other one out.
// Contra lies in the folder Contra beside the program. Its archives are called *.ctr, because the original game loads every
// *.big it finds below its folder. It keeps its saves, replays, maps and its unfinished match apart from the original game;
// the options (screen, sound, keys) are common.

#pragma once

#include "Lib/BaseType.h"
#include "Common/AsciiString.h"

struct HINSTANCE__;

namespace GameChoice
{
	Bool isContra();

	/// -game contra|original: the game without the window.
	Bool setFromCommandLine(const char *name);

	/// Finds out which game to start. FALSE: none, the window was closed or the game runs already.
	/// cover: called with TRUE before the other game ends and its picture goes, with FALSE when a message has to be seen.
	Bool choose(HINSTANCE__ *instance, void (*cover)(Bool show));

	/// The main menu is there: this start went well.
	void setStarted();

	/// -switchFrom <process id>: started by the other game, see switchGame.
	void setSwitchFrom(const char *processId);

	/// The main menu: the other game is installed too.
	Bool canSwitch();
	/// Starts this program again as the other game, without the choice window. TRUE: the new process waits for the end of this one,
	/// which must quit now. FALSE: it did not start, this game goes on.
	Bool switchGame();
	/// The same for the game that runs, after a change of the language.
	Bool restartGame();

	/// Points the program to the files and the folder of the chosen game. Call once, before the archives are opened.
	void apply();

	/// The folder for the options, the logs and the crash reports of both games, with a closing backslash.
	const char *getCommonUserDataDir();

	/// The folder of Contra with a closing backslash, also while Zero Hour runs. An empty text when it is not installed.
	const char *getContraDir();

	/// The folder for voices of ours, beside the program. It needs not be there.
	AsciiString getVoiceDir();
	/// The archive is there and was not cut off.
	Bool isArchiveComplete(const char *file);

	/// The archive with the maps that came with this version, beside the program. Empty when it is missing or cut off.
	AsciiString getMapsArchive();

	/// Whether the texts will be Russian: the choice of the player, or else the last start. For what is shown before they are loaded.
	Bool isLastTextRussian();

	/// The picture shown while the game loads, nullptr for the one of the original game.
	const char *getSplashFile();

	/// Where a font of the chosen game lies: Contra brings its own beside its archives.
	AsciiString getFontFile(const char *name);

	/// The version told to other players. The one of Contra has a zero more in its last number ("3.0.00"): it compares as equal,
	/// also in older versions, and shows which game it is.
	const char *getWireVersion();
	Bool isContraVersion(const char *version);
}
