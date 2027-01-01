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

///////////////////////////////////////////////////////////////////////////////////////
// FILE: FileTransfer.cpp
// Author: Matthew D. Campbell, December 2002
// Description: File Transfer wrapper using TheNetwork
///////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "Common/CommonMaps.h"
#include "Common/FrameShots.h"
#include "Common/GameEngine.h"
#include "Common/GameState.h"
#include "Common/LocalFileSystem.h"
#include "Common/MatchLog.h"
#include "Common/MessageStream.h"
#include "GameClient/LoadScreen.h"
#include "GameClient/MapUtil.h"
#include "GameClient/Shell.h"
#include "GameLogic/GameLogic.h"
#include "GameNetwork/FileTransfer.h"
#include "GameNetwork/networkutil.h"

//-------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------

#if RTS_NETWORK_SIMULATION
// TheSuperHackers @test -lanTestNoMap: a copy without graphics goes through the loop as often as a real one draws.
Int TheTestMapDrawTime = 0;
#endif

// TheSuperHackers @feature DarBaala 31/12/2026 A map is sent as long as it moves. It used to have two minutes in all, which a big map
// needs on a slow line, and every computer counted its own two minutes, so one could give up while another started the match.
static const UnsignedInt STUCK_TIME = 60 * 1000;					// host: the percent of nobody moved for so long
static const UnsignedInt FILE_TIME_LIMIT = 10 * 60 * 1000;	// host: a file never takes longer
static const UnsignedInt HOST_LOST_TIME = 70 * 1000;			// others: nothing moved and the host did not decide. Longer than STUCK_TIME
static const UnsignedInt CANCEL_ANSWER_TIME = 5 * 1000;		// others: after Cancel the host has so long to answer
static const UnsignedInt STOP_FLUSH_TIME = 3 * 1000;			// host: so long for its decision to arrive
static const UnsignedInt LOG_PROGRESS_TIME = 10 * 1000;

static const char *const s_endNames[] =
{
	"done",
	"the host cancelled",
	"a player cancelled",
	"no progress",
	"a player refused the file",
	"the host is silent",
};
static_assert(ARRAY_SIZE(s_endNames) == MAP_TRANSFER_END_COUNT, "Incorrect array size");

static Bool isReceiver(Int slot)
{
	return TheGameInfo->getConstSlot(slot)->isHuman() && !TheGameInfo->getConstSlot(slot)->hasMap();
}

static AsciiString getTransferProgressText(const AsciiString &filename)
{
	AsciiString text;
	for (Int i = 1; i < MAX_SLOTS; ++i)
	{
		if (isReceiver(i))
		{
			const Int value = TheNetwork->getFileTransferProgress(i, filename);
			AsciiString player;
			if (value == FILE_PROGRESS_CANCELLED || value == FILE_PROGRESS_REFUSED)
				player.format("%splayer %d %s", text.isEmpty() ? "" : ", ", i + 1, value == FILE_PROGRESS_CANCELLED ? "cancelled" : "refused");
			else
				player.format("%splayer %d %d%%", text.isEmpty() ? "" : ", ", i + 1, value);
			text.concat(player);
		}
	}
	return text;
}

static Bool isLeavingGame()
{
	// The window was closed: that is a message which only the normal update of the game reads, after the whole map.
	if (TheMessageStream != nullptr && TheMessageStream->containsMessageOfType(GameMessage::MSG_META_DEMO_INSTANT_QUIT))
		return TRUE;
	return TheGameEngine->getQuitting() || (TheGameLogic != nullptr && TheGameLogic->isQuitToDesktopRequested());
}

/// Serves the network and the screen until all messages are confirmed, at most for this time.
static void flushMessages(MapTransferLoadScreen *ls, UnsignedInt limit)
{
	const UnsignedInt startTime = timeGetTime();
	do
	{
		ls->update(0);
	}
	while (timeGetTime() - startTime < limit && !TheNetwork->areAllQueuesEmpty());
}

static Bool doFileTransfer( AsciiString filename, MapTransferLoadScreen *ls, Int mask, Bool isMap, MapTransferResult &result )
{
	const Bool isHost = TheGameInfo->amIHost();
	const Int localSlot = TheGameInfo->getLocalSlotNum();
	const UnsignedInt startTime = timeGetTime();
	const AsciiString name = TheGameState->getMapLeafName(filename);
	result.fileName = name;
	ls->setFile(filename, isMap);

	UnsignedShort fileCommandID = 0;
	Bool sentFile = !isHost;
	if (isHost)
	{
		Int size = 0;
		char commonName[_MAX_PATH];
		File *file = TheLocalFileSystem->openFile(CommonMaps::findFile(filename.str(), commonName));
		if (file != nullptr)
		{
			size = file->size();
			file->close();
		}
		MatchLog::event("map transfer: '%s' starts, %d bytes to send, players without the map %02X", name.str(), size, mask);
		// the others need a moment to come here as well
		while (timeGetTime() - startTime < 500)
			ls->update(0);
		fileCommandID = TheNetwork->sendFileAnnounce(filename, mask);
	}
	else
	{
		MatchLog::event("map transfer: '%s' starts, players without the map %02X", name.str(), mask);
	}

	UnsignedInt moveTime = timeGetTime();
	UnsignedInt logTime = startTime;
	// a Cancel that came too late for the file before still counts
	UnsignedInt cancelTime = result.isLocalCancel ? startTime : 0;
	Bool isCancelSent = FALSE;
	Int lastSum = -1;
	MapTransferEnd end = MAP_TRANSFER_DONE;
	Int endSlot = 0;

	for (;;)
	{
		if (!sentFile && TheNetwork->areAllQueuesEmpty())
		{
			TheNetwork->sendFile(filename, mask, fileCommandID);
			sentFile = TRUE;
		}

		// the progress of each player
		const UnsignedInt now = timeGetTime();
		Int percent = 100;
		Int sum = 0;
		Int slowest = 0;
		Int asker = 0;
		Int answer = 0;
		for (Int i = 1; i < MAX_SLOTS; ++i)
		{
			if (!TheGameInfo->getConstSlot(i)->isHuman())
				continue;
			const Int value = TheNetwork->getFileTransferProgress(i, filename);
			if ((value == FILE_PROGRESS_CANCELLED || value == FILE_PROGRESS_REFUSED) && answer == 0)
			{
				answer = value;
				asker = i;
			}
			if (!isReceiver(i))
				continue;
			const Int shown = min(value, 100);
			ls->setProgress(i, value > 100 ? 0 : shown);
			sum += shown;
			if (slowest == 0 || shown < percent)
			{
				percent = shown;
				slowest = i;
			}
		}
		if (sum != lastSum)
		{
			lastSum = sum;
			moveTime = now;
		}
		if (now - logTime >= LOG_PROGRESS_TIME)
		{
			logTime = now;
			MatchLog::event("map transfer: '%s' after %u s: %s", name.str(), (now - startTime) / 1000, getTransferProgressText(filename).str());
		}

		const Bool isLeaving = isLeavingGame();
		if (cancelTime == 0 && (isLeaving || ls->isCancelClicked()))
		{
			cancelTime = now;
			result.isLocalCancel = TRUE;
			ls->setCancelling();
			MatchLog::event("map transfer: this player %s", isLeaving ? "closes the game" : "pressed Cancel");
		}

		if (isHost)
		{
			endSlot = 0;
			if (cancelTime != 0 || fileCommandID == 0)
				end = MAP_TRANSFER_HOST_CANCELLED;
			else if (answer != 0)
			{
				end = answer == FILE_PROGRESS_CANCELLED ? MAP_TRANSFER_PLAYER_CANCELLED : MAP_TRANSFER_REFUSED;
				endSlot = asker;
			}
			else if (percent >= 100)
			{
				TheNetwork->sendFileProgress(filename, FILE_PROGRESS_GO);
				break;
			}
			else if (now - moveTime > STUCK_TIME || now - startTime > FILE_TIME_LIMIT)
			{
				end = MAP_TRANSFER_NOT_RECEIVED;
				endSlot = slowest;
			}
			if (end != MAP_TRANSFER_DONE)
			{
				TheNetwork->dropFileChunks();
				TheNetwork->sendFileProgress(filename, FILE_PROGRESS_STOP + 10 * end + endSlot);
				flushMessages(ls, isLeaving ? 500 : STOP_FLUSH_TIME);
				break;
			}
		}
		else
		{
			const Int decision = TheNetwork->getFileTransferProgress(0, filename);
			if (decision >= FILE_PROGRESS_STOP)
			{
				end = (MapTransferEnd)clamp((Int)MAP_TRANSFER_HOST_CANCELLED, (decision - FILE_PROGRESS_STOP) / 10, (Int)MAP_TRANSFER_REFUSED);
				endSlot = clamp(0, (decision - FILE_PROGRESS_STOP) % 10, MAX_SLOTS - 1);
				flushMessages(ls, 300);
				break;
			}
			if (decision == FILE_PROGRESS_GO)
			{
				// the host was faster than the Cancel of this player: with the map itself the match starts
				if (isMap)
					result.isLocalCancel = FALSE;
				break;
			}
			if (cancelTime != 0 && !isCancelSent)
				isCancelSent = TheNetwork->sendFileProgress(filename, FILE_PROGRESS_CANCELLED);
			if (isLeaving || (cancelTime != 0 && now - cancelTime > CANCEL_ANSWER_TIME))
			{
				end = MAP_TRANSFER_PLAYER_CANCELLED;
				endSlot = localSlot;
				flushMessages(ls, 500);
				break;
			}
			if (now - moveTime > HOST_LOST_TIME || now - startTime > FILE_TIME_LIMIT + HOST_LOST_TIME - STUCK_TIME)
			{
				end = MAP_TRANSFER_HOST_LOST;
				break;
			}
		}

		ls->update(percent);
#if RTS_NETWORK_SIMULATION
		if (TheTestMapDrawTime > 0)
			Sleep(TheTestMapDrawTime);
#endif
	}

	result.end = end;
	result.slot = endSlot;
	MatchLog::event("map transfer: '%s' %s%s after %u ms: %s", name.str(), end == MAP_TRANSFER_DONE ? "" : "GIVEN UP, ", s_endNames[end],
		timeGetTime() - startTime, getTransferProgressText(filename).str());
	return end == MAP_TRANSFER_DONE;
}

//-------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------

AsciiString GetBasePathFromPath( AsciiString path )
{
	const char *s = getLastPathSeparator(path.str());
	if (s)
	{
		return AsciiString(path.str(), s - path.str());
	}
	return AsciiString::TheEmptyString;
}

AsciiString GetBaseFileFromFile( AsciiString fname )
{
	const char *s = getExtension(fname.str());
	if (s)
	{
		return AsciiString(fname.str(), s - fname.str());
	}
	return AsciiString::TheEmptyString;
}

AsciiString GetPreviewFromMap( AsciiString path )
{
	AsciiString fname = GetBaseFileFromFile(getFileName(path.str()));
	AsciiString base = GetBasePathFromPath(path);

	AsciiString out;
	out.format("%s\\%s.tga", base.str(), fname.str());
	return out;
}

AsciiString GetINIFromMap( AsciiString path )
{
	AsciiString base = GetBasePathFromPath(path);

	AsciiString out;
	out.format("%s\\map.ini", base.str());
	return out;
}

AsciiString GetStrFileFromMap( AsciiString path )
{
	AsciiString base = GetBasePathFromPath(path);

	AsciiString out;
	out.format("%s\\map.str", base.str());
	return out;
}

AsciiString GetSoloINIFromMap( AsciiString path )
{
	AsciiString base = GetBasePathFromPath(path);

	AsciiString out;
	out.format("%s\\solo.ini", base.str());
	return out;
}

AsciiString GetAssetUsageFromMap( AsciiString path )
{
	AsciiString base = GetBasePathFromPath(path);

	AsciiString out;
	out.format("%s\\assetusage.txt", base.str());
	return out;
}

AsciiString GetReadmeFromMap( AsciiString path )
{
	AsciiString base = GetBasePathFromPath(path);

	AsciiString out;
	out.format("%s\\readme.txt", base.str());
	return out;
}

//-------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------

// TheSuperHackers @bugfix DarBaala 01/01/2027 The player had another map in a folder of this name. Its map.ini stayed beside the new map when
// the host has none, so this player alone played with these rules.
static void putAwayOldFile(const AsciiString &path, Bool isSent)
{
	if (isSent || !TheLocalFileSystem->doesFileExist(path.str()))
		return;
	AsciiString oldPath = path;
	oldPath.concat(".old");
	const Bool isMoved = MoveFileExA(path.str(), oldPath.str(), MOVEFILE_REPLACE_EXISTING);
	TheFileSystem->forgetFile(path.str());
	MatchLog::event("map transfer: '%s' of an older map %s", TheGameState->getMapLeafName(path).str(), isMoved ? "is put away" : "could not be put away");
}

Bool DoAnyMapTransfers(GameInfo *game, MapTransferResult *result)
{
	TheGameInfo = game;
	Int mask = 0;
	for (Int i = 1; i < MAX_SLOTS; ++i)
	{
		if (isReceiver(i))
		{
			DEBUG_LOG(("Adding player %d to transfer mask", i));
			mask |= (1<<i);
		}
	}
	if (!mask)
		return TRUE;

	MapTransferResult ownResult;
	if (result == nullptr)
		result = &ownResult;

	TheShell->hideShell();
	MapTransferLoadScreen *ls = NEW MapTransferLoadScreen;
	ls->init(TheGameInfo);
	// TheSuperHackers @tweak DarBaala 31/12/2026 The paced sending made for the return of a player also carries the map.
	TheNetwork->setFileTransferMode(TRUE);

	const AsciiString map = game->getMap();
	const Int contents = TheGameInfo->getMapContentsMask();
	Bool ok = TRUE;
	if (contents & 2)
		ok = doFileTransfer(GetPreviewFromMap(map), ls, mask, FALSE, *result);
	if (ok && (contents & 4))
		ok = doFileTransfer(GetINIFromMap(map), ls, mask, FALSE, *result);
	if (ok && (contents & 8))
		ok = doFileTransfer(GetStrFileFromMap(map), ls, mask, FALSE, *result);
	if (ok && (contents & 16))
		ok = doFileTransfer(GetSoloINIFromMap(map), ls, mask, FALSE, *result);
	if (ok && (contents & 32))
		ok = doFileTransfer(GetAssetUsageFromMap(map), ls, mask, FALSE, *result);
	if (ok && (contents & 64))
		ok = doFileTransfer(GetReadmeFromMap(map), ls, mask, FALSE, *result);
	if (ok)
		ok = doFileTransfer(map, ls, mask, TRUE, *result);
	if (ok && WouldMapTransfer(map) && (mask & (1 << game->getLocalSlotNum())))
	{
		putAwayOldFile(GetINIFromMap(map), (contents & 4) != 0);
		putAwayOldFile(GetStrFileFromMap(map), (contents & 8) != 0);
		putAwayOldFile(GetSoloINIFromMap(map), (contents & 16) != 0);
	}

	TheNetwork->setFileTransferMode(FALSE);
	delete ls;
	ls = nullptr;
	return ok;
}
