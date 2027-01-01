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

#pragma once

#include "Lib/BaseType.h"
#include "Common/FileSystem.h"

// TheSuperHackers @feature DarBaala 01/01/2027 Contra keeps its own maps in Contra\Maps of the documents folder, but players put maps
// into the Maps folder beside it, the one of Zero Hour. Contra finds them there as well.
//
// The game only knew the map Maps\<name>\<name>.map. Archives are often unpacked in another way: the folder has another name, lies one
// folder deeper or is missing, several maps lie in one folder. All of them are found now, in both games.
//
// Every such map has the name it would have as Maps\<name>\<name>.map in the own folder, <name> is the one of the .map file. So the name in
// the network, in recordings, in saves and in the settings is the same on every computer, wherever the map lies. Only where a file is opened
// for reading the name leads to the real place. The place is chosen for a whole map, never for a single file: when Maps\<name>\<name>.map
// exists, nothing else is used. Everything that is written, such as a map received from another player, goes there. Nothing of the player is
// renamed or moved.
namespace CommonMaps
{
	/// The own folder of the user and the common one with a closing backslash. "" when there is only one.
	void init(const char *ownUserDataDir, const char *commonUserDataDir);

	/// The folders are known. Tools have no such folders.
	Bool isActive();

	/// There are two folders, and the map with this name is in one of them.
	Bool isUserMap(const char *path);

	/// The file to read for this name: in its real place, written into the buffer, or the name itself.
	const char *findFile(const char *path, char (&buffer)[_MAX_PATH]);

	/// The map with this name is read from the common folder.
	Bool isInCommonFolder(const char *path);

	/// Looks for all maps of the user and adds their names. What cannot be used is named in the log, once in every run.
	void findMaps(FilenameList &files);

	/// The name of the .map file as the player sees it in Windows, for the list of the maps.
	UnicodeString getShownName(const char *path);

	/// Writes once in every run into the log why a map is not in the list.
	void logSkipped(const char *path, const char *reason);
}
