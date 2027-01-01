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

#include "PreRTS.h"

#include "Common/CommonMaps.h"

#include "Common/LocalFileSystem.h"

#include <ctype.h>

namespace CommonMaps
{

namespace
{
	char s_ownDir[_MAX_PATH] = "";	///< with a closing backslash, "" while there is only one folder
	char s_commonDir[_MAX_PATH] = "";

	Bool isSeparator(char c) { return c == '\\' || c == '/'; }

	/// What follows after the folder of the own maps, nullptr for a path outside of it. Upper and lower case as in AsciiString::toLower.
	const char *getNameInOwnDir(const char *path)
	{
		if (s_ownDir[0] == '\0')
			return nullptr;
		for (const char *dir = s_ownDir; *dir != '\0'; ++dir, ++path)
		{
			if (isSeparator(*dir) ? !isSeparator(*path) : tolower((UnsignedByte)*dir) != tolower((UnsignedByte)*path))
				return nullptr;
		}
		return path;
	}

	/// Only names that stay below the folder: no step upwards, no other drive.
	Bool isPlainName(const char *name)
	{
		Bool isStep = TRUE;	///< nothing but dots and blanks since the last separator: Windows drops those at the end of a name
		for (; *name != '\0'; ++name)
		{
			if (isSeparator(*name))
			{
				if (isStep)
					return FALSE;
				isStep = TRUE;
			}
			else if (*name == ':')
				return FALSE;
			else if (*name != '.' && *name != ' ')
				isStep = FALSE;
		}
		return !isStep;
	}

	/// dir + "folder\\name" has the map folder\\name\\name.map
	Bool hasMap(const char *dir, const char *folder, Int length)
	{
		Int leaf = length;
		while (leaf > 0 && !isSeparator(folder[leaf - 1]))
			--leaf;
		char map[_MAX_PATH];
		const int size = snprintf(map, sizeof(map), "%s%.*s\\%.*s.map", dir, length, folder, length - leaf, folder + leaf);
		if (size < 0 || size >= (int)sizeof(map))
			return FALSE;
		const DWORD attributes = GetFileAttributesA(map);
		return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
	}
}

void init(const char *ownUserDataDir, const char *commonUserDataDir)
{
	const int ownSize = snprintf(s_ownDir, sizeof(s_ownDir), "%sMaps\\", ownUserDataDir);
	const int commonSize = snprintf(s_commonDir, sizeof(s_commonDir), "%sMaps\\", commonUserDataDir);
	if (ownSize < 0 || ownSize >= (int)sizeof(s_ownDir) || commonSize < 0 || commonSize >= (int)sizeof(s_commonDir))
		s_ownDir[0] = '\0';
}

Bool isActive()
{
	return s_ownDir[0] != '\0';
}

Bool isUserMap(const char *path)
{
	return getNameInOwnDir(path) != nullptr;
}

const char *findFile(const char *path, char (&buffer)[_MAX_PATH])
{
	const char *name = getNameInOwnDir(path);
	if (name == nullptr || !isPlainName(name))
		return path;
	Int length = (Int)strlen(name);
	while (length > 0 && !isSeparator(name[length - 1]))
		--length;
	if (--length <= 0)
		return path;	// a file beside the folders of the maps, such as the list of them
	if (hasMap(s_ownDir, name, length) || !hasMap(s_commonDir, name, length))
		return path;
	const int size = snprintf(buffer, sizeof(buffer), "%s%s", s_commonDir, name);
	return size > 0 && size < (int)sizeof(buffer) ? buffer : path;
}

Bool isInCommonFolder(const char *path)
{
	char buffer[_MAX_PATH];
	return findFile(path, buffer) != path;
}

void addFiles(const AsciiString &searchName, FilenameList &files)
{
	if (!isActive())
		return;
	FilenameList commonFiles;
	TheLocalFileSystem->getFileListInDirectory(AsciiString::TheEmptyString, s_commonDir, searchName, commonFiles, TRUE);
	const size_t length = strlen(s_commonDir);
	for (FilenameListIter it = commonFiles.begin(); it != commonFiles.end(); ++it)
	{
		AsciiString name = s_ownDir;
		name.concat(it->str() + length);
		if (isInCommonFolder(name.str()))
			files.insert(name);
	}
}

}
