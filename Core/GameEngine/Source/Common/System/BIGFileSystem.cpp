/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2025 Electronic Arts Inc.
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

////////////////////////////////////////////////////////////////////////////////
//																																						//
//  (c) 2001-2003 Electronic Arts Inc.																				//
//																																						//
////////////////////////////////////////////////////////////////////////////////

//////// BIGFileSystem.cpp ///////////////////////////
// Bryan Cleveland, August 2002
/////////////////////////////////////////////////////////////

#include "PreRTS.h"

#include "Common/BIGFileSystem.h"

#include "Common/ClassicMap.h"
#include "Common/CommandLine.h"
#include "Common/crc.h"

#include "Common/AudioAffect.h"
#include "Common/ArchiveFile.h"
#include "Common/file.h"
#include "Common/GameAudio.h"
#include "Common/GameChoice.h"
#include "Common/GameLanguage.h"
#include "Common/GameMemory.h"
#include "Common/LocalFileSystem.h"

#if RTS_ZEROHOUR
#include "Common/Registry.h"
#endif

#include "Utility/endian_compat.h"


static const char BIGFileIdentifier[] = { 'B', 'I', 'G', 'F' };

struct BIGFileHeader {
	char identifier[sizeof(BIGFileIdentifier)];
	UnsignedInt archiveFileSize; // little endian, retail reads it as Int so 2 GB max
	UnsignedInt numFiles; // big endian
	UnsignedInt firstEntryOffset; // big endian
};

struct BIGFileEntryHeader {
	UnsignedInt fileOffset; // big endian
	UnsignedInt fileSize; // big endian
};

static_assert(sizeof(BIGFileHeader) == 16, "Incorrect BIG header size");
static_assert(sizeof(BIGFileEntryHeader) == 8, "Incorrect BIG entry header size");

// Returns the length of the string, or -1 if it is truncated or does not fit the buffer.
static Int readNullTerminatedString(File *fp, char *buffer, Int bufferSize) {
	for (Int i = 0; i < bufferSize; ++i) {
		if (fp->read(buffer + i, 1) != 1) {
			return -1;
		}
		if (buffer[i] == 0) {
			return i;
		}
	}
	return -1;
}

#if RTS_ZEROHOUR
// TheSuperHackers @feature Looks for the folder of Generals beside the game folder and one level higher, for copies whose
// installer wrote no registry key. The result ends with a backslash; it is empty when there is no such folder.
static AsciiString findGeneralsDirectory() {
	static const char *const archives[] = { "W3D.big", "INI.big", "Textures.big", "Terrain.big" };
	char gameDir[_MAX_PATH];
	const DWORD length = GetCurrentDirectoryA(ARRAY_SIZE(gameDir), gameDir);
	if (length == 0 || length >= ARRAY_SIZE(gameDir)) {
		return AsciiString::TheEmptyString;
	}

	char parent[_MAX_PATH];
	strlcpy(parent, gameDir, ARRAY_SIZE(parent));
	for (Int level = 0; level < 2; ++level) {
		char *separator = strrchr(parent, '\\');
		if (separator == nullptr || separator[1] == 0) {
			break;
		}
		*separator = 0;

		char path[_MAX_PATH * 2];
		snprintf(path, ARRAY_SIZE(path), "%s\\*", parent);
		WIN32_FIND_DATAA findData;
		HANDLE find = FindFirstFileA(path, &findData);
		if (find == INVALID_HANDLE_VALUE) {
			continue;
		}
		do {
			if (!(findData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || strcmp(findData.cFileName, ".") == 0 || strcmp(findData.cFileName, "..") == 0) {
				continue;
			}
			Bool complete = TRUE;
			for (size_t i = 0; complete && i < ARRAY_SIZE(archives); ++i) {
				snprintf(path, ARRAY_SIZE(path), "%s\\%s\\%s", parent, findData.cFileName, archives[i]);
				const DWORD attributes = GetFileAttributesA(path);
				complete = attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
			}
			if (complete) {
				FindClose(find);
				snprintf(path, ARRAY_SIZE(path), "%s\\%s\\", parent, findData.cFileName);
				return AsciiString(path);
			}
		} while (FindNextFileA(find, &findData));
		FindClose(find);
	}
	return AsciiString::TheEmptyString;
}
#endif

#if RTS_ZEROHOUR
// TheSuperHackers @bugfix DarBaala 29/12/2026 The archives of an older Contra (!Contra007.big and the like) that lie in the game
// folder were loaded into Zero Hour and into our own Contra, and the game ended at the start with an error in one of their INI files.
static Bool isOldContraArchive(const AsciiString &path) {
	const char *name = path.str();
	for (const char *c = name; *c != 0; ++c) {
		if (*c == '\\' || *c == '/') {
			name = c + 1;
		}
	}
	while (*name == '!') {
		++name;
	}
	return strnicmp(name, "contra", 6) == 0;
}
#endif

BIGFileSystem::BIGFileSystem() : ArchiveFileSystem() {
}

BIGFileSystem::~BIGFileSystem() {
	for (size_t i = 0; i < m_voiceArchives.size(); ++i) {
		delete m_voiceArchives[i];
	}
}

void BIGFileSystem::init() {
	DEBUG_ASSERTCRASH(TheLocalFileSystem != nullptr, ("TheLocalFileSystem must be initialized before TheArchiveFileSystem."));
	if (TheLocalFileSystem == nullptr) {
		return;
	}

	// TheSuperHackers @feature A self-contained folder names its archives in an ordered list file next to the exe
	// (Archives_Generals.txt or Archives_ZeroHour.txt). Without that file the folder and, for Zero Hour, the registry
	// install path of Generals are searched as before.
	if (const Char *listFile = CommandLine::getArchiveListFile())
	{
		if (loadArchiveFilesFromList(listFile))
		{
			GameLanguage::findEdition(*this);
			loadVoiceArchives();
			return;
		}
		DEBUG_LOG(("BIGFileSystem::init - no archive could be loaded from %s, searching for archives instead.", listFile));
	}

	loadArchiveFilesFromDirectory("", "*.big");

#if RTS_ZEROHOUR
    // load original Generals assets
    AsciiString installPath;
    GetStringFromGeneralsRegistry("", "InstallPath", installPath );
    //@todo this will need to be ramped up to a crash for release
    DEBUG_ASSERTCRASH(!installPath.isEmpty(), ("Be 1337! Go install Generals!"));
    if (!installPath.isEmpty())
    {
      if (!installPath.endsWith("\\") && !installPath.endsWith("/"))
        installPath.concat('\\');
      loadArchiveFilesFromDirectory(installPath, "*.big");
    }

    // TheSuperHackers @bugfix Without the registry key, or with one to a folder that is gone, the archives of Generals were
    // missing: models were invisible and the menu crashed. Now a folder of Generals near the game is used.
    if (!doesFileExist(getGeneralsTestFile()))
    {
      const AsciiString generalsDir = findGeneralsDirectory();
      if (!generalsDir.isEmpty())
        loadArchiveFilesFromDirectory(generalsDir, "*.big");
    }
#endif
	GameLanguage::findEdition(*this);
	loadVoiceArchives();
}

void BIGFileSystem::loadVoiceArchives() {
	const std::vector<GameLanguage::VoiceSet> &sets = GameLanguage::getVoiceSets();
	for (size_t i = 0; i < sets.size(); ++i) {
		if (sets[i].archive.isEmpty()) {
			continue;
		}
		ArchiveFile *archive = openArchiveFile(sets[i].archive.str());
		if (archive == nullptr) {
			continue;
		}
		m_voiceArchives.push_back(archive);

		FilenameList names;
		archive->getFileListInDirectory("", "", "*", names, TRUE);
		for (FilenameListIter it = names.begin(); it != names.end(); ++it) {
			// Data\Audio\Speech\<any>\x.wav, Data\Audio\Sounds\<any>\x.wav and Data\<any>\Movies\x.bik, also without the folder <any>
			AsciiString path = *it;
			path.toLower();
			const char *const leaf = getFileName(path.str());
			AsciiString alias;
			if (path.startsWith("data\\audio\\speech\\")) {
				alias.format("data\\audio\\speech\\%s\\%s", sets[i].id.str(), leaf);
			} else if (path.startsWith("data\\audio\\sounds\\")) {
				alias.format("data\\audio\\sounds\\%s\\%s", sets[i].id.str(), leaf);
			} else if (path.startsWith("data\\") && strstr(path.str(), "movies\\") != nullptr) {
				alias.format("data\\%s\\movies\\%s", sets[i].id.str(), leaf);
			} else {
				continue;
			}
			alias.toLower();
			addAlias(archive, *it, alias);
		}
	}
}

void BIGFileSystem::reset() {
}

void BIGFileSystem::update() {
}

void BIGFileSystem::postProcessLoad() {
}

ArchiveFile * BIGFileSystem::openArchiveFile(const Char *filename) {
	File *fp = TheLocalFileSystem->openFile(filename, File::READ | File::BINARY);
	AsciiString archiveFileName;
	archiveFileName = filename;
	archiveFileName.toLower();
	UnsignedInt archiveFileSize = 0;
	UnsignedInt numLittleFiles = 0;
	BIGFileHeader header;

	DEBUG_LOG(("BIGFileSystem::openArchiveFile - opening BIG file %s", filename));

	if (fp == nullptr) {
		DEBUG_CRASH(("Could not open archive file %s for parsing", filename));
		return nullptr;
	}

	AsciiString asciibuf;
	char buffer[_MAX_PATH];
	if (fp->read(&header, sizeof(header)) != sizeof(header) || memcmp(header.identifier, BIGFileIdentifier, sizeof(BIGFileIdentifier)) != 0) {
		DEBUG_CRASH(("Error reading BIG file header in file %s", filename));
		fp->close();
		fp = nullptr;
		return nullptr;
	}

	archiveFileSize = letoh(header.archiveFileSize);
	numLittleFiles = betoh(header.numFiles);

	DEBUG_LOG(("BIGFileSystem::openArchiveFile - size of archive file is %u bytes", archiveFileSize));

//	char t;

	DEBUG_LOG(("BIGFileSystem::openArchiveFile - %u are contained in archive", numLittleFiles));
//	for (Int i = 0; i < 2; ++i) {
//		t = buffer[i];
//		buffer[i] = buffer[(4-i)-1];
//		buffer[(4-i)-1] = t;
//	}

	// read in each directory listing.
	ArchivedFileInfo fileInfo;
	ArchiveFile *archiveFile = NEW ArchiveFile(filename, AsciiString::TheEmptyString);

	Bool corrupt = FALSE;
	for (UnsignedInt i = 0; i < numLittleFiles; ++i) {
		BIGFileEntryHeader entry;
		if (fp->read(&entry, sizeof(entry)) != sizeof(entry)) {
			corrupt = TRUE;
			break;
		}

		fileInfo.m_archiveFilename = archiveFileName;
		fileInfo.m_offset = betoh(entry.fileOffset);
		fileInfo.m_size = betoh(entry.fileSize);

		// read in the path name of the file.
		const Int pathIndex = readNullTerminatedString(fp, buffer, sizeof(buffer));
		if (pathIndex < 0) {
			corrupt = TRUE;
			break;
		}

		char *leafName = getFileName(buffer);

		fileInfo.m_filename = leafName;
		fileInfo.m_filename.toLower();
		*leafName = 0;

		AsciiString path;
		path = buffer;

		AsciiString debugpath;
		debugpath = path;
		debugpath.concat(fileInfo.m_filename);
//		DEBUG_LOG(("BIGFileSystem::openArchiveFile - adding file %s to archive file %s, file number %d", debugpath.str(), fileInfo.m_archiveFilename.str(), i));

		archiveFile->addFile(path, &fileInfo);
	}

	if (corrupt) {
		DEBUG_CRASH(("Truncated or corrupt directory in BIG file %s", filename));
		delete archiveFile;
		fp->close();
		fp = nullptr;
		return nullptr;
	}

	archiveFile->attachFile(fp);

	// leave fp open as the archive file will be using it.

	return archiveFile;
}

void BIGFileSystem::closeArchiveFile(const Char *filename) {
	// Need to close the specified big file
	ArchiveFileMap::iterator it =  m_archiveFileMap.find(filename);
	if (it == m_archiveFileMap.end()) {
		return;
	}

	if (stricmp(filename, MUSIC_BIG) == 0) {
		// Stop the current audio
		TheAudio->stopAudio(AudioAffect_Music);

		// No need to turn off other audio, as the lookups will just fail.
	}
	DEBUG_ASSERTCRASH(stricmp(filename, MUSIC_BIG) == 0, ("Attempting to close Archive file '%s', need to add code to handle its shutdown correctly.", filename));

	// may need to do some other processing here first.

	delete (it->second);
	m_archiveFileMap.erase(it);
}

void BIGFileSystem::closeAllArchiveFiles() {
}

void BIGFileSystem::closeAllFiles() {
}

Bool BIGFileSystem::loadArchiveFilesFromList(const Char *listFile) {

	FILE *list = fopen(listFile, "r");
	if (list == nullptr) {
		DEBUG_LOG(("BIGFileSystem::loadArchiveFilesFromList - could not open %s", listFile));
		return FALSE;
	}

	// Archive paths are relative to the folder of the list file.
	AsciiString listDir = listFile;
	const Char *lastSeparator = listDir.reverseFind('\\');
	if (lastSeparator != nullptr) {
		listDir.truncateTo(lastSeparator - listDir.str() + 1);
	} else {
		listDir.clear();
	}

	Bool actuallyAdded = FALSE;
	Char line[_MAX_PATH];
	while (fgets(line, sizeof(line), list) != nullptr) {
		AsciiString entry = line;
		entry.trim();
		if (entry.isEmpty() || entry.getCharAt(0) == '#') {
			continue;
		}

		AsciiString path;
		const Bool absolute = entry.getLength() > 1 && (entry.getCharAt(1) == ':' || entry.getCharAt(0) == '\\');
		if (!absolute) {
			path = listDir;
		}
		path.concat(entry);

		if (!TheLocalFileSystem->doesFileExist(path.str())) {
			DEBUG_LOG(("BIGFileSystem::loadArchiveFilesFromList - listed archive %s does not exist.", path.str()));
			continue;
		}
		if (GameLanguage::isArchiveSkipped(path.str())) {
			continue;
		}

		ArchiveFile *archiveFile = openArchiveFile(path.str());
		if (archiveFile != nullptr) {
			DEBUG_LOG(("BIGFileSystem::loadArchiveFilesFromList - loading %s into the directory tree.", path.str()));
			loadIntoDirectoryTree(archiveFile, FALSE);
			m_archiveFileMap[path] = archiveFile;
			actuallyAdded = TRUE;
		}
	}

	fclose(list);
	return actuallyAdded;
}

Bool BIGFileSystem::loadArchiveFilesFromDirectory(AsciiString dir, AsciiString fileMask, Bool overwrite) {

	FilenameList filenameList;
	TheLocalFileSystem->getFileListInDirectory(dir, "", fileMask, filenameList, TRUE);

	Bool actuallyAdded = FALSE;
	FilenameListIter it = filenameList.begin();
	while (it != filenameList.end()) {
#if RTS_ZEROHOUR
		// TheSuperHackers @bugfix bobtista 18/11/2025 Skip duplicate INIZH.big in Data\INI to prevent CRC mismatches.
		// English, Chinese, and Korean SKUs shipped with two INIZH.big files (one in Run directory, one in Run\Data\INI).
		// The DeleteFile cleanup doesn't work on EA App/Origin installs because the folder is not writable, so we skip loading it instead.
		if (it->endsWithNoCase("Data\\INI\\INIZH.big") || it->endsWithNoCase("Data/INI/INIZH.big")) {
			it++;
			continue;
		}

		// Archives of a mod that was asked for (overwrite) are never skipped.
		if (!overwrite && isOldContraArchive(*it)) {
			DEBUG_LOG(("BIGFileSystem::loadArchiveFilesFromDirectory - skipping %s of an older Contra.", (*it).str()));
			it++;
			continue;
		}
#endif

		if (!overwrite && GameLanguage::isArchiveSkipped((*it).str())) {
			it++;
			continue;
		}

		ArchiveFile *archiveFile = openArchiveFile((*it).str());

		if (archiveFile != nullptr) {
			DEBUG_LOG(("BIGFileSystem::loadArchiveFilesFromDirectory - loading %s into the directory tree.", (*it).str()));
			loadIntoDirectoryTree(archiveFile, overwrite);
			m_archiveFileMap[(*it)] = archiveFile;
			DEBUG_LOG(("BIGFileSystem::loadArchiveFilesFromDirectory - %s inserted into the archive file map.", (*it).str()));
			actuallyAdded = TRUE;
		}

		it++;
	}

	return actuallyAdded;
}

void BIGFileSystem::addClassicMap()
{
	AsciiString source = ClassicMap::SOURCE;
	AsciiString alias = ClassicMap::ALIAS;
	source.concat(".map");
	alias.concat(".map");
	if (doesFileExist(alias.str()))
		return;

	// Several archives can hold a map of this name: the one of Zero Hour, an older one of Generals, the one of the mod.
	for (FileInstance instance = 0; ArchiveFile *archive = getArchiveFile(source, instance); ++instance)
	{
		FileInfo info;
		if (!archive->getFileInfo(source, &info) || info.sizeHigh != 0 || info.sizeLow != (Int)ClassicMap::SIZE)
			continue;

		File *file = archive->openFile(source.str(), File::READ | File::BINARY);
		if (file == nullptr)
			continue;
		CRC crc;
		UnsignedByte buffer[4096];
		for (Int length; (length = file->read(buffer, sizeof(buffer))) > 0; )
			crc.computeCRC(buffer, length);
		file->close();
		if (crc.get() != ClassicMap::CHECKSUM)
			continue;

		addAlias(archive, source, alias);
		source.truncateBy(4);
		alias.truncateBy(4);
		source.concat(".tga");
		alias.concat(".tga");
		addAlias(archive, source, alias);
		return;
	}
}

void BIGFileSystem::loadMods()
{
	if (GameChoice::isContra())
		addClassicMap();

	if (TheGlobalData->m_modBIG.isNotEmpty())
	{
		ArchiveFile *archiveFile = openArchiveFile(TheGlobalData->m_modBIG.str());

		if (archiveFile != nullptr) {
			DEBUG_LOG(("BIGFileSystem::loadMods - loading %s into the directory tree.", TheGlobalData->m_modBIG.str()));
			loadIntoDirectoryTree(archiveFile, TRUE);
			m_archiveFileMap[TheGlobalData->m_modBIG] = archiveFile;
			DEBUG_LOG(("BIGFileSystem::loadMods - %s inserted into the archive file map.", TheGlobalData->m_modBIG.str()));
		}
		else
		{
			DEBUG_LOG(("BIGFileSystem::loadMods - could not openArchiveFile(%s)", TheGlobalData->m_modBIG.str()));
		}
	}

	if (TheGlobalData->m_modDir.isNotEmpty())
	{
		MAYBE_UNUSED Bool ret = loadArchiveFilesFromDirectory(TheGlobalData->m_modDir, "*.big", TRUE);
		// Our Contra lies below the game folder, where every *.big belongs to the original game.
		if (loadArchiveFilesFromDirectory(TheGlobalData->m_modDir, "*.ctr", TRUE))
			ret = TRUE;
		(void)ret;
		DEBUG_ASSERTLOG(ret, ("loadArchiveFilesFromDirectory(%s) returned FALSE!", TheGlobalData->m_modDir.str()));
	}

	// Maps of ours for the original game and for Contra. Files of the game and of the mod go first.
	const AsciiString mapsArchive = GameChoice::getMapsArchive();
	if (mapsArchive.isNotEmpty() && m_archiveFileMap.find(mapsArchive) == m_archiveFileMap.end())
	{
		if (ArchiveFile *archiveFile = openArchiveFile(mapsArchive.str()))
		{
			loadIntoDirectoryTree(archiveFile, FALSE);
			m_archiveFileMap[mapsArchive] = archiveFile;
		}
	}
}
