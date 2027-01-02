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

#include "Common/MatchLog.h"

#include <ctype.h>

#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>

namespace CommonMaps
{

namespace
{
	const Int MAX_DEPTH = 8;					///< so many folders below Maps
	const size_t MAX_FOLDERS = 3000;	///< somebody could have unpacked half a disk there
	const size_t MAX_LOGGED = 50;			///< the log is for more than maps

	char s_ownDir[_MAX_PATH] = "";	///< with a closing backslash, "" while the folders are not known
	char s_commonDir[_MAX_PATH] = "";

	/// Where the files of a map really are. All names are complete and in the code page of Windows.
	struct Place
	{
		std::string map;
		std::string preview;	///< "" when there is none
		std::string dir;			///< of the other files, "" when they do not belong to this map
	};
	typedef std::map<std::string, Place> Places;	///< by the name without folder and .map, in small letters

	std::mutex s_mutex;	///< of all below: files are also opened by other threads
	Places s_places;		///< only the maps that are not in s_ownDir\<name>\<name>.map
	std::map<std::string, std::wstring> s_shownNames;
	std::set<std::string> s_logged;

	Bool isSeparator(char c) { return c == '\\' || c == '/'; }

	/// What follows after this folder, nullptr for a path outside of it. Upper and lower case as in AsciiString::toLower.
	const char *getNameInDir(const char *path, const char *dir)
	{
		if (dir[0] == '\0')
			return nullptr;
		for (; *dir != '\0'; ++dir, ++path)
		{
			if (isSeparator(*dir) ? !isSeparator(*path) : tolower((UnsignedByte)*dir) != tolower((UnsignedByte)*path))
				return nullptr;
		}
		return path;
	}

	/// The length of <name> in "<name>\file", 0 for everything else. No step upwards, no other drive.
	size_t getMapFolderLength(const char *name)
	{
		const size_t length = strcspn(name, "\\/");
		if (name[length] == '\0' || name[length + 1] == '\0' || strpbrk(name + length + 1, "\\/") != nullptr)
			return 0;
		if (strchr(name, ':') != nullptr || strspn(name, ". ") >= length)
			return 0;
		return length;
	}

	Bool isFile(const char *path)
	{
		const DWORD attributes = GetFileAttributesA(path);
		return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
	}

	/// dir has the map <name>\<name>.map
	Bool hasMap(const char *dir, const char *name, size_t length)
	{
		char map[_MAX_PATH];
		const int size = snprintf(map, sizeof(map), "%s%.*s\\%.*s.map", dir, (int)length, name, (int)length, name);
		return size > 0 && size < (int)sizeof(map) && isFile(map);
	}

	/// In small letters, also those of other languages.
	std::string getKey(const char *name, size_t length)
	{
		std::string key(name, length);
		if (!key.empty())
			CharLowerBuffA(&key[0], (DWORD)key.size());
		return key;
	}

	/// "" when a letter does not exist in this code page.
	std::string toAnsi(const std::wstring &text, UINT codePage)
	{
		BOOL isLost = FALSE;
		char buffer[2 * _MAX_PATH];
		const int size = WideCharToMultiByte(codePage, WC_NO_BEST_FIT_CHARS, text.c_str(), (int)text.size(), buffer, sizeof(buffer), nullptr, &isLost);
		return size > 0 && !isLost ? std::string(buffer, size) : std::string();
	}

	std::wstring toWide(const char *text, size_t length)
	{
		WideChar buffer[_MAX_PATH];
		const int size = MultiByteToWideChar(CP_ACP, 0, text, (int)length, buffer, ARRAY_SIZE(buffer));
		return std::wstring(buffer, max(0, size));
	}

	/// The name with which the game can open a file. A name with letters of another language has a short one for such programs.
	std::string getRealName(const WIN32_FIND_DATAW &data)
	{
		std::string name = toAnsi(data.cFileName, CP_ACP);
		if (name.empty() && data.cAlternateFileName[0] != L'\0')
			name = toAnsi(data.cAlternateFileName, CP_ACP);
		return name;
	}

	Bool hasExtension(const WideChar *name, const WideChar *extension)
	{
		const size_t length = wcslen(name);
		return length > 4 && _wcsicmp(name + length - 4, extension) == 0;
	}

	Bool isSameName(const std::wstring &a, const std::wstring &b)
	{
		return CompareStringOrdinal(a.c_str(), (int)a.size(), b.c_str(), (int)b.size(), TRUE) == CSTR_EQUAL;
	}

	struct FoundFile
	{
		std::wstring name;	///< without the extension
		std::string realName;
		ULARGE_INTEGER size = {};
	};

	struct Folder
	{
		std::wstring path;	///< below Maps, with a closing backslash, "" for Maps itself
		std::wstring name;
		std::string realPath;
		Int depth;
	};

	struct FoundMap
	{
		FoundFile file;
		Place place;
		std::wstring folder;	///< the name of its folder, "" for Maps itself
		std::string logName;
		Bool isInPlace = FALSE;	///< <name>\<name>.map: the game opens it by this name
	};

	/// Both files have the same bytes, or both are missing. "" is a missing file.
	Bool isSameFile(const std::string &a, const std::string &b)
	{
		FILE *const files[2] = { a.empty() ? nullptr : fopen(a.c_str(), "rb"), b.empty() ? nullptr : fopen(b.c_str(), "rb") };
		Bool isSame = (files[0] != nullptr) == (files[1] != nullptr);
		if (isSame && files[0] != nullptr)
		{
			std::vector<char> buffers[2] = { std::vector<char>(64 * 1024), std::vector<char>(64 * 1024) };
			size_t size;
			do
			{
				size = fread(&buffers[0][0], 1, buffers[0].size(), files[0]);
				isSame = fread(&buffers[1][0], 1, buffers[1].size(), files[1]) == size && memcmp(&buffers[0][0], &buffers[1][0], size) == 0;
			}
			while (isSame && size != 0);
		}
		for (Int i = 0; i < 2; ++i)
		{
			if (files[i] != nullptr)
				fclose(files[i]);
		}
		return isSame;
	}

	/// A copy. Packs of maps also have the same .map in several folders, each with other rules in its map.ini. The time of the file
	/// says nothing: a map that came from another player has the time of its arrival.
	Bool isSameMap(const FoundMap &a, const FoundMap &b)
	{
		if (a.file.size.QuadPart != b.file.size.QuadPart)
			return FALSE;
		const std::string iniA = a.place.dir.empty() ? a.place.dir : a.place.dir + "map.ini";
		const std::string iniB = b.place.dir.empty() ? b.place.dir : b.place.dir + "map.ini";
		return isSameFile(iniA, iniB) && isSameFile(a.place.map, b.place.map);
	}

	typedef std::pair<DWORD, ULONGLONG> FolderId;	///< disk and number of a folder, the same by every path

	FolderId getFolderId(const std::wstring &path)
	{
		FolderId id;
		BY_HANDLE_FILE_INFORMATION info;
		const HANDLE handle = CreateFileW(path.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
		if (handle == INVALID_HANDLE_VALUE)
			return id;
		if (GetFileInformationByHandle(handle, &info))
			id = FolderId(info.dwVolumeSerialNumber, (ULONGLONG)info.nFileIndexHigh << 32 | info.nFileIndexLow);
		CloseHandle(handle);
		return id;
	}

	void logOnce(const std::string &name, const char *reason)
	{
		if (s_logged.size() > MAX_LOGGED || !s_logged.insert(name + reason).second)
			return;
		if (s_logged.size() > MAX_LOGGED)
			MatchLog::event("maps: more files and folders are not in the list, they are not named here");
		else
			MatchLog::event("maps: '%s' is not in the list: %s", name.c_str(), reason);
	}

	std::string getLogName(const std::wstring &path, const WideChar *name)
	{
		std::wstring text = path + name;
		char buffer[3 * _MAX_PATH];
		const int size = WideCharToMultiByte(CP_ACP, 0, text.c_str(), (int)text.size(), buffer, sizeof(buffer), nullptr, nullptr);
		return std::string(buffer, max(0, size));
	}

	/// All maps of one of the two folders, those nearer to the top first.
	void search(const char *dir, std::vector<FoundMap> &maps)
	{
		const std::wstring wideDir = toWide(dir, strlen(dir));
		std::vector<Folder> folders(1, Folder());
		folders[0].depth = 0;
		std::set<FolderId> searched;	///< only this folder and those behind links
		searched.insert(FolderId());	// a link that leads nowhere
		searched.insert(getFolderId(wideDir));

		for (size_t i = 0; i < folders.size(); ++i)
		{
			const Folder folder = folders[i];
			std::vector<FoundFile> mapFiles;
			std::vector<FoundFile> previews;

			WIN32_FIND_DATAW data;
			HANDLE handle = FindFirstFileExW((wideDir + folder.path + L"*").c_str(), FindExInfoStandard, &data, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
			if (handle == INVALID_HANDLE_VALUE)
				continue;
			do
			{
				if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
				{
					if (wcscmp(data.cFileName, L".") == 0 || wcscmp(data.cFileName, L"..") == 0)
						continue;
					Folder next;
					next.name = data.cFileName;
					next.path = folder.path + data.cFileName + L"\\";
					next.realPath = getRealName(data);
					next.depth = folder.depth + 1;
					if (next.realPath.empty())
					{
						logOnce(getLogName(folder.path, data.cFileName), "Windows has no name for this folder that the game can use");
						continue;
					}
					next.realPath = folder.realPath + next.realPath + "\\";
					// A link to another folder is searched once: it could lead back to this one. OneDrive marks its folders in the same way, but they are
					// no links.
					if ((data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && IsReparseTagNameSurrogate(data.dwReserved0)
						&& !searched.insert(getFolderId(wideDir + next.path)).second)
					{
						logOnce(getLogName(folder.path, data.cFileName), "this link leads to no other folder");
						continue;
					}
					if (next.depth > MAX_DEPTH || folders.size() >= MAX_FOLDERS)
						logOnce(getLogName(folder.path, data.cFileName), next.depth > MAX_DEPTH ? "this folder lies too deep" : "there are too many folders");
					else
						folders.push_back(next);
					continue;
				}

				const Bool isMap = hasExtension(data.cFileName, L".map");
				if (!isMap && !hasExtension(data.cFileName, L".tga"))
					continue;
				FoundFile file;
				file.name.assign(data.cFileName, wcslen(data.cFileName) - 4);
				file.realName = getRealName(data);
				file.size.LowPart = data.nFileSizeLow;
				file.size.HighPart = data.nFileSizeHigh;
				(isMap ? mapFiles : previews).push_back(file);
			}
			while (FindNextFileW(handle, &data));
			FindClose(handle);

			// map.ini, solo.ini and map.str belong to the map with the name of the folder, otherwise to every map in it. Directly in Maps they
			// belong to the only map there. With several nobody knows.
			Bool hasOwner = FALSE;
			for (size_t m = 0; m < mapFiles.size(); ++m)
				hasOwner |= folder.depth > 0 && isSameName(mapFiles[m].name, folder.name);
			const std::string realDir = dir + folder.realPath;
			if (folder.depth == 0 && mapFiles.size() > 1 && isFile((realDir + "map.ini").c_str()))
				logOnce("map.ini", "several maps lie beside it without a folder, it is not used");

			for (size_t m = 0; m < mapFiles.size(); ++m)
			{
				FoundMap map;
				map.file = mapFiles[m];
				map.folder = folder.name;
				map.logName = getLogName(folder.path, (map.file.name + L".map").c_str());
				const Bool isFolderName = folder.depth > 0 && isSameName(map.file.name, folder.name);
				if (map.file.realName.empty())
				{
					logOnce(map.logName, "Windows has no name for this file that the game can use");
					continue;
				}
				map.place.map = realDir + map.file.realName;
				if (map.place.map.size() + 8 >= _MAX_PATH)
				{
					logOnce(map.logName, "the path is too long");
					continue;
				}
				if (folder.depth == 0 ? mapFiles.size() == 1 : (isFolderName || !hasOwner))
					map.place.dir = realDir;
				for (size_t p = 0; p < previews.size(); ++p)
				{
					if (isSameName(previews[p].name, map.file.name) && !previews[p].realName.empty())
						map.place.preview = realDir + previews[p].realName;
				}
				// ';' ends the name of the map in the text of a room
				map.isInPlace = folder.depth == 1 && isFolderName && map.file.name.find(L';') == std::wstring::npos
					&& !toAnsi(folder.name, CP_ACP).empty() && !toAnsi(map.file.name, CP_ACP).empty();
				maps.push_back(map);
			}
		}
	}

	/// The bytes of the name as they are in the network. A computer with Russian Windows sends a Cyrillic name in its own code page.
	std::string getNetworkName(const FoundFile &file)
	{
		std::string name = toAnsi(file.name, CP_ACP);
		if (name.empty())
			name = toAnsi(file.name, 1251);
		if (name.empty())
			name = file.realName.substr(0, file.realName.size() - 4);
		for (size_t i = 0; i < name.size(); ++i)
		{
			if (name[i] == ';')
				name[i] = ',';
		}
		return name;
	}
}

void init(const char *ownUserDataDir, const char *commonUserDataDir)
{
	const int ownSize = snprintf(s_ownDir, sizeof(s_ownDir), "%sMaps\\", ownUserDataDir);
	if (ownSize < 0 || ownSize >= (int)sizeof(s_ownDir))
		s_ownDir[0] = '\0';
	s_commonDir[0] = '\0';
	if (commonUserDataDir[0] != '\0')
	{
		const int commonSize = snprintf(s_commonDir, sizeof(s_commonDir), "%sMaps\\", commonUserDataDir);
		if (commonSize < 0 || commonSize >= (int)sizeof(s_commonDir))
			s_commonDir[0] = '\0';
	}
}

Bool isActive()
{
	return s_ownDir[0] != '\0';
}

Bool isUserMap(const char *path)
{
	return s_commonDir[0] != '\0' && getNameInDir(path, s_ownDir) != nullptr;
}

const char *findFile(const char *path, char (&buffer)[_MAX_PATH])
{
	const char *name = getNameInDir(path, s_ownDir);
	if (name == nullptr)
		return path;
	const size_t length = getMapFolderLength(name);
	if (length == 0)
		return path;	// a file beside the folders of the maps, such as the list of them
	if (hasMap(s_ownDir, name, length))
		return path;

	const char *file = name + length + 1;
	const size_t fileLength = strlen(file);
	{
		std::lock_guard<std::mutex> lock(s_mutex);
		const Places::const_iterator it = s_places.find(getKey(name, length));
		if (it != s_places.end() && isFile(it->second.map.c_str()))
		{
			std::string real;
			if (fileLength == length + 4 && _strnicmp(file, name, length) == 0 && _stricmp(file + length, ".map") == 0)
				real = it->second.map;
			else if (fileLength == length + 4 && _strnicmp(file, name, length) == 0 && _stricmp(file + length, ".tga") == 0)
				real = it->second.preview;
			else if (!it->second.dir.empty())
				real = it->second.dir + file;
			if (real.empty() || real.size() >= _MAX_PATH)
				return path;
			strlcpy(buffer, real.c_str(), ARRAY_SIZE(buffer));
			return buffer;
		}
	}

	// A map that came into the common folder since the last search.
	if (s_commonDir[0] == '\0' || !hasMap(s_commonDir, name, length))
		return path;
	const int size = snprintf(buffer, sizeof(buffer), "%s%s", s_commonDir, name);
	return size > 0 && size < (int)sizeof(buffer) ? buffer : path;
}

Bool isInCommonFolder(const char *path)
{
	char buffer[_MAX_PATH];
	const char *real = findFile(path, buffer);
	return real != path && getNameInDir(real, s_commonDir) != nullptr;
}

void findMaps(FilenameList &files)
{
	if (!isActive())
		return;

	std::lock_guard<std::mutex> lock(s_mutex);
	Places places;
	std::map<std::string, std::wstring> shownNames;
	std::map<std::string, const FoundMap *> taken;
	std::vector<FoundMap> maps[2];
	const char *const dirs[2] = { s_ownDir, s_commonDir };
	for (Int i = 0; i < 2; ++i)
	{
		if (dirs[i][0] == '\0')
			continue;
		search(dirs[i], maps[i]);

		// First the maps in the place where the game always looked: nothing may take their names.
		for (Int pass = 0; pass < 2; ++pass)
		{
			for (size_t m = 0; m < maps[i].size(); ++m)
			{
				const FoundMap &map = maps[i][m];
				if (map.isInPlace != (pass == 0))
					continue;
				std::string name = getNetworkName(map.file);
				std::string key = getKey(name.c_str(), name.size());
				std::map<std::string, const FoundMap *>::const_iterator it = taken.find(key);
				Bool hasFolderName = FALSE;
				if (it != taken.end() && !map.isInPlace && !map.folder.empty() && !isSameMap(*it->second, map))
				{
					// Two different maps whose files have the same name.
					const std::string folder = toAnsi(map.folder, CP_ACP);
					if (!folder.empty() && folder.find(';') == std::string::npos)
					{
						name += " (" + folder + ")";
						key = getKey(name.c_str(), name.size());
						it = taken.find(key);
						hasFolderName = TRUE;
					}
				}
				if (it != taken.end())
				{
					// The own folder comes before the common one, that is no mistake of the player.
					if (!map.isInPlace)
						logOnce(map.logName, "a map with this file name is there already");
					continue;
				}
				const std::string path = s_ownDir + name + "\\" + name + ".map";
				if (path.size() + 8 >= _MAX_PATH)
				{
					logOnce(map.logName, "the path is too long");
					continue;
				}
				taken[key] = &map;
				shownNames[key] = hasFolderName ? map.file.name + L" (" + map.folder + L")" : map.file.name;
				if (i != 0 || !map.isInPlace)
					places[key] = map.place;
				files.insert(path.c_str());
			}
		}
	}
	s_places.swap(places);
	s_shownNames.swap(shownNames);
}

UnicodeString getShownName(const char *path)
{
	const char *name = getNameInDir(path, s_ownDir);
	const size_t length = name != nullptr ? getMapFolderLength(name) : 0;
	std::wstring shown;
	if (length != 0)
	{
		std::lock_guard<std::mutex> lock(s_mutex);
		const std::map<std::string, std::wstring>::const_iterator it = s_shownNames.find(getKey(name, length));
		if (it != s_shownNames.end())
			shown = it->second;
	}
	if (shown.empty())
	{
		const char *file = path;
		for (const char *c = path; *c != '\0'; ++c)
		{
			if (isSeparator(*c))
				file = c + 1;
		}
		const size_t fileLength = strlen(file);
		shown = toWide(file, fileLength > 4 && _stricmp(file + fileLength - 4, ".map") == 0 ? fileLength - 4 : fileLength);
	}
	return UnicodeString(shown.c_str());
}

void logSkipped(const char *path, const char *reason)
{
	const char *name = getNameInDir(path, s_ownDir);
	std::lock_guard<std::mutex> lock(s_mutex);
	logOnce(name != nullptr ? name : path, reason);
}

}
