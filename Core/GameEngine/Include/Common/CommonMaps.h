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
// Such a map has the name it would have in Contra\Maps. So the name in the network, in recordings, in saves and in the settings is
// the same wherever the map lies. Only where a file is opened for reading the name leads to the common folder. The place is chosen
// for a whole map folder, never for a single file: when Contra\Maps has the .map itself, nothing of the common folder is used.
// Everything that is written, such as a map received from another player, goes to Contra\Maps. The common folder is only read.
namespace CommonMaps
{
	/// Both folders of the user with a closing backslash. Without this call there is only one folder of maps.
	void init(const char *ownUserDataDir, const char *commonUserDataDir);

	/// There are two folders of maps.
	Bool isActive();

	/// There are two folders, and the map with this name is in one of them.
	Bool isUserMap(const char *path);

	/// The file to read for this name: in the common folder, written into the buffer, or the name itself.
	const char *findFile(const char *path, char (&buffer)[_MAX_PATH]);

	/// The map with this name is read from the common folder.
	Bool isInCommonFolder(const char *path);

	/// Adds the files of the maps that are only in the common folder, with their names in Contra\Maps.
	void addFiles(const AsciiString &searchName, FilenameList &files);
}
