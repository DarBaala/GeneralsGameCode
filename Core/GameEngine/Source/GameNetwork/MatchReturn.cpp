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

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameNetwork/MatchReturn.h"

#include "Common/CommandLine.h"
#include "Common/crc.h"
#include "Common/GameChoice.h"
#include "Common/GlobalData.h"
#include "Common/MatchLog.h"
#include "GameClient/MapUtil.h"
#include "GameNetwork/AdapterChoice.h"
#include "GameNetwork/GameInfo.h"
#include "GameNetwork/LANAPI.h"
#include "GameNetwork/LANAPICallbacks.h"
#include "GameNetwork/LANGameInfo.h"
#include "GameNetwork/NetworkDefs.h"
#include "GameNetwork/RoomLink.h"

#include <shlobj.h>

namespace MatchReturn
{
namespace
{
	const UnsignedInt FILE_MAGIC = 0x54524D4E;					// "NMRT"
	const UnsignedShort FILE_VERSION = 2;			// 2: the code of the room
	const Int ROOM_CODE_LENGTH = 16;
	const Int OPTIONS_MAX = 2048;
	const Int NAME_LENGTH = 16;
	const UnsignedInt REFRESH_TIME = 30 * 1000;
	// The units of a removed player wait RETURN_ABSENT_TIME; it is removed about a minute after its last refresh.
	const Int64 MAX_AGE = (Int64)(RETURN_ABSENT_TIME + 60 * 1000) * 10000;	// in 100 ns

#pragma pack(push, 1)
	struct FileHeader
	{
		UnsignedInt magic;
		UnsignedShort version;
		UnsignedShort optionsLength;
		UnsignedInt crc;							// of everything after this field
		UnsignedInt exeCRC;
		UnsignedInt iniCRC;
		UnsignedInt mapCRC;
		UnsignedInt mapSize;
		Int seed;
		UnsignedInt localIP;
		UnsignedByte localSlot;
		UnsignedByte reserved[3];
		UnsignedByte token[TOKEN_SIZE];
		Int64 writtenUtc;							// FILETIME
		WideChar names[MAX_SLOTS][NAME_LENGTH];
		char roomCode[ROOM_CODE_LENGTH];			// a match of a room (NMTEG rooms): the room is entered again first; else empty
	};
#pragma pack(pop)

	struct Loaded
	{
		FileHeader header;
		AsciiString options;
	};

	UnsignedInt s_lastWrite = 0;
	Bool s_written = FALSE;
	// The match whose file was given up (refused for good, over, too old): no further write for it. The writer thread takes write and
	// delete in the order they were queued, so a delete is never overtaken by an earlier write.
	UnsignedByte s_lastToken[TOKEN_SIZE];
	UnsignedByte s_forgottenToken[TOKEN_SIZE];
	Bool s_hasLastToken = FALSE;
	Bool s_hasForgotten = FALSE;
	Bool s_starting = FALSE;
	UnsignedByte s_startToken[TOKEN_SIZE];

	const WideChar *const s_texts[TEXT_COUNT] =
	{
		L"\x0412\x0435\x0440\x043D\x0443\x0442\x044C\x0441\x044F \x0432 \x0438\x0434\x0443\x0449\x0438\x0439 \x043C\x0430\x0442\x0447 / Return to the running match",
		L"\x041D\x0435\x0442 \x043C\x0430\x0442\x0447\x0430, \x0432 \x043A\x043E\x0442\x043E\x0440\x044B\x0439 \x043C\x043E\x0436\x043D\x043E \x0432\x0435\x0440\x043D\x0443\x0442\x044C\x0441\x044F. / There is no match to return to.",
		L"\x041C\x0430\x0442\x0447 \x0431\x044B\x043B \x0441\x043B\x0438\x0448\x043A\x043E\x043C \x0434\x0430\x0432\x043D\x043E: \x0432\x0435\x0440\x043D\x0443\x0442\x044C\x0441\x044F \x0443\x0436\x0435 \x043D\x0435\x043B\x044C\x0437\x044F. / The match was too long ago to return to.",
		L"\x042D\x0442\x0430 \x0432\x0435\x0440\x0441\x0438\x044F \x0438\x0433\x0440\x044B \x043D\x0435 \x0442\x0430, \x0447\x0442\x043E \x0431\x044B\x043B\x0430 \x0432 \x043C\x0430\x0442\x0447\x0435. / This version of the game is not the one of the match.",
		L"\x041A\x0430\x0440\x0442\x0430 \x043C\x0430\x0442\x0447\x0430 \x043D\x0435 \x043D\x0430\x0439\x0434\x0435\x043D\x0430 \x0438\x043B\x0438 \x0438\x0437\x043C\x0435\x043D\x0438\x043B\x0430\x0441\x044C. / The map of the match is missing or changed.",
		L"\x0421\x0435\x0442\x0435\x0432\x043E\x0439 \x0430\x0434\x0440\x0435\x0441 \x044D\x0442\x043E\x0433\x043E \x043A\x043E\x043C\x043F\x044C\x044E\x0442\x0435\x0440\x0430 \x0438\x0437\x043C\x0435\x043D\x0438\x043B\x0441\x044F. / The network address of this computer changed.",
		L"\x0424\x0430\x0439\x043B \x0432\x043E\x0437\x0432\x0440\x0430\x0442\x0430 \x043F\x043E\x0432\x0440\x0435\x0436\x0434\x0451\x043D. / The return file is damaged.",
		L"\x041C\x0430\x0442\x0447 \x043D\x0435 \x043E\x0442\x0432\x0435\x0447\x0430\x0435\x0442: \x0434\x0440\x0443\x0433\x0438\x0435 \x0438\x0433\x0440\x043E\x043A\x0438 \x043D\x0435 \x043D\x0430\x0439\x0434\x0435\x043D\x044B. / The match does not answer: the other players were not found.",
		L"\x0414\x0440\x0443\x0433\x0438\x0435 \x0438\x0433\x0440\x043E\x043A\x0438 \x043D\x0435 \x043C\x043E\x0433\x0443\x0442 \x0432\x0437\x044F\x0442\x044C \x044D\x0442\x043E\x0442 \x043A\x043E\x043C\x043F\x044C\x044E\x0442\x0435\x0440 \x043E\x0431\x0440\x0430\x0442\x043D\x043E. / The other players cannot take this computer back.",
		L"\x0412\x0430\x0448 \x043C\x0430\x0442\x0447 \x0435\x0449\x0451 \x0438\x0434\x0451\x0442. \x0412\x0435\x0440\x043D\x0443\x0442\x044C\x0441\x044F? / Your match is still running. Go back?",
		L"\x0421\x0435\x0442\x0435\x0432\x043E\x0433\x043E \x0430\x0434\x0440\x0435\x0441\x0430 \x043C\x0430\x0442\x0447\x0430 \x043F\x043E\x043A\x0430 \x043D\x0435\x0442 \x043D\x0430 \x044D\x0442\x043E\x043C \x043A\x043E\x043C\x043F\x044C\x044E\x0442\x0435\x0440\x0435: Radmin VPN \x0438\x043B\x0438 Hamachi \x0435\x0449\x0451 \x043D\x0435 \x043F\x043E\x0434\x043A\x043B\x044E\x0447\x0451\x043D. \x041F\x043E\x0434\x043A\x043B\x044E\x0447\x0438\x0442\x0435 \x0435\x0433\x043E \x0438 \x043F\x043E\x043F\x0440\x043E\x0431\x0443\x0439\x0442\x0435 \x0441\x043D\x043E\x0432\x0430. / The network address of the match is not on this computer yet: Radmin VPN or Hamachi is not connected. Connect it and try again.",
		L"\x041D\x0435 \x0443\x0434\x0430\x043B\x043E\x0441\x044C \x0432\x0435\x0440\x043D\x0443\x0442\x044C\x0441\x044F \x0432 \x043A\x043E\x043C\x043D\x0430\x0442\x0443 \x043C\x0430\x0442\x0447\x0430. \x041F\x043E\x043F\x0440\x043E\x0431\x0443\x0439\x0442\x0435 \x0435\x0449\x0451 \x0440\x0430\x0437. / Could not enter the room of the match again. Try again.",
	};

	Int64 nowUtc()
	{
		FILETIME ft;
		GetSystemTimeAsFileTime(&ft);
		return ((Int64)ft.dwHighDateTime << 32) | ft.dwLowDateTime;
	}

	/// <-userDataDir>\MatchReturn.dat, else %LOCALAPPDATA%\NMTEG\MatchReturn.dat. Not the Documents folder: it may be synchronized.
	/// The match of Contra has a file of its own, MatchReturnContra.dat.
	Bool getPath(wchar_t *path, size_t size, Bool contra = GameChoice::isContra())
	{
		const wchar_t *const leaf = contra ? L"MatchReturnContra.dat" : L"MatchReturn.dat";
		const char *overrideDir = CommandLine::getUserDataDirOverride();
		if (overrideDir != nullptr)
		{
			wchar_t dir[MAX_PATH];
			if (MultiByteToWideChar(CP_ACP, 0, overrideDir, -1, dir, MAX_PATH) == 0)
				return FALSE;
			const size_t length = wcslen(dir);
			return swprintf_s(path, size, (length > 0 && (dir[length - 1] == L'\\' || dir[length - 1] == L'/')) ? L"%s%s" : L"%s\\%s", dir, leaf) > 0;
		}
		wchar_t *local = nullptr;
		if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local)) || local == nullptr)
			return FALSE;
		const Bool ok = swprintf_s(path, size, L"%s\\NMTEG\\%s", local, leaf) > 0;
		CoTaskMemFree(local);
		return ok;
	}

	UnsignedInt computeFileCRC(const FileHeader &header, const char *options, Int optionsLength)
	{
		CRC crc;
		const UnsignedByte *start = (const UnsignedByte *)&header + offsetof(FileHeader, crc) + sizeof(header.crc);
		crc.computeCRC(start, (Int)(sizeof(header) - (start - (const UnsignedByte *)&header)));
		if (optionsLength > 0)
			crc.computeCRC(options, optionsLength);
		return crc.get();
	}

	enum LoadResult { LOAD_OK, LOAD_NO_FILE, LOAD_DAMAGED };

	/// The file is untrusted input: every size, slot and the checksum are checked.
	LoadResult load(Loaded *out, Bool contra = GameChoice::isContra())
	{
		wchar_t path[MAX_PATH];
		if (!getPath(path, MAX_PATH, contra))
			return LOAD_NO_FILE;
		HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (file == INVALID_HANDLE_VALUE)
			return LOAD_NO_FILE;
		char data[sizeof(FileHeader) + OPTIONS_MAX + 1];
		DWORD length = 0;
		const BOOL read = ReadFile(file, data, sizeof(data), &length, nullptr);
		CloseHandle(file);
		if (!read || length < sizeof(FileHeader) || length >= sizeof(data))
			return LOAD_DAMAGED;
		FileHeader &header = out->header;
		memcpy(&header, data, sizeof(header));
		const Int optionsLength = header.optionsLength;
		if (header.magic != FILE_MAGIC || header.version != FILE_VERSION || optionsLength <= 0 || optionsLength > OPTIONS_MAX
				|| length != sizeof(FileHeader) + optionsLength || header.localSlot >= MAX_SLOTS)
			return LOAD_DAMAGED;
		const char *options = data + sizeof(FileHeader);
		if (computeFileCRC(header, options, optionsLength) != header.crc || memchr(options, 0, optionsLength) != nullptr)
			return LOAD_DAMAGED;
		for (Int i = 0; i < MAX_SLOTS; ++i)
			header.names[i][NAME_LENGTH - 1] = 0;
		header.roomCode[ROOM_CODE_LENGTH - 1] = 0;
		data[sizeof(FileHeader) + optionsLength] = 0;
		out->options = options;
		return LOAD_OK;
	}

	/// Everything that can be checked before the match is set up. *loaded is filled in when the result is TRUE.
	Bool check(Loaded *loaded, UnicodeString *why, Bool *forgetIt)
	{
		*forgetIt = FALSE;
		const LoadResult result = load(loaded);
		if (result != LOAD_OK)
		{
			*forgetIt = result == LOAD_DAMAGED;
			if (why)
				*why = getText(result == LOAD_NO_FILE ? TEXT_NO_FILE : TEXT_DAMAGED);
			return FALSE;
		}
		const FileHeader &header = loaded->header;
		const Int64 age = nowUtc() - header.writtenUtc;
		if (age < 0 || age > MAX_AGE)
		{
			*forgetIt = TRUE;
			if (why)
				*why = getText(TEXT_TOO_OLD);
			return FALSE;
		}
		if (header.exeCRC != TheGlobalData->m_exeCRC || header.iniCRC != TheGlobalData->m_iniCRC)
		{
			if (why)
				*why = getText(TEXT_OTHER_BUILD);
			return FALSE;
		}
		return TRUE;
	}
}

const WideChar *getText(TextId id)
{
	return (id >= 0 && id < TEXT_COUNT) ? s_texts[id] : L"";
}

void update(const GameInfo *game, Int localSlot, const UnsignedByte *token)
{
	if (game == nullptr || token == nullptr || localSlot < 0 || localSlot >= MAX_SLOTS || TheLAN == nullptr)
		return;
	if (s_hasForgotten && memcmp(token, s_forgottenToken, TOKEN_SIZE) == 0)
		return;
	memcpy(s_lastToken, token, TOKEN_SIZE);
	s_hasLastToken = TRUE;
	const UnsignedInt now = timeGetTime();
	if (s_written && now - s_lastWrite < REFRESH_TIME)
		return;
	s_lastWrite = now;
	s_written = TRUE;

	const AsciiString options = GameInfoToAsciiString(game);
	const GameSlot *own = game->getConstSlot(localSlot);
	if (options.isEmpty() || options.getLength() > OPTIONS_MAX || own == nullptr)
		return;
	char data[sizeof(FileHeader) + OPTIONS_MAX];
	FileHeader header;
	memset(&header, 0, sizeof(header));
	header.magic = FILE_MAGIC;
	header.version = FILE_VERSION;
	header.optionsLength = (UnsignedShort)options.getLength();
	header.exeCRC = TheGlobalData->m_exeCRC;
	header.iniCRC = TheGlobalData->m_iniCRC;
	header.mapCRC = game->getMapCRC();
	header.mapSize = game->getMapSize();
	header.seed = game->getSeed();
	header.localIP = own->getIP();
	header.localSlot = (UnsignedByte)localSlot;
	if (RoomLink::isRoomAddress(header.localIP) && RoomLink::isInRoom())
		strncpy(header.roomCode, RoomLink::getCode().str(), ROOM_CODE_LENGTH - 1);
	memcpy(header.token, token, TOKEN_SIZE);
	header.writtenUtc = nowUtc();
	for (Int i = 0; i < MAX_SLOTS; ++i)
	{
		const GameSlot *slot = game->getConstSlot(i);
		if (slot != nullptr && slot->isHuman())
			wcsncpy(header.names[i], slot->getName().str(), NAME_LENGTH - 1);
	}
	header.crc = computeFileCRC(header, options.str(), header.optionsLength);
	memcpy(data, &header, sizeof(header));
	memcpy(data + sizeof(header), options.str(), header.optionsLength);

	wchar_t path[MAX_PATH];
	if (getPath(path, MAX_PATH))
		MatchLog::writeSideFile(path, data, (unsigned int)(sizeof(header) + header.optionsLength));
}

void forget()
{
	wchar_t path[MAX_PATH];
	if (getPath(path, MAX_PATH))
		MatchLog::deleteSideFile(path);
	s_written = FALSE;
	s_lastWrite = 0;
	if (s_hasLastToken)
	{
		memcpy(s_forgottenToken, s_lastToken, TOKEN_SIZE);
		s_hasForgotten = TRUE;
	}
}

Bool isUnfinished(Bool contra)
{
	Loaded loaded;
	if (load(&loaded, contra) != LOAD_OK)
		return FALSE;
	const Int64 age = nowUtc() - loaded.header.writtenUtc;
	return age >= 0 && age <= MAX_AGE;
}

Int getSecondsLeft()
{
	Loaded loaded;
	if (load(&loaded, GameChoice::isContra()) != LOAD_OK)
		return 0;
	const Int64 seconds = (nowUtc() - loaded.header.writtenUtc) / 10000000;
	return seconds >= 0 ? (Int)max((Int64)0, (Int64)(RETURN_ABSENT_TIME / 1000) - seconds) : 0;
}

Bool isOffered(UnicodeString *why)
{
	Loaded loaded;
	Bool forgetIt = FALSE;
	if (!check(&loaded, why, &forgetIt))
	{
		if (forgetIt)
			forget();
		return FALSE;
	}
	return TRUE;
}

static Bool startFromFile(UnicodeString *why, Bool *canRetry)
{
	if (canRetry)
		*canRetry = FALSE;
	Loaded loaded;
	Bool forgetIt = FALSE;
	if (!check(&loaded, why, &forgetIt))
	{
		if (forgetIt)
			forget();
		return FALSE;
	}
	const FileHeader &header = loaded.header;
	const MapMetaData *md = nullptr;

	// A match of a room: the copy must be in that room again, with the same number (the helper gives it back to the same
	// identity). The rooms screen enters the room first, see getRoomCode.
	if (header.roomCode[0] != 0)
	{
		if (!RoomLink::isInRoom() || RoomLink::getCode() != header.roomCode
				|| RoomLink::addressOf(RoomLink::getMyNumber()) != header.localIP)
		{
			MatchLog::event("return: the room of the match is not entered (number %d)", RoomLink::getMyNumber());
			if (why)
				*why = getText(TEXT_NO_ROOM);
			if (canRetry)
				*canRetry = TRUE;
			return FALSE;
		}
	}
	// The address of the match must be on this computer (loopback for test copies). Radmin or Hamachi may still be
	// connecting after a restart: say so and let the player try again, the file stays.
	else if ((header.localIP >> 24) != 127)
	{
		const UnsignedInt found = AdapterChoice::chooseForThisComputer(header.localIP);
		if (found != 0 && found != header.localIP)
		{
			MatchLog::event("return: the address of the match is not on this computer yet");
			if (why)
				*why = getText(TEXT_NO_ADDRESS);
			if (canRetry)
				*canRetry = TRUE;
			return FALSE;
		}
	}

	// the game info takes the address of this computer from TheLAN
	if (TheLAN == nullptr)
	{
		// started without the lobby (-rejoin)
		TheLAN = NEW LANAPI;
		TheLAN->SetLocalIP(header.localIP);
		TheLAN->init();
	}
	else if (TheLAN->GetLocalIP() != header.localIP)
	{
		if (why)
			*why = getText(TEXT_OTHER_ADDRESS);
		return FALSE;
	}

	LANGameInfo *game = NEW LANGameInfo;
	game->enterGame();
	if (!ParseAsciiStringToGameInfo(game, loaded.options) || game->getSeed() != header.seed || game->getMapCRC() != header.mapCRC)
	{
		delete game;
		forget();
		if (why)
			*why = getText(TEXT_DAMAGED);
		return FALSE;
	}
	md = TheMapCache ? TheMapCache->findMap(game->getMap()) : nullptr;
	if (md == nullptr || md->m_CRC != header.mapCRC || md->m_filesize != header.mapSize)
	{
		delete game;
		if (why)
			*why = getText(TEXT_NO_MAP);
		return FALSE;
	}
	GameSlot *own = game->getSlot(header.localSlot);
	if (own == nullptr || !own->isHuman() || own->getIP() != header.localIP)
	{
		delete game;
		forget();
		if (why)
			*why = getText(TEXT_DAMAGED);
		return FALSE;
	}
	// The names as the others know them (the options text may shorten them or lose letters).
	for (Int i = 0; i < MAX_SLOTS; ++i)
	{
		GameSlot *slot = game->getSlot(i);
		if (slot == nullptr || !slot->isHuman())
			continue;
		if (header.names[i][0] != 0)
			slot->setName(UnicodeString(header.names[i]));
		slot->setMapAvailability(TRUE);	// nothing to transfer: the others play on
	}
	TheLAN->RequestSetName(UnicodeString(header.names[header.localSlot]));

	memcpy(s_startToken, header.token, TOKEN_SIZE);
	s_starting = TRUE;
	MatchLog::event("return: the match is started from the return file, slot %d", (Int)header.localSlot);
	if (!TheLAN->startReturnMatch(game))
	{
		// OnGameStart backed out: it deleted the game info or made no network
		s_starting = FALSE;
		SecureZeroMemory(s_startToken, sizeof(s_startToken));
		MatchLog::event("return: the match could not be started from the return file");
		if (why)
			*why = getText(TEXT_DAMAGED);
		return FALSE;
	}
	return TRUE;
}

// The reason of a refused start goes into the match log too (the player sees it in a message box).
Bool start(UnicodeString *why, Bool *canRetry)
{
	UnicodeString reason;
	if (startFromFile(&reason, canRetry))
		return TRUE;
	static const char *const s_names[TEXT_COUNT] = { "button", "no file", "too old", "other build", "no map", "other address",
		"damaged", "not found", "refused", "question", "address not there yet", "room not entered" };
	Int id = -1;
	for (Int i = 0; i < TEXT_COUNT; ++i)
		if (reason.compare(getText((TextId)i)) == 0)
			id = i;
	MatchLog::event("return: not started from the return file: %s", id >= 0 ? s_names[id] : "other");
	if (why)
		*why = reason;
	return FALSE;
}

Bool getRoomCode(AsciiString *code)
{
	Loaded loaded;
	Bool forgetIt = FALSE;
	if (!check(&loaded, nullptr, &forgetIt) || loaded.header.roomCode[0] == 0)
		return FALSE;
	if (code)
		*code = loaded.header.roomCode;
	return TRUE;
}

Bool isStarting()
{
	return s_starting;
}

void stopStarting()
{
	s_starting = FALSE;
	SecureZeroMemory(s_startToken, sizeof(s_startToken));
}

const UnsignedByte *getStartToken()
{
	return s_starting ? s_startToken : nullptr;
}
}
