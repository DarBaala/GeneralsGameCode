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

// TheSuperHackers @feature DarBaala 31/12/2026 The language of the texts and the one of the voices, chosen apart from each other.
// The original game has one language, that of its registry entry, and its files lie in folders of this name (Data\English).
// Texts: Russian comes from 00RussianZH.big, which holds the same files as the texts of the game and hides them. The other
// choice is the game without this archive. Voices: SpeechEnglishZH.big and its like in the game folder, or one file of ours,
// Voices\<Language>.ctr beside the program. Both are stored in Options.ini and are the same for Zero Hour and Contra. Nothing
// here may change the simulation: players with different languages play with each other.

#pragma once

#include "Lib/BaseType.h"
#include "Common/AsciiString.h"
#include "Common/UnicodeString.h"

#include <vector>

class ArchiveFileSystem;

namespace GameLanguage
{
	// ---- the edition: the language in which the game was bought, a folder below Data

	/// Call once, when the archives of the game are open and those of mods are not. TheSuperHackers @bugfix DarBaala 01/01/2027
	/// The registry was asked only. Without its value (or with an old one) an Italian game looked for English files and ended.
	void findEdition(const ArchiveFileSystem &archives);
	/// The value of the registry when the game has files for it, otherwise the language that the archives have. Before
	/// findEdition it is the value of the registry.
	const AsciiString &getEdition();
	/// For the log: the edition and why it was taken.
	const AsciiString &getEditionNote();
	/// The folder for the texts and what belongs to them (fonts, keys, pictures with words). The Russian archive and Contra keep
	/// theirs below Data\English in every edition.
	const AsciiString &getTextFolder();
	/// The same, or the edition when only that has this file.
	const AsciiString &getTextFolder(const Char *file);

	// ---- texts

	/// What Options.ini says, 1: Russian, 0: the language of the game, -1: nothing. Without a choice it is Russian if that is there.
	Int getTextChoice();
	/// The Russian archive is wanted, and it is there.
	Bool isRussianText();
	struct TextLanguage
	{
		Bool russian;
		UnicodeString name;	///< in its own words
	};
	/// The languages that the files in the game folder have for the game that runs now. The Russian one comes first.
	std::vector<TextLanguage> getTextLanguages();

	/// The archive is not opened: it holds the texts of the other language.
	Bool isArchiveSkipped(const Char *path);
	/// A file of this archive is not used: a picture of ours with Russian words.
	Bool isFileSkipped(const Char *archive, const Char *path);
	/// The texts of Contra in English, a file beside its archives. Empty when they are not wanted or not there.
	AsciiString getTextFile();

	// ---- voices

	struct VoiceSet
	{
		AsciiString id;			///< also the name of the folder below Data\Audio\Speech, Data\Audio\Sounds
		AsciiString archive;	///< of ours; empty for the voices that belong to the game
		UnicodeString name;	///< in its own words
	};
	/// Only what is there. Can be empty.
	const std::vector<VoiceSet> &getVoiceSets();
	/// Index in getVoiceSets, -1 when there is none.
	Int getVoiceIndex();
	void setVoiceIndex(Int index);
	/// The folder that is searched for a voice before the one of the game.
	const AsciiString &getVoiceFolder();

	/// The length of a spoken line decides how long a script waits. In a game that has to be the same on all computers this is
	/// the length of the original voice, whatever the player hears.
	class OriginalVoiceScope
	{
	public:
		OriginalVoiceScope(Bool on);
		~OriginalVoiceScope();
	private:
		Bool m_before;
	};
}
