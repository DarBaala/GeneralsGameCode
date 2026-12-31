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

#include "Common/GameLanguage.h"

#include "Common/ArchiveFile.h"
#include "Common/ArchiveFileSystem.h"
#include "Common/file.h"
#include "Common/GameChoice.h"
#include "Common/GlobalData.h"
#include "Common/Registry.h"

namespace GameLanguage
{

namespace
{
	const char *const RUSSIAN_ARCHIVE = "00RussianZH.big";
	const char *const PICTURE_ARCHIVE = "!ZH_HD_Textures.big";
	const char *const CONTRA_ENGLISH = "Texts_English.str";

	/// The pictures of our texture archive that were made from the ones of the Russian archive.
	const char *const s_russianPictures[] =
	{
		"defeated.dds", "gameover.dds", "victorious.dds", "loadpageuserinterface.dds", "mp_loaduserinterface.dds",
		"returnloadpageuserinterface.dds", "scsmshelluserinterface512_001.dds", "ssuserinterface512_002.dds", "titlescreenuserinterface.dds",
	};

	struct Name
	{
		const char *id;
		const WideChar *own;
	};
	// The fonts of the game have no Korean and Chinese letters on every computer, so these two stay in English.
	const Name s_names[] =
	{
		{ "English", L"English" },
		{ "Russian", L"\u0420\u0443\u0441\u0441\u043a\u0438\u0439" },
		{ "German", L"Deutsch" },
		{ "German2", L"Deutsch" },
		{ "French", L"Fran\u00e7ais" },
		{ "Italian", L"Italiano" },
		{ "Spanish", L"Espa\u00f1ol" },
		{ "Polish", L"Polski" },
		{ "Brazilian", L"Portugu\u00eas" },
		{ "Ukrainian", L"\u0423\u043a\u0440\u0430\u0457\u043d\u0441\u044c\u043a\u0430" },
	};

	/// Lines of the Russian voices of Zero Hour and how long their files are.
	struct VoiceLine
	{
		const char *file;
		UnsignedInt size;
	};
	const VoiceLine s_russianLines[] =
	{
		{ "dxxoc003.wav", 172092 },
		{ "dxxoc014.wav", 223292 },
		{ "dxxoc016.wav", 212540 },
		{ "dxxoc031.wav", 155196 },
		{ "dxxou001.wav", 164924 },
		{ "dxxou009.wav", 181820 },
		{ "dxxou015.wav", 207420 },
		{ "dxxou017.wav", 225340 },
		{ "dxxou026.wav", 205884 },
		{ "ttoxi104.wav", 175676 },
	};
	const Int RUSSIAN_LINES_NEEDED = 7;

	Bool s_isLoaded = FALSE;
	Int s_textChoice = -1;
	Bool s_isRussianThere = FALSE;
	Int s_voiceIndex = -1;
	Bool s_useOriginalVoice = FALSE;

	/// Never deleted: at the end of the program the memory of the game goes before the static variables.
	struct Voices
	{
		AsciiString choice;
		std::vector<VoiceSet> sets;
		AsciiString folder;
		AsciiString original;	///< the folder of the game
	};
	Voices &voices()
	{
		static Voices *s_voices = NEW Voices;
		return *s_voices;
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

	Bool isFile(const char *path)
	{
		const DWORD attributes = GetFileAttributesA(path);
		return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
	}

	UnicodeString getOwnName(const AsciiString &id)
	{
		for (size_t i = 0; i < ARRAY_SIZE(s_names); ++i)
		{
			if (id.compareNoCase(s_names[i].id) == 0)
				return UnicodeString(s_names[i].own);
		}
		UnicodeString name;
		name.translate(id);
		if (name.getLength() > 0 && name.getCharAt(0) >= L'a' && name.getCharAt(0) <= L'z')
		{
			UnicodeString upper;
			upper.format(L"%lc%ls", name.getCharAt(0) - L'a' + L'A', name.str() + 1);
			return upper;
		}
		return name;
	}

	UnsignedInt readBigEndian(const UnsignedByte *data)
	{
		return ((UnsignedInt)data[0] << 24) | ((UnsignedInt)data[1] << 16) | ((UnsignedInt)data[2] << 8) | data[3];
	}

	/// The Russian editions of the game keep their voices under the name "English". Their lines have other lengths than the English
	/// ones, so the list of files at the start of the archive tells them apart.
	Bool isRussianVoiceArchive(const char *path)
	{
		const UnsignedInt MAX_LIST = 4 * 1024 * 1024;
		FILE *file = fopen(path, "rb");
		if (file == nullptr)
			return FALSE;
		UnsignedByte head[16];
		std::vector<UnsignedByte> list;
		UnsignedInt count = 0;
		if (fread(head, 1, sizeof(head), file) == sizeof(head) && memcmp(head, "BIGF", 4) == 0)
		{
			count = readBigEndian(head + 8);
			const UnsignedInt end = readBigEndian(head + 12);
			if (end > sizeof(head) && end <= MAX_LIST)
			{
				list.resize(end - sizeof(head));
				list.resize(fread(&list[0], 1, list.size(), file));
			}
		}
		fclose(file);

		Int found = 0;
		size_t pos = 0;
		for (UnsignedInt i = 0; i < count && pos + 8 < list.size(); ++i)
		{
			const UnsignedInt size = readBigEndian(&list[pos + 4]);
			const char *const name = (const char *)&list[pos + 8];
			const void *const end = memchr(name, 0, list.size() - (pos + 8));
			if (end == nullptr)
				break;
			const char *const leaf = getLeaf(name);
			for (size_t j = 0; j < ARRAY_SIZE(s_russianLines); ++j)
			{
				if (size == s_russianLines[j].size && stricmp(leaf, s_russianLines[j].file) == 0)
					++found;
			}
			pos = (const UnsignedByte *)end - &list[0] + 1;
		}
		return found >= RUSSIAN_LINES_NEEDED;
	}

	void addVoiceSet(const AsciiString &id, const AsciiString &archive)
	{
		for (size_t i = 0; i < voices().sets.size(); ++i)
		{
			if (voices().sets[i].id.compareNoCase(id) == 0)
				return;
		}
		VoiceSet set;
		set.id = id;
		set.archive = archive;
		set.name = getOwnName(id);
		if (archive.isEmpty())
		{
			AsciiString path;
			path.format("Speech%sZH.big", id.str());
			if (isRussianVoiceArchive(path.str()))
				set.name = getOwnName("Russian");
		}
		// one Russian line in the list is enough
		for (size_t i = 0; i < voices().sets.size(); ++i)
		{
			if (voices().sets[i].name.compare(set.name) == 0)
				return;
		}
		voices().sets.push_back(set);
	}

	/// before and after: what stands around the name of the language, ".ctr" or "Speech" and "ZH.big".
	void findVoiceSets(const AsciiString &dir, const char *before, const char *after, Bool ours)
	{
		AsciiString mask = dir;
		mask.concat(before);
		mask.concat("*");
		mask.concat(after);
		WIN32_FIND_DATAA data;
		HANDLE find = FindFirstFileA(mask.str(), &data);
		if (find == INVALID_HANDLE_VALUE)
			return;
		const size_t around = strlen(before) + strlen(after);
		do
		{
			const size_t length = strlen(data.cFileName);
			// "SpeechZH.big" holds the lines that are the same in every language
			if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0 || length <= around || (data.nFileSizeHigh == 0 && data.nFileSizeLow == 0))
				continue;
			AsciiString id = data.cFileName + strlen(before);
			id.truncateTo((Int)(length - around));
			AsciiString archive;
			if (ours)
			{
				archive = dir;
				archive.concat(data.cFileName);
				if (!GameChoice::isArchiveComplete(archive.str()))
					continue;
			}
			addVoiceSet(id, archive);
		} while (FindNextFileA(find, &data));
		FindClose(find);
	}

	Int findVoice(const AsciiString &id)
	{
		for (size_t i = 0; i < voices().sets.size(); ++i)
		{
			if (voices().sets[i].id.compareNoCase(id) == 0)
				return (Int)i;
		}
		return -1;
	}

	/// The archives are opened before the options of the game are read, so the two lines are read here.
	void readChoice()
	{
		AsciiString path = GameChoice::getCommonUserDataDir();
		path.concat("Options.ini");
		FILE *file = fopen(path.str(), "r");
		if (file == nullptr)
			return;
		char line[1024];
		while (fgets(line, sizeof(line), file) != nullptr)
		{
			char *value = strchr(line, '=');
			if (value == nullptr)
				continue;
			*value++ = '\0';
			AsciiString key = line, text = value;
			key.trim();
			text.trim();
			if (key.compareNoCase("TextLanguage") == 0 && text.isNotEmpty())
				s_textChoice = text.compareNoCase("Russian") == 0 ? 1 : 0;
			else if (key.compareNoCase("VoiceLanguage") == 0)
				voices().choice = text;
		}
		fclose(file);
	}

	void load()
	{
		if (s_isLoaded)
			return;
		s_isLoaded = TRUE;
		s_isRussianThere = isFile(RUSSIAN_ARCHIVE);
		voices().original = GetRegistryLanguage();
		readChoice();

		findVoiceSets(AsciiString::TheEmptyString, "Speech", "ZH.big", FALSE);
		const AsciiString dir = GameChoice::getVoiceDir();
		if (dir.isNotEmpty())
			findVoiceSets(dir, "", ".ctr", TRUE);
		s_voiceIndex = findVoice(voices().choice);
		if (s_voiceIndex < 0)
			s_voiceIndex = findVoice(GetRegistryLanguage());
		if (s_voiceIndex < 0 && !voices().sets.empty())
			s_voiceIndex = 0;
		voices().folder = s_voiceIndex >= 0 ? voices().sets[s_voiceIndex].id : GetRegistryLanguage();
	}

	/// Whether the texts in this file are Russian: the string file keeps its letters inverted, so 04xx becomes FBxx.
	Bool isRussianStringFile(ArchiveFile *archive, const char *name)
	{
		File *file = archive->openFile(name, File::READ | File::BINARY);
		if (file == nullptr)
			return FALSE;
		const Int size = file->size();
		std::vector<UnsignedByte> data(size > 0 ? size : 0);
		const Bool ok = size > 0 && file->read(&data[0], size) == size;
		file->close();
		Int letters = 0;
		for (Int i = 1; ok && i < size; ++i)
		{
			const UnsignedByte low = (UnsignedByte)~data[i - 1];
			if (data[i] == 0xFB && low >= 0x10 && low <= 0x4F)
				++letters;
		}
		return letters > 5000;
	}

	Bool isContraEnglishThere()
	{
		AsciiString path = GameChoice::getContraDir();
		path.concat(CONTRA_ENGLISH);
		return isFile(path.str());
	}

	/// The texts of the game without the Russian archive. Somebody can have a Zero Hour that is Russian by itself.
	Bool isGameTextThere(Bool &russian)
	{
		if (GameChoice::isContra())
		{
			russian = FALSE;
			return isContraEnglishThere();
		}
		AsciiString name;
		name.format("Data\\%s\\generals.csf", GetRegistryLanguage().str());
		for (FileInstance i = 0; ArchiveFile *archive = TheArchiveFileSystem->getArchiveFile(name, i); ++i)
		{
			if (stricmp(getLeaf(archive->getName().str()), RUSSIAN_ARCHIVE) == 0)
				continue;
			russian = isRussianStringFile(archive, name.str());
			return TRUE;
		}
		return FALSE;
	}
}

Int getTextChoice()
{
	load();
	return s_textChoice;
}

Bool isRussianText()
{
	load();
	// Contra has its own texts. While they are there in Russian only, half of the game would be in another language.
	return s_isRussianThere && (s_textChoice != 0 || (GameChoice::isContra() && !isContraEnglishThere()));
}

std::vector<TextLanguage> getTextLanguages()
{
	load();
	std::vector<TextLanguage> list;
	TextLanguage language;
	Bool isGameRussian = FALSE;
	const Bool isGameThere = isGameTextThere(isGameRussian);
	if (s_isRussianThere || (isGameThere && isGameRussian) || (GameChoice::isContra() && !isGameThere))
	{
		language.russian = TRUE;
		language.name = getOwnName("Russian");
		list.push_back(language);
	}
	if (isGameThere && !isGameRussian)
	{
		language.russian = FALSE;
		language.name = getOwnName(GameChoice::isContra() ? AsciiString("English") : GetRegistryLanguage());
		list.push_back(language);
	}
	return list;
}

Bool isArchiveSkipped(const Char *path)
{
	return !isRussianText() && stricmp(getLeaf(path), RUSSIAN_ARCHIVE) == 0;
}

Bool isFileSkipped(const Char *archive, const Char *path)
{
	if (stricmp(getLeaf(archive), PICTURE_ARCHIVE) != 0 || isRussianText())
		return FALSE;
	const char *const leaf = getLeaf(path);
	for (size_t i = 0; i < ARRAY_SIZE(s_russianPictures); ++i)
	{
		if (stricmp(leaf, s_russianPictures[i]) == 0)
			return TRUE;
	}
	return FALSE;
}

AsciiString getTextFile()
{
	AsciiString path;
	if (GameChoice::isContra() && !isRussianText())
	{
		path = GameChoice::getContraDir();
		path.concat(CONTRA_ENGLISH);
		if (!isFile(path.str()))
			path.clear();
	}
	return path;
}

const std::vector<VoiceSet> &getVoiceSets()
{
	load();
	return voices().sets;
}

Int getVoiceIndex()
{
	load();
	return s_voiceIndex;
}

void setVoiceIndex(Int index)
{
	load();
	if (index < 0 || index >= (Int)voices().sets.size())
		return;
	s_voiceIndex = index;
	voices().folder = voices().sets[index].id;
}

const AsciiString &getVoiceFolder()
{
	load();
	return s_useOriginalVoice ? voices().original : voices().folder;
}

OriginalVoiceScope::OriginalVoiceScope(Bool on) : m_before(s_useOriginalVoice)
{
	s_useOriginalVoice = on;
}

OriginalVoiceScope::~OriginalVoiceScope()
{
	s_useOriginalVoice = m_before;
}

}
