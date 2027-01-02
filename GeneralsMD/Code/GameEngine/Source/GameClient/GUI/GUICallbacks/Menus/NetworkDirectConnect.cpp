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
// FILE: NetworkDirectConnect.cpp
// Author: Bryan Cleveland, November 2001
// Description: Lan Lobby Menu
///////////////////////////////////////////////////////////////////////////////////////

// INCLUDES ///////////////////////////////////////////////////////////////////////////////////////
#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "gamespy/peer/peer.h"

#include "Common/QuotedPrintable.h"
#include "Common/OptionPreferences.h"
#include "GameClient/MenuStyle.h"
#include "GameClient/AnimateWindowManager.h"
#include "GameClient/WindowLayout.h"
#include "GameClient/Gadget.h"
#include "GameClient/GameText.h"
#include "GameClient/MenuText.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/GadgetComboBox.h"
#include "GameClient/GadgetTextEntry.h"
#include "GameClient/GadgetStaticText.h"
#include "GameClient/Shell.h"
#include "GameClient/GameWindowTransitions.h"

#include "GameNetwork/IPEnumeration.h"
#include "GameNetwork/LANAPI.h"
#include "GameNetwork/LANAPICallbacks.h"
#include "GameNetwork/MatchReturn.h"
#include "GameNetwork/NetworkInterface.h"
#include "Common/FrameShots.h"
#include "Common/GameChoice.h"
#include "GameClient/ClientInstance.h"
#include "GameNetwork/RoomLink.h"
#include "GameClient/GadgetListBox.h"
#include "GameClient/MapUtil.h"
#include "GameClient/GadgetPushButton.h"
#include "GameClient/MessageBox.h"
#include "Common/MatchLog.h"

#include <vector>


// window ids ------------------------------------------------------------------------------

// Window Pointers ------------------------------------------------------------------------

// PRIVATE DATA ///////////////////////////////////////////////////////////////////////////////////

extern Bool LANbuttonPushed;
extern Bool LANisShuttingDown;

static Bool isShuttingDown = false;
static Bool buttonPushed = false;

static NameKeyType buttonBackID = NAMEKEY_INVALID;
static NameKeyType buttonHostID = NAMEKEY_INVALID;
static NameKeyType buttonJoinID = NAMEKEY_INVALID;
static NameKeyType editPlayerNameID = NAMEKEY_INVALID;
static NameKeyType comboboxRemoteIPID = NAMEKEY_INVALID;
static NameKeyType staticLocalIPID = NAMEKEY_INVALID;

static GameWindow *buttonBack = nullptr;
static GameWindow *buttonHost = nullptr;
static GameWindow *buttonJoin = nullptr;
static GameWindow *editPlayerName = nullptr;
static GameWindow *comboboxRemoteIP = nullptr;
static GameWindow *staticLocalIP = nullptr;

void PopulateRemoteIPComboBox()
{
	LANPreferences userprefs;
	GadgetComboBoxReset(comboboxRemoteIP);

	Int numRemoteIPs = userprefs.getNumRemoteIPs();
	Color white = GameMakeColor(255,255,255,255);

	for (Int i = 0; i < numRemoteIPs; ++i)
	{
		UnicodeString entry;
		entry = userprefs.getRemoteIPEntry(i);
		GadgetComboBoxAddEntry(comboboxRemoteIP, entry, white);
	}

	if (numRemoteIPs > 0)
	{
		GadgetComboBoxSetSelectedPos(comboboxRemoteIP, 0, TRUE);
	}
	userprefs.write();
}

void UpdateRemoteIPList()
{
	Int n1[4], n2[4];
	LANPreferences prefs;
	Int numEntries = GadgetComboBoxGetLength(comboboxRemoteIP);
	Int currentSelection = -1;
	GadgetComboBoxGetSelectedPos(comboboxRemoteIP, &currentSelection);
	UnicodeString unisel = GadgetComboBoxGetText(comboboxRemoteIP);
	AsciiString sel;
	sel.translate(unisel);

//	UnicodeString newEntry = prefs.getRemoteIPEntry(0);
	UnicodeString newEntry = unisel;
	UnicodeString newIP;
	newEntry.nextToken(&newIP, L":");
	Int numFields = swscanf(newIP.str(), L"%d.%d.%d.%d", &(n1[0]), &(n1[1]), &(n1[2]), &(n1[3]));

	if (numFields != 4) {
		// this is not a properly formatted IP, don't change a thing.
		return;
	}

	prefs["RemoteIP0"] = sel;

	Int currentINIEntry = 1;

	for (Int i = 0; i < numEntries; ++i)
	{
		if (i != currentSelection)
		{
			GadgetComboBoxSetSelectedPos(comboboxRemoteIP, i, FALSE);
			UnicodeString uni;
			uni = GadgetComboBoxGetText(comboboxRemoteIP);
			AsciiString ascii;
			ascii.translate(uni);

			// prevent more than one copy of an IP address from being put in the list.
			if (currentSelection == -1)
			{
				UnicodeString oldEntry = uni;
				UnicodeString oldIP;
				oldEntry.nextToken(&oldIP, L":");

				swscanf(oldIP.str(), L"%d.%d.%d.%d", &(n2[0]), &(n2[1]), &(n2[2]), &(n2[3]));

				Bool isEqual = TRUE;
				for (Int i = 0; (i < 4) && (isEqual == TRUE); ++i) {
					if (n1[i] != n2[i]) {
						isEqual = FALSE;
					}
				}
				// check to see if this is a duplicate or if this is not a properly formatted IP address.
				if (isEqual == TRUE)
				{
					--numEntries;
					continue;
				}
			}
			AsciiString temp;
			temp.format("RemoteIP%d", currentINIEntry);
			++currentINIEntry;
			prefs[temp.str()] = ascii;
		}
	}

	if (currentSelection == -1)
	{
		++numEntries;
	}

	AsciiString numRemoteIPs;
	numRemoteIPs.format("%d", numEntries);

	prefs["NumRemoteIPs"] = numRemoteIPs;

	prefs.write();
}

void HostDirectConnectGame()
{
	// Init LAN API Singleton
	DEBUG_ASSERTCRASH(TheLAN != nullptr, ("TheLAN is null!"));
	if (!TheLAN)
	{
		TheLAN = NEW LANAPI();
	}

	UnsignedInt localIP = TheLAN->GetLocalIP();
	UnicodeString localIPString;
	localIPString.format(L"%d.%d.%d.%d", PRINTF_IP_AS_4_INTS(localIP));

	UnicodeString name;
	name = GadgetTextEntryGetText(editPlayerName);

	LANPreferences prefs;
	prefs["UserName"] = UnicodeStringToQuotedPrintable(name);
	prefs.write();

	name.truncateTo(g_lanPlayerNameLength);
	TheLAN->RequestSetName(name);
	TheLAN->RequestGameCreate(localIPString, TRUE);
}

static Bool s_addressWrong = FALSE;	///< the player asked to join without a whole address: a line below the field says so
static UnicodeString s_wrongAddress;	///< what stood in the field then, the line goes with the next letter

/// The address at the start of the field, a name in brackets or a port may follow. 0: it is not a whole address.
static UnsignedInt readAddress(const UnicodeString &text)
{
	Int part[4] = { 0, 0, 0, 0 };
	Int length = 0;
	if (swscanf(text.str(), L"%d.%d.%d.%d%n", &part[0], &part[1], &part[2], &part[3], &length) != 4)
		return 0;
	for (Int i = 0; i < 4; ++i)
	{
		if (part[i] < 0 || part[i] > 255)
			return 0;
	}
	const WideChar *rest = text.str() + length;
	while (iswspace(*rest))
		++rest;
	if (part[0] == 0 || (*rest != 0 && *rest != L'(' && *rest != L':'))
		return 0;
	return ((UnsignedInt)part[0] << 24) | (part[1] << 16) | (part[2] << 8) | part[3];
}

void JoinDirectConnectGame()
{
	// TheSuperHackers @fix DarBaala 28/12/2026 Without a whole address the game asked a random one and waited for its answer.
	const UnsignedInt ipaddress = readAddress(GadgetComboBoxGetText(comboboxRemoteIP));
	s_addressWrong = ipaddress == 0;
	if (s_addressWrong)
	{
		s_wrongAddress = GadgetComboBoxGetText(comboboxRemoteIP);
		if (!MenuStyle::isActive())
			MessageBoxOk(UnicodeString(MenuText::get(MenuText::DIRECT_TITLE)), UnicodeString(MenuText::get(MenuText::DIRECT_ADDRESS_WRONG)), nullptr);
		return;
	}

	// Init LAN API Singleton

	if (!TheLAN)
	{
		TheLAN = NEW LANAPI();
	}

	DEBUG_LOG(("JoinDirectConnectGame - joining at %d.%d.%d.%d", PRINTF_IP_AS_4_INTS(ipaddress)));

	UnicodeString name;
	name = GadgetTextEntryGetText(editPlayerName);

	LANPreferences prefs;
	prefs["UserName"] = UnicodeStringToQuotedPrintable(name);
	prefs.write();

	UpdateRemoteIPList();
	PopulateRemoteIPComboBox();

	name.truncateTo(g_lanPlayerNameLength);
	TheLAN->RequestSetName(name);

	TheLAN->RequestGameJoinDirectConnect(ipaddress);
}

//-------------------------------------------------------------------------------------------------
// TheSuperHackers @feature DarBaala 26/12/2026 The rooms screen (NMTEG rooms) is this screen in another mode: the name of the
// player, "create room", a field for the code of a room and "join", a line with the state of the link to the helper. In a room
// the owner (number 1 at first) creates the usual LAN game on 10.77.0.<number>, the others join it by themselves with a direct
// connect; then the usual LAN game options screen follows. The .big files stay as they are.
//-------------------------------------------------------------------------------------------------
static Bool s_roomsMode = FALSE;
static Bool s_roomsLanStarted = FALSE;		///< TheLAN was made for the room
static Bool s_roomsCodeShown = FALSE;			///< the owner got the line with the code in the options screen
static UnsignedInt s_roomsNextJoin = 0;
static UnsignedInt s_roomsShownChange = 0xFFFFFFFF;
static UnsignedInt s_roomsMatchCount = 0;
static UnicodeString s_roomsShownError;
static AsciiString s_roomsReturnCode;			///< return into a match of a room: this room first, then the return file
static Bool s_roomsReturnJoinAsked = FALSE;
static Bool s_roomsLanAsGuest = FALSE;		///< the LAN of the room was started to ask the owner for its game
static Bool s_roomsAfterMatch = FALSE;		///< a match of this room is over (for the host maybe not yet) and the room goes on
static Bool s_roomsGameFull = FALSE;			///< the game of a closed room has no free place now, the host can change that
static Int s_roomsRefusal = -1;						///< the last reason why the host did not let this player into its game, for the log
static UnsignedInt s_roomsUnknownSince = 0;	///< since when the host lets this player into games it does not know, 0: it does not
static UnsignedInt s_roomsUnknownLast = 0;
static Int s_roomsGuestOf = 0;						///< the number of the owner whose game this player is in as a guest
static Bool s_roomsBackPressed = FALSE;		///< the player pressed Back in the game options screen
static UnsignedInt s_roomsOutsideSince[RoomLink::MAX_NUMBER + 1];	///< since when this player is in the room but not in the game of this host, 0: it is
static UnsignedInt s_roomsJoinCount[RoomLink::MAX_NUMBER + 1];
static UnicodeString s_roomsNames[RoomLink::MAX_NUMBER + 1];	///< as it was called in the game
static UnsignedInt s_roomsToldOutside = 0;	///< a bit for each player the host was told about
static UnsignedInt s_roomsLoggedPlaces = 0;
static UnsignedInt s_roomsHostGoneTime = 0;	///< since when the room has another owner than the game this player is in, 0: it has not

// TheSuperHackers @feature DarBaala 29/12/2026 Open rooms: everybody sees them in the list on the right and joins with one click.
// Only the new look has the list and the choice; without it the screen makes code rooms as before.
static GameWindow *buttonRoomByCode = nullptr;
static GameWindow *buttonRoomForAll = nullptr;
static GameWindow *entryRoomTitle = nullptr;
static GameWindow *listboxRooms = nullptr;
static GameWindow *buttonRoomsRefresh = nullptr;
static GameWindow *buttonRoomHere = nullptr;		///< in the empty list: makes an open room at once
static Bool s_openRoomChosen = FALSE;			///< the next room is an open one
static UnicodeString s_openRoomTitle;			///< of the room of this player
static UnicodeString s_openRoomName;			///< the name in the open room, maybe with a number because another player has the same
static Int s_openRoomNameTries = 0;
static UnsignedInt s_listShownChange = 0xFFFFFFFF;
static UnsignedInt s_listNext = 0;				///< when the list is asked for again
static Bool s_listEmpty = FALSE;					///< the last answer came and had no room of this version
static UnsignedInt s_listFilledTime = 0;	///< a click just after the lines changed could mean another room
static UnicodeString s_listNote;					///< why the last click did not join
static std::vector<RoomLink::OpenRoom> s_shownRooms;
static const UnsignedInt LIST_INTERVAL = 10 * 1000;	// Epic allows 30 searches per minute for each player
static const UnsignedInt LIST_CLICK_PAUSE = 400;
static void updateOpenRooms();
static void updateRoomHere();
static void placeRoomControls();

void NetworkDirectConnectNoteBackPressed()
{
	s_roomsBackPressed = TRUE;
}

void NetworkDirectConnectSetRoomsMode(Bool on, const AsciiString &returnCode)
{
	s_roomsMode = on;
	s_roomsReturnCode = returnCode;
	s_roomsReturnJoinAsked = FALSE;
}

static Bool copyToClipboard(const UnicodeString &text)
{
	// test copies (-lanTest) leave the clipboard of the PC alone: it belongs to the person at the PC. Instead the code goes to
	// roomcode.txt in their user data folder, for the test script that starts the copy which joins.
	if (FrameShots::getLanTestSlot() >= 0)
	{
		AsciiString path = TheGlobalData->getPath_UserData();
		path.concat("roomcode.txt");
		AsciiString ascii;
		ascii.translate(text);
		FILE *f = fopen(path.str(), "w");
		if (f != nullptr)
		{
			fputs(ascii.str(), f);
			fclose(f);
		}
		return TRUE;
	}
	if (!OpenClipboard(nullptr))
		return FALSE;
	EmptyClipboard();
	const size_t bytes = (text.getLength() + 1) * sizeof(WCHAR);
	HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
	Bool ok = FALSE;
	if (memory != nullptr)
	{
		void *data = GlobalLock(memory);
		if (data != nullptr)
		{
			memcpy(data, text.str(), bytes);
			GlobalUnlock(memory);
			ok = SetClipboardData(CF_UNICODETEXT, memory) != nullptr;
		}
		if (!ok)
			GlobalFree(memory);
	}
	CloseClipboard();
	return ok;
}

/// The button beside the code in the match setup.
Bool NetworkDirectConnectCopyCode()
{
	UnicodeString code;
	code.translate(RoomLink::getCode());
	return !code.isEmpty() && copyToClipboard(code);
}

static UnicodeString roomsPlayerName()
{
	UnicodeString name = GadgetTextEntryGetText(editPlayerName);
	if (name.isEmpty())
		name = TheGameText->fetch("GUI:Player");
	LANPreferences prefs;
	prefs["UserName"] = UnicodeStringToQuotedPrintable(name);
	prefs.write();
	name.truncateTo(g_lanPlayerNameLength);
	return name;
}

/// "Player 47": friends and strangers who never typed a name do not all have the same one.
static UnicodeString getNumberedName()
{
	UnicodeString name;
	name.format(MenuText::get(MenuText::OPEN_ROOM_PLAYER), (Int)(10 + timeGetTime() / 7 % 90));
	return name;
}

/// The game offers the name of the PC as the name of the player. Strangers must not see it, so an open room gets another one.
static void hidePCName()
{
	WideChar pc[MAX_COMPUTERNAME_LENGTH + 1];
	DWORD length = ARRAY_SIZE(pc);
	UnicodeString name = GadgetTextEntryGetText(editPlayerName);
	name.trim();
	if (name.isEmpty() || (GetComputerNameW(pc, &length) && name.compareNoCase(pc) == 0))
		GadgetTextEntrySetText(editPlayerName, getNumberedName());
}

/// The owner did not let this player into its game. FALSE: the usual message. roomsUpdate asks again every two seconds, so whatever
/// lasts for a while must not open a window: the player could never close the last one.
Bool NetworkDirectConnectJoinRefused(Int reason)
{
	if (!s_roomsMode)
		return FALSE;
	if (reason == LANAPIInterface::RET_BUSY || reason == LANAPIInterface::RET_CRC_MISMATCH)
		return FALSE;
	// TheSuperHackers @bugfix DarBaala 01/01/2027 The host made its next game between the two messages of a join: this player asked for
	// the game of the last match and was let into the new one, which it had not heard of. That is no refusal, and leaving the room made
	// the host throw the player out. Asked again, the host tells its new game first and gives the same place back.
	if (reason == LANAPIInterface::RET_UNKNOWN)
	{
		const UnsignedInt UNKNOWN_LIMIT = 15 * 1000;
		const UnsignedInt UNKNOWN_PAUSE = 6 * 1000;	// longer than a try takes: a new case
		const UnsignedInt now = timeGetTime();
		if (s_roomsUnknownSince == 0 || now - s_roomsUnknownLast > UNKNOWN_PAUSE)
			s_roomsUnknownSince = max(now, 1u);
		s_roomsUnknownLast = now;
		if (now - s_roomsUnknownSince < UNKNOWN_LIMIT)
		{
			MatchLog::event("rooms: the host has a new game, it is asked for again");
			s_roomsNextJoin = now + 250;
			return TRUE;
		}
	}
	if (reason != s_roomsRefusal)
	{
		s_roomsRefusal = reason;
		MatchLog::event("rooms: the host does not let this player in yet, reason %d", reason);
	}
	// TheSuperHackers @bugfix DarBaala 01/01/2027 The owner still plays or looks at the results of the match: the line of the screen says
	// so until the next game is there. This also holds for a player who left the room and came back with the code.
	const Bool isOpen = RoomLink::isOpen();
	s_roomsGameFull = !isOpen && reason == LANAPIInterface::RET_GAME_FULL;
	if ((s_roomsAfterMatch || !isOpen) && (reason == LANAPIInterface::RET_GAME_STARTED || reason == LANAPIInterface::RET_GAME_GONE))
	{
		s_roomsAfterMatch = TRUE;
		return TRUE;
	}
	if (s_roomsGameFull)
		return TRUE;
	if (reason == LANAPIInterface::RET_DUPLICATE_NAME && s_openRoomNameTries < 6 && TheLAN != nullptr)
	{
		// the next try of roomsUpdate goes with another name
		++s_openRoomNameTries;
		UnicodeString name = roomsPlayerName();
		UnicodeString number;
		number.format(L" %d", s_openRoomNameTries + 1);
		name.truncateTo(g_lanPlayerNameLength - number.getLength());
		name.concat(number);
		s_openRoomName = name;
		TheLAN->RequestSetName(name);
		MatchLog::event("rooms: the name is taken in the room, trying number %d", s_openRoomNameTries + 1);
		return TRUE;
	}
	// full, started or gone: out of the room, so that the player can choose another one
	MatchLog::event("rooms: the room did not take this player (%d)", reason);
	RoomLink::leave();
	const MenuText::Id text = reason == LANAPIInterface::RET_GAME_FULL ? MenuText::OPEN_ROOM_IS_FULL
		: reason == LANAPIInterface::RET_GAME_STARTED ? MenuText::ROOM_ERROR_LOCKED : MenuText::ROOM_CLOSED;
	MessageBoxOk(UnicodeString(MenuText::get(MenuText::FRIENDS)), UnicodeString(MenuText::get(text)), nullptr);
	return TRUE;
}

static void roomsDeleteLan()
{
	s_roomsHostGoneTime = 0;
	s_roomsGameFull = FALSE;
	s_roomsRefusal = -1;
	s_roomsUnknownSince = 0;
	for (Int n = 0; n <= RoomLink::MAX_NUMBER; ++n)
		s_roomsOutsideSince[n] = 0;
	s_roomsToldOutside = s_roomsLoggedPlaces = 0;
	delete TheLAN;
	TheLAN = nullptr;
	s_roomsLanStarted = FALSE;
	s_roomsCodeShown = FALSE;
}

static UnicodeString roomsStatusText()
{
	const Int owner = RoomLink::getOwnerNumber();
	const RoomLink::PeerState link = RoomLink::getPeerState(owner);
	if ((!s_roomsAfterMatch && !s_roomsGameFull) || !RoomLink::isInRoom() || owner == RoomLink::getMyNumber() || (TheLAN != nullptr && TheLAN->GetMyGame() != nullptr)
			|| (link != RoomLink::PEER_DIRECT && link != RoomLink::PEER_RELAY))
		return RoomLink::getStatusText();
	if (s_roomsGameFull)
		return UnicodeString(MenuText::get(MenuText::ROOM_ERROR_FULL));
	UnicodeString code, text;
	code.translate(RoomLink::getCode());
	text.format(MenuText::get(MenuText::ROOM_NEXT_GAME), code.str());
	return text;
}

static void roomsShowState()
{
	const RoomLink::State state = RoomLink::getState();
	GadgetStaticTextSetText(staticLocalIP, roomsStatusText());
	const Bool ready = state == RoomLink::STATE_READY || state == RoomLink::STATE_STARTING;
	if (buttonHost)
		buttonHost->winEnable(ready && s_roomsReturnCode.isEmpty());
	if (buttonJoin)
		buttonJoin->winEnable(ready && s_roomsReturnCode.isEmpty());
	GameWindow *const controls[] = { buttonRoomByCode, buttonRoomForAll, entryRoomTitle };
	for (GameWindow *control : controls)
	{
		if (control != nullptr)
			control->winEnable(ready && s_roomsReturnCode.isEmpty());
	}

	// a new error once in a message box: the line on the screen is too short for most of them
	// (never over a running match: the room is entered again by itself, and the match does not need the lobby)
	if (TheNetwork != nullptr)
		return;
	const UnicodeString error = RoomLink::getErrorText();
	if (!error.isEmpty() && error.compare(s_roomsShownError) != 0)
	{
		GameWindow *box = MessageBoxOk(UnicodeString(MenuText::get(MenuText::FRIENDS)), error, nullptr);
		GameWindow *ok = box ? TheWindowManager->winGetWindowFromId(box, TheNameKeyGenerator->nameToKey("MessageBox.wnd:ButtonOk")) : nullptr;
		if (ok != nullptr)
		{
			Int x = 0, y = 0, w = 0, h = 0;
			ok->winGetScreenPosition(&x, &y);
			ok->winGetSize(&w, &h);
			MatchLog::event("ui: rooms message OK at %d,%d size %d,%d", x, y, w, h);
		}
	}
	s_roomsShownError = error;
}

/// The owner of an open room: what the list of the other players shows.
static void tellOpenRoom()
{
	const LANGameInfo *game = TheLAN->GetMyGame();
	// after a match the old game stays until the owner leaves the results
	if (!RoomLink::isOpen() || game == nullptr || game->isGameInProgress() || TheNetwork != nullptr)
		return;
	Int players = 0, places = 0, observers = 0;
	for (Int i = 0; i < MAX_SLOTS; ++i)
	{
		const GameSlot *slot = game->getConstSlot(i);
		observers += slot->isOccupied() && slot->getPlayerTemplate() == PLAYERTEMPLATE_OBSERVER ? 1 : 0;
		players += slot->isOccupied() ? 1 : 0;
		places += slot->isOccupied() || slot->isOpen() ? 1 : 0;
	}
	// more lines can be open than the map has places; who only watches takes none of them
	const MapMetaData *map = TheMapCache->findMap(game->getMap());
	if (map != nullptr)
		places = max(players, min(places, map->m_numPlayers + observers));
	RoomLink::setInfo(players, places, map != nullptr ? map->m_CRC : 0, map != nullptr ? map->m_displayName : UnicodeString::TheEmptyString,
		TheLAN->GetMyName(), s_openRoomTitle);
}

/// As host in the setup screen: the members of the room and the lines of the game should be the same players. A room holds
/// eight, so a member without a line keeps a new player out although a line is open.
static void watchPlaces(LANGameInfo *game)
{
	const UnsignedInt TELL_TIME = 8 * 1000;	// most come into the game at once
	const UnsignedInt now = max(timeGetTime(), 1u);

	UnsignedInt inGame = 1u << RoomLink::getMyNumber();
	Int open = 0, closed = 0, computers = 0;
	for (Int i = 0; i < MAX_SLOTS; ++i)
	{
		const GameSlot *slot = game->getConstSlot(i);
		open += slot->isOpen() ? 1 : 0;
		closed += slot->getState() == SLOT_CLOSED ? 1 : 0;
		computers += slot->isAI() ? 1 : 0;
		const Int number = slot->isHuman() ? RoomLink::numberOf(slot->getIP()) : 0;
		if (number != 0)
		{
			inGame |= 1u << number;
			s_roomsNames[number] = slot->getName();
		}
	}
	UnsignedInt members = 1u << RoomLink::getMyNumber(), noLink = 0;
	for (Int n = 1; n <= RoomLink::MAX_NUMBER; ++n)
	{
		const RoomLink::PeerState state = RoomLink::getPeerState(n);
		const Bool isMember = n != RoomLink::getMyNumber() && state != RoomLink::PEER_NONE && state != RoomLink::PEER_LEFT;
		if (isMember)
			members |= 1u << n;
		if (!isMember || s_roomsJoinCount[n] != RoomLink::getJoinCount(n))
		{
			// somebody else has the number from now on
			s_roomsJoinCount[n] = RoomLink::getJoinCount(n);
			s_roomsOutsideSince[n] = 0;
			s_roomsNames[n].clear();
		}
		const Bool isOutside = isMember && (inGame & (1u << n)) == 0;
		if (!isOutside)
			s_roomsOutsideSince[n] = 0;
		else if (s_roomsOutsideSince[n] == 0)
			s_roomsOutsideSince[n] = now;
		if (isOutside && state != RoomLink::PEER_DIRECT && state != RoomLink::PEER_RELAY)
			noLink |= 1u << n;
	}
	Int memberCount = 0;
	UnsignedInt outside = 0;
	for (Int n = 1; n <= RoomLink::MAX_NUMBER; ++n)
	{
		memberCount += (members & (1u << n)) != 0 ? 1 : 0;
		if (s_roomsOutsideSince[n] != 0 && now - s_roomsOutsideSince[n] >= TELL_TIME)
			outside |= 1u << n;
	}
	// for the log: whenever the two counts do not agree for a while
	const UnsignedInt places = outside == 0 ? 0 : outside << 16 | memberCount << 12 | open << 8 | closed << 4 | computers;
	if (places != s_roomsLoggedPlaces)
	{
		s_roomsLoggedPlaces = places;
		MatchLog::event("rooms: %d in the room, not in the game 0x%X, of these without a link 0x%X; lines: %d open, %d closed, %d computers", memberCount, outside, outside & noLink, open, closed, computers);
	}

	if (memberCount < RoomLink::MAX_NUMBER || open == 0)
	{
		s_roomsToldOutside = 0;
		return;
	}
	UnicodeString names;
	UnsignedInt waiting = 0;
	Bool isNamelessTold = FALSE;
	for (Int n = 1; n <= RoomLink::MAX_NUMBER; ++n)
	{
		if ((outside & (1u << n)) == 0)
			continue;
		waiting |= 1u << n;
		if (s_roomsNames[n].isEmpty() && isNamelessTold)
			continue;
		isNamelessTold = isNamelessTold || s_roomsNames[n].isEmpty();
		if (!names.isEmpty())
			names.concat(L", ");
		names.concat(s_roomsNames[n].isEmpty() ? UnicodeString(MenuText::get(MenuText::ROOM_NEW_PLAYER)) : s_roomsNames[n]);
	}
	if ((waiting & ~s_roomsToldOutside) != 0 && listboxChatWindowLanGame != nullptr)
	{
		UnicodeString text;
		text.format(MenuText::get(MenuText::ROOM_PLACES_TAKEN), names.str());
		GadgetListBoxAddEntryText(listboxChatWindowLanGame, text, chatSystemColor, -1, -1);
	}
	s_roomsToldOutside = waiting;
}

/// In a room: the owner creates the LAN game, the others ask the owner for it until they are in.
static void roomsStartLan()
{
	const Int me = RoomLink::getMyNumber();
	const Int owner = RoomLink::getOwnerNumber();
	if (me == 0 || owner == 0)
		return;
	// the lobby list boxes of the LAN code belong to the LAN lobby screen; without it on the stack they are gone
	if (TheShell->findScreenByFilename("Menus/LanLobbyMenu.wnd") == nullptr)
	{
		listboxChatWindow = nullptr;
		listboxPlayers = nullptr;
		listboxGames = nullptr;
	}
	roomsDeleteLan();
	TheLAN = NEW LANAPI();
	// the address first: init() opens the port, a room address makes it a loopback socket of the room
	TheLAN->SetLocalIP(RoomLink::addressOf(me));
	TheLAN->init();
	if (s_openRoomName.isEmpty() || !RoomLink::isOpen())
		s_openRoomName = roomsPlayerName();
	TheLAN->RequestSetName(s_openRoomName);
	s_openRoomNameTries = 0;
	s_roomsLanStarted = TRUE;
	s_roomsLanAsGuest = me != owner;
	s_roomsNextJoin = 0;
	s_roomsMatchCount = RoomLink::getMatchCount();
	if (me == owner)
	{
		UnicodeString localIPString;
		localIPString.format(L"%d.%d.%d.%d", PRINTF_IP_AS_4_INTS(RoomLink::addressOf(me)));
		TheLAN->RequestGameCreate(localIPString, TRUE);
		MatchLog::event("rooms: the LAN game of the room is created (number %d)", me);
	}
	else
		MatchLog::event("rooms: the LAN of the room is ready, the game of number %d is asked for (number %d)", owner, me);
}

static void roomsUpdate()
{
	const UnsignedInt now = timeGetTime();
	if (RoomLink::getChangeCount() != s_roomsShownChange)
	{
		s_roomsShownChange = RoomLink::getChangeCount();
		roomsShowState();
	}
	else if (RoomLink::isInRoom() && TheNetwork == nullptr && staticLocalIP != nullptr)
	{
		// the text of a missing link changes with the time
		const UnicodeString text = roomsStatusText();
		if (text.compare(GadgetStaticTextGetText(staticLocalIP)) != 0)
			GadgetStaticTextSetText(staticLocalIP, text);
	}
	updateOpenRooms();
	updateRoomHere();
	if (TheShell->isAnimFinished() && !LANbuttonPushed && TheLAN)
		TheLAN->update();

	const RoomLink::State state = RoomLink::getState();
	if (s_roomsReturnCode.isNotEmpty())
	{
		// return into a match of the room: enter the room again, then start from the return file
		if (state == RoomLink::STATE_READY && !s_roomsReturnJoinAsked)
		{
			s_roomsReturnJoinAsked = TRUE;
			RoomLink::join(s_roomsReturnCode);
		}
		else if (state == RoomLink::STATE_READY && s_roomsReturnJoinAsked)
		{
			// the join failed (the message box said why)
			s_roomsReturnCode.clear();
			roomsShowState();
		}
		else if (state == RoomLink::STATE_IN_ROOM)
		{
			s_roomsReturnCode.clear();
			UnicodeString why;
			if (!MatchReturn::start(&why))
			{
				MessageBoxOk(UnicodeString(MatchReturn::getText(MatchReturn::TEXT_BUTTON)), why, nullptr);
				roomsShowState();
			}
		}
		return;
	}

	if (TheNetwork != nullptr)
		return;	// a match runs: the room may be gone for a while (RoomLink enters it again), the match goes on
	if (state != RoomLink::STATE_IN_ROOM)
	{
		s_roomsAfterMatch = FALSE;
		// out of the room (closed, helper gone): the game options screen leaves its game and comes back here, which ends the LAN
		if (s_roomsLanStarted && TheLAN != nullptr && TheLAN->GetMyGame() != nullptr)
		{
			if (!LANbuttonPushed)
				TheLAN->RequestGameLeave();
		}
		else if (s_roomsLanStarted)
			roomsDeleteLan();
		return;
	}
	if (!s_roomsLanStarted)
	{
		roomsStartLan();
		return;
	}
	if (TheLAN == nullptr)
		return;
	const Int me = RoomLink::getMyNumber();
	const Int owner = RoomLink::getOwnerNumber();
	// TheSuperHackers @bugfix DarBaala 31/12/2026 The host closed its game or lost its network in the setup screen, and its last message did
	// not arrive. The room has another owner then, but this player stayed in the setup screen of a game without a host for up to 160 seconds.
	const UnsignedInt HOST_GONE_WAIT = 2000;	// the message of the host itself usually comes first
	LANGameInfo *game = TheLAN->GetMyGame();
	if (game != nullptr && !game->isGameInProgress() && owner != 0 && game->getIP(0) != 0 && game->getIP(0) != RoomLink::addressOf(owner))
	{
		if (s_roomsHostGoneTime == 0)
		{
			s_roomsHostGoneTime = max(now, 1u);
		}
		else if (now - s_roomsHostGoneTime >= HOST_GONE_WAIT && !LANbuttonPushed)
		{
			MatchLog::event("rooms: the host of the setup screen is gone, the owner is now %d", owner);
			s_roomsHostGoneTime = 0;
			TheLAN->leaveGameOfLostHost();
		}
		return;
	}
	s_roomsHostGoneTime = 0;
	if (me == owner && s_roomsLanAsGuest && TheLAN->GetMyGame() == nullptr && s_roomsGuestOf == 0)
	{
		// TheSuperHackers @bugfix DarBaala 29/12/2026 The owner left before this player was in its game, so the room fell to this player.
		// There is no game to wait for any more. After a match the players know each other: the room goes on with a game of this player.
		// TheSuperHackers @bugfix DarBaala 01/01/2027 So does every room with a code: only friends have it, and those who come after this
		// player find the room open instead of gone. An open room is left, a stranger does not become its host.
		if (s_roomsAfterMatch || !RoomLink::isOpen())
		{
			MatchLog::event("rooms: the owner left, the room goes on with this player as the owner");
			roomsDeleteLan();
			return;
		}
		MatchLog::event("rooms: the owner left before this player was in the game");
		RoomLink::leave();
		MessageBoxOk(UnicodeString(MenuText::get(MenuText::FRIENDS)), UnicodeString(MenuText::get(MenuText::ROOM_CLOSED)), nullptr);
		return;
	}
	if (me == owner)
	{
		// TheSuperHackers @bugfix DarBaala 01/01/2027 A player who is out of the room is out of the setup screen too, not 80 seconds later.
		for (Int i = 1; game != nullptr && !game->isGameInProgress() && i < MAX_SLOTS; ++i)
		{
			const UnsignedInt ip = game->getSlot(i)->isHuman() ? game->getIP(i) : 0;
			if (RoomLink::isRoomAddress(ip) && RoomLink::getPeerState(RoomLink::numberOf(ip)) == RoomLink::PEER_LEFT)
			{
				MatchLog::event("rooms: player %d is out of the room, its place in the game is free", RoomLink::numberOf(ip));
				TheLAN->dropLostPlayer(i);
			}
		}
		// the code for the friends: in the chat of the game options screen, and in the clipboard
		if (!s_roomsCodeShown && TheLAN->GetMyGame() != nullptr && listboxChatWindowLanGame != nullptr)
		{
			s_roomsCodeShown = TRUE;
			UnicodeString code;
			code.translate(RoomLink::getCode());
			const Bool copied = copyToClipboard(code);
			UnicodeString line;
			line.format(MenuText::get(copied ? MenuText::CODE_IN_CHAT : MenuText::CODE_IN_CHAT_NOT_COPIED), code.str());
			GadgetListBoxAddEntryText(listboxChatWindowLanGame, line, chatSystemColor, -1, -1);
			MatchLog::event("rooms: the code is shown in the game options, clipboard %d", (Int)copied);
			if (RoomLink::isOpen())
				GadgetListBoxAddEntryText(listboxChatWindowLanGame, UnicodeString(MenuText::get(MenuText::OPEN_ROOM_IN_CHAT)), chatSystemColor, -1, -1);
		}
		if (game != nullptr && !game->isGameInProgress())
			watchPlaces(game);
		tellOpenRoom();
		return;
	}
	const RoomLink::PeerState ownerState = RoomLink::getPeerState(owner);
	if (TheLAN->GetMyGame() != nullptr)
	{
		s_roomsGuestOf = owner;
		s_roomsGameFull = FALSE;
		s_roomsRefusal = -1;
		s_roomsUnknownSince = 0;
	}
	if (TheLAN->GetMyGame() == nullptr && !LANbuttonPushed && now >= s_roomsNextJoin
			&& (ownerState == RoomLink::PEER_DIRECT || ownerState == RoomLink::PEER_RELAY))
	{
		// the owner may not have created the game yet: ask again until it answers
		s_roomsNextJoin = now + 2000;
		TheLAN->RequestGameJoinDirectConnect(RoomLink::addressOf(owner));
	}
}

//-------------------------------------------------------------------------------------------------
// TheSuperHackers @feature DarBaala 28/12/2026 The look of MenuStyle for both modes of this screen: the player name, then the big
// button that creates, then the code or the address of a friend with the button that joins. The labels are part of the picture.
//-------------------------------------------------------------------------------------------------
static Bool s_styled = FALSE;
static Int getOtherVersionCount();
static const Real LOOK_LEFT = 96.0f;
static const Real LOOK_WIDTH = 700.0f;
static const Real LOOK_JOIN_WIDTH = 220.0f;

static UnicodeString getMenuText(MenuText::Id id)
{
	return UnicodeString(MenuText::get(id));
}

// The choice of the room stands above the button that creates, the list on the right.
static const Real KIND_TOP = 376.0f;
static const Real KIND_HEIGHT = 52.0f;
static const Real TITLE_HEIGHT = 58.0f;
static const Real ROOMS_LEFT = 876.0f;
static const Real ROOMS_TOP = 196.0f;
static const Real ROOMS_LIST_TOP = 326.0f;
static const Real ROOMS_ROW = 48.0f;
static const Real ROOMS_NOTE = 84.0f;
static const Real ROOMS_TEXT = 24.0f;
static const Int ROOMS_COLUMNS[] = { 37, 33, 13, 17 };

static Real getJoinShift()
{
	return !s_roomsMode ? 0.0f : s_openRoomChosen ? 64.0f + 70.0f : 64.0f;
}

static Real getRoomsWidth(const MenuStyle::Page &page)
{
	return page.width() - 96.0f - ROOMS_LEFT;
}

static Real getRoomsListHeight(const MenuStyle::Page &page)
{
	return page.height() - 42.0f - ROOMS_NOTE - ROOMS_LIST_TOP;
}

static void paintOpenRooms(const MenuStyle::Page &page)
{
	if (listboxRooms == nullptr)
		return;
	const Real width = getRoomsWidth(page);
	const Real bottom = ROOMS_LIST_TOP + getRoomsListHeight(page);
	page.glass(ROOMS_LEFT, ROOMS_TOP, width, bottom + ROOMS_NOTE - ROOMS_TOP, 0.9f);
	page.text(getMenuText(MenuText::OPEN_ROOMS), ROOMS_LEFT + 24.0f, ROOMS_TOP + 12.0f, width - 300.0f, 58.0f, 32.0f, MenuStyle::LIGHT, MenuStyle::WHITE);
	page.line(ROOMS_LEFT + 14.0f, bottom, width - 28.0f, MenuStyle::LINE);

	const UnsignedInt others = (UnsignedInt)getOtherVersionCount();
	if (s_shownRooms.empty())
	{
		const RoomLink::ListState state = RoomLink::getListState();
		const Bool failed = state == RoomLink::LIST_FAILED || RoomLink::getState() == RoomLink::STATE_FAILED;
		const Bool known = RoomLink::getListChange() != 0 && s_listShownChange != 0xFFFFFFFF && state != RoomLink::LIST_NONE;
		page.paragraph(getMenuText(failed ? MenuText::OPEN_ROOM_LIST_FAILED : known ? MenuText::OPEN_ROOM_NONE : MenuText::OPEN_ROOM_SEARCHING),
			ROOMS_LEFT + 24.0f, ROOMS_LIST_TOP - 22.0f, width - 48.0f, ROOMS_TEXT, MenuStyle::REGULAR, MenuStyle::TEXT);
	}
	else
	{
		static const MenuText::Id titles[] = { MenuText::OPEN_ROOM_COLUMN_ROOM, MenuText::REPLAY_MAP, MenuText::REPLAY_PLAYERS, MenuText::OPEN_ROOM_COLUMN_GAME };
		static_assert(ARRAY_SIZE(titles) == ARRAY_SIZE(ROOMS_COLUMNS), "A title for each column");
		Int pixels = 0, unused = 0;
		listboxRooms->winGetSize(&pixels, &unused);
		Real x = ROOMS_LEFT + 14.0f;
		for (Int i = 0; i < ARRAY_SIZE(titles); ++i)
		{
			const Real columnWidth = GadgetListBoxGetColumnWidth(listboxRooms, i) * (width - 28.0f) / max(1, pixels);
			page.text(getMenuText(titles[i]), x + 10.0f, ROOMS_LIST_TOP - 42.0f, columnWidth - 14.0f, 36.0f, 20.0f, MenuStyle::REGULAR, MenuStyle::TEXT_DIM);
			x += columnWidth;
		}
	}

	UnicodeString note = s_listNote;
	if (note.isEmpty() && others > 0)
		note.format(MenuText::get(MenuText::OPEN_ROOM_OTHER_VERSION), others);
	else if (note.isEmpty() && !s_shownRooms.empty())
		note = getMenuText(MenuText::OPEN_ROOM_CLICK);
	page.paragraph(note, ROOMS_LEFT + 24.0f, bottom + 12.0f, width - 48.0f, 21.0f, MenuStyle::REGULAR, s_listNote.isEmpty() ? MenuStyle::TEXT_SOFT : MenuStyle::ACCENT);
}

static void paintConnect(GameWindow *, const MenuStyle::Page &page)
{
	page.shadeLeft();
	page.text(getMenuText(s_roomsMode ? MenuText::FRIENDS : MenuText::DIRECT_TITLE), LOOK_LEFT, 52.0f, 1200.0f, 76.0f, 50.0f, MenuStyle::LIGHT, MenuStyle::WHITE);
	if (s_roomsMode)
		page.text(getMenuText(MenuText::OPEN_ROOM_HINT), LOOK_LEFT, 128.0f, 1200.0f, 34.0f, 24.0f, MenuStyle::REGULAR, MenuStyle::TEXT_SOFT);
	page.text(getMenuText(MenuText::FRIENDS_TITLE_NAME), LOOK_LEFT, 214.0f, LOOK_WIDTH, 34.0f, 22.0f, MenuStyle::REGULAR, MenuStyle::TEXT_SOFT);
	page.line(LOOK_LEFT, 346.0f, LOOK_WIDTH, MenuStyle::LINE);
	const Real down = getJoinShift();
	page.text(getMenuText(s_roomsMode ? MenuText::FRIENDS_ENTER_CODE : MenuText::DIRECT_REMOTE), LOOK_LEFT, 492.0f + down, LOOK_WIDTH, 34.0f, 22.0f,
		MenuStyle::REGULAR, MenuStyle::TEXT_SOFT);
	page.line(LOOK_LEFT, 624.0f + down, LOOK_WIDTH, MenuStyle::LINE);
	if (s_roomsMode)
		paintOpenRooms(page);
	const UnicodeString state = staticLocalIP != nullptr ? GadgetStaticTextGetText(staticLocalIP) : UnicodeString::TheEmptyString;
	if (s_roomsMode)
		page.paragraph(state, LOOK_LEFT, 650.0f + down, LOOK_WIDTH, 24.0f, MenuStyle::REGULAR, MenuStyle::TEXT);
	else
	{
		page.text(getMenuText(MenuText::DIRECT_ADDRESS), LOOK_LEFT, 646.0f, LOOK_WIDTH, 40.0f, 24.0f, MenuStyle::REGULAR, MenuStyle::TEXT_SOFT);
		page.text(state, LOOK_LEFT, 646.0f, LOOK_WIDTH, 40.0f, 24.0f, MenuStyle::REGULAR, MenuStyle::WHITE, MenuStyle::RIGHT);
		if (s_addressWrong && GadgetComboBoxGetText(comboboxRemoteIP).compare(s_wrongAddress) == 0)
			page.text(getMenuText(MenuText::DIRECT_ADDRESS_WRONG), LOOK_LEFT, 590.0f, LOOK_WIDTH, 32.0f, 22.0f, MenuStyle::REGULAR, MenuStyle::ACCENT);
	}
}

static void openRoomControls(GameWindow *parent, const MenuStyle::Page &page);

static const Real HERE_HEIGHT = 68.0f;

/// TheSuperHackers @feature DarBaala 31/12/2026 Players waited before an empty list for others: the button that fills it stands in it.
/// Only while the list is known to be empty and a room can be made, so not while it loads, after an error or on the way into a room.
static void updateRoomHere()
{
	if (buttonRoomHere == nullptr)
		return;
	const Bool show = s_listEmpty && RoomLink::getListState() != RoomLink::LIST_FAILED && RoomLink::getState() == RoomLink::STATE_READY
		&& s_roomsReturnCode.isEmpty() && TheNetwork == nullptr;
	if (show != !buttonRoomHere->winIsHidden())
	{
		buttonRoomHere->winHide(!show);
		if (show)
		{
			Int x = 0, y = 0, width = 0, height = 0;
			buttonRoomHere->winGetScreenPosition(&x, &y);
			buttonRoomHere->winGetSize(&width, &height);
			MatchLog::event("ui: open room button of the empty list at %d,%d size %d,%d", x, y, width, height);
		}
	}
}

static void openLook()
{
	GameWindow *parent = TheWindowManager->winGetWindowFromId(nullptr, TheNameKeyGenerator->nameToKey("NetworkDirectConnect.wnd:NetworkDirectConnectParent"));
	GameWindow *const controls[] = { editPlayerName, buttonHost, comboboxRemoteIP, buttonJoin, buttonBack };
	s_styled = MenuStyle::isActive() && parent != nullptr;
	for (GameWindow *control : controls)
		s_styled = s_styled && control != nullptr;
	if (!s_styled)
		return;
	for (GameWindow *control : controls)
	{
		// out of the old frame, which stays hidden
		control->winSetParent(parent);
		control->winSetOwner(parent);
	}
	MenuStyle::hideAll(parent);
	MenuStyle::Page::placeFullScreen(parent);
	MenuStyle::dress(parent, MenuStyle::PAGE).paint = paintConnect;

	const MenuStyle::Page page;
	page.place(editPlayerName, LOOK_LEFT, 252.0f, LOOK_WIDTH, 58.0f);
	MenuStyle::dress(editPlayerName, MenuStyle::ENTRY);
	page.place(buttonHost, LOOK_LEFT, 382.0f + getJoinShift(), LOOK_WIDTH, 76.0f);
	MenuStyle::Look &create = MenuStyle::dress(buttonHost, MenuStyle::PRIMARY);
	create.title = getMenuText(s_roomsMode ? MenuText::FRIENDS_CREATE : MenuText::DIRECT_CREATE);
	if (s_roomsMode)
		create.hint = getMenuText(MenuText::FRIENDS_CREATE_HINT);
	const UnicodeString join = getMenuText(s_roomsMode ? MenuText::FRIENDS_JOIN : MenuText::DIRECT_JOIN);
	const Real joinWidth = max(LOOK_JOIN_WIDTH, page.textWidth(join, 26.0f, MenuStyle::REGULAR) + 60.0f);
	page.place(comboboxRemoteIP, LOOK_LEFT, 530.0f + getJoinShift(), LOOK_WIDTH - joinWidth - 12.0f, 58.0f);
	MenuStyle::dress(comboboxRemoteIP, MenuStyle::COMBO).quiet = s_roomsMode;
	page.place(buttonJoin, LOOK_LEFT + LOOK_WIDTH - joinWidth, 530.0f + getJoinShift(), joinWidth, 58.0f);
	MenuStyle::dress(buttonJoin, MenuStyle::BUTTON).title = join;
	const UnicodeString back = getMenuText(MenuText::BACK);
	page.place(buttonBack, LOOK_LEFT, page.height() - 114.0f, page.textWidth(back, 26.0f, MenuStyle::REGULAR) + 76.0f, 72.0f);
	MenuStyle::dress(buttonBack, MenuStyle::BUTTON).title = back;
	for (GameWindow *control : controls)
		control->winHide(FALSE);
	GadgetComboBoxGetDropDownButton(comboboxRemoteIP)->winHide(s_roomsMode);	// there is no list of codes
	if (s_roomsMode)
		openRoomControls(parent, page);
}

/// Only the mouse joins: the arrow keys would do it with each step through the list.
static WindowMsgHandledType roomsListInput(GameWindow *window, UnsignedInt msg, WindowMsgData mData1, WindowMsgData mData2)
{
	return msg == GWM_CHAR ? MSG_IGNORED : GadgetListBoxInput(window, msg, mData1, mData2);
}

static void openRoomControls(GameWindow *parent, const MenuStyle::Page &page)
{
	buttonRoomByCode = MenuStyle::createButton(parent, "NetworkDirectConnect.wnd:ButtonRoomByCode");
	buttonRoomForAll = MenuStyle::createButton(parent, "NetworkDirectConnect.wnd:ButtonRoomForAll");
	entryRoomTitle = MenuStyle::createEntry(parent, "NetworkDirectConnect.wnd:EntryRoomTitle", 28);
	listboxRooms = MenuStyle::createList(parent, "NetworkDirectConnect.wnd:ListboxRooms", RoomLink::MAX_OPEN_ROOMS);
	buttonRoomsRefresh = MenuStyle::createButton(parent, "NetworkDirectConnect.wnd:ButtonRoomsRefresh");
	if (buttonRoomByCode == nullptr || buttonRoomForAll == nullptr || entryRoomTitle == nullptr || listboxRooms == nullptr || buttonRoomsRefresh == nullptr)
	{
		listboxRooms = nullptr;
		return;
	}
	MenuStyle::dress(buttonRoomByCode, MenuStyle::SEGMENT).title = getMenuText(MenuText::OPEN_ROOM_BY_CODE);
	MenuStyle::dress(buttonRoomForAll, MenuStyle::SEGMENT).title = getMenuText(MenuText::OPEN_ROOM_FOR_ALL);
	MenuStyle::dress(entryRoomTitle, MenuStyle::ENTRY).hint = getMenuText(MenuText::OPEN_ROOM_TITLE);
	GadgetTextEntrySetText(entryRoomTitle, s_openRoomTitle);
	placeRoomControls();

	const Real width = getRoomsWidth(page);
	const UnicodeString refresh = getMenuText(MenuText::OPEN_ROOM_REFRESH);
	const Real refreshWidth = page.textWidth(refresh, 26.0f, MenuStyle::REGULAR) + 56.0f;
	page.place(buttonRoomsRefresh, ROOMS_LEFT + width - refreshWidth - 14.0f, ROOMS_TOP + 14.0f, refreshWidth, 54.0f);
	MenuStyle::dress(buttonRoomsRefresh, MenuStyle::BUTTON).title = refresh;
	page.place(listboxRooms, ROOMS_LEFT + 14.0f, ROOMS_LIST_TOP, width - 28.0f, getRoomsListHeight(page));
	MenuStyle::Look &list = MenuStyle::dress(listboxRooms, MenuStyle::LIST);
	list.arrow = TRUE;
	list.still = TRUE;

	// above the list, which lies over the whole plate
	buttonRoomHere = MenuStyle::createButton(parent, "NetworkDirectConnect.wnd:ButtonRoomHere");
	if (buttonRoomHere != nullptr)
	{
		const UnicodeString here = getMenuText(MenuText::OPEN_ROOM_CREATE_HERE);
		const Real top = ROOMS_LIST_TOP - 22.0f + page.paragraphHeight(getMenuText(MenuText::OPEN_ROOM_NONE), width - 48.0f, ROOMS_TEXT, MenuStyle::REGULAR) + 26.0f;
		page.place(buttonRoomHere, ROOMS_LEFT + 24.0f, top, min(width - 48.0f, page.textWidth(here, 26.0f, MenuStyle::SEMIBOLD) + 80.0f), HERE_HEIGHT);
		MenuStyle::dress(buttonRoomHere, MenuStyle::PRIMARY).title = here;
		buttonRoomHere->winHide(TRUE);
	}
	MenuStyle::setRowHeight(listboxRooms, ROOMS_ROW);
	MenuStyle::setColumns(listboxRooms, ROOMS_COLUMNS, ARRAY_SIZE(ROOMS_COLUMNS));
	listboxRooms->winSetInputFunc(roomsListInput);
	GameWindow *const controls[] = { buttonRoomByCode, buttonRoomForAll, listboxRooms, buttonRoomsRefresh };
	for (GameWindow *control : controls)
		control->winHide(FALSE);
	s_shownRooms.clear();
	s_listEmpty = FALSE;
	s_listShownChange = 0xFFFFFFFF;
	s_listNext = 0;
	s_listNote.clear();
}

/// The left column, after the choice between a closed and an open room too.
static void placeRoomControls()
{
	const MenuStyle::Page page;
	const Real half = LOOK_WIDTH * 0.5f;
	page.place(buttonRoomByCode, LOOK_LEFT, KIND_TOP, half, KIND_HEIGHT);
	page.place(buttonRoomForAll, LOOK_LEFT + half, KIND_TOP, half, KIND_HEIGHT);
	MenuStyle::getLook(buttonRoomByCode)->selected = !s_openRoomChosen;
	MenuStyle::getLook(buttonRoomForAll)->selected = s_openRoomChosen;
	page.place(entryRoomTitle, LOOK_LEFT, KIND_TOP + KIND_HEIGHT + 12.0f, LOOK_WIDTH, TITLE_HEIGHT);
	entryRoomTitle->winHide(!s_openRoomChosen);
	page.place(buttonHost, LOOK_LEFT, 382.0f + getJoinShift(), LOOK_WIDTH, 76.0f);
	MenuStyle::setHint(buttonHost, getMenuText(s_openRoomChosen ? MenuText::OPEN_ROOM_CREATE_HINT : MenuText::FRIENDS_CREATE_HINT));
	GameWindow *const joinControls[] = { comboboxRemoteIP, buttonJoin };
	for (GameWindow *control : joinControls)
	{
		Real x = 0.0f, y = 0.0f, width = 0.0f, height = 0.0f;
		page.getPlace(control, x, y, width, height);
		page.place(control, x, 530.0f + getJoinShift(), width, height);
	}
}

static void chooseRoomKind(Bool open)
{
	if (open == s_openRoomChosen)
		return;
	s_openRoomChosen = open;
	if (open)
		hidePCName();
	placeRoomControls();
}

static Bool isJoinable(const RoomLink::OpenRoom &room)
{
	return room.kind == RoomLink::ROOM_CAN_JOIN && room.players < room.places;
}

static Int getOtherVersionCount()
{
	Int count = 0;
	for (Int i = 0; i < RoomLink::getListCount(); ++i)
		count += RoomLink::getListRoom(i).kind == RoomLink::ROOM_OTHER_VERSION ? 1 : 0;
	return count;
}

/// The map as this player knows it: the maps have Russian names in one copy and English ones in the other.
static UnicodeString getRoomMap(const RoomLink::OpenRoom &room)
{
	for (MapCache::const_iterator it = TheMapCache->begin(); room.mapCRC != 0 && !room.isContra == !GameChoice::isContra() && it != TheMapCache->end(); ++it)
	{
		if (it->second.m_CRC == room.mapCRC)
			return it->second.m_displayName;
	}
	return room.map;
}

/// Rooms one can join first. A room keeps its place among the others, so that the lines do not jump about.
static void fillRooms()
{
	std::vector<RoomLink::OpenRoom> rooms;
	for (size_t i = 0; i < s_shownRooms.size(); ++i)
	{
		for (Int k = 0; k < RoomLink::getListCount(); ++k)
		{
			if (RoomLink::getListRoom(k).code == s_shownRooms[i].code)
				rooms.push_back(RoomLink::getListRoom(k));
		}
	}
	for (Int k = 0; k < RoomLink::getListCount(); ++k)
	{
		Bool known = FALSE;
		for (size_t i = 0; i < rooms.size() && !known; ++i)
			known = rooms[i].code == RoomLink::getListRoom(k).code;
		if (!known)
			rooms.push_back(RoomLink::getListRoom(k));
	}
	std::vector<RoomLink::OpenRoom> sorted;
	for (Int pass = 0; pass < 2; ++pass)
	{
		for (size_t i = 0; i < rooms.size(); ++i)
		{
			if (rooms[i].kind != RoomLink::ROOM_OTHER_VERSION && isJoinable(rooms[i]) == (pass == 0))
				sorted.push_back(rooms[i]);
		}
	}
	Bool moved = sorted.size() != s_shownRooms.size();
	for (size_t i = 0; i < sorted.size() && !moved; ++i)
		moved = sorted[i].code != s_shownRooms[i].code;
	if (moved)
		s_listFilledTime = timeGetTime();
	s_shownRooms.swap(sorted);

	const Int top = GadgetListBoxGetTopVisibleEntry(listboxRooms);
	GadgetListBoxReset(listboxRooms);
	for (size_t i = 0; i < s_shownRooms.size(); ++i)
	{
		const RoomLink::OpenRoom &room = s_shownRooms[i];
		const Bool joinable = isJoinable(room);
		const Color color = joinable ? MenuStyle::TEXT : MenuStyle::fade(MenuStyle::TEXT_DIM, 0.6f);
		UnicodeString players;
		players.format(L"%d / %d", room.players, room.places);
		const UnicodeString texts[] = { !room.title.isEmpty() ? room.title : room.owner, getRoomMap(room), players,
			UnicodeString(room.isContra ? L"Contra 009" : L"Zero Hour") };
		for (Int column = 0; column < ARRAY_SIZE(texts); ++column)
			GadgetListBoxAddEntryText(listboxRooms, texts[column], joinable && column == 0 ? MenuStyle::WHITE : color, (Int)i, column);
	}
	if (top > 0)
		GadgetListBoxSetTopVisibleEntry(listboxRooms, min(top, (Int)s_shownRooms.size() - 1));
}

/// Every frame of the rooms screen, also while the match setup stands over it.
static void updateOpenRooms()
{
	if (listboxRooms == nullptr || TheNetwork != nullptr)
		return;
	const RoomLink::State state = RoomLink::getState();
	if (state != RoomLink::STATE_READY || s_roomsReturnCode.isNotEmpty())
		return;	// not while entering a room or being in one
	const UnsignedInt now = timeGetTime();
	if (RoomLink::getListChange() != s_listShownChange && RoomLink::getListState() != RoomLink::LIST_NONE && RoomLink::getListState() != RoomLink::LIST_WAITING)
	{
		s_listShownChange = RoomLink::getListChange();
		s_listNext = now + LIST_INTERVAL;
		fillRooms();
		s_listEmpty = RoomLink::getListState() == RoomLink::LIST_DONE && s_shownRooms.empty();
	}
	else if ((Int)(now - s_listNext) >= 0)
	{
		s_listNext = now + LIST_INTERVAL + 20 * 1000;	// when no answer comes; an answer sets it anew
		RoomLink::requestList();
	}
}

static void joinShownRoom(Int line)
{
	GadgetListBoxSetSelected(listboxRooms, -1);
	if (line < 0 || line >= (Int)s_shownRooms.size() || timeGetTime() - s_listFilledTime < LIST_CLICK_PAUSE
		|| RoomLink::getState() != RoomLink::STATE_READY || s_roomsReturnCode.isNotEmpty())
		return;
	const RoomLink::OpenRoom &room = s_shownRooms[line];
	s_listNote.clear();
	if (room.kind == RoomLink::ROOM_OTHER_GAME)
		s_listNote.format(MenuText::get(MenuText::OPEN_ROOM_OTHER_GAME), room.isContra ? L"Contra 009" : L"Zero Hour");
	else if (!isJoinable(room))
		s_listNote = getMenuText(MenuText::OPEN_ROOM_IS_FULL);
	else
	{
		hidePCName();
		s_openRoomName = roomsPlayerName();
		MatchLog::event("rooms: joining an open room from the list");
		RoomLink::join(room.code);
		roomsShowState();
	}
}

static void roomsInit(WindowLayout *layout)
{
	UnicodeString text;
	GadgetComboBoxReset(comboboxRemoteIP);
	GadgetComboBoxSetAsciiOnly(comboboxRemoteIP, TRUE);	// a code has Latin letters: keys of a Russian layout count as the Latin ones
	extern AsciiString TheTestRoomCodeField;
	if (s_roomsReturnCode.isNotEmpty() || TheTestRoomCodeField.isNotEmpty())
	{
		text.translate(s_roomsReturnCode.isNotEmpty() ? s_roomsReturnCode : TheTestRoomCodeField);
		GadgetComboBoxSetText(comboboxRemoteIP, text);
	}

	// back from the game options screen: after a match the room goes on with a new game, else the player left the room
	// a guest whose host left the setup screen is told so instead of a silent return
	// (the LAN news that the host left the game can come before the helper says that the room was closed, so any return of
	// a guest from the setup screen without its own Back and without a match counts)
	const Bool hostLeft = s_roomsGuestOf != 0 && TheNetwork == nullptr && !s_roomsBackPressed
		&& RoomLink::getMatchCount() == s_roomsMatchCount;
	s_roomsGuestOf = 0;
	s_roomsBackPressed = FALSE;
	if (RoomLink::isInRoom() && TheNetwork == nullptr)
	{
		if (RoomLink::getMatchCount() == s_roomsMatchCount || hostLeft)
			RoomLink::leave();
		else
			s_roomsAfterMatch = TRUE;
		roomsDeleteLan();
	}
	else if (!RoomLink::isInRoom())
	{
		roomsDeleteLan();
	}
	s_roomsShownError.clear();
	s_roomsShownChange = 0xFFFFFFFF;
	if (hostLeft)
	{
		MatchLog::event("rooms: the host left the setup screen, the guest is told");
		MessageBoxOk(UnicodeString(MenuText::get(MenuText::FRIENDS)), UnicodeString(MenuText::get(MenuText::FRIENDS_CLOSED)), nullptr);
	}
	if (!RoomLink::start())
		MatchLog::event("rooms: the helper could not be started");
	roomsShowState();

	layout->hide(FALSE);
	layout->bringForward();
	openLook();
	if (!s_styled)
		TheTransitionHandler->setGroup("NetworkDirectConnectFade");
}

static void roomsBack()
{
	roomsPlayerName();
	roomsDeleteLan();
	RoomLink::stop();
	s_roomsMode = FALSE;
	s_openRoomChosen = FALSE;
	s_roomsReturnCode.clear();
	buttonPushed = true;
	LANbuttonPushed = true;
	TheShell->pop();
}

static void roomsCreate()
{
	const Bool open = listboxRooms != nullptr && s_openRoomChosen;
	if (open)
	{
		hidePCName();
		s_openRoomTitle = GadgetTextEntryGetText(entryRoomTitle);
	}
	s_openRoomName = roomsPlayerName();
	RoomLink::create(open);
	roomsShowState();
}

static void roomsJoin()
{
	s_openRoomName = roomsPlayerName();
	AsciiString code;
	code.translate(GadgetComboBoxGetText(comboboxRemoteIP));
	RoomLink::join(code);
	roomsShowState();
}

//-------------------------------------------------------------------------------------------------
/** Initialize the WOL Welcome Menu */
//-------------------------------------------------------------------------------------------------
void NetworkDirectConnectInit( WindowLayout *layout, void *userData )
{
	LANbuttonPushed = false;
	LANisShuttingDown = false;

	if (!s_roomsMode)
	{
		if (TheLAN == nullptr)
		{
			TheLAN = NEW LANAPI();
			TheLAN->init();
		}
		TheLAN->reset();
	}

	buttonPushed = false;
	isShuttingDown = false;
	TheShell->showShellMap(TRUE);
	buttonBackID = TheNameKeyGenerator->nameToKey( "NetworkDirectConnect.wnd:ButtonBack" );
	buttonHostID = TheNameKeyGenerator->nameToKey( "NetworkDirectConnect.wnd:ButtonHost" );
	buttonJoinID = TheNameKeyGenerator->nameToKey( "NetworkDirectConnect.wnd:ButtonJoin" );
	editPlayerNameID = TheNameKeyGenerator->nameToKey( "NetworkDirectConnect.wnd:EditPlayerName" );
	comboboxRemoteIPID = TheNameKeyGenerator->nameToKey( "NetworkDirectConnect.wnd:ComboboxRemoteIP" );
	staticLocalIPID = TheNameKeyGenerator->nameToKey( "NetworkDirectConnect.wnd:StaticLocalIP" );

	buttonBack = TheWindowManager->winGetWindowFromId( nullptr,  buttonBackID);
	buttonHost = TheWindowManager->winGetWindowFromId( nullptr,	buttonHostID);
	buttonJoin = TheWindowManager->winGetWindowFromId( nullptr,	buttonJoinID);
	editPlayerName = TheWindowManager->winGetWindowFromId( nullptr,	editPlayerNameID);
	comboboxRemoteIP = TheWindowManager->winGetWindowFromId( nullptr,	comboboxRemoteIPID);
	staticLocalIP = TheWindowManager->winGetWindowFromId( nullptr, staticLocalIPID);

//	// animate controls
//	TheShell->registerWithAnimateManager(buttonBack, WIN_ANIMATION_SLIDE_LEFT, TRUE, 800);
//	TheShell->registerWithAnimateManager(buttonHost, WIN_ANIMATION_SLIDE_LEFT, TRUE, 600);
//	TheShell->registerWithAnimateManager(buttonJoin, WIN_ANIMATION_SLIDE_LEFT, TRUE, 200);
//
	LANPreferences userprefs;
	UnicodeString name;
	name = userprefs.getUserName();

	if (name.isEmpty())
	{
		name = TheGameText->fetch("GUI:Player");
	}

	// a player who never typed a name does not go to other homes with the name of the PC
	if (s_roomsMode && userprefs.find("UserName") == userprefs.end() && rts::ClientInstance::getInstanceId() <= 1u)
		name = getNumberedName();
	GadgetTextEntrySetText(editPlayerName, name);

	buttonRoomByCode = nullptr;
	buttonRoomForAll = nullptr;
	entryRoomTitle = nullptr;
	listboxRooms = nullptr;
	buttonRoomsRefresh = nullptr;
	buttonRoomHere = nullptr;
	if (s_roomsMode)
	{
		roomsInit(layout);
		return;
	}

	PopulateRemoteIPComboBox();
	s_addressWrong = FALSE;

	UnicodeString ipstr;

	delete TheLAN;
	TheLAN = nullptr;

	if (TheLAN == nullptr) {
//		DEBUG_ASSERTCRASH(TheLAN != nullptr, ("TheLAN is null initializing the direct connect screen."));
		TheLAN = NEW LANAPI();

		OptionPreferences prefs;
		// TheSuperHackers @tweak The address of the LAN, the only one that the settings still show.
		UnsignedInt IP = prefs.getLANIPAddress();

		IPEnumeration IPs;

//		if (!IP)
//		{
			EnumeratedIP *IPlist = IPs.getAddresses();
			DEBUG_ASSERTCRASH(IPlist, ("No IP addresses found!"));
			if (!IPlist)
			{
				/// @todo: display error and exit lan lobby if no IPs are found
			}

			Bool foundIP = FALSE;
			EnumeratedIP *tempIP = IPlist;
			while ((tempIP != nullptr) && (foundIP == FALSE)) {
				if (IP == tempIP->getIP()) {
					foundIP = TRUE;
				}
				tempIP = tempIP->getNext();
			}

			if (foundIP == FALSE) {
				// The IP that we had no longer exists, we need to pick a new one.
				IP = IPlist->getIP();
			}

//			IP = IPlist->getIP();
//		}
		// TheSuperHackers @fix The address comes first, as in the LAN lobby: init() opens the port on the address it has, and a new
		// LANAPI has none, so the port was open on all addresses for a moment and Windows could ask about the firewall.
		TheLAN->SetLocalIP(IP);
		TheLAN->init();
	}

	UnsignedInt ip = TheLAN->GetLocalIP();
	ipstr.format(L"%d.%d.%d.%d", PRINTF_IP_AS_4_INTS(ip));
	GadgetStaticTextSetText(staticLocalIP, ipstr);

	TheLAN->RequestLobbyLeave(true);
	layout->hide(FALSE);
	layout->bringForward();
	openLook();
	if (!s_styled)
		TheTransitionHandler->setGroup("NetworkDirectConnectFade");


}

//-------------------------------------------------------------------------------------------------
/** This is called when a shutdown is complete for this menu */
//-------------------------------------------------------------------------------------------------
static void shutdownComplete( WindowLayout *layout )
{

	isShuttingDown = false;

	// hide the layout
	layout->hide( TRUE );

	// our shutdown is complete
	TheShell->shutdownComplete( layout );

}

//-------------------------------------------------------------------------------------------------
/** WOL Welcome Menu shutdown method */
//-------------------------------------------------------------------------------------------------
void NetworkDirectConnectShutdown( WindowLayout *layout, void *userData )
{
	isShuttingDown = true;

	// if we are shutting down for an immediate pop, skip the animations
	Bool popImmediate = *(Bool *)userData;
	if( popImmediate )
	{

		shutdownComplete( layout );
		return;

	}

	TheShell->reverseAnimatewindow();

	if (!s_styled)
		TheTransitionHandler->reverse("NetworkDirectConnectFade");
}


//-------------------------------------------------------------------------------------------------
/** WOL Welcome Menu update method */
//-------------------------------------------------------------------------------------------------
void NetworkDirectConnectUpdate( WindowLayout * layout, void *userData)
{
	// We'll only be successful if we've requested to
	if(isShuttingDown && TheShell->isAnimFinished() && TheTransitionHandler->isFinished())
		shutdownComplete(layout);
	else if (s_roomsMode && !isShuttingDown)
		roomsUpdate();
}

//-------------------------------------------------------------------------------------------------
/** WOL Welcome Menu input callback */
//-------------------------------------------------------------------------------------------------
WindowMsgHandledType NetworkDirectConnectInput( GameWindow *window, UnsignedInt msg,
																			 WindowMsgData mData1, WindowMsgData mData2 )
{
	switch( msg )
	{

		// --------------------------------------------------------------------------------------------
		case GWM_CHAR:
		{
			UnsignedByte key = mData1;
			UnsignedByte state = mData2;
			if (buttonPushed)
				break;

			switch( key )
			{

				// ----------------------------------------------------------------------------------------
				case KEY_ESC:
				{

					//
					// send a simulated selected event to the parent window of the
					// back/exit button
					//
					if( BitIsSet( state, KEY_STATE_UP ) )
					{
						TheWindowManager->winSendSystemMsg( window, GBM_SELECTED,
																							(WindowMsgData)buttonBack, buttonBackID );

					}

					// don't let key fall through anywhere else
					return MSG_HANDLED;

				}

			}

		}

	}

	return MSG_IGNORED;
}

//-------------------------------------------------------------------------------------------------
/** WOL Welcome Menu window system callback */
//-------------------------------------------------------------------------------------------------
WindowMsgHandledType NetworkDirectConnectSystem( GameWindow *window, UnsignedInt msg,
														 WindowMsgData mData1, WindowMsgData mData2 )
{
	UnicodeString txtInput;

	switch( msg )
	{


		case GWM_CREATE:
			{

				break;
			}

		case GWM_DESTROY:
			{
				break;
			}

		case GWM_INPUT_FOCUS:
			{
				// if we're givin the opportunity to take the keyboard focus we must say we want it
				if( mData1 == TRUE )
					*(Bool *)mData2 = TRUE;

				return MSG_HANDLED;
			}

		case GBM_SELECTED:
			{
				if (buttonPushed)
					break;

				GameWindow *control = (GameWindow *)mData1;
				Int controlID = control->winGetWindowId();

				if (s_roomsMode)
				{
					if (controlID == buttonBackID)
						roomsBack();
					else if (controlID == buttonHostID)
						roomsCreate();
					else if (controlID == buttonJoinID)
						roomsJoin();
					else if (listboxRooms != nullptr && (control == buttonRoomByCode || control == buttonRoomForAll))
						chooseRoomKind(control == buttonRoomForAll);
					else if (buttonRoomHere != nullptr && control == buttonRoomHere)
					{
						// the same as "open" and then "create room"
						MatchLog::event("ui: open room button of the empty list pressed");
						chooseRoomKind(TRUE);
						roomsCreate();
						updateRoomHere();
					}
					else if (listboxRooms != nullptr && control == buttonRoomsRefresh)
					{
						s_listNote.clear();
						s_listNext = timeGetTime();	// updateOpenRooms asks, the helper keeps to the limit of Epic
					}
					break;
				}
				if ( controlID == buttonBackID )
				{
					UnicodeString name;
					name = GadgetTextEntryGetText(editPlayerName);

					LANPreferences prefs;
					prefs["UserName"] = UnicodeStringToQuotedPrintable(name);
					prefs.write();

					name.truncateTo(g_lanPlayerNameLength);
					TheLAN->RequestSetName(name);

					buttonPushed = true;
					LANbuttonPushed = true;
					TheShell->pop();
				}
				else if (controlID == buttonHostID)
				{
					HostDirectConnectGame();
				}
				else if (controlID == buttonJoinID)
				{
					JoinDirectConnectGame();
				}
				break;
			}

		case GLM_SELECTED:
			{
				if (!buttonPushed && listboxRooms != nullptr && (GameWindow *)mData1 == listboxRooms && (Int)mData2 >= 0)
					joinShownRoom((Int)mData2);
				break;
			}

		case GEM_EDIT_DONE:
			{
				break;
			}
		default:
			return MSG_IGNORED;

	}

	return MSG_HANDLED;
}
