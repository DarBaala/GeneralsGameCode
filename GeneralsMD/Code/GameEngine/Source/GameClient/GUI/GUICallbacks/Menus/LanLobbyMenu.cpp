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
// FILE: LanLobbyMenu.cpp
// Author: Chris Huybregts, October 2001
// Description: Lan Lobby Menu
///////////////////////////////////////////////////////////////////////////////////////

// INCLUDES ///////////////////////////////////////////////////////////////////////////////////////
#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameNetwork/DisconnectManager.h"
#include "Common/crc.h"
#include "Common/GameEngine.h"
#include "Common/GlobalData.h"
#include "Common/MultiplayerSettings.h"
#include "Common/NameKeyGenerator.h"
#include "Common/Player.h"
#include "Common/PlayerTemplate.h"
#include "Common/QuotedPrintable.h"
#include "Common/OptionPreferences.h"
#include "GameClient/AnimateWindowManager.h"
#include "GameClient/ClientInstance.h"
#include "GameClient/GameText.h"
#include "GameClient/MapUtil.h"
#include "GameClient/Mouse.h"
#include "GameClient/WindowLayout.h"
#include "GameClient/Gadget.h"
#include "GameClient/Shell.h"
#include "GameClient/ShellHooks.h"
#include "GameClient/KeyDefs.h"
#include "GameClient/GameInfoWindow.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/GadgetListBox.h"
#include "GameClient/GadgetPushButton.h"
#include "GameClient/GadgetTextEntry.h"
#include "GameClient/MenuText.h"
#include "GameClient/MenuStyle.h"
#include "GameClient/MessageBox.h"
#include "GameClient/GameWindowTransitions.h"
#include "GameLogic/GameLogic.h"
#include "GameNetwork/AdapterChoice.h"
#include "GameNetwork/IPEnumeration.h"
#include "GameNetwork/LANAPICallbacks.h"
#include "GameNetwork/LANGameInfo.h"
#include "GameNetwork/MatchReturn.h"
#include "Common/MatchLog.h"

Bool LANisShuttingDown = false;
Bool LANbuttonPushed = false;
Bool LANSocketErrorDetected = FALSE;
char *LANnextScreen = nullptr;

static Int	initialGadgetDelay = 2;
static Bool justEntered = FALSE;



LANPreferences::LANPreferences()
{
	loadFromIniFile();
}

LANPreferences::~LANPreferences()
{
}

Bool LANPreferences::loadFromIniFile()
{
	if (rts::ClientInstance::getInstanceId() > 1u)
	{
		AsciiString fname;
		fname.format("Network_Instance%.2u.ini", rts::ClientInstance::getInstanceId());
		return load(fname);
	}

	return load("Network.ini");
}

UnicodeString LANPreferences::getUserName()
{
	UnicodeString ret;

	LANPreferences::const_iterator it = find("UserName");
	if (it != end())
	{
		// Found an user name. Use it if valid.
		ret = QuotedPrintableToUnicodeString(it->second);
		ret.trim();
		if (!ret.isEmpty())
		{
			return ret;
		}
	}

	if (rts::ClientInstance::getInstanceId() > 1u)
	{
		// TheSuperHackers @feature Use the instance id as default user name
		// to avoid duplicate names for multiple client instances.
		ret.format(L"Instance%.2d", rts::ClientInstance::getInstanceId());
		return ret;
	}

	// Use machine name as default user name.
	IPEnumeration IPs;
	ret.translate(IPs.getMachineName());
	return ret;
}

Int LANPreferences::getPreferredColor()
{
	Int ret;
	LANPreferences::const_iterator it = find("Color");
	if (it == end())
	{
		return -1;
	}

	ret = atoi(it->second.str());
	if (ret < -1 || ret >= TheMultiplayerSettings->getNumColors())
		ret = -1;

	return ret;
}

Int LANPreferences::getPreferredFaction()
{
	Int ret;
	LANPreferences::const_iterator it = find("PlayerTemplate");
	if (it == end())
	{
		return PLAYERTEMPLATE_RANDOM;
	}

	ret = atoi(it->second.str());
	if (ret == PLAYERTEMPLATE_OBSERVER || ret < PLAYERTEMPLATE_MIN || ret >= ThePlayerTemplateStore->getPlayerTemplateCount())
		ret = PLAYERTEMPLATE_RANDOM;

	if (ret >= 0)
	{
		const PlayerTemplate *fac = ThePlayerTemplateStore->getNthPlayerTemplate(ret);
		if (!fac)
			ret = PLAYERTEMPLATE_RANDOM;
		else if (fac->getStartingBuilding().isEmpty())
			ret = PLAYERTEMPLATE_RANDOM;
	}

	return ret;
}

Bool LANPreferences::usesSystemMapDir()
{
	OptionPreferences::const_iterator it = find("UseSystemMapDir");
	if (it == end())
		return TRUE;

	if (stricmp(it->second.str(), "yes") == 0) {
		return TRUE;
	}
	return FALSE;
}

AsciiString LANPreferences::getPreferredMap()
{
	AsciiString ret;
	LANPreferences::const_iterator it = find("Map");
	if (it == end())
	{
		ret = getDefaultMap(TRUE);
		return ret;
	}

	ret = QuotedPrintableToAsciiString(it->second);
	ret.trim();
	if (ret.isEmpty() || !isValidMap(ret, TRUE))
	{
		ret = getDefaultMap(TRUE);
		return ret;
	}

	return ret;
}

Int LANPreferences::getNumRemoteIPs()
{
	Int ret;
	LANPreferences::const_iterator it = find("NumRemoteIPs");
	if (it == end())
	{
		ret = 0;
		return ret;
	}

	ret = atoi(it->second.str());
	return ret;
}

UnicodeString LANPreferences::getRemoteIPEntry(Int i)
{
	UnicodeString ret;
	AsciiString key;
	key.format("RemoteIP%d", i);

	AsciiString ipstr;
	AsciiString asciientry;

	LANPreferences::const_iterator it = find(key.str());
	if (it == end())
	{
		asciientry = "";
		return ret;
	}

	asciientry = it->second;

	asciientry.nextToken(&ipstr, ":");
	if (!asciientry.isEmpty())
		asciientry.set(asciientry.str() + 1); // skip the ':'

	ret.translate(ipstr);
	if (!asciientry.isEmpty())
	{
		ret.concat(L"(");
		ret.concat(QuotedPrintableToUnicodeString(asciientry));
		ret.concat(L")");
	}

	return ret;
}

static const char superweaponRestrictionKey[] = "SuperweaponRestrict";

Bool LANPreferences::getSuperweaponRestricted() const
{
  LANPreferences::const_iterator it = find(superweaponRestrictionKey);
  if (it == end())
  {
    return false;
  }

  return ( it->second.compareNoCase( "yes" ) == 0 );
}

void LANPreferences::setSuperweaponRestricted( Bool superweaponRestricted )
{
  (*this)[superweaponRestrictionKey] = superweaponRestricted ? "Yes" : "No";
}

static const char startingCashKey[] = "StartingCash";
Money LANPreferences::getStartingCash() const
{
  LANPreferences::const_iterator it = find(startingCashKey);
  if (it == end())
  {
    return TheMultiplayerSettings->getDefaultStartingMoney();
  }

  Money money;
  money.deposit( strtoul( it->second.str(), nullptr, 10 ), FALSE, FALSE );

  return money;
}

void LANPreferences::setStartingCash( const Money & startingCash )
{
  AsciiString option;

  option.format( "%d", startingCash.countMoney() );

  (*this)[startingCashKey] = option;
}

// PRIVATE DATA ///////////////////////////////////////////////////////////////////////////////////


// window ids ------------------------------------------------------------------------------
static NameKeyType parentLanLobbyID = NAMEKEY_INVALID;
static NameKeyType buttonBackID = NAMEKEY_INVALID;
static NameKeyType buttonClearID = NAMEKEY_INVALID;
static NameKeyType buttonHostID = NAMEKEY_INVALID;
static NameKeyType buttonJoinID = NAMEKEY_INVALID;
static NameKeyType buttonDirectConnectID = NAMEKEY_INVALID;
static NameKeyType buttonChatID = NAMEKEY_INVALID;
static NameKeyType staticToolTipID = NAMEKEY_INVALID;
static NameKeyType textEntryPlayerNameID = NAMEKEY_INVALID;
static NameKeyType textEntryChatID = NAMEKEY_INVALID;
static NameKeyType listboxPlayersID = NAMEKEY_INVALID;
static NameKeyType staticTextGameInfoID = NAMEKEY_INVALID;


// Window Pointers ------------------------------------------------------------------------
static GameWindow *parentLanLobby = nullptr;
static GameWindow *buttonBack = nullptr;
static GameWindow *buttonClear = nullptr;
static GameWindow *buttonHost = nullptr;
static GameWindow *buttonJoin = nullptr;
static GameWindow *buttonDirectConnect = nullptr;
static GameWindow *buttonChat = nullptr;
static GameWindow *staticToolTip = nullptr;
static GameWindow *textEntryPlayerName = nullptr;
static GameWindow *textEntryChat = nullptr;
static GameWindow *staticTextGameInfo = nullptr;
static GameWindow *buttonReturn = nullptr;	///< TheSuperHackers @feature the return into the match the game was closed in, see MatchReturn

//external declarations of the Gadgets the callbacks can use
NameKeyType listboxChatWindowID = NAMEKEY_INVALID;
GameWindow *listboxChatWindow = nullptr;
GameWindow *listboxPlayers = nullptr;
NameKeyType listboxGamesID = NAMEKEY_INVALID;
GameWindow *listboxGames = nullptr;

// hack to disable framerate limiter in LAN games
//static Bool shellmapOn;
static Bool useFpsLimit;
static UnicodeString defaultName;

static void playerTooltip(GameWindow *window,
													WinInstanceData *instData,
													UnsignedInt mouse)
{
	Int x, y, row, col;
	x = LOLONGTOSHORT(mouse);
	y = HILONGTOSHORT(mouse);

	GadgetListBoxGetEntryBasedOnXY(window, x, y, row, col);

	if (row == -1 || col == -1)
	{
		//TheMouse->setCursorTooltip( TheGameText->fetch("TOOLTIP:LobbyPlayers") );
		return;
	}

	UnsignedInt playerIP = (UnsignedInt)(uintptr_t)GadgetListBoxGetItemData( window, row, col );
	LANPlayer *player = TheLAN->LookupPlayer(playerIP);
	if (!player)
	{
		DEBUG_CRASH(("No player info in listbox!"));
		//TheMouse->setCursorTooltip( TheGameText->fetch("TOOLTIP:LobbyPlayers") );
		return;
	}

	setLANPlayerTooltip(player);
}


//-------------------------------------------------------------------------------------------------
/** Initialize the Lan Lobby Menu */
//-------------------------------------------------------------------------------------------------
/** TheSuperHackers @feature DarBaala 26/12/2026 The button for the return into the match this computer left when the game
    closed. The layout file has no such button: it is made at run time with the look of Direct Connect, below it, and only
    while a usable return file is there (MatchReturn::isOffered). */
static void createReturnButton()
{
	buttonReturn = nullptr;
	// a match of a room goes back through the rooms screen, which enters the room first
	if (buttonDirectConnect == nullptr || !MatchReturn::isOffered(nullptr) || MatchReturn::getRoomCode(nullptr))
		return;

	Int x = 0, y = 0, width = 0, height = 0;
	buttonDirectConnect->winGetPosition(&x, &y);
	buttonDirectConnect->winGetSize(&width, &height);
	const WinInstanceData *look = buttonDirectConnect->winGetInstanceData();

	WinInstanceData instData;
	instData.init();
	BitSet(instData.m_style, GWS_PUSH_BUTTON | GWS_MOUSE_TRACK);
	memcpy(instData.m_enabledDrawData, look->m_enabledDrawData, sizeof(instData.m_enabledDrawData));
	memcpy(instData.m_disabledDrawData, look->m_disabledDrawData, sizeof(instData.m_disabledDrawData));
	memcpy(instData.m_hiliteDrawData, look->m_hiliteDrawData, sizeof(instData.m_hiliteDrawData));
	instData.m_enabledText = look->m_enabledText;
	instData.m_disabledText = look->m_disabledText;
	instData.m_hiliteText = look->m_hiliteText;
	instData.m_font = look->m_font;
	// the owner gets GBM_SELECTED; init() leaves it empty and the click would be dropped (the layout loader sets the parent)
	instData.m_owner = look->m_owner;

	// The window system hit-tests a child only inside its parent. Below Direct Connect the button may lie outside the frame of
	// Direct Connect, where it is drawn but never clicked: then it goes into the next parent that holds it, at the same place.
	GameWindow *parent = buttonDirectConnect->winGetParent();
	Int buttonX = x;
	Int buttonY = y + height + 6;
	Int levels = 0;
	while (parent != nullptr && parent->winGetParent() != nullptr)
	{
		Int parentWidth = 0, parentHeight = 0;
		parent->winGetSize(&parentWidth, &parentHeight);
		if (buttonX >= 0 && buttonY >= 0 && buttonX + width <= parentWidth && buttonY + height <= parentHeight)
			break;
		Int parentX = 0, parentY = 0;
		parent->winGetPosition(&parentX, &parentY);
		buttonX += parentX;
		buttonY += parentY;
		parent = parent->winGetParent();
		++levels;
	}
	buttonReturn = TheWindowManager->gogoGadgetPushButton(parent,
		buttonDirectConnect->winGetStatus() | WIN_STATUS_ENABLED, buttonX, buttonY, width, height, &instData, look->m_font, FALSE);
	if (levels > 0)
		MatchLog::event("ui: return button placed %d window level(s) above Direct Connect, it lies outside its frame", levels);
	if (buttonReturn != nullptr)
	{
		GadgetButtonSetText(buttonReturn, UnicodeString(MatchReturn::getText(MatchReturn::TEXT_BUTTON)));
		Int screenX = 0, screenY = 0;
		buttonReturn->winGetScreenPosition(&screenX, &screenY);
		MatchLog::event("ui: return button at %d,%d size %d,%d", screenX, screenY, width, height);
	}
}

// TheSuperHackers @feature DarBaala 28/12/2026 The look of MenuStyle: the name, below it the games, the chosen game and the
// players, then the chat. The windows of the layout file and their handlers stay.
static const Real LOBBY_LEFT = 96.0f;
static const Real LOBBY_WIDTH = 1728.0f;
static const Real LOBBY_TOP = 252.0f;					///< of the three lists
static const Real LOBBY_ENTRY = 48.0f;
static const Real LOBBY_BUTTON = 72.0f;
static const Real LOBBY_NAME_WIDTH = 420.0f;

struct LobbyColumn
{
	Real x, width;
	MenuText::Id title;
};
static const LobbyColumn LOBBY_COLUMNS[] =
{
	{ LOBBY_LEFT, 640.0f, MenuText::LAN_GAMES },
	{ LOBBY_LEFT + 664.0f, 560.0f, MenuText::LAN_GAME },
	{ LOBBY_LEFT + 1248.0f, 480.0f, MenuText::REPLAY_PLAYERS },
};

static UnicodeString getLobbyText(MenuText::Id id)
{
	return UnicodeString(MenuText::get(id));
}

static Real getLobbyFooter(const MenuStyle::Page &page)
{
	return page.height() - 114.0f;
}

/// The lists and the chat share what is left of the height.
static Real getLobbyListHeight(const MenuStyle::Page &page)
{
	return (getLobbyFooter(page) - 72.0f - LOBBY_TOP - 36.0f) * 0.6f;
}

static void paintLobby(GameWindow *, const MenuStyle::Page &)
{
	const MenuStyle::Page page(MenuStyle::PAGE_WIDTH);
	page.shade(0.93f);
	page.text(getLobbyText(MenuText::LAN), LOBBY_LEFT, 52.0f, 1200.0f, 76.0f, 50.0f, MenuStyle::LIGHT, MenuStyle::WHITE);
	page.text(getLobbyText(MenuText::FRIENDS_TITLE_NAME), LOBBY_LEFT, 142.0f, 300.0f, LOBBY_ENTRY, 23.0f, MenuStyle::REGULAR, MenuStyle::TEXT_SOFT);
	for (Int i = 0; i < ARRAY_SIZE(LOBBY_COLUMNS); ++i)
	{
		const LobbyColumn &column = LOBBY_COLUMNS[i];
		page.text(getLobbyText(column.title), column.x, LOBBY_TOP - 40.0f, column.width, 36.0f, 20.0f, MenuStyle::REGULAR, MenuStyle::TEXT_DIM);
		page.fill(column.x, LOBBY_TOP, column.width, getLobbyListHeight(page), (Color)0x0DFFFFFF);
	}
	Int selected = -1;
	GadgetListBoxGetSelected(listboxGames, &selected);
	const Bool isEmpty = GadgetListBoxGetNumEntries(listboxGames) == 0;
	if (isEmpty)
		page.paragraph(getLobbyText(MenuText::LAN_NO_GAMES), LOBBY_COLUMNS[0].x + 14.0f, LOBBY_TOP + 12.0f, LOBBY_COLUMNS[0].width - 28.0f, 22.0f,
			MenuStyle::REGULAR, MenuStyle::TEXT_DIM);
	else if (selected < 0)
		page.paragraph(getLobbyText(MenuText::LAN_CHOOSE), LOBBY_COLUMNS[1].x + 14.0f, LOBBY_TOP + 12.0f, LOBBY_COLUMNS[1].width - 28.0f, 22.0f,
			MenuStyle::REGULAR, MenuStyle::TEXT_DIM);
}

static void paintSendSign(GameWindow *window, const MenuStyle::Page &page)
{
	Real x, y, width, height;
	page.getPlace(window, x, y, width, height);
	page.icon(MenuStyle::ICON_CHEVRON_RIGHT, x + (width - 11.0f) * 0.5f, y + (height - 20.0f) * 0.5f, 11.0f, 20.0f, MenuStyle::ACCENT);
}

static MenuStyle::Look &showLobbyControl(const MenuStyle::Page &page, GameWindow *control, MenuStyle::Kind kind, Real x, Real y, Real width, Real height)
{
	if (control->winGetParent() != parentLanLobby)
		control->winSetParent(parentLanLobby);
	control->winSetOwner(parentLanLobby);
	page.place(control, x, y, width, height);
	control->winHide(FALSE);
	return MenuStyle::dress(control, kind);
}

/// Before the lists are filled.
static void openLook()
{
	const MenuStyle::Page page(MenuStyle::PAGE_WIDTH);
	MenuStyle::hideAll(parentLanLobby);
	MenuStyle::Page::placeFullScreen(parentLanLobby);
	MenuStyle::dress(parentLanLobby, MenuStyle::PAGE).paint = paintLobby;

	Real x = LOBBY_LEFT + page.textWidth(getLobbyText(MenuText::FRIENDS_TITLE_NAME), 23.0f, MenuStyle::REGULAR) + 24.0f;
	showLobbyControl(page, textEntryPlayerName, MenuStyle::ENTRY, x, 142.0f, LOBBY_NAME_WIDTH, LOBBY_ENTRY);
	x += LOBBY_NAME_WIDTH + 12.0f;
	const UnicodeString clear = getLobbyText(MenuText::CHAT_CLEAR);
	MenuStyle::Look &clearLook = showLobbyControl(page, buttonClear, MenuStyle::BUTTON, x, 142.0f,
		page.textWidth(clear, 22.0f, MenuStyle::REGULAR) + 44.0f, LOBBY_ENTRY);
	clearLook.title = clear;
	clearLook.size = 22.0f;

	const Real listHeight = getLobbyListHeight(page);
	showLobbyControl(page, listboxGames, MenuStyle::LIST, LOBBY_COLUMNS[0].x, LOBBY_TOP, LOBBY_COLUMNS[0].width, listHeight).arrow = TRUE;
	MenuStyle::setRowHeight(listboxGames, 44.0f);
	showLobbyControl(page, listboxPlayers, MenuStyle::LIST, LOBBY_COLUMNS[2].x, LOBBY_TOP, LOBBY_COLUMNS[2].width, listHeight);
	MenuStyle::setRowHeight(listboxPlayers, 40.0f);
	// only the place of the window with the chosen game
	showLobbyControl(page, staticTextGameInfo, MenuStyle::NONE, LOBBY_COLUMNS[1].x, LOBBY_TOP, LOBBY_COLUMNS[1].width, listHeight);

	const Real footer = getLobbyFooter(page);
	const Real entryTop = footer - 72.0f;
	const Real chatTop = LOBBY_TOP + listHeight + 24.0f;
	showLobbyControl(page, listboxChatWindow, MenuStyle::LIST, LOBBY_LEFT, chatTop, LOBBY_WIDTH, entryTop - 12.0f - chatTop).quiet = TRUE;
	showLobbyControl(page, textEntryChat, MenuStyle::ENTRY, LOBBY_LEFT, entryTop, LOBBY_WIDTH - LOBBY_ENTRY - 10.0f, LOBBY_ENTRY).hint
		= getLobbyText(MenuText::MESSAGE);
	MenuStyle::Look &send = showLobbyControl(page, buttonChat, MenuStyle::BUTTON, LOBBY_LEFT + LOBBY_WIDTH - LOBBY_ENTRY, entryTop, LOBBY_ENTRY, LOBBY_ENTRY);
	send.title = UnicodeString(L" ");
	send.paint = paintSendSign;

	const Real create = 300.0f;
	const UnicodeString join = getLobbyText(MenuText::DIRECT_JOIN);
	const Real joinWidth = page.textWidth(join, 26.0f, MenuStyle::REGULAR) + 76.0f;
	const Real right = LOBBY_LEFT + LOBBY_WIDTH;
	showLobbyControl(page, buttonHost, MenuStyle::PRIMARY, right - create, footer, create, LOBBY_BUTTON).title = getLobbyText(MenuText::DIRECT_CREATE);
	showLobbyControl(page, buttonJoin, MenuStyle::BUTTON, right - create - 16.0f - joinWidth, footer, joinWidth, LOBBY_BUTTON).title = join;

	const UnicodeString back = getLobbyText(MenuText::BACK);
	Real width = page.textWidth(back, 26.0f, MenuStyle::REGULAR) + 76.0f;
	showLobbyControl(page, buttonBack, MenuStyle::BUTTON, LOBBY_LEFT, footer, width, LOBBY_BUTTON).title = back;
	x = LOBBY_LEFT + width + 16.0f;
	const UnicodeString direct = getLobbyText(MenuText::DIRECT_TITLE);
	width = page.textWidth(direct, 26.0f, MenuStyle::REGULAR) + 76.0f;
	showLobbyControl(page, buttonDirectConnect, MenuStyle::BUTTON, x, footer, width, LOBBY_BUTTON).title = direct;
}

/// Beside Direct Connect, when there is a match to go back to.
static void showReturnButton()
{
	if (buttonReturn == nullptr)
		return;
	const MenuStyle::Page page(MenuStyle::PAGE_WIDTH);
	Real x, y, width, height;
	page.getPlace(buttonDirectConnect, x, y, width, height);
	const UnicodeString title(MatchReturn::getText(MatchReturn::TEXT_BUTTON));
	x += width + 16.0f;
	width = page.textWidth(title, 26.0f, MenuStyle::REGULAR) + 76.0f;
	showLobbyControl(page, buttonReturn, MenuStyle::BUTTON, x, y, width, height).title = title;
}

void LanLobbyMenuInit( WindowLayout *layout, void *userData )
{
	LANnextScreen = nullptr;
	LANbuttonPushed = false;
	LANisShuttingDown = false;

	// get the ids for our controls
	parentLanLobbyID = TheNameKeyGenerator->nameToKey( "LanLobbyMenu.wnd:LanLobbyMenuParent" );
	buttonBackID = TheNameKeyGenerator->nameToKey( "LanLobbyMenu.wnd:ButtonBack" );
	buttonClearID = TheNameKeyGenerator->nameToKey( "LanLobbyMenu.wnd:ButtonClear" );
	buttonHostID = TheNameKeyGenerator->nameToKey( "LanLobbyMenu.wnd:ButtonHost" );
	buttonJoinID = TheNameKeyGenerator->nameToKey( "LanLobbyMenu.wnd:ButtonJoin" );
	buttonDirectConnectID = TheNameKeyGenerator->nameToKey( "LanLobbyMenu.wnd:ButtonDirectConnect" );
	buttonChatID = TheNameKeyGenerator->nameToKey( "LanLobbyMenu.wnd:ButtonEmote" ); // TODO Rename ButtonEmote to ButtonChat in .wnd file
	staticToolTipID = TheNameKeyGenerator->nameToKey( "LanLobbyMenu.wnd:StaticToolTip" );
	textEntryPlayerNameID = TheNameKeyGenerator->nameToKey( "LanLobbyMenu.wnd:TextEntryPlayerName" );
	textEntryChatID = TheNameKeyGenerator->nameToKey( "LanLobbyMenu.wnd:TextEntryChat" );
	listboxPlayersID = TheNameKeyGenerator->nameToKey( "LanLobbyMenu.wnd:ListboxPlayers" );
	listboxChatWindowID = TheNameKeyGenerator->nameToKey( "LanLobbyMenu.wnd:ListboxChatWindowLanLobby" );
	listboxGamesID = TheNameKeyGenerator->nameToKey( "LanLobbyMenu.wnd:ListboxGames" );
	staticTextGameInfoID = TheNameKeyGenerator->nameToKey( "LanLobbyMenu.wnd:StaticTextGameInfo" );


	// Get pointers to the window buttons
	parentLanLobby = TheWindowManager->winGetWindowFromId( nullptr, parentLanLobbyID );
	buttonBack = TheWindowManager->winGetWindowFromId( nullptr,  buttonBackID);
	buttonClear = TheWindowManager->winGetWindowFromId( nullptr,  buttonClearID);
	buttonHost = TheWindowManager->winGetWindowFromId( nullptr, buttonHostID );
	buttonJoin = TheWindowManager->winGetWindowFromId( nullptr, buttonJoinID );
	buttonDirectConnect = TheWindowManager->winGetWindowFromId( nullptr, buttonDirectConnectID );
	buttonChat = TheWindowManager->winGetWindowFromId( nullptr,buttonChatID  );
	staticToolTip = TheWindowManager->winGetWindowFromId( nullptr, staticToolTipID );
	textEntryPlayerName = TheWindowManager->winGetWindowFromId( nullptr, textEntryPlayerNameID );
	textEntryChat = TheWindowManager->winGetWindowFromId( nullptr, textEntryChatID );
	listboxPlayers = TheWindowManager->winGetWindowFromId( nullptr, listboxPlayersID );
	listboxChatWindow = TheWindowManager->winGetWindowFromId( nullptr, listboxChatWindowID );
	listboxGames = TheWindowManager->winGetWindowFromId( nullptr, listboxGamesID );
	staticTextGameInfo = TheWindowManager->winGetWindowFromId( nullptr, staticTextGameInfoID );
	listboxPlayers->winSetTooltipFunc(playerTooltip);

	if (MenuStyle::isActive())
		openLook();

	// Show Menu
	layout->hide( FALSE );

	// Init LAN API Singleton
	if (!TheLAN)
	{
		TheLAN = NEW LANAPI();	/// @todo clh delete TheLAN and
		useFpsLimit = TheGlobalData->m_useFpsLimit;
	}
	else
	{
		TheWritableGlobalData->m_useFpsLimit = useFpsLimit;
		TheLAN->reset();
	}

	// Choose an IP address, then initialize the LAN singleton
	UnsignedInt IP = TheGlobalData->m_defaultIP;
	IPEnumeration IPs;
	const WideChar* IPSource;
	// TheSuperHackers @feature The address chosen by the player while an adapter that is up has it, else Radmin VPN,
	// Hamachi, home network, the rest. Copies on one computer for tests keep their own 127.x address.
	if (!rts::ClientInstance::isMultiInstance())
	{
		const UnsignedInt chosenIP = AdapterChoice::chooseForThisComputer(IP);
		if (chosenIP != 0)
			IP = chosenIP;
	}
	if (!IP)
	{
		EnumeratedIP *IPlist = IPs.getAddresses();
		/*
		while (IPlist && IPlist->getNext())
		{
			IPlist = IPlist->getNext();
		}
		*/
		DEBUG_ASSERTCRASH(IPlist, ("No IP addresses found!"));
		if (!IPlist)
		{
			/// @todo: display error and exit lan lobby if no IPs are found
		}

		IPSource = L"Local IP chosen";
		IP = IPlist->getIP();
	}
	else
	{
		IPSource = L"Default local IP";
	}
#if defined(RTS_DEBUG)
	UnicodeString str;
	str.format(L"%s: %d.%d.%d.%d", IPSource, PRINTF_IP_AS_4_INTS(IP));
	GadgetListBoxAddEntryText(listboxChatWindow, str, chatSystemColor, -1, 0);
#endif

	// TheSuperHackers @fix The address comes first: init() opens the port on the address it has, and a new LANAPI has none,
	// so the port was open on all addresses for a moment and Windows asked about the firewall for a new exe.
	if (TheLAN->SetLocalIP(IP) == FALSE) {
		LANSocketErrorDetected = TRUE;
	}
	// TheLAN->init() sets us to be in a LAN menu screen automatically.
	TheLAN->init();

	// TheSuperHackers @feature Shows the address in use, so that friends can see they are in the same network.
	{
		UnicodeString addressLine;
		addressLine.format(L"%ls: %d.%d.%d.%d (%ls)", MenuText::get(MenuText::YOUR_ADDRESS),
			PRINTF_IP_AS_4_INTS(IP), AdapterChoice::kindText(AdapterChoice::kindOfAddress(IP)));
		// back from Direct Connect or a game the line is still there
		const Int lines = GadgetListBoxGetNumEntries(listboxChatWindow);
		if (lines <= 0 || GadgetListBoxGetText(listboxChatWindow, lines - 1, 0).compare(addressLine) != 0)
			GadgetListBoxAddEntryText(listboxChatWindow, addressLine, chatSystemColor, -1, 0);
	}

	//Initialize the gadgets on the window
	//UnicodeString	txtInput;
	//txtInput.translate(IPs.getMachineName());
	LANPreferences prefs;
	defaultName = prefs.getUserName();
	defaultName.truncateTo(g_lanPlayerNameLength);

	GadgetTextEntrySetText( textEntryPlayerName, defaultName);
	// Clear the text entry line
	GadgetTextEntrySetText(textEntryChat, UnicodeString::TheEmptyString);

	GadgetListBoxReset(listboxPlayers);
	GadgetListBoxReset(listboxGames);

	defaultName.truncateTo(g_lanPlayerNameLength);
	TheLAN->RequestSetName(defaultName);
	TheLAN->RequestLocations();

	/*
	UnicodeString unicodeChat;

	unicodeChat = L"Local IP list:";
	GadgetListBoxAddEntryText(listboxChatWindow, unicodeChat, chatSystemColor, -1, 0);

	IPlist = IPs.getAddresses();
	while (IPlist)
	{
		unicodeChat.translate(IPlist->getIPstring());
		GadgetListBoxAddEntryText(listboxChatWindow, unicodeChat, chatSystemColor, -1, 0);
		IPlist = IPlist->getNext();
	}
	*/

	// Set Keyboard to Main Parent
	//TheWindowManager->winSetFocus( parentLanLobby );
	TheWindowManager->winSetFocus( textEntryChat );
	CreateLANGameInfoWindow(staticTextGameInfo);
	createReturnButton();
	if (MenuStyle::isActive())
		showReturnButton();

	//TheShell->showShellMap(FALSE);
	//shellmapOn = FALSE;
	// coming out of a game, re-load the shell map
	TheShell->showShellMap(TRUE);

	// check for MOTD
	TheLAN->checkMOTD();
	layout->hide(FALSE);
	layout->bringForward();

	justEntered = !MenuStyle::isActive();
	initialGadgetDelay = 2;
	GameWindow *win = TheWindowManager->winGetWindowFromId(nullptr, TheNameKeyGenerator->nameToKey("LanLobbyMenu.wnd:GadgetParent"));
	if(win)
		win->winHide(TRUE);


	// animate controls
	//TheShell->registerWithAnimateManager(parentLanLobby, WIN_ANIMATION_SLIDE_TOP, TRUE);
//	TheShell->registerWithAnimateManager(buttonHost, WIN_ANIMATION_SLIDE_LEFT, TRUE, 600);
//	TheShell->registerWithAnimateManager(buttonJoin, WIN_ANIMATION_SLIDE_LEFT, TRUE, 400);
//	TheShell->registerWithAnimateManager(buttonDirectConnect, WIN_ANIMATION_SLIDE_LEFT, TRUE, 200);
//	//TheShell->registerWithAnimateManager(buttonOptions, WIN_ANIMATION_SLIDE_LEFT, TRUE, 1);
//	TheShell->registerWithAnimateManager(buttonBack, WIN_ANIMATION_SLIDE_RIGHT, TRUE, 1);

}

//-------------------------------------------------------------------------------------------------
/** This is called when a shutdown is complete for this menu */
//-------------------------------------------------------------------------------------------------
static void shutdownComplete( WindowLayout *layout )
{

	LANisShuttingDown = false;

	// hide the layout
	layout->hide( TRUE );

	// our shutdown is complete
	TheShell->shutdownComplete( layout, (LANnextScreen != nullptr) );

	if (LANnextScreen != nullptr)
	{
		TheShell->push(LANnextScreen);
	}

	LANnextScreen = nullptr;

}

//-------------------------------------------------------------------------------------------------
/** Lan Lobby menu shutdown method */
//-------------------------------------------------------------------------------------------------
void LanLobbyMenuShutdown( WindowLayout *layout, void *userData )
{
	LANPreferences prefs;
	prefs["UserName"] = UnicodeStringToQuotedPrintable(GadgetTextEntryGetText( textEntryPlayerName ));
	prefs.write();

	DestroyGameInfoWindow();
	// hide menu
	//layout->hide( TRUE );

	TheLAN->RequestLobbyLeave( true );

	// Reset the LAN singleton
	//TheLAN->reset();

	// our shutdown is complete
	//TheShell->shutdownComplete( layout );
	TheWritableGlobalData->m_useFpsLimit = useFpsLimit;

	LANisShuttingDown = true;

	// if we are shutting down for an immediate pop, skip the animations
	Bool popImmediate = *(Bool *)userData;

	LANSocketErrorDetected = FALSE;

	if( popImmediate || MenuStyle::isActive() )
	{

		shutdownComplete( layout );
		return;

	}

	TheShell->reverseAnimatewindow();
	TheTransitionHandler->reverse("LanLobbyFade");
	//if(	shellmapOn)
//		TheShell->showShellMap(TRUE);
}


//-------------------------------------------------------------------------------------------------
/** Lan Lobby menu update method */
//-------------------------------------------------------------------------------------------------
void LanLobbyMenuUpdate( WindowLayout * layout, void *userData)
{
	if (TheGameLogic->isInShellGame() && TheGameLogic->getFrame() == 1)
	{
		SignalUIInteraction(SHELL_SCRIPT_HOOK_LAN_ENTERED_FROM_GAME);
	}

	if(justEntered)
	{
		if(initialGadgetDelay == 1)
		{
			TheTransitionHandler->setGroup("LanLobbyFade");
			initialGadgetDelay = 2;
			justEntered = FALSE;
		}
		else
			initialGadgetDelay--;
	}

	if(LANisShuttingDown && TheShell->isAnimFinished() && TheTransitionHandler->isFinished())
		shutdownComplete(layout);

	if (TheShell->isAnimFinished() && !LANbuttonPushed && TheLAN)
		TheLAN->update();

	// TheSuperHackers @feature The reason why the lost player flow ended the last match, once.
	{
		const UnicodeString matchEndReason = DisconnectManager::takeMatchEndReason();
		if (!matchEndReason.isEmpty())
			MessageBoxOk(UnicodeString(MenuText::get(MenuText::MATCH_ENDED)), MenuText::getOwnPart(matchEndReason), nullptr);
	}

	if (LANSocketErrorDetected == TRUE) {
		LANSocketErrorDetected = FALSE;
		DEBUG_LOG(("SOCKET ERROR!  BAILING!"));
		MessageBoxOk(TheGameText->fetch("GUI:NetworkError"), TheGameText->fetch("GUI:SocketError"), nullptr);

		// we have a socket problem, back out to the main menu.
		TheWindowManager->winSendSystemMsg(buttonBack->winGetParent(), GBM_SELECTED,
																			 (WindowMsgData)buttonBack, buttonBackID);
	}


}

//-------------------------------------------------------------------------------------------------
/** Lan Lobby menu input callback */
//-------------------------------------------------------------------------------------------------
WindowMsgHandledType LanLobbyMenuInput( GameWindow *window, UnsignedInt msg,
																			 WindowMsgData mData1, WindowMsgData mData2 )
{
	switch( msg )
	{

		// --------------------------------------------------------------------------------------------
		case GWM_CHAR:
		{
			UnsignedByte key = mData1;
			UnsignedByte state = mData2;
			if (LANbuttonPushed)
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
/** Lan Lobby menu window system callback */
//-------------------------------------------------------------------------------------------------
WindowMsgHandledType LanLobbyMenuSystem( GameWindow *window, UnsignedInt msg,
														 WindowMsgData mData1, WindowMsgData mData2 )
{
	UnicodeString txtInput;

	switch( msg )
	{


		case GWM_CREATE:
			{
				SignalUIInteraction(SHELL_SCRIPT_HOOK_LAN_OPENED);
				break;
			}

		case GWM_DESTROY:
			{
				SignalUIInteraction(SHELL_SCRIPT_HOOK_LAN_CLOSED);
				break;
			}

		case GWM_INPUT_FOCUS:
			{
				// if we're givin the opportunity to take the keyboard focus we must say we want it
				if( mData1 == TRUE )
					*(Bool *)mData2 = TRUE;

				return MSG_HANDLED;
			}
		case GLM_DOUBLE_CLICKED:
			{
				if (LANbuttonPushed)
					break;
				GameWindow *control = (GameWindow *)mData1;
				Int controlID = control->winGetWindowId();
				if( controlID == listboxGamesID )
				{
					int rowSelected = mData2;

					if (rowSelected >= 0)
					{
						LANGameInfo * theGame = TheLAN->LookupGameByListOffset(rowSelected);
						if (theGame)
						{
							TheLAN->RequestGameJoin(theGame);
						}
					}
				}
				break;
			}
		case GLM_SELECTED:
			{
				if (LANbuttonPushed)
					break;
				GameWindow *control = (GameWindow *)mData1;
				Int controlID = control->winGetWindowId();
				if( controlID == listboxGamesID )
				{
					int rowSelected = mData2;
					if( rowSelected < 0 )
					{
						HideGameInfoWindow(TRUE);
						break;
					}
					LANGameInfo * theGame = TheLAN->LookupGameByListOffset(rowSelected);
					if (theGame)
						RefreshGameInfoWindow(theGame, theGame->getName());
					else
						HideGameInfoWindow(TRUE);

				}
				break;
			}
		case GBM_SELECTED:
			{
				if (LANbuttonPushed)
					break;
				GameWindow *control = (GameWindow *)mData1;
				Int controlID = control->winGetWindowId();

				if ( controlID == buttonBackID )
				{
					//shellmapOn = TRUE;
					LANbuttonPushed = true;
					DEBUG_LOG(("Back was hit - popping to main menu"));
					TheShell->pop();
					delete TheLAN;
					TheLAN = nullptr;
					//TheTransitionHandler->reverse("LanLobbyFade");

				}
				else if ( controlID == buttonHostID )
				{
					TheLAN->RequestGameCreate( L"", FALSE);

				}
				else if ( controlID == buttonClearID )
				{
					GadgetTextEntrySetText(textEntryPlayerName, UnicodeString::TheEmptyString);
					TheWindowManager->winSendSystemMsg( window,
																						GEM_UPDATE_TEXT,
																						(WindowMsgData)textEntryPlayerName,
																						0 );

				}
				else if ( controlID == buttonJoinID )
				{

					//TheShell->push( "Menus/LanGameOptionsMenu.wnd" );

					int rowSelected = -1;
					GadgetListBoxGetSelected( listboxGames, &rowSelected );

					if (rowSelected >= 0)
					{
						LANGameInfo * theGame = TheLAN->LookupGameByListOffset(rowSelected);
						if (theGame)
						{
							TheLAN->RequestGameJoin(theGame);
						}
					}
					else
					{
						GadgetListBoxAddEntryText(listboxChatWindow, TheGameText->fetch("LAN:ErrorNoGameSelected") , chatSystemColor, -1, 0);
					}

				}
				else if ( controlID == buttonChatID )
				{
					// read the user's input
					txtInput.set(GadgetTextEntryGetText( textEntryChat ));
					// Clear the text entry line
					GadgetTextEntrySetText(textEntryChat, UnicodeString::TheEmptyString);
					// Clean up the text (remove leading/trailing chars, etc)
					txtInput.trim();
					// Echo the user's input to the chat window
					if (!txtInput.isEmpty()) {
						TheLAN->RequestPlayerChat(txtInput);
					}
				}
				else if (buttonReturn != nullptr && control == buttonReturn)
				{
					MatchLog::event("ui: return button pressed");
					UnicodeString why;
					if (!MatchReturn::start(&why))
					{
						// the button stays only while the file is still usable
						if (!MatchReturn::isOffered(nullptr))
						{
							buttonReturn->winHide(TRUE);
							buttonReturn->winEnable(FALSE);
						}
						MessageBoxOk(UnicodeString(MatchReturn::getText(MatchReturn::TEXT_BUTTON)), why, nullptr);
					}
				}
				else if (controlID == buttonDirectConnectID)
				{
					TheLAN->RequestLobbyLeave( false );
					// the same screen serves NMTEG rooms: from the LAN lobby it is always the plain Direct Connect
					extern void NetworkDirectConnectSetRoomsMode(Bool on, const AsciiString &returnCode);
					NetworkDirectConnectSetRoomsMode(FALSE, AsciiString::TheEmptyString);
					TheShell->push("Menus/NetworkDirectConnect.wnd");
				}

				break;
			}

		case GEM_UPDATE_TEXT:
			{
				if (LANbuttonPushed)
					break;
				GameWindow *control = (GameWindow *)mData1;
				Int controlID = control->winGetWindowId();

				if ( controlID == textEntryPlayerNameID )
				{
					// grab the user's name
					txtInput.set(GadgetTextEntryGetText( textEntryPlayerName ));

					// Clean up the text (remove leading/trailing chars, etc)
					const WideChar *c = txtInput.str();
					while (c && (iswspace(*c)))
						c++;

					if (c)
						txtInput = UnicodeString(c);
					else
						txtInput = UnicodeString::TheEmptyString;

					txtInput.truncateTo(g_lanPlayerNameLength);

					if (!txtInput.isEmpty() && txtInput.getCharAt(txtInput.getLength()-1) == L',')
						txtInput.removeLastChar(); // we use , for strtok's so we can't allow them in names.  :(

					if (!txtInput.isEmpty() && txtInput.getCharAt(txtInput.getLength()-1) == L':')
						txtInput.removeLastChar(); // we use : for strtok's so we can't allow them in names.  :(

					if (!txtInput.isEmpty() && txtInput.getCharAt(txtInput.getLength()-1) == L';')
						txtInput.removeLastChar(); // we use ; for strtok's so we can't allow them in names.  :(

					// send it over the network
					if (!txtInput.isEmpty())
						TheLAN->RequestSetName(txtInput);
					else
						{
							TheLAN->RequestSetName(defaultName);
						}

					// Put the whitespace-free version in the box
					GadgetTextEntrySetText( textEntryPlayerName, txtInput );

				}
				break;
			}
		case GEM_EDIT_DONE:
			{
				if (LANbuttonPushed)
					break;
				GameWindow *control = (GameWindow *)mData1;
				Int controlID = control->winGetWindowId();

				// Take the user's input and echo it into the chat window as well as
				// send it to the other clients on the lan
				if ( controlID == textEntryChatID )
				{

					// read the user's input
					txtInput.set(GadgetTextEntryGetText( textEntryChat ));
					// Clear the text entry line
					GadgetTextEntrySetText(textEntryChat, UnicodeString::TheEmptyString);
					// Clean up the text (remove leading/trailing chars, etc)
					while (!txtInput.isEmpty() && iswspace(txtInput.getCharAt(0)))
						txtInput = UnicodeString(txtInput.str()+1);

					// Echo the user's input to the chat window
					if (!txtInput.isEmpty())
					{
						TheLAN->RequestPlayerChat(txtInput);
					}

				}
				/*
				else if ( controlID == textEntryPlayerNameID )
				{
					// grab the user's name
					txtInput.set(GadgetTextEntryGetText( textEntryPlayerName ));

					// Clean up the text (remove leading/trailing chars, etc)
					txtInput.trim();

					// send it over the network
					if (!txtInput.isEmpty())
						TheLAN->RequestSetName(txtInput);

					// Put the whitespace-free version in the box
					GadgetTextEntrySetText( textEntryPlayerName, txtInput );

				}
				*/
				break;
			}
		default:
			return MSG_IGNORED;

	}

	return MSG_HANDLED;
}
