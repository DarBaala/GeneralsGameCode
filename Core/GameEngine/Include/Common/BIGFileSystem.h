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

//////// BIGFileSystem.h ///////////////////////////
// Bryan Cleveland, August 2002
/////////////////////////////////////////////////////////////

#pragma once

#include "Common/ArchiveFileSystem.h"

class BIGFileSystem : public ArchiveFileSystem
{
public:
	BIGFileSystem();
	virtual ~BIGFileSystem() override;

	virtual void init() override;
	virtual void update() override;
	virtual void reset() override;
	virtual void postProcessLoad() override;

	// ArchiveFile operations
	virtual void closeAllArchiveFiles() override;											///< Close all Archivefiles currently open

	// File operations
	virtual ArchiveFile * openArchiveFile(const Char *filename) override;
	virtual void closeArchiveFile(const Char *filename) override;
	virtual void closeAllFiles() override;															///< Close all files associated with ArchiveFiles

	virtual Bool loadArchiveFilesFromDirectory(AsciiString dir, AsciiString fileMask, Bool overwrite = FALSE) override;

	virtual void loadMods() override;

#if RTS_ZEROHOUR
	// TheSuperHackers @feature A model that only the archives of Generals hold. Zero Hour needs them.
	static const char *getGeneralsTestFile() { return "Art\\W3D\\PTDogwod02.W3D"; }
#endif

protected:
	// TheSuperHackers @feature Loads the archives named in an archive list file, in file order (the first one wins).
	// Returns TRUE when at least one archive was loaded.
	Bool loadArchiveFilesFromList(const Char *listFile);

	// TheSuperHackers @feature DarBaala 31/12/2026 The voices of our own archives, each set in the folder of its name. Only sounds
	// and movies are taken from them: the file lists of the game (rules, maps) never see these archives.
	void loadVoiceArchives();
	std::vector<ArchiveFile *> m_voiceArchives;

	// Finds the Twilight Flame of Zero Hour and gives it the name that it has in Contra. See ClassicMap.h
	void addClassicMap();

};
