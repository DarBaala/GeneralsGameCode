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
#include "GameNetwork/RoomLink.h"
#include "GameClient/GadgetPushButton.h"
#include "GameClient/MessageBox.h"
#include "Common/MatchLog.h"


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
static Int s_roomsGuestOf = 0;						///< the number of the owner whose game this player is in as a guest
static Bool s_roomsBackPressed = FALSE;		///< the player pressed Back in the game options screen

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

static void roomsDeleteLan()
{
	delete TheLAN;
	TheLAN = nullptr;
	s_roomsLanStarted = FALSE;
	s_roomsCodeShown = FALSE;
}

static void roomsShowState()
{
	const RoomLink::State state = RoomLink::getState();
	GadgetStaticTextSetText(staticLocalIP, RoomLink::getStatusText());
	const Bool ready = state == RoomLink::STATE_READY || state == RoomLink::STATE_STARTING;
	if (buttonHost)
		buttonHost->winEnable(ready && s_roomsReturnCode.isEmpty());
	if (buttonJoin)
		buttonJoin->winEnable(ready && s_roomsReturnCode.isEmpty());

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
	TheLAN->RequestSetName(roomsPlayerName());
	s_roomsLanStarted = TRUE;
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
		const UnicodeString text = RoomLink::getStatusText();
		if (text.compare(GadgetStaticTextGetText(staticLocalIP)) != 0)
			GadgetStaticTextSetText(staticLocalIP, text);
	}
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
	if (me == owner)
	{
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
		}
		return;
	}
	const RoomLink::PeerState ownerState = RoomLink::getPeerState(owner);
	if (TheLAN->GetMyGame() != nullptr)
		s_roomsGuestOf = owner;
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
static const Real LOOK_LEFT = 96.0f;
static const Real LOOK_WIDTH = 700.0f;
static const Real LOOK_JOIN_WIDTH = 220.0f;

static UnicodeString getMenuText(MenuText::Id id)
{
	return UnicodeString(MenuText::get(id));
}

static void paintConnect(GameWindow *, const MenuStyle::Page &page)
{
	page.shadeLeft();
	page.text(getMenuText(s_roomsMode ? MenuText::FRIENDS : MenuText::DIRECT_TITLE), LOOK_LEFT, 52.0f, 1200.0f, 76.0f, 50.0f, MenuStyle::LIGHT, MenuStyle::WHITE);
	if (s_roomsMode)
		page.text(getMenuText(MenuText::FRIENDS_HINT), LOOK_LEFT, 128.0f, 1200.0f, 34.0f, 24.0f, MenuStyle::REGULAR, MenuStyle::TEXT_SOFT);
	page.text(getMenuText(MenuText::FRIENDS_TITLE_NAME), LOOK_LEFT, 214.0f, LOOK_WIDTH, 34.0f, 22.0f, MenuStyle::REGULAR, MenuStyle::TEXT_SOFT);
	page.line(LOOK_LEFT, 346.0f, LOOK_WIDTH, MenuStyle::LINE);
	page.text(getMenuText(s_roomsMode ? MenuText::FRIENDS_ENTER_CODE : MenuText::DIRECT_REMOTE), LOOK_LEFT, 492.0f, LOOK_WIDTH, 34.0f, 22.0f,
		MenuStyle::REGULAR, MenuStyle::TEXT_SOFT);
	page.line(LOOK_LEFT, 624.0f, LOOK_WIDTH, MenuStyle::LINE);
	const UnicodeString state = staticLocalIP != nullptr ? GadgetStaticTextGetText(staticLocalIP) : UnicodeString::TheEmptyString;
	if (s_roomsMode)
		page.paragraph(state, LOOK_LEFT, 650.0f, LOOK_WIDTH, 24.0f, MenuStyle::REGULAR, MenuStyle::TEXT);
	else
	{
		page.text(getMenuText(MenuText::DIRECT_ADDRESS), LOOK_LEFT, 646.0f, LOOK_WIDTH, 40.0f, 24.0f, MenuStyle::REGULAR, MenuStyle::TEXT_SOFT);
		page.text(state, LOOK_LEFT, 646.0f, LOOK_WIDTH, 40.0f, 24.0f, MenuStyle::REGULAR, MenuStyle::WHITE, MenuStyle::RIGHT);
		if (s_addressWrong && GadgetComboBoxGetText(comboboxRemoteIP).compare(s_wrongAddress) == 0)
			page.text(getMenuText(MenuText::DIRECT_ADDRESS_WRONG), LOOK_LEFT, 590.0f, LOOK_WIDTH, 32.0f, 22.0f, MenuStyle::REGULAR, MenuStyle::ACCENT);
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
	page.place(buttonHost, LOOK_LEFT, 382.0f, LOOK_WIDTH, 76.0f);
	MenuStyle::Look &create = MenuStyle::dress(buttonHost, MenuStyle::PRIMARY);
	create.title = getMenuText(s_roomsMode ? MenuText::FRIENDS_CREATE : MenuText::DIRECT_CREATE);
	if (s_roomsMode)
		create.hint = getMenuText(MenuText::FRIENDS_CREATE_HINT);
	const UnicodeString join = getMenuText(s_roomsMode ? MenuText::FRIENDS_JOIN : MenuText::DIRECT_JOIN);
	const Real joinWidth = max(LOOK_JOIN_WIDTH, page.textWidth(join, 26.0f, MenuStyle::REGULAR) + 60.0f);
	page.place(comboboxRemoteIP, LOOK_LEFT, 530.0f, LOOK_WIDTH - joinWidth - 12.0f, 58.0f);
	MenuStyle::dress(comboboxRemoteIP, MenuStyle::COMBO).quiet = s_roomsMode;
	page.place(buttonJoin, LOOK_LEFT + LOOK_WIDTH - joinWidth, 530.0f, joinWidth, 58.0f);
	MenuStyle::dress(buttonJoin, MenuStyle::BUTTON).title = join;
	const UnicodeString back = getMenuText(MenuText::BACK);
	page.place(buttonBack, LOOK_LEFT, page.height() - 114.0f, page.textWidth(back, 26.0f, MenuStyle::REGULAR) + 76.0f, 72.0f);
	MenuStyle::dress(buttonBack, MenuStyle::BUTTON).title = back;
	for (GameWindow *control : controls)
		control->winHide(FALSE);
	GadgetComboBoxGetDropDownButton(comboboxRemoteIP)->winHide(s_roomsMode);	// there is no list of codes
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
	s_roomsReturnCode.clear();
	buttonPushed = true;
	LANbuttonPushed = true;
	TheShell->pop();
}

static void roomsCreate()
{
	roomsPlayerName();
	RoomLink::create();
	roomsShowState();
}

static void roomsJoin()
{
	roomsPlayerName();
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

	GadgetTextEntrySetText(editPlayerName, name);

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

		case GEM_EDIT_DONE:
			{
				break;
			}
		default:
			return MSG_IGNORED;

	}

	return MSG_HANDLED;
}
