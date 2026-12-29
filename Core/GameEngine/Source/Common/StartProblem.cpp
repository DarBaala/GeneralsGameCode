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

#include "Common/StartProblem.h"

#include "Common/ArchiveFile.h"
#include "Common/ArchiveFileSystem.h"
#include "Common/Debug.h"
#include "Common/FileSystem.h"
#include "Common/GameChoice.h"
#include "Common/GlobalData.h"
#include "Common/LocalFileSystem.h"
#include "GameClient/GameText.h"
#include "GameClient/MenuText.h"

#include <string>
#include <vector>

namespace
{
	char s_file[_MAX_PATH] = "";
	Bool s_isMissing = FALSE;

	void note(const char *file, Bool isMissing)
	{
		if (s_file[0] != '\0')	// a file inside of a file: the inner one is at fault
			return;
		strlcpy(s_file, file, ARRAY_SIZE(s_file));
		s_isMissing = isMissing;
	}

	const char *getLeaf(const char *path)
	{
		const char *leaf = path;
		for (const char *c = path; *c != '\0'; ++c)
		{
			if (*c == '\\' || *c == '/')
				leaf = c + 1;
		}
		return leaf;
	}

	const char *const LANGUAGES[] = { "english", "german", "german2", "french", "spanish", "italian", "polish", "korean",
		"chinese", "brazilian", "russian", "japanese" };

	/// Archives of the original games of every edition: EnglishZH.big, AudioGermanZH.big, INI.big and so on.
	Bool isOriginalArchive(const char *path)
	{
		static const char *const names[] = { "audio", "gensec", "ini", "maps", "music", "patch", "patchdata", "patchini", "patchwindow",
			"shaders", "speech", "terrain", "textures", "w3d", "window" };
		static const char *const spoken[] = { "", "audio", "speech", "w3d" };

		std::string name = getLeaf(path);
		for (size_t i = 0; i < name.size(); ++i)
			name[i] = (char)tolower((unsigned char)name[i]);
		if (name.size() < 4 || name.compare(name.size() - 4, 4, ".big") != 0)
			return FALSE;
		name.resize(name.size() - 4);
		if (name.size() > 2 && name.compare(name.size() - 2, 2, "zh") == 0)
			name.resize(name.size() - 2);
		for (size_t i = 0; i < ARRAY_SIZE(names); ++i)
		{
			if (name == names[i])
				return TRUE;
		}
		for (size_t i = 0; i < ARRAY_SIZE(spoken); ++i)
		{
			for (size_t k = 0; k < ARRAY_SIZE(LANGUAGES); ++k)
			{
				if (name == std::string(spoken[i]) + LANGUAGES[k])
					return TRUE;
			}
		}
		return FALSE;
	}

	/// Archives that our setup brings.
	Bool isOurArchive(const char *path)
	{
		const char *const leaf = getLeaf(path);
		const char *const dot = strrchr(leaf, '.');
		return (dot != nullptr && stricmp(dot, ".ctr") == 0) || stricmp(leaf, "!ZH_HD_Textures.big") == 0 || stricmp(leaf, "00RussianZH.big") == 0;
	}

	/// The length of the folder of the player in the documents at this place, 0 when the text does not go on with it.
	size_t matchUserDir(const char *text)
	{
		const char *const dirs[] = { TheGlobalData != nullptr ? TheGlobalData->getPath_UserData().str() : "", GameChoice::getCommonUserDataDir() };
		for (size_t i = 0; i < ARRAY_SIZE(dirs); ++i)
		{
			const size_t length = strlen(dirs[i]);
			if (length != 0 && strnicmp(text, dirs[i], length) == 0)
				return length;
		}
		return 0;
	}

	/// The path to the documents holds the name of the player: not for the logs.
	std::string hideUserDir(const char *text)
	{
		std::string result;
		while (*text != '\0')
		{
			const size_t length = matchUserDir(text);
			if (length != 0)
				result += "<documents>\\";
			else
				result += *text;
			text += length != 0 ? length : 1;
		}
		return result;
	}

	Bool isLoose(const char *file)
	{
		return !TheArchiveFileSystem->isModFile(file) && TheLocalFileSystem->doesFileExist(file);
	}

	/// The original game or our Contra has a file of this name.
	Bool isKnownFile(const char *file)
	{
		const AsciiString name = file;
		for (FileInstance i = 0; const ArchiveFile *archive = TheArchiveFileSystem->getArchiveFile(name, i); ++i)
		{
			const AsciiString path = const_cast<ArchiveFile *>(archive)->getName();
			if (isOriginalArchive(path.str()) || isOurArchive(path.str()))
				return TRUE;
		}
		if (GameChoice::isContra())
			return FALSE;
		// Contra is not open while Zero Hour runs
		char path[_MAX_PATH];
		const DWORD length = GetModuleFileNameA(nullptr, path, ARRAY_SIZE(path));
		if (length == 0 || length >= ARRAY_SIZE(path))
			return FALSE;
		path[getLeaf(path) - path] = '\0';
		strlcat(path, "Contra\\Contra1_Data.ctr", ARRAY_SIZE(path));
		if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES)
			return FALSE;
		ArchiveFile *contra = TheArchiveFileSystem->openArchiveFile(path);
		FileInfo info;
		const Bool isKnown = contra != nullptr && contra->getFileInfo(name, &info);
		delete contra;
		return isKnown;
	}

	Bool isLoaded(const char *archiveName)
	{
		std::vector<AsciiString> names;
		TheArchiveFileSystem->getArchiveFileNames(names);
		for (size_t i = 0; i < names.size(); ++i)
		{
			if (stricmp(getLeaf(names[i].str()), archiveName) == 0)
				return TRUE;
		}
		return FALSE;
	}

	/// The archive under another name, such as INIZH.big.bak or INIZH.gib. Empty when there is none.
	std::string findRenamed(const char *archiveName)
	{
		std::string found;
		std::string mask = "*";
		mask.append(archiveName, strlen(archiveName) - 4);
		mask += "*";
		WIN32_FIND_DATAA data;
		HANDLE find = FindFirstFileA(mask.c_str(), &data);
		if (find == INVALID_HANDLE_VALUE)
			return found;
		do
		{
			// the smallest INIZH.big has more than ten megabytes
			if (!(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !isOriginalArchive(data.cFileName) && data.nFileSizeHigh == 0 && data.nFileSizeLow > 1024 * 1024)
				found = data.cFileName;
		} while (found.empty() && FindNextFileA(find, &data));
		FindClose(find);
		return found;
	}

	/// Data\English\HeaderTemplate: the archive of this language, EnglishZH.big. Empty when the file belongs to no language, or when
	/// this archive may be innocent: another language is installed, or the archive has nothing of this language at all.
	std::string findLanguageArchive(const std::string &file)
	{
		std::string archive;
		for (size_t i = 0; i < ARRAY_SIZE(LANGUAGES); ++i)
		{
			const std::string dir = std::string("data\\") + LANGUAGES[i] + "\\";
			std::string name = std::string(LANGUAGES[i]) + "ZH.big";
			name[0] = (char)toupper((unsigned char)name[0]);
			if (strnicmp(file.c_str(), dir.c_str(), dir.size()) == 0)
			{
				if (isLoaded(name.c_str()))
				{
					ArchiveFile *const opened = TheArchiveFileSystem->openArchiveFile(name.c_str());
					FilenameList files;
					if (opened != nullptr)
						opened->getFileListInDirectory("", dir.c_str(), "*.*", files, TRUE);
					delete opened;
					return files.empty() ? std::string() : name;
				}
				archive = name;
			}
			else if (isLoaded(name.c_str()))
				return std::string();
		}
		return archive;
	}

	/// Something in the game folder that brings rules of the game and is neither original nor ours. Empty when there is nothing.
	std::string findForeignRules()
	{
		std::vector<AsciiString> names;
		TheArchiveFileSystem->getArchiveFileNames(names);
		FilenameList files;
		for (size_t i = 0; i < names.size(); ++i)
		{
			if (isOriginalArchive(names[i].str()) || isOurArchive(names[i].str()))
				continue;
			ArchiveFile *archive = TheArchiveFileSystem->openArchiveFile(names[i].str());
			if (archive == nullptr)
				continue;
			files.clear();
			archive->getFileListInDirectory("", "data\\ini\\", "*.ini", files, TRUE);
			delete archive;
			if (!files.empty())
				return getLeaf(names[i].str());
		}
		files.clear();
		TheLocalFileSystem->getFileListInDirectory("", "Data\\INI\\", "*.ini", files, TRUE);
		return files.empty() ? std::string() : std::string(files.begin()->str());
	}

	std::wstring widen(const std::string &text)
	{
		wchar_t buffer[2 * _MAX_PATH];
		if (MultiByteToWideChar(CP_ACP, 0, text.c_str(), -1, buffer, ARRAY_SIZE(buffer)) == 0)
			return std::wstring();
		return buffer;
	}

	std::wstring say(MenuText::Id id, const std::string &name = std::string())
	{
		const Bool russian = TheGameText != nullptr ? MenuText::isRussian() : GameChoice::isLastTextRussian();
		std::wstring text = MenuText::get(id, russian);
		const size_t place = text.find(L"%ls");
		if (place != std::wstring::npos)
			text.replace(place, 3, widen(name));
		return text;
	}

	/// The archive is there and nothing is wrong inside of it, but an antivirus or missing rights keep or kept the game from it.
	Bool isUnreadable(const char *archiveName)
	{
		HANDLE handle = CreateFileA(archiveName, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
		if (handle == INVALID_HANDLE_VALUE)
			return TRUE;
		char head[4];
		DWORD length = 0;
		const BOOL isRead = ReadFile(handle, head, sizeof(head), &length, nullptr);
		CloseHandle(handle);
		if (!isRead)
			return TRUE;
		ArchiveFile *const archive = TheArchiveFileSystem->openArchiveFile(archiveName);	// it works now
		delete archive;
		return archive != nullptr;
	}

	/// An archive of the game that is not in use, although the game needs it.
	void explainArchive(const char *name, const std::string &found, std::string &reason, std::wstring &message)
	{
		if (GetFileAttributesA(name) != INVALID_FILE_ATTRIBUTES)
		{
			if (isUnreadable(name))
			{
				reason = std::string("unreadable game file ") + name + found;
				message = say(MenuText::START_ARCHIVE_UNREADABLE, name);
				return;
			}
			reason = std::string("damaged game file ") + name + " (is no archive)" + found;
			message = say(MenuText::START_ARCHIVE_BROKEN, name) + say(MenuText::START_CLEAN_GAME);
			return;
		}
		const std::string renamed = findRenamed(name);
		reason = std::string("missing game file ") + name + (renamed.empty() ? "" : ", perhaps renamed to " + renamed) + found;
		message = say(MenuText::START_ARCHIVE_MISSING, name) + (renamed.empty() ? std::wstring() : say(MenuText::START_ARCHIVE_RENAMED, renamed))
			+ say(MenuText::START_CLEAN_GAME);
	}

	/// FALSE: the cause is not known.
	Bool explain(std::string &reason, std::wstring &message)
	{
		// every edition of the game has them
		static const char *const needed[] = { "INIZH.big", "WindowZH.big", "W3DZH.big", "TexturesZH.big", "TerrainZH.big", "MapsZH.big", "AudioZH.big" };
		if (TheArchiveFileSystem == nullptr || TheLocalFileSystem == nullptr || TheFileSystem == nullptr)
			return FALSE;

		const std::string file = s_file;
		if (matchUserDir(s_file) != 0)	// the player owns this folder, no installation brings or repairs a file there
		{
			reason = (s_isMissing ? "unreadable file in the documents: " : "damaged file in the documents: ") + hideUserDir(s_file);
			message = say(MenuText::START_USER_FILE, file);
			return TRUE;
		}
		for (size_t i = 0; i < (file.empty() ? ARRAY_SIZE(needed) : 1); ++i)
		{
			const char *const name = needed[i];
			if (isLoaded(name))
				continue;
			explainArchive(name, file.empty() ? std::string() : (s_isMissing ? ", not found: " : ", not read: ") + file, reason, message);
			return TRUE;
		}
		if (file.empty())
			return FALSE;

		if (s_isMissing && strnicmp(s_file, "Data\\INI\\", 9) != 0)
		{
			std::string path = file;
			if (getLeaf(s_file)[0] != '\0' && strchr(getLeaf(s_file), '.') == nullptr)
				path += ".ini";
			const std::string archive = findLanguageArchive(file);
			if (archive.empty())
			{
				reason = "missing file: " + path;
				message = say(MenuText::START_FILE_MISSING, path) + say(MenuText::START_CLEAN_GAME);
			}
			else if (isLoaded(archive.c_str()))
			{
				reason = "missing in the game file " + archive + ": " + path;
				message = say(MenuText::START_ARCHIVE_BROKEN, archive) + say(MenuText::START_NOT_IN_ARCHIVE, path) + say(MenuText::START_CLEAN_GAME);
			}
			else
				explainArchive(archive.c_str(), ", not found: " + path, reason, message);
			return TRUE;
		}

		const std::string foreign = findForeignRules();
		const std::wstring others = foreign.empty() ? std::wstring() : say(MenuText::START_FOREIGN_TOO, foreign);
		const std::string othersReason = foreign.empty() ? "" : ", foreign rules: " + foreign;
		if (s_isMissing)
		{
			reason = "missing in the game file INIZH.big: " + file + othersReason;
			message = say(MenuText::START_ARCHIVE_BROKEN, needed[0]) + say(MenuText::START_NOT_IN_ARCHIVE, file) + others + say(MenuText::START_CLEAN_GAME);
			return TRUE;
		}
		if (isLoose(file.c_str()))
		{
			const Bool isKnown = isKnownFile(file.c_str());
			reason = (isKnown ? "damaged or changed loose file " : "foreign loose file ") + file;
			message = say(isKnown ? MenuText::START_FILE_BROKEN : MenuText::START_FILE_FOREIGN, file) + say(MenuText::START_LOOSE)
				+ (isKnown ? std::wstring() : say(MenuText::START_FOREIGN_WHY)) + say(MenuText::START_CLEAN_GAME);
			return TRUE;
		}
		ArchiveFile *const archive = TheArchiveFileSystem->getArchiveFile(file.c_str());
		if (archive == nullptr)
			return FALSE;
		const AsciiString path = archive->getName();
		const std::string name = getLeaf(path.str());
		const std::wstring place = say(MenuText::START_IN_ARCHIVE, name);
		if (isOurArchive(path.str()))
		{
			reason = "damaged file of our own archive " + name + ": " + file + othersReason;
			message = say(MenuText::START_FILE_OURS, file) + place + others + say(MenuText::START_OUR_SETUP);
		}
		else if (isOriginalArchive(path.str()))
		{
			reason = "damaged or changed file in the game file " + name + ": " + file + othersReason;
			message = say(MenuText::START_FILE_BROKEN, file) + place + others + say(MenuText::START_CLEAN_GAME);
		}
		else
		{
			reason = "foreign archive " + name + ": " + file;
			message = say(MenuText::START_FILE_FOREIGN, file) + place + say(MenuText::START_FOREIGN_ARCHIVE_WHY) + say(MenuText::START_CLEAN_GAME);
		}
		return TRUE;
	}
}

namespace StartProblem
{

void forget()
{
	s_file[0] = '\0';
	s_isMissing = FALSE;
}

void noteBadFile(const char *file)
{
	note(file, FALSE);
}

void noteMissingFile(const char *file)
{
	note(file, TRUE);
}

void crash(const char *reason)
{
	std::string cause;
	std::wstring message;
	if (!explain(cause, message))
	{
		RELEASE_CRASH(reason);
		return;
	}
	cause += " (";
	cause += hideUserDir(reason);
	while (cause.back() == '\n')
		cause.pop_back();
	cause += ")";

	// for runs without a window
	char text[4096];
	if (WideCharToMultiByte(CP_UTF8, 0, message.c_str(), -1, text, ARRAY_SIZE(text), nullptr, nullptr) != 0)
	{
		printf("Start message:\n%s\nEnd of the start message\n", text);
		fflush(stdout);
	}
	ReleaseCrashWithMessage(cause.c_str(), L"Generals NMTEG", message.c_str());
}

}	// namespace StartProblem
