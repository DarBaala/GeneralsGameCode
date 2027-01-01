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

// FILE: MainMenu.cpp /////////////////////////////////////////////////////////////////////////////
// Author: Colin Day, October 2001
// Description: Main menu window callbacks
///////////////////////////////////////////////////////////////////////////////////////////////////

// INCLUDES ///////////////////////////////////////////////////////////////////////////////////////
#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameNetwork/DisconnectManager.h"
#include "GameNetwork/MatchReturn.h"
#include "GameClient/Supporters.h"
#include "GameClient/SupportPage.h"
#include "GameClient/UpdateCheck.h"
#include "Common/MatchLog.h"
#include "Common/CommandLine.h"
#include "Common/FrameShots.h"
#include "Common/GameChoice.h"
#include "Common/NmtegVersion.h"
#include "gamespy/ghttp/ghttp.h"

#include "Common/GameEngine.h"
#include "Common/GameState.h"
#include "Common/GlobalData.h"
#include "Common/NameKeyGenerator.h"
#include "Common/RandomValue.h"
#include "Common/OptionPreferences.h"
#include "Common/version.h"
#include "Common/GameLOD.h"
#include "GameClient/AnimateWindowManager.h"
#include "GameClient/ExtendedMessageBox.h"
#include "GameClient/MessageBox.h"
#include "GameClient/Display.h"
#include "GameClient/WindowLayout.h"
#include "GameClient/Gadget.h"
#include "GameClient/GameText.h"
#include "GameClient/HeaderTemplate.h"
#include "GameClient/MapUtil.h"
#include "GameClient/Shell.h"
#include "GameClient/GadgetPushButton.h"
#include "GameClient/ShellHooks.h"
#include "GameClient/KeyDefs.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/GadgetStaticText.h"
#include "GameClient/MenuStyle.h"
#include "GameClient/MenuText.h"
#include "GameClient/Mouse.h"
#include "GameClient/WindowVideoManager.h"
#include "GameClient/CampaignManager.h"
#include "GameClient/HotKey.h"
#include "GameClient/GameClient.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/ScriptEngine.h"
#include "GameNetwork/GameSpyOverlay.h"
#include "GameClient/GameWindowTransitions.h"
#include "GameClient/ChallengeGenerals.h"

#include "GameNetwork/GameSpy/PeerDefs.h"
#include "GameNetwork/GameSpy/PeerThread.h"
#include "GameNetwork/GameSpy/BuddyThread.h"

#include "GameNetwork/DownloadManager.h"
#include "GameNetwork/GameSpy/MainMenuUtils.h"

#include "GameClient/InGameUI.h"


// PRIVATE DATA ///////////////////////////////////////////////////////////////////////////////////

enum
{
	DROPDOWN_NONE = 0,
	DROPDOWN_SINGLE,
	DROPDOWN_MULTIPLAYER,
	DROPDOWN_MAIN,
	DROPDOWN_LOADREPLAY,
	DROPDOWN_DIFFICULTY,

	DROPDOWN_COUNT
};

static Bool raiseMessageBoxes = TRUE;
static Bool campaignSelected = FALSE;
#if defined(RTS_DEBUG) || defined RTS_PROFILE_LEGACY
static NameKeyType campaignID = NAMEKEY_INVALID;
static GameWindow *buttonCampaign = nullptr;
#ifdef TEST_COMPRESSION
static GameWindow *buttonCompressTest = nullptr;
void DoCompressTest();
#endif // TEST_COMPRESSION
#endif


// window ids -------------------------------------------------------------------------------------
static NameKeyType mainMenuID = NAMEKEY_INVALID;
static NameKeyType skirmishID = NAMEKEY_INVALID;
static NameKeyType onlineID = NAMEKEY_INVALID;
static NameKeyType networkID = NAMEKEY_INVALID;
static NameKeyType optionsID = NAMEKEY_INVALID;
static NameKeyType exitID = NAMEKEY_INVALID;
static NameKeyType motdID = NAMEKEY_INVALID;
static NameKeyType worldBuilderID = NAMEKEY_INVALID;
static NameKeyType getUpdateID = NAMEKEY_INVALID;
static NameKeyType buttonTRAININGID = NAMEKEY_INVALID;
static NameKeyType buttonChallengeID = NAMEKEY_INVALID;
static NameKeyType buttonUSAID = NAMEKEY_INVALID;
static NameKeyType buttonGLAID = NAMEKEY_INVALID;
static NameKeyType buttonChinaID = NAMEKEY_INVALID;
static NameKeyType buttonUSARecentSaveID = NAMEKEY_INVALID;
static NameKeyType buttonUSALoadGameID = NAMEKEY_INVALID;
static NameKeyType buttonGLARecentSaveID = NAMEKEY_INVALID;
static NameKeyType buttonGLALoadGameID = NAMEKEY_INVALID;
static NameKeyType buttonChinaRecentSaveID = NAMEKEY_INVALID;
static NameKeyType buttonChinaLoadGameID = NAMEKEY_INVALID;
static NameKeyType buttonSinglePlayerID = NAMEKEY_INVALID;
static NameKeyType buttonMultiPlayerID = NAMEKEY_INVALID;
static NameKeyType buttonMultiBackID = NAMEKEY_INVALID;
static NameKeyType buttonSingleBackID = NAMEKEY_INVALID;
static NameKeyType buttonLoadReplayBackID = NAMEKEY_INVALID;
static NameKeyType buttonReplayID = NAMEKEY_INVALID;
static NameKeyType buttonLoadReplayID = NAMEKEY_INVALID;
static NameKeyType buttonLoadID = NAMEKEY_INVALID;
static NameKeyType buttonCreditsID = NAMEKEY_INVALID;
static NameKeyType buttonEasyID = NAMEKEY_INVALID;
static NameKeyType buttonMediumID = NAMEKEY_INVALID;
static NameKeyType buttonHardID = NAMEKEY_INVALID;
static NameKeyType buttonDiffBackID = NAMEKEY_INVALID;


// window pointers --------------------------------------------------------------------------------
static GameWindow *parentMainMenu = nullptr;
static GameWindow *buttonSinglePlayer = nullptr;
static GameWindow *buttonMultiPlayer = nullptr;
static GameWindow *buttonSkirmish = nullptr;
static GameWindow *buttonOnline = nullptr;
static GameWindow *buttonNetwork = nullptr;
static GameWindow *buttonOptions = nullptr;
static GameWindow *buttonExit = nullptr;
static GameWindow *buttonMOTD = nullptr;
static GameWindow *buttonWorldBuilder = nullptr;
static GameWindow *mainMenuMovie = nullptr;
static GameWindow *getUpdate = nullptr;
static GameWindow *buttonTRAINING = nullptr;
static GameWindow *buttonChallenge = nullptr;
static GameWindow *buttonUSA = nullptr;
static GameWindow *buttonGLA = nullptr;
static GameWindow *buttonChina = nullptr;
static GameWindow *buttonUSARecentSave = nullptr;
static GameWindow *buttonUSALoadGame = nullptr;
static GameWindow *buttonGLARecentSave = nullptr;
static GameWindow *buttonGLALoadGame = nullptr;
static GameWindow *buttonChinaRecentSave = nullptr;
static GameWindow *buttonChinaLoadGame = nullptr;
static GameWindow *buttonReplay = nullptr;
static GameWindow *buttonLoadReplay = nullptr;
static GameWindow *buttonLoad = nullptr;
static GameWindow *buttonCredits = nullptr;
static GameWindow *buttonEasy = nullptr;
static GameWindow *buttonMedium = nullptr;
static GameWindow *buttonHard = nullptr;
static GameWindow *buttonDiffBack = nullptr;
static GameWindow *dropDownWindows[DROPDOWN_COUNT];

static Bool buttonPushed = FALSE;
static Bool isShuttingDown = FALSE;
static Bool startGame = FALSE;
static Int	initialGadgetDelay = 210;

enum
{
	SHOW_NONE = 0,
	SHOW_TRAINING,
	SHOW_USA,
	SHOW_GLA,
	SHOW_CHINA,
	SHOW_SKIRMISH,
	SHOW_FRAMES_LIMIT = 20
};

static Int showFade = FALSE;
static Int dropDown = DROPDOWN_NONE;
static Int pendingDropDown = DROPDOWN_NONE;
static AnimateWindowManager *localAnimateWindowManager = nullptr;
static Bool notShown = TRUE;
static Bool FirstTimeRunningTheGame = TRUE;

static Bool showLogo = FALSE;
static Int  showFrames = 0;
static Int  showSide = SHOW_NONE;
static Bool logoIsShown = FALSE;
static Bool justEntered = FALSE;
static Bool launchChallengeMenu = FALSE;

static Bool dontAllowTransitions = FALSE;

const Int TIME_OUT = 15, CORNER = 10;
void AcceptResolution();
void DeclineResolution();
GameWindow *resAcceptMenu = nullptr;
extern DisplaySettings oldDispSettings, newDispSettings;
extern Bool dispChanged;
extern Bool SwitchResolution(const DisplaySettings &settings);
void TellResolutionFailed();
static UnsignedInt s_resAskStarted = 0;	///< timeGetTime()
static Int s_resAskShown = 0;	///< seconds in the text
static UnsignedInt s_resAskFront = 0;	///< GameEngine::getActiveChanges() at the start of the countdown

//-------------------------------------------------------------------------------------------------
// TheSuperHackers @feature DarBaala 28/12/2026 The look of MenuStyle. The windows and handlers of the layout file stay, but the
// buttons stand directly in the parent window: the main list on the left is always there, the list of the pressed item opens
// beside it. The frames of the old look and their transitions are not used then.
//-------------------------------------------------------------------------------------------------
enum MenuPart
{
	PART_NONE,
	PART_SINGLE,
	PART_MULTIPLAYER,
	PART_LOADREPLAY,
	PART_DIFFICULTY,
};
static Bool s_styled = FALSE;
static MenuPart s_part = PART_NONE;
static void showMenuPart(MenuPart part);

static void startMenuEffect(const char *group, Bool immediate = FALSE)
{
	if (!s_styled)
		TheTransitionHandler->setGroup(group, immediate);
}

static void reverseMenuEffect(const char *group)
{
	if (!s_styled)
		TheTransitionHandler->reverse(group);
}

static void removeMenuEffect(const char *group, Bool skipPending = FALSE)
{
	if (!s_styled)
		TheTransitionHandler->remove(group, skipPending);
}

static void showDropDown(Int which)
{
	if (!s_styled)
		dropDownWindows[which]->winHide(FALSE);
}

void diffReverseSide();
void HandleCanceledDownload( Bool resetDropDown )
{
	buttonPushed = FALSE;
	if (resetDropDown)
	{
		showDropDown(DROPDOWN_MAIN);
		startMenuEffect("MainMenuDefaultMenuLogoFade");
	}
}

//-------------------------------------------------------------------------------------------------
/** This is called when a shutdown is complete for this menu */
//-------------------------------------------------------------------------------------------------

static void showSelectiveButtons( Int show )
{
	buttonUSARecentSave->winHide(!(show == SHOW_USA ));
	buttonUSALoadGame->winHide(!(show == SHOW_USA ));
	buttonGLARecentSave->winHide(!(show == SHOW_GLA ));
	buttonGLALoadGame->winHide(!(show == SHOW_GLA ));
	buttonChinaRecentSave->winHide(!(show == SHOW_CHINA ));
	buttonChinaLoadGame->winHide(!(show == SHOW_CHINA ));
}

static void quitCallback()
{
	buttonPushed = TRUE;
	TheScriptEngine->signalUIInteract(TheShellHookNames[SHELL_SCRIPT_HOOK_MAIN_MENU_EXIT_SELECTED]);
	TheShell->pop();
	TheGameEngine->setQuitting( TRUE );



	//if (!TheGameLODManager->didMemPass())
	{
		//GIANT CRAPTACULAR HACK ALERT!!!!  On sytems with little memory, we skip all normal exit code
//		//and let Windows clean up the mess.  This reduces exit times from minutes to seconds.
//		//8-19-03. MW
//		delete TheGameClient;
//		_exit(EXIT_SUCCESS);

//  THE CRAP IS NOW EVEN MORE TACULAR
//  NOW WE PERSUADE THE MEMORYPOOLMANAGER TO RETURN STUPID FROM ITS FREE()
//    if (TheMemoryPoolFactory) TheMemoryPoolFactory->prepareForMinSpecShutDown();

	}
	if (TheGameLogic->isInGame())
		TheGameLogic->exitGame();
}


void setupGameStart(AsciiString mapName, GameDifficulty diff)
{
	TheCampaignManager->setGameDifficulty(diff);

	if (launchChallengeMenu)
	{
		if (TheChallengeGenerals)
			TheChallengeGenerals->setCurrentDifficulty(diff);

		campaignSelected = TRUE;
		TheShell->push( "Menus/ChallengeMenu.wnd" );
		reverseMenuEffect("MainMenuDifficultyMenuTraining");
	}
	else
	{
		startGame = TRUE;
		TheWritableGlobalData->m_pendingFile = mapName;
		TheShell->reverseAnimatewindow();
		TheTransitionHandler->setGroup("FadeWholeScreen");
	}
}

void prepareCampaignGame(GameDifficulty diff)
{
	dontAllowTransitions = TRUE;
	OptionPreferences pref;
	pref.setCampaignDifficulty(diff);
	pref.write();
	TheScriptEngine->setGlobalDifficulty(diff);

	buttonPushed = FALSE;
	reverseMenuEffect("MainMenuDifficultyMenuBack");
	setupGameStart(TheCampaignManager->getCurrentMap(), diff );
}

static void doGameStart()
{
	startGame = FALSE;

	if (TheGameLogic->isInGame())
		TheGameLogic->clearGameData();

	// send a message to the logic for a new game
	GameMessage *msg = TheMessageStream->appendMessage( GameMessage::MSG_NEW_GAME );
	msg->appendIntegerArgument(GAME_SINGLE_PLAYER);
	msg->appendIntegerArgument(TheCampaignManager->getGameDifficulty());
	msg->appendIntegerArgument(TheCampaignManager->getRankPoints());
	InitRandom(0);

	isShuttingDown = TRUE;
}

static void shutdownComplete( WindowLayout *layout )
{
	isShuttingDown = FALSE;

	// hide the layout
	layout->hide( TRUE );

	// our shutdown is complete
	TheShell->shutdownComplete( layout );

}



/*
static void TimetToFileTime( time_t t, LPFILETIME pft )
{
	LONGLONG ll = Int32x32To64(t, 10000000) + 116444736000000000;
	pft->dwLowDateTime = (DWORD) ll;
	pft->dwHighDateTime = ll >>32;
}
*/

void initialHide()
{
GameWindow *win = nullptr;
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionGLA"));
	if(win)
		win->winHide(TRUE);
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionChina"));
	if(win)
		win->winHide(TRUE);
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionUS"));
	if(win)
		win->winHide(TRUE);
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinGrowMarker"));
	if(win)
		win->winHide(TRUE);
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionTraining"));
	if(win)
		win->winHide(TRUE);
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionTrainingSmall"));
	if(win)
		win->winHide(TRUE);
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionTrainingMedium"));
	if(win)
		win->winHide(TRUE);

	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionSkirmish"));
	if(win)
		win->winHide(TRUE);
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionSkirmishSmall"));
	if(win)
		win->winHide(TRUE);
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionSkirmishMedium"));
	if(win)
		win->winHide(TRUE);

	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionUS"));
	if(win)
		win->winHide(TRUE);
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionUSSmall"));
	if(win)
		win->winHide(TRUE);
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionUSMedium"));
	if(win)
		win->winHide(TRUE);

	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionGLA"));
	if(win)
		win->winHide(TRUE);
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionGLASmall"));
	if(win)
		win->winHide(TRUE);
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionGLAMedium"));
	if(win)
		win->winHide(TRUE);

	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionChina"));
	if(win)
		win->winHide(TRUE);
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionChinaSmall"));
	if(win)
		win->winHide(TRUE);
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionChinaMedium"));
	if(win)
		win->winHide(TRUE);

}

// TheSuperHackers @tweak Now prints version information in an optional version label.
// Originally this label does not exist in the Main Menu. It can be copied from the Options Menu.
static void initLabelVersion()
{
	NameKeyType versionID = TheNameKeyGenerator->nameToKey( "MainMenu.wnd:LabelVersion" );
	GameWindow *labelVersion = TheWindowManager->winGetWindowFromId( nullptr, versionID );

	if (labelVersion)
	{
		if (TheVersion && TheGlobalData)
		{
			UnicodeString text = TheVersion->getUnicodeProductVersionHashString();
			GadgetStaticTextSetText( labelVersion, text );
		}
		else
		{
			labelVersion->winHide( TRUE );
		}
	}
}

//-------------------------------------------------------------------------------------------------
// TheSuperHackers @feature DarBaala 26/12/2026 The third item of the network menu, "Play online" (rooms over the internet), under
// Online and LAN. The layout file has no such button: it is made at run time with the look of the LAN button where Back was, Back
// and the frame of the menu move down by one row. It follows the LAN button when the menu group flashes in and out.
//-------------------------------------------------------------------------------------------------
/// A push button with the look, size, parent and state of a button of the layout file.
static GameWindow *createButtonLike(GameWindow *model, Int x, Int y)
{
	Int width = 0, height = 0;
	model->winGetSize(&width, &height);
	const WinInstanceData *look = model->winGetInstanceData();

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

	return TheWindowManager->gogoGadgetPushButton(model->winGetParent(), model->winGetStatus() | WIN_STATUS_ENABLED,
		x, y, width, height, &instData, look->m_font, FALSE);
}

static GameWindow *buttonRooms = nullptr;
extern void NetworkDirectConnectSetRoomsMode(Bool on, const AsciiString &returnCode);

static void createRoomsButton()
{
	const NameKeyType roomsID = TheNameKeyGenerator->nameToKey("MainMenu.wnd:ButtonRoomsNMTEG");
	buttonRooms = TheWindowManager->winGetWindowFromId(parentMainMenu, roomsID);
	if (buttonRooms != nullptr || buttonNetwork == nullptr || buttonOnline == nullptr)
		return;	// made already (the main menu keeps its windows when it comes back)
	GameWindow *buttonBack = TheWindowManager->winGetWindowFromId(parentMainMenu, buttonMultiBackID);

	Int x = 0, y = 0, width = 0, height = 0, onlineX = 0, onlineY = 0;
	buttonNetwork->winGetPosition(&x, &y);
	buttonNetwork->winGetSize(&width, &height);
	buttonOnline->winGetPosition(&onlineX, &onlineY);
	const Int step = y - onlineY;
	if (step <= 0)
		return;
	buttonRooms = createButtonLike(buttonNetwork, x, y + step);
	if (buttonRooms == nullptr)
		return;
	buttonRooms->winSetWindowId(roomsID);
	GadgetButtonSetText(buttonRooms, UnicodeString(MenuText::get(MenuText::FRIENDS)));

	// Back one row lower, the frame and its inner window one row taller
	if (buttonBack != nullptr)
	{
		Int backX = 0, backY = 0;
		buttonBack->winGetPosition(&backX, &backY);
		buttonBack->winSetPosition(backX, backY + step);
	}
	GameWindow *frames[2] = { dropDownWindows[DROPDOWN_MULTIPLAYER],
		TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:EarthMap1")) };
	for (Int i = 0; i < 2; ++i)
	{
		if (frames[i] == nullptr)
			continue;
		Int frameWidth = 0, frameHeight = 0;
		frames[i]->winGetSize(&frameWidth, &frameHeight);
		frames[i]->winSetSize(frameWidth, frameHeight + step);
	}
	Int screenX = 0, screenY = 0;
	buttonRooms->winGetScreenPosition(&screenX, &screenY);
	MatchLog::event("ui: rooms button at %d,%d size %d,%d", screenX, screenY, width, height);
}

/// The button shows, hides and is enabled with the LAN button (the flash of the menu group handles only the windows it knows).
static void updateRoomsButton()
{
	if (buttonRooms == nullptr || buttonNetwork == nullptr || s_styled)
		return;
	const Bool hidden = buttonNetwork->winIsHidden();
	if (buttonRooms->winIsHidden() != hidden)
		buttonRooms->winHide(hidden);
	const Bool enabled = BitIsSet(buttonNetwork->winGetStatus(), WIN_STATUS_ENABLED);
	if (BitIsSet(buttonRooms->winGetStatus(), WIN_STATUS_ENABLED) != enabled)
		buttonRooms->winEnable(enabled);
}

//-------------------------------------------------------------------------------------------------
// TheSuperHackers @feature DarBaala 26/12/2026 The last row of the main menu, "Return to the match": there only while a usable
// return file is (MatchReturn::isOffered), for a match of a room and of the LAN alike. It does what Yes of the question at the
// start does, so No (or a failed try) is not the end. The frame of the menu is one row taller while the button is there.
//-------------------------------------------------------------------------------------------------
static GameWindow *buttonReturnMatch = nullptr;
static GameWindow *buttonSwitchGame = nullptr;	///< see createSwitchGameButton
static Bool s_returnRowShown = FALSE;
static UnsignedInt s_returnNextCheck = 0;
static UnsignedInt s_returnUntil = 0;	///< timeGetTime() when the others stop waiting
static void updateReturnTime(UnsignedInt now);

static Int returnRowStep()
{
	Int x = 0, exitY = 0, creditsY = 0;
	buttonExit->winGetPosition(&x, &exitY);
	buttonCredits->winGetPosition(&x, &creditsY);
	return exitY - creditsY;
}

/// The frame of the menu and its inner window grow with the rows under Exit.
static void growMainFrame(Int step)
{
	if (s_styled)
		return;
	GameWindow *frames[2] = { dropDownWindows[DROPDOWN_MAIN],
		TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:EarthMap2")) };
	for (Int i = 0; i < 2; ++i)
	{
		if (frames[i] == nullptr)
			continue;
		Int frameWidth = 0, frameHeight = 0;
		frames[i]->winGetSize(&frameWidth, &frameHeight);
		frames[i]->winSetSize(frameWidth, frameHeight + step);
	}
}

/// A row under Exit flashes in and out with Exit, the last button of the group.
static void followExitButton(GameWindow *button, Bool shown)
{
	if (s_styled)
		return;
	const Bool hidden = !shown || buttonExit->winIsHidden();
	if (button->winIsHidden() != hidden)
		button->winHide(hidden);
	const Bool enabled = BitIsSet(buttonExit->winGetStatus(), WIN_STATUS_ENABLED);
	if (BitIsSet(button->winGetStatus(), WIN_STATUS_ENABLED) != enabled)
		button->winEnable(enabled);
}

static void createReturnMatchButton()
{
	const NameKeyType returnID = TheNameKeyGenerator->nameToKey("MainMenu.wnd:ButtonReturnMatchNMTEG");
	s_returnNextCheck = 0;
	buttonReturnMatch = TheWindowManager->winGetWindowFromId(parentMainMenu, returnID);
	if (buttonReturnMatch != nullptr)
		return;	// made already (the main menu keeps its windows when it comes back)
	s_returnRowShown = FALSE;
	if (buttonExit == nullptr || buttonCredits == nullptr || returnRowStep() <= 0)
		return;
	Int x = 0, y = 0;
	buttonExit->winGetPosition(&x, &y);
	buttonReturnMatch = createButtonLike(buttonExit, x, y + returnRowStep() * (buttonSwitchGame != nullptr ? 2 : 1));
	if (buttonReturnMatch == nullptr)
		return;
	buttonReturnMatch->winSetWindowId(returnID);
	GadgetButtonSetText(buttonReturnMatch, UnicodeString(L"\x0412\x0415\x0420\x041D\x0423\x0422\x042C\x0421\x042F \x0412 \x041C\x0410\x0422\x0427"));
	buttonReturnMatch->winHide(TRUE);
}

static void updateReturnMatchButton()
{
	if (buttonReturnMatch == nullptr)
		return;
	const UnsignedInt now = timeGetTime();
	if (s_returnNextCheck == 0 || (Int)(now - s_returnNextCheck) >= 0)
	{
		s_returnNextCheck = (now + 1000) | 1;	// never 0, which asks for a check at once
		const Bool offered = !MatchReturn::isStarting() && MatchReturn::isOffered(nullptr);
		if (offered != s_returnRowShown)
		{
			s_returnRowShown = offered;
			growMainFrame(offered ? returnRowStep() : -returnRowStep());
			s_returnUntil = now + (offered ? MatchReturn::getSecondsLeft() * 1000 : 0);
			if (s_styled)
				showMenuPart(s_part);
			Int x = 0, y = 0, width = 0, height = 0;
			buttonReturnMatch->winGetScreenPosition(&x, &y);
			buttonReturnMatch->winGetSize(&width, &height);
			MatchLog::event("ui: main menu return button %s at %d,%d size %d,%d", offered ? "on" : "off", x, y, width, height);
		}
		updateReturnTime(now);
	}
	followExitButton(buttonReturnMatch, s_returnRowShown);
}

//-------------------------------------------------------------------------------------------------
// TheSuperHackers @feature DarBaala 28/12/2026 The row under Exit, "Go to Contra" or "Go to Zero Hour", there when both games are
// installed. After Yes the game closes and opens again as the other one (GameChoice::switchGame), without the choice window.
//-------------------------------------------------------------------------------------------------
/// The menu of the original game is written in capitals, the one of Contra is not.
static Bool isMenuUpperCase()
{
	const UnicodeString text = buttonExit != nullptr ? buttonExit->winGetText() : UnicodeString::TheEmptyString;
	const WideChar second = text.getLength() > 1 ? text.getCharAt(1) : 0;
	return (second >= L'A' && second <= L'Z') || (second >= 0x0410 && second <= 0x042F);
}

static const WideChar *getOtherGameName()
{
	return GameChoice::isContra() ? L"Zero Hour" : L"Contra";
}

static void createSwitchGameButton()
{
	const NameKeyType switchID = TheNameKeyGenerator->nameToKey("MainMenu.wnd:ButtonSwitchGameNMTEG");
	buttonSwitchGame = TheWindowManager->winGetWindowFromId(parentMainMenu, switchID);
	if (buttonSwitchGame != nullptr)
		return;	// made already (the main menu keeps its windows when it comes back)
	if (buttonExit == nullptr || buttonCredits == nullptr || returnRowStep() <= 0 || !GameChoice::canSwitch())
		return;
	Int x = 0, y = 0;
	buttonExit->winGetPosition(&x, &y);
	buttonSwitchGame = createButtonLike(buttonExit, x, y + returnRowStep());
	if (buttonSwitchGame == nullptr)
		return;
	buttonSwitchGame->winSetWindowId(switchID);
	UnicodeString text;
	if (isMenuUpperCase())
		text.format(MenuText::isRussian() ? L"\x041F\x0415\x0420\x0415\x0419\x0422\x0418 \x0412 %ls" : L"GO TO %ls", GameChoice::isContra() ? L"ZERO HOUR" : L"CONTRA");
	else
		text.format(MenuText::isRussian() ? L"\x041F\x0435\x0440\x0435\x0439\x0442\x0438 \x0432 %ls" : L"Go to %ls", getOtherGameName());
	GadgetButtonSetText(buttonSwitchGame, text);
	buttonSwitchGame->winHide(TRUE);
	growMainFrame(returnRowStep());
	Int width = 0, height = 0;
	buttonSwitchGame->winGetScreenPosition(&x, &y);
	buttonSwitchGame->winGetSize(&width, &height);
	MatchLog::event("ui: switch button at %d,%d size %d,%d", x, y, width, height);
}

static void switchGameYes()
{
	if (GameChoice::switchGame())
	{
		quitCallback();
		return;
	}
	UnicodeString title, body;
	title.format(MenuText::get(MenuText::SWITCH_TITLE), getOtherGameName());
	body.format(MenuText::get(MenuText::SWITCH_FAILED), getOtherGameName());
	MessageBoxOk(title, body, nullptr);
}

// TheSuperHackers @feature DarBaala 31/12/2026 The same for another language of the texts, asked by the settings.
void RestartGameForLanguage()
{
	if (GameChoice::restartGame())
	{
		quitCallback();
		return;
	}
	MessageBoxOk(UnicodeString(MenuText::get(MenuText::LANGUAGE)), UnicodeString(MenuText::get(MenuText::LANGUAGE_RESTART_FAILED)), nullptr);
}

/// The map editor beside the game: its own one, or the one of TheSuperHackers. Null when there is none.
static const char *findMapEditor()
{
#if defined RTS_DEBUG
	static const char *const editors[] = { "WorldBuilderD.exe", "WorldBuilderZHD.exe", "WorldBuilder.exe", "WorldBuilderZH.exe" };
#else
	static const char *const editors[] = { "WorldBuilder.exe", "WorldBuilderZH.exe" };
#endif
	for (Int i = 0; i < (Int)ARRAY_SIZE(editors); ++i)
	{
		const DWORD attributes = ::GetFileAttributes(editors[i]);
		if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
			return editors[i];
	}
	return nullptr;
}

static void askSwitchGame()
{
	UnicodeString title, body;
	title.format(MenuText::get(MenuText::SWITCH_ASK), getOtherGameName());
	body = MenuText::get(MenuText::SWITCH_ASK_TEXT);
	if (MatchReturn::isUnfinished(GameChoice::isContra()))
		body.concat(MenuText::get(MenuText::SWITCH_WAITS_HERE));
	if (MatchReturn::isUnfinished(!GameChoice::isContra()))
		body.concat(MenuText::get(MenuText::SWITCH_WAITS_THERE));
	MessageBoxYesNo(title, body, switchGameYes, nullptr);
}

//-------------------------------------------------------------------------------------------------
// The main menu with the look of MenuStyle, see showMenuPart.
//-------------------------------------------------------------------------------------------------
static const Real LEFT_MARGIN = 96.0f;
static const Real MAIN_TOP = 330.0f;
static const Real MAIN_WIDTH = 480.0f;
static const Real MAIN_ROW = 72.0f;
static const Real RETURN_HEIGHT = 84.0f;
static const Real SIDE_LEFT = 640.0f;
static const Real SIDE_WIDTH = 530.0f;
static const Real SIDE_TITLE = 64.0f;
static const Real SIDE_ROW = 73.0f;
static const Real SIDE_HINT_ROW = 100.0f;
static const Real FOOTER_HEIGHT = 78.0f;	///< from the lower edge

static Real s_sideTop = 0.0f;
static Real s_sideBottom = 0.0f;
static GameWindow *buttonThisGame = nullptr;	///< the name of the running game beside buttonSwitchGame
static GameWindow *buttonUpdate = nullptr;	///< looks for a newer version, see placeUpdateButton
static AsciiString s_updateShown;	///< the newer version on it
static GameWindow *buttonChannel = nullptr;	///< the address of the channel in the line with the version, asks and then opens it in the browser
static GameWindow *buttonSupport = nullptr;	///< asks and then opens the support page in the browser, see placeSupportButton
static GameWindow *cardSupporters = nullptr;	///< the people who supported the project, above this button, see placeSupportersCard

static UnicodeString getMenuText(MenuText::Id id)
{
	return UnicodeString(MenuText::get(id));
}

static const Real LOGO_WIDTH = 212.0f;
static const Real LOGO_HEIGHT = 56.0f;

// Behind the logo: the version, the address of the channel (buttonChannel) and the authors (buttonCredits), with dots between them.
static const Real FOOTER_LEFT = LEFT_MARGIN + LOGO_WIDTH + 28.0f;
static const Real FOOTER_TEXT = 20.0f;
static const WideChar *const FOOTER_ADDRESS = L"t.me/generals_nmteg";
static const WideChar *const FOOTER_DOT = L"  \x00B7";

static UnicodeString getFooterVersion()
{
	UnicodeString text;
	text.format(L"%ls %hs  \x00B7  ", MenuText::get(MenuText::VERSION), NMTEG_VERSION);
	return text;
}

static Real getFooterWidth(const MenuStyle::Page &page, const UnicodeString &text)
{
	return page.textWidth(text, FOOTER_TEXT, MenuStyle::REGULAR);
}

/// Contra changes the money, the enemy and the own army with the level and explains it in its layout file. Zero Hour has no such text.
static Bool hasDifficultyTable()
{
	GameWindow *info = TheWindowManager->winGetWindowFromId(parentMainMenu,
		TheNameKeyGenerator->nameToKey("LanGameOptionsMenu.wnd:StaticTextDifficultyInfo"));
	return info != nullptr && !GadgetStaticTextGetText(info).isEmpty();
}

static const MenuText::Id s_difficultyTable[3][4] =	// title, easy, medium, hard
{
	{ MenuText::START_MONEY, MenuText::MONEY_HIGH, MenuText::MONEY_NORMAL, MenuText::MONEY_LOW },
	{ MenuText::ENEMY_FIRE, MenuText::LEVEL_LOW, MenuText::LEVEL_NORMAL, MenuText::LEVEL_HIGH },
	{ MenuText::OWN_HEALTH, MenuText::LEVEL_HIGH, MenuText::LEVEL_NORMAL, MenuText::LEVEL_LOW },
};
static const Real DIFFICULTY_NAMES = 230.0f;
static const Real DIFFICULTY_GAP = 44.0f;

static Real getSideWidth(const MenuStyle::Page &page)
{
	if (s_part != PART_DIFFICULTY || !hasDifficultyTable())
		return SIDE_WIDTH;
	Real width = DIFFICULTY_NAMES + 33.0f - DIFFICULTY_GAP;
	for (Int i = 0; i < 3; ++i)
		width += page.textWidth(getMenuText(s_difficultyTable[i][0]), 20.0f, MenuStyle::REGULAR) + DIFFICULTY_GAP;
	return width;
}

static void paintMainMenu(GameWindow *, const MenuStyle::Page &page)
{
#if RTS_NETWORK_SIMULATION
	static Bool s_isTold = FALSE;
	if (!s_isTold)
	{
		s_isTold = TRUE;
		FILETIME started, unused, now;
		GetProcessTimes(GetCurrentProcess(), &started, &unused, &unused, &unused);
		GetSystemTimeAsFileTime(&now);
		const LONG64 passed = ((LONG64)now.dwHighDateTime << 32 | now.dwLowDateTime) - ((LONG64)started.dwHighDateTime << 32 | started.dwLowDateTime);
		MatchLog::event("test: first picture of the main menu after %d ms, the card is %s", (Int)(passed / 10000),
			cardSupporters != nullptr && !cardSupporters->winIsHidden() ? "there" : "away");
	}
#endif
	page.shadeLeft();
	if (GameChoice::isContra())
		page.image(MenuStyle::getLogo(), 1.0f, 44.0f, 500.0f, 400.0f, FALSE);
	else
		page.image(MenuStyle::getLogo(), 70.0f, 64.0f, 390.0f, 400.0f, FALSE);
	page.picture(MenuStyle::PICTURE_LOGO, LEFT_MARGIN, page.height() - FOOTER_HEIGHT + 14.0f - LOGO_HEIGHT * 0.5f, LOGO_WIDTH, LOGO_HEIGHT);
	const UnicodeString version = getFooterVersion();
	const Real dotX = FOOTER_LEFT + getFooterWidth(page, version) + getFooterWidth(page, FOOTER_ADDRESS);
	page.text(version, FOOTER_LEFT, page.height() - FOOTER_HEIGHT, 900.0f, 28.0f, FOOTER_TEXT, MenuStyle::REGULAR, (Color)0xFFA9B8C6);
	page.text(UnicodeString(FOOTER_DOT), dotX, page.height() - FOOTER_HEIGHT, 100.0f, 28.0f, FOOTER_TEXT, MenuStyle::REGULAR, (Color)0xFFA9B8C6);
	if (buttonUpdate != nullptr)
	{
		// the scene can be bright here
		Real x, y, width, height;
		page.getPlace(buttonUpdate, x, y, width, height);
		page.fill(x, y, width, height, MenuStyle::fade(MenuStyle::SHADE, 0.6f));
	}

	if (s_part == PART_NONE)
		return;
	page.glass(SIDE_LEFT, s_sideTop, getSideWidth(page), s_sideBottom - s_sideTop);
	if (s_part != PART_DIFFICULTY)
		return;
	page.text(getMenuText(MenuText::CHOOSE_DIFFICULTY), SIDE_LEFT + 33.0f, s_sideTop + 6.0f, SIDE_WIDTH - 60.0f, SIDE_TITLE - 6.0f, 22.0f,
		MenuStyle::SEMIBOLD, MenuStyle::ACCENT);
	if (!hasDifficultyTable())
		return;
	Real x = SIDE_LEFT + DIFFICULTY_NAMES;
	for (Int column = 0; column < 3; ++column)
	{
		Real width = 0.0f;
		for (Int line = 0; line < 4; ++line)
		{
			const Real used = page.text(getMenuText(s_difficultyTable[column][line]), x, line == 0 ? s_sideTop + 6.0f : s_sideTop + SIDE_TITLE + (line - 1) * SIDE_ROW - 2.0f,
				600.0f, line == 0 ? SIDE_TITLE - 6.0f : SIDE_ROW, line == 0 ? 20.0f : 23.0f, MenuStyle::REGULAR, line == 0 ? MenuStyle::TEXT_DIM : MenuStyle::TEXT);
			if (line == 0)
				width = used;
		}
		x += width + DIFFICULTY_GAP;
	}
}

/// Takes the button out of its old frame. FALSE: the layout file hides it (the campaigns in Contra), it stays away.
static Bool isUsedInMenu(GameWindow *button)
{
	if (button == nullptr)
		return FALSE;
	if (button->winGetParent() == parentMainMenu)
		return TRUE;
	if (button->winIsHidden())
		return FALSE;
	button->winSetParent(parentMainMenu);
	button->winSetOwner(parentMainMenu);
	return TRUE;
}

/// The button that closes this part of the menu.
static GameWindow *findPartBack(MenuPart part)
{
	const NameKeyType id = part == PART_SINGLE ? buttonSingleBackID : part == PART_MULTIPLAYER ? buttonMultiBackID : buttonLoadReplayBackID;
	return TheWindowManager->winGetWindowFromId(parentMainMenu, id);
}

/// A part of the line with the version that can be pressed. Returns its width.
static Real placeFooterLink(const MenuStyle::Page &page, GameWindow *button, const UnicodeString &title, Real x)
{
	const Real width = getFooterWidth(page, title) + 8.0f;
	page.place(button, x, page.height() - FOOTER_HEIGHT - 6.0f, width, 40.0f);
	MenuStyle::Look &look = MenuStyle::dress(button, MenuStyle::LINK);
	look.title = title;
	look.size = FOOTER_TEXT;
	button->winHide(FALSE);
	return width;
}

/// At the end of the line with the version: quiet, or yellow while a newer version is known.
static void placeUpdateButton(const MenuStyle::Page &page, Real x)
{
	if (buttonUpdate == nullptr)
		return;
	s_updateShown = UpdateCheck::getNewerVersion();
	const Bool isNewer = !s_updateShown.isEmpty();
	UnicodeString title = getMenuText(MenuText::UPDATE_CHECK);
	if (isNewer)
		title.format(MenuText::get(MenuText::UPDATE_TO), s_updateShown.str());
	const Real width = page.textWidth(title, 20.0f, isNewer ? MenuStyle::SEMIBOLD : MenuStyle::REGULAR);
	const Real height = isNewer ? 46.0f : 40.0f;
	page.place(buttonUpdate, x, page.height() - FOOTER_HEIGHT + 14.0f - height * 0.5f, width + 48.0f, height);
	MenuStyle::Look &look = MenuStyle::dress(buttonUpdate, isNewer ? MenuStyle::PRIMARY : MenuStyle::BUTTON);
	look.title = title;
	look.size = 20.0f;
	buttonUpdate->winEnable(TRUE);
	buttonUpdate->winHide(FALSE);
}

/// TheSuperHackers @feature DarBaala 29/12/2026 In the right lower corner, on the line of the logo. It gives way to the other buttons of this line.
static void placeSupportButton(const MenuStyle::Page &page)
{
	if (buttonSupport == nullptr)
		return;
	const UnicodeString title = getMenuText(MenuText::SUPPORT);
	const Real width = MenuStyle::getHeartButtonWidth(page, title);
	const Real height = 52.0f;
	const Real left = page.width() - LEFT_MARGIN - width;
	GameWindow *const others[] = { buttonCredits, buttonUpdate };
	for (GameWindow *other : others)
	{
		if (other == nullptr || other->winIsHidden())
			continue;
		Real x, y, otherWidth, otherHeight;
		page.getPlace(other, x, y, otherWidth, otherHeight);
		if (x + otherWidth + 24.0f > left)
			return;	// it stays hidden
	}
	page.place(buttonSupport, left, page.height() - FOOTER_HEIGHT + 14.0f - height * 0.5f, width, height);
	MenuStyle::dress(buttonSupport, MenuStyle::HEART_BUTTON).title = title;
	buttonSupport->winEnable(TRUE);
	buttonSupport->winHide(FALSE);
}

//-------------------------------------------------------------------------------------------------
// TheSuperHackers @feature DarBaala 01/01/2027 The card with the people who supported the project. It stands on the support button
// and is as wide. Up to seven names, more of them go by with the mouse wheel or the bar at the right.
//-------------------------------------------------------------------------------------------------
static const Real CARD_GAP = 8.0f;
static const Real CARD_PADDING = 26.0f;
static const Real CARD_HEAD = 54.0f;
static const Real CARD_ROW = 36.0f;
static const Real CARD_END = 12.0f;
static const Real CARD_BAR = 5.0f;
static const Real CARD_BAR_RIGHT = 10.0f;		///< from the right edge
static const Real CARD_BAR_GRAB = 30.0f;		///< from the right edge: here the mouse takes the bar
static const Int CARD_ROWS = 7;
static const Int CARD_WHEEL_ROWS = 3;

static Int s_cardRows = 0;					///< names that are visible at once
static Int s_cardFirst = 0;					///< the upper one
static Bool s_cardDragged = FALSE;
static Real s_cardGrab = 0.0f;			///< the mouse holds the thumb here, from its upper end

static Int getCardLast()	///< the biggest s_cardFirst
{
	return max(0, (Int)Supporters::getNames().size() - s_cardRows);
}

static void scrollCard(Int first)
{
	s_cardFirst = clamp(0, first, getCardLast());
}

/// The bar and its thumb from top to bottom, in units of the page.
static void getCardBar(const MenuStyle::Page &page, Real &top, Real &height, Real &thumbTop, Real &thumbHeight)
{
	Real x, y, width, cardHeight;
	page.getPlace(cardSupporters, x, y, width, cardHeight);
	top = y + CARD_HEAD;
	height = cardHeight - CARD_HEAD - CARD_END;
	thumbHeight = max(20.0f, height * (Real)s_cardRows / (Real)max(1, (Int)Supporters::getNames().size()));
	thumbTop = top + (height - thumbHeight) * (Real)s_cardFirst / (Real)max(1, getCardLast());
}

static void paintSupportersCard(GameWindow *window, const MenuStyle::Page &page)
{
	const std::vector<UnicodeString> &names = Supporters::getNames();
	Real x, y, width, height;
	page.getPlace(window, x, y, width, height);
	page.fill(x, y, width, height, (Color)0xC8080E16);

	const Real left = x + CARD_PADDING;
	const Real room = width - 2.0f * CARD_PADDING;
	const UnicodeString title = getMenuText(MenuText::SUPPORTERS);
	page.text(title, left, y + 10.0f, room, 34.0f, 20.0f, MenuStyle::REGULAR, MenuStyle::TEXT_DIM);
	const Bool scrolls = getCardLast() > 0;
	if (scrolls)
	{
		UnicodeString count;
		count.format(L"%d", (Int)names.size());
		const Real free = room - page.textWidth(title, 20.0f, MenuStyle::REGULAR) - 6.0f;
		if (page.textWidth(count, 20.0f, MenuStyle::REGULAR) <= free)
			page.text(count, left, y + 10.0f, room, 34.0f, 20.0f, MenuStyle::REGULAR, MenuStyle::fade(MenuStyle::TEXT_DIM, 0.8f), MenuStyle::RIGHT);
	}
	for (Int i = 0; i < s_cardRows && s_cardFirst + i < (Int)names.size(); ++i)
		page.text(names[s_cardFirst + i], left, y + CARD_HEAD - 4.0f + i * CARD_ROW, room, CARD_ROW, 23.0f, MenuStyle::SEMIBOLD, MenuStyle::WHITE);
	if (scrolls)
	{
		Real top, barHeight, thumbTop, thumbHeight;
		getCardBar(page, top, barHeight, thumbTop, thumbHeight);
		const Real barX = x + width - CARD_BAR_RIGHT - CARD_BAR;
		page.fill(barX, top, CARD_BAR, barHeight, (Color)0xFF323E4A);
		page.fill(barX, thumbTop, CARD_BAR, thumbHeight, MenuStyle::ACCENT);
	}
}

static WindowMsgHandledType supportersCardInput(GameWindow *window, UnsignedInt msg, WindowMsgData data1, WindowMsgData)
{
	switch (msg)
	{
		case GWM_WHEEL_UP:
		case GWM_WHEEL_DOWN:
			scrollCard(s_cardFirst + (msg == GWM_WHEEL_UP ? -CARD_WHEEL_ROWS : CARD_WHEEL_ROWS));
			return MSG_HANDLED;

		case GWM_LEFT_DOWN:
		case GWM_LEFT_DRAG:
		{
			const MenuStyle::Page page;
			Real x, y, width, height, top, barHeight, thumbTop, thumbHeight;
			page.getPlace(window, x, y, width, height);
			getCardBar(page, top, barHeight, thumbTop, thumbHeight);
			const Real unit = 1000.0f / (Real)page.pixels(1000.0f);
			const Real mouseX = (Real)(Int)(data1 & 0xFFFF) * unit;
			const Real mouseY = (Real)(Short)((data1 >> 16) & 0xFFFF) * unit;
			if (msg == GWM_LEFT_DOWN)
			{
				s_cardDragged = getCardLast() > 0 && mouseX >= x + width - CARD_BAR_GRAB && mouseY >= top && mouseY < top + barHeight;
				// beside the thumb: it comes to the mouse
				s_cardGrab = mouseY >= thumbTop && mouseY < thumbTop + thumbHeight ? mouseY - thumbTop : thumbHeight * 0.5f;
			}
			if (s_cardDragged)
				scrollCard((Int)floorf((mouseY - s_cardGrab - top) / max(1.0f, barHeight - thumbHeight) * (Real)getCardLast() + 0.5f));
			return MSG_HANDLED;
		}

		case GWM_LEFT_UP:
			s_cardDragged = FALSE;
			return MSG_HANDLED;

		default:
			return MSG_IGNORED;
	}
}

/// Only together with the support button. Where a list of the menu reaches so far to the right, the card gets lower or stays away.
static void placeSupportersCard(const MenuStyle::Page &page)
{
	if (cardSupporters == nullptr || buttonSupport == nullptr || buttonSupport->winIsHidden() || Supporters::getNames().empty())
		return;
	Real x, y, width, height;
	page.getPlace(buttonSupport, x, y, width, height);
	const Real bottom = y - CARD_GAP;
	Real top = 20.0f;
	if (s_part != PART_NONE && SIDE_LEFT + getSideWidth(page) + 24.0f > x)
		top = s_sideBottom + 24.0f;
	s_cardRows = min(min(CARD_ROWS, (Int)Supporters::getNames().size()), (Int)floorf((bottom - top - CARD_HEAD - CARD_END) / CARD_ROW));
	if (s_cardRows <= 0)
		return;
	scrollCard(s_cardFirst);
	const Real cardHeight = CARD_HEAD + s_cardRows * CARD_ROW + CARD_END;
	page.place(cardSupporters, x, bottom - cardHeight, width, cardHeight);
	MenuStyle::dress(cardSupporters, MenuStyle::PAGE).paint = paintSupportersCard;
	cardSupporters->winSetInputFunc(supportersCardInput);
	cardSupporters->winEnable(TRUE);
	cardSupporters->winHide(FALSE);
}

/// The current list may come while the menu is open. Only the card changes, and not under the hand of the player.
static void updateSupportersCard()
{
	if (s_cardDragged && TheWindowManager->winGetGrabWindow() == cardSupporters)
		return;
	const std::vector<UnicodeString> &names = Supporters::getNames();
	const UnicodeString upper = s_cardFirst > 0 && s_cardFirst < (Int)names.size() ? names[s_cardFirst] : UnicodeString::TheEmptyString;
	if (!Supporters::update() || !s_styled || cardSupporters == nullptr)
		return;
	// who was the upper one stays it
	for (Int i = 0; !upper.isEmpty() && i < (Int)names.size(); ++i)
	{
		if (names[i] == upper)
		{
			s_cardFirst = i;
			break;
		}
	}
	cardSupporters->winHide(TRUE);
	placeSupportersCard(MenuStyle::Page());
}

/// Shows the main list and, beside the pressed item, the list of this part.
static void showMenuPart(MenuPart part)
{
	if (!s_styled)
		return;
	s_part = part;
	const MenuStyle::Page page;

	struct MainItem { GameWindow *button; MenuText::Id title; MenuPart part; };
	const MainItem mainItems[] =
	{
		{ buttonSinglePlayer, MenuText::SINGLE, PART_SINGLE },
		{ buttonMultiPlayer, MenuText::NETWORK, PART_MULTIPLAYER },
		{ buttonLoadReplay, MenuText::REPLAYS, PART_LOADREPLAY },
		{ buttonOptions, MenuText::SETTINGS, PART_NONE },
		{ buttonWorldBuilder, MenuText::EDITOR, PART_NONE },
		{ buttonExit, MenuText::EXIT, PART_NONE },
	};
	GameWindow *const buttonSingleBack = findPartBack(PART_SINGLE);
	GameWindow *const buttonMultiBack = findPartBack(PART_MULTIPLAYER);
	GameWindow *const buttonLoadReplayBack = findPartBack(PART_LOADREPLAY);
	struct SideItem { GameWindow *button; MenuPart part; MenuText::Id title; MenuText::Id hint; };	// hint COUNT: none
	const SideItem sideItems[] =
	{
		{ buttonUSA, PART_SINGLE, MenuText::CAMPAIGN_USA, MenuText::COUNT },
		{ buttonGLA, PART_SINGLE, MenuText::CAMPAIGN_GLA, MenuText::COUNT },
		{ buttonChina, PART_SINGLE, MenuText::CAMPAIGN_CHINA, MenuText::COUNT },
		{ buttonChallenge, PART_SINGLE, MenuText::CHALLENGE, MenuText::CHALLENGE_HINT },
		{ buttonSkirmish, PART_SINGLE, MenuText::SKIRMISH, MenuText::SKIRMISH_HINT },
		{ buttonSingleBack, PART_SINGLE, MenuText::BACK, MenuText::COUNT },
		{ buttonRooms, PART_MULTIPLAYER, MenuText::FRIENDS, MenuText::FRIENDS_HINT },
		{ buttonNetwork, PART_MULTIPLAYER, MenuText::LAN, MenuText::LAN_HINT },
		// ButtonOnline has no row and so stays hidden: its servers (EA, GameSpy) are gone for both games
		{ buttonMultiBack, PART_MULTIPLAYER, MenuText::BACK, MenuText::COUNT },
		{ buttonLoad, PART_LOADREPLAY, MenuText::LOAD_GAME, MenuText::LOAD_GAME_HINT },
		{ buttonReplay, PART_LOADREPLAY, MenuText::LOAD_REPLAY, MenuText::LOAD_REPLAY_HINT },
		{ buttonLoadReplayBack, PART_LOADREPLAY, MenuText::BACK, MenuText::COUNT },
		{ buttonEasy, PART_DIFFICULTY, MenuText::EASY, MenuText::COUNT },
		{ buttonMedium, PART_DIFFICULTY, MenuText::MEDIUM, MenuText::COUNT },
		{ buttonHard, PART_DIFFICULTY, MenuText::HARD, MenuText::COUNT },
		{ buttonDiffBack, PART_DIFFICULTY, MenuText::BACK, MenuText::COUNT },
	};

	// first all buttons out of the old frames, then the frames away
	Bool mainUsed[ARRAY_SIZE(mainItems)];
	Bool sideUsed[ARRAY_SIZE(sideItems)];
	Int i = 0;
	for (; i < (Int)ARRAY_SIZE(mainItems); ++i)
		mainUsed[i] = isUsedInMenu(mainItems[i].button);
	for (i = 0; i < (Int)ARRAY_SIZE(sideItems); ++i)
		sideUsed[i] = isUsedInMenu(sideItems[i].button);
	GameWindow *others[] = { buttonCredits, buttonReturnMatch, buttonSwitchGame, buttonThisGame };
	for (i = 0; i < (Int)ARRAY_SIZE(others); ++i)
	{
		if (others[i] == nullptr || others[i]->winGetParent() == parentMainMenu)
			continue;
		others[i]->winSetParent(parentMainMenu);
		others[i]->winSetOwner(parentMainMenu);
	}
	MenuStyle::hideAll(parentMainMenu);

	// Zero Hour | Contra 009
	if (buttonSwitchGame != nullptr && buttonThisGame != nullptr)
	{
		Real x = LEFT_MARGIN;
		for (i = 0; i < 2; ++i)
		{
			const UnicodeString name(i == 0 ? L"Zero Hour" : L"Contra 009");
			GameWindow *button = (i == 1) == (GameChoice::isContra() != FALSE) ? buttonThisGame : buttonSwitchGame;
			const Real width = page.textWidth(name, 21.0f, MenuStyle::SEMIBOLD) + 44.0f;
			page.place(button, x, 226.0f, width, 46.0f);
			MenuStyle::Look &look = MenuStyle::dress(button, MenuStyle::SEGMENT);
			look.title = name;
			look.selected = button == buttonThisGame;
			button->winEnable(TRUE);
			button->winHide(FALSE);
			x += width;
		}
	}

	Real y = MAIN_TOP;
	if (s_returnRowShown && buttonReturnMatch != nullptr)
	{
		page.place(buttonReturnMatch, LEFT_MARGIN, y, MAIN_WIDTH, RETURN_HEIGHT);
		MenuStyle::dress(buttonReturnMatch, MenuStyle::PRIMARY).title = getMenuText(MenuText::RETURN);
		updateReturnTime(timeGetTime());
		buttonReturnMatch->winEnable(TRUE);
		buttonReturnMatch->winHide(FALSE);
		y += RETURN_HEIGHT + 22.0f;
	}
	const MenuPart mainPart = part == PART_DIFFICULTY ? PART_SINGLE : part;
	s_sideTop = y;
	for (i = 0; i < (Int)ARRAY_SIZE(mainItems); ++i)
	{
		if (!mainUsed[i])
			continue;
		GameWindow *button = mainItems[i].button;
		page.place(button, LEFT_MARGIN, y, MAIN_WIDTH, MAIN_ROW);
		MenuStyle::Look &look = MenuStyle::dress(button, MenuStyle::MENU_ITEM);
		look.title = getMenuText(mainItems[i].title);
		look.arrow = mainItems[i].part != PART_NONE;
		look.selected = look.arrow && mainItems[i].part == mainPart;
		if (look.selected)
			s_sideTop = y;
		button->winHide(FALSE);
		y += MAIN_ROW;
	}

	if (part != PART_NONE)
	{
		Real height = part == PART_DIFFICULTY ? SIDE_TITLE : 0.0f;
		for (i = 0; i < (Int)ARRAY_SIZE(sideItems); ++i)
		{
			if (sideUsed[i] && sideItems[i].part == part)
				height += sideItems[i].hint != MenuText::COUNT ? SIDE_HINT_ROW : SIDE_ROW;
		}
		s_sideTop = max(20.0f, min(s_sideTop, page.height() - 90.0f - height));
		s_sideBottom = s_sideTop + height;
		const Real sideWidth = getSideWidth(page);
		y = s_sideTop + (part == PART_DIFFICULTY ? SIDE_TITLE : 0.0f);
		for (i = 0; i < (Int)ARRAY_SIZE(sideItems); ++i)
		{
			if (!sideUsed[i] || sideItems[i].part != part)
				continue;
			GameWindow *button = sideItems[i].button;
			const Bool hasHint = sideItems[i].hint != MenuText::COUNT;
			const Real rowHeight = hasHint ? SIDE_HINT_ROW : SIDE_ROW;
			page.place(button, SIDE_LEFT, y, sideWidth, rowHeight);
			MenuStyle::Look &look = MenuStyle::dress(button, MenuStyle::SIDE_ITEM);
			look.title = getMenuText(sideItems[i].title);
			look.quiet = sideItems[i].title == MenuText::BACK;
			if (hasHint)
				look.hint = getMenuText(sideItems[i].hint);
			button->winHide(FALSE);
			y += rowHeight;
		}
	}

	Real footerX = FOOTER_LEFT + getFooterWidth(page, getFooterVersion());
	if (buttonChannel != nullptr)
		placeFooterLink(page, buttonChannel, UnicodeString(FOOTER_ADDRESS), footerX);
	footerX += getFooterWidth(page, FOOTER_ADDRESS) + getFooterWidth(page, FOOTER_DOT) + 12.0f;
	if (buttonCredits != nullptr)
		footerX += placeFooterLink(page, buttonCredits, getMenuText(MenuText::CREDITS), footerX) + 32.0f;
	placeUpdateButton(page, footerX);
	placeSupportButton(page);
	placeSupportersCard(page);
}

/// "2:35 left" on the return button.
static void updateReturnTime(UnsignedInt now)
{
	if (!s_styled || !s_returnRowShown || buttonReturnMatch == nullptr)
		return;
	const Int seconds = max(0, (Int)(s_returnUntil - now) / 1000);
	UnicodeString left;
	if (seconds > 0)
		left.format(MenuText::get(MenuText::RETURN_LEFT), seconds / 60, seconds % 60);
	MenuStyle::setHint(buttonReturnMatch, left);
}

static void styleMainMenu()
{
	buttonThisGame = buttonSwitchGame != nullptr ? MenuStyle::createButton(parentMainMenu, "MainMenu.wnd:ButtonThisGameNMTEG") : nullptr;
	buttonUpdate = UpdateCheck::canCheck() ? MenuStyle::createButton(parentMainMenu, "MainMenu.wnd:ButtonUpdateNMTEG") : nullptr;
	buttonChannel = MenuStyle::createButton(parentMainMenu, "MainMenu.wnd:ButtonChannelNMTEG");
	buttonSupport = MenuStyle::createButton(parentMainMenu, "MainMenu.wnd:ButtonSupportNMTEG");
	cardSupporters = MenuStyle::createButton(parentMainMenu, "MainMenu.wnd:CardSupportersNMTEG");
	s_cardDragged = FALSE;

	MenuStyle::Page::placeFullScreen(parentMainMenu);
	MenuStyle::dress(parentMainMenu, MenuStyle::PAGE).paint = paintMainMenu;
	parentMainMenu->winHide(FALSE);
	showMenuPart(PART_NONE);
	// the menu is there at once, without waiting for the mouse
	notShown = FALSE;
	TheMouse->setVisibility(TRUE);
}

/// The settings lie over the menu and have no solid background of their own.
static void hideMenuUnderOptions()
{
	const WindowLayout *options = TheShell->getOptionsLayout(FALSE);
	const Bool covered = options != nullptr && !options->isHidden();
	if (parentMainMenu->winIsHidden() != covered)
		parentMainMenu->winHide(covered);
}

/// The buttons that only open or close a part of the menu. FALSE: another button, it works as ever.
static Bool handleStyledButton(GameWindow *button)
{
	MenuPart part = PART_NONE;
	if (button == buttonSinglePlayer)
		part = PART_SINGLE;
	else if (button == buttonMultiPlayer)
		part = PART_MULTIPLAYER;
	else if (button == buttonLoadReplay)
		part = PART_LOADREPLAY;
	else if (button != buttonDiffBack && button != findPartBack(PART_SINGLE) && button != findPartBack(PART_MULTIPLAYER)
		&& button != findPartBack(PART_LOADREPLAY))
		return FALSE;

	if (s_part == PART_DIFFICULTY)
	{
		// no campaign is chosen any more, as with the button Back
		TheCampaignManager->setCampaign(AsciiString::TheEmptyString);
		campaignSelected = FALSE;
		launchChallengeMenu = FALSE;
		if (button == buttonDiffBack)
			part = PART_SINGLE;
	}
	// the second half of a double click would close the list that the first one opened
	static UnsignedInt s_openedTime = 0;
	const UnsignedInt now = timeGetTime();
	if (s_part == part && part != PART_NONE && now - s_openedTime <= GetDoubleClickTime())
		return TRUE;
	showMenuPart(s_part == part ? PART_NONE : part);
	s_openedTime = now;
	return TRUE;
}

Bool MainMenuGoBack()
{
	const WindowLayout *top = TheShell->top();
	if (!s_styled || top == nullptr || parentMainMenu == nullptr || top->getFirstWindow() != parentMainMenu || parentMainMenu->winIsHidden())
		return FALSE;
	GameWindow *button = s_part == PART_NONE ? nullptr : s_part == PART_DIFFICULTY ? buttonDiffBack : findPartBack(s_part);
	if (button != nullptr)
		TheWindowManager->winSendSystemMsg(parentMainMenu, GBM_SELECTED, (WindowMsgData)button, 0);
	return TRUE;
}

static void openRoomsScreen(const AsciiString &returnCode)
{
	NetworkDirectConnectSetRoomsMode(TRUE, returnCode);
	TheShell->push("Menus/NetworkDirectConnect.wnd");
}

//-------------------------------------------------------------------------------------------------
/** Initialize the main menu */
//-------------------------------------------------------------------------------------------------
void MainMenuInit( WindowLayout *layout, void *userData )
{
	TheWritableGlobalData->m_breakTheMovie = FALSE;

	UpdateCheck::start();
	if (MenuStyle::isActive())
		Supporters::start();	// before the first picture: the names of this computer are in it
	TheShell->showShellMap(TRUE);
	TheMouse->setVisibility(TRUE);
	//winVidManager = NEW WindowVideoManager;
	buttonPushed = FALSE;
	isShuttingDown = FALSE;
	startGame = FALSE;
	dropDown = DROPDOWN_NONE;
	pendingDropDown = DROPDOWN_NONE;
	s_styled = MenuStyle::isActive();
	Int i = 0;
	for(; i < DROPDOWN_COUNT; ++i)
		dropDownWindows[i] = nullptr;

	// get ids for our windows
	mainMenuID = TheNameKeyGenerator->nameToKey( "MainMenu.wnd:MainMenuParent" );
//	campaignID = TheNameKeyGenerator->nameToKey( "MainMenu.wnd:ButtonCampaign" );
	skirmishID = TheNameKeyGenerator->nameToKey( "MainMenu.wnd:ButtonSkirmish" );
	onlineID = TheNameKeyGenerator->nameToKey( "MainMenu.wnd:ButtonOnline" );
	networkID = TheNameKeyGenerator->nameToKey( "MainMenu.wnd:ButtonNetwork" );
	optionsID = TheNameKeyGenerator->nameToKey( "MainMenu.wnd:ButtonOptions" );
	exitID = TheNameKeyGenerator->nameToKey( "MainMenu.wnd:ButtonExit" );
	motdID = TheNameKeyGenerator->nameToKey( "MainMenu.wnd:ButtonMOTD" );
	worldBuilderID = TheNameKeyGenerator->nameToKey( "MainMenu.wnd:ButtonWorldBuilder" );
	getUpdateID = TheNameKeyGenerator->nameToKey( "MainMenu.wnd:ButtonGetUpdate" );
//	buttonTRAININGID = TheNameKeyGenerator->nameToKey( "MainMenu.wnd:ButtonTRAINING" );
	buttonChallengeID = TheNameKeyGenerator->nameToKey( "MainMenu.wnd:ButtonChallenge" );
	buttonUSAID = TheNameKeyGenerator->nameToKey( "MainMenu.wnd:ButtonUSA" );
	buttonGLAID = TheNameKeyGenerator->nameToKey( "MainMenu.wnd:ButtonGLA" );
	buttonChinaID = TheNameKeyGenerator->nameToKey( "MainMenu.wnd:ButtonChina" );
	buttonUSARecentSaveID = TheNameKeyGenerator->nameToKey( "MainMenu.wnd:ButtonUSARecentSave" );
	buttonUSALoadGameID = TheNameKeyGenerator->nameToKey( "MainMenu.wnd:ButtonUSALoadGame" );
	buttonGLARecentSaveID = TheNameKeyGenerator->nameToKey( "MainMenu.wnd:ButtonGLARecentSave" );
	buttonGLALoadGameID = TheNameKeyGenerator->nameToKey( "MainMenu.wnd:ButtonGLALoadGame" );
	buttonChinaRecentSaveID = TheNameKeyGenerator->nameToKey( "MainMenu.wnd:ButtonChinaRecentSave" );
	buttonChinaLoadGameID = TheNameKeyGenerator->nameToKey( "MainMenu.wnd:ButtonChinaLoadGame" );
	buttonSinglePlayerID = TheNameKeyGenerator->nameToKey( "MainMenu.wnd:ButtonSinglePlayer" );
	buttonMultiPlayerID = TheNameKeyGenerator->nameToKey( "MainMenu.wnd:ButtonMultiplayer" );
	buttonMultiBackID = TheNameKeyGenerator->nameToKey( "MainMenu.wnd:ButtonMultiBack" );
	buttonSingleBackID = TheNameKeyGenerator->nameToKey( "MainMenu.wnd:ButtonSingleBack" );
	buttonLoadReplayBackID = TheNameKeyGenerator->nameToKey( "MainMenu.wnd:ButtonLoadReplayBack" );
	buttonReplayID = TheNameKeyGenerator->nameToKey( "MainMenu.wnd:ButtonReplay" );
	buttonLoadReplayID = TheNameKeyGenerator->nameToKey( "MainMenu.wnd:ButtonLoadReplay" );
	buttonLoadID = TheNameKeyGenerator->nameToKey( "MainMenu.wnd:ButtonLoadGame" );
	buttonCreditsID = TheNameKeyGenerator->nameToKey( "MainMenu.wnd:ButtonCredits" );

	buttonEasyID = TheNameKeyGenerator->nameToKey( "MainMenu.wnd:ButtonEasy" );
	buttonMediumID = TheNameKeyGenerator->nameToKey( "MainMenu.wnd:ButtonMedium" );
	buttonHardID = TheNameKeyGenerator->nameToKey( "MainMenu.wnd:ButtonHard" );
	buttonDiffBackID = TheNameKeyGenerator->nameToKey( "MainMenu.wnd:ButtonDiffBack" );

	// get pointers to the window buttons
	parentMainMenu = TheWindowManager->winGetWindowFromId( nullptr, mainMenuID );
	//buttonCampaign = TheWindowManager->winGetWindowFromId( parentMainMenu, campaignID );
	buttonSinglePlayer = TheWindowManager->winGetWindowFromId( parentMainMenu, buttonSinglePlayerID );
	buttonMultiPlayer = TheWindowManager->winGetWindowFromId( parentMainMenu, buttonMultiPlayerID );
	buttonSkirmish = TheWindowManager->winGetWindowFromId( parentMainMenu, skirmishID );
	buttonOnline = TheWindowManager->winGetWindowFromId( parentMainMenu, onlineID );
	buttonNetwork = TheWindowManager->winGetWindowFromId( parentMainMenu, networkID );
	buttonOptions = TheWindowManager->winGetWindowFromId( parentMainMenu, optionsID );
	buttonExit = TheWindowManager->winGetWindowFromId( parentMainMenu, exitID );
	buttonMOTD = TheWindowManager->winGetWindowFromId( parentMainMenu, motdID );
	buttonWorldBuilder = TheWindowManager->winGetWindowFromId( parentMainMenu, worldBuilderID );
	// TheSuperHackers @bugfix No item for a map editor that is not there.
	if (buttonWorldBuilder != nullptr && findMapEditor() == nullptr)
	{
		buttonWorldBuilder->winHide(TRUE);
		buttonWorldBuilder = nullptr;
	}
	buttonReplay = TheWindowManager->winGetWindowFromId( parentMainMenu, buttonReplayID );
	buttonLoadReplay = TheWindowManager->winGetWindowFromId( parentMainMenu, buttonLoadReplayID );
	buttonLoad = TheWindowManager->winGetWindowFromId( parentMainMenu, buttonLoadID );
	buttonCredits = TheWindowManager->winGetWindowFromId( parentMainMenu, buttonCreditsID );

	buttonEasy = TheWindowManager->winGetWindowFromId( parentMainMenu, buttonEasyID );
	buttonMedium = TheWindowManager->winGetWindowFromId( parentMainMenu, buttonMediumID );
	buttonHard = TheWindowManager->winGetWindowFromId( parentMainMenu, buttonHardID );
	buttonDiffBack = TheWindowManager->winGetWindowFromId( parentMainMenu, buttonDiffBackID );

	getUpdate = TheWindowManager->winGetWindowFromId( parentMainMenu, getUpdateID );
//	buttonTRAINING = TheWindowManager->winGetWindowFromId( parentMainMenu, buttonTRAININGID );
	buttonChallenge = TheWindowManager->winGetWindowFromId( parentMainMenu, buttonChallengeID );
	buttonUSA = TheWindowManager->winGetWindowFromId( parentMainMenu, buttonUSAID );
	buttonGLA = TheWindowManager->winGetWindowFromId( parentMainMenu, buttonGLAID );
	buttonChina = TheWindowManager->winGetWindowFromId( parentMainMenu, buttonChinaID );
	buttonUSARecentSave = TheWindowManager->winGetWindowFromId( parentMainMenu, buttonUSARecentSaveID );
	buttonUSALoadGame = TheWindowManager->winGetWindowFromId( parentMainMenu, buttonUSALoadGameID );
	buttonGLARecentSave = TheWindowManager->winGetWindowFromId( parentMainMenu, buttonGLARecentSaveID );
	buttonGLALoadGame = TheWindowManager->winGetWindowFromId( parentMainMenu, buttonGLALoadGameID );
	buttonChinaRecentSave = TheWindowManager->winGetWindowFromId( parentMainMenu, buttonChinaRecentSaveID );
	buttonChinaLoadGame = TheWindowManager->winGetWindowFromId( parentMainMenu, buttonChinaLoadGameID );

	dropDownWindows[DROPDOWN_SINGLE] = TheWindowManager->winGetWindowFromId( parentMainMenu, TheNameKeyGenerator->nameToKey( "MainMenu.wnd:MapBorder" ));
	dropDownWindows[DROPDOWN_MULTIPLAYER] = TheWindowManager->winGetWindowFromId( parentMainMenu, TheNameKeyGenerator->nameToKey( "MainMenu.wnd:MapBorder1" ) );
	dropDownWindows[DROPDOWN_MAIN] = TheWindowManager->winGetWindowFromId( parentMainMenu, TheNameKeyGenerator->nameToKey( "MainMenu.wnd:MapBorder2" ) );
	dropDownWindows[DROPDOWN_LOADREPLAY] = TheWindowManager->winGetWindowFromId( parentMainMenu, TheNameKeyGenerator->nameToKey( "MainMenu.wnd:MapBorder3" ) );
	dropDownWindows[DROPDOWN_DIFFICULTY] = TheWindowManager->winGetWindowFromId( parentMainMenu, TheNameKeyGenerator->nameToKey( "MainMenu.wnd:MapBorder4" ) );
	for(i = 1; i < DROPDOWN_COUNT; ++i)
		dropDownWindows[i]->winHide(TRUE);
	createRoomsButton();
	createSwitchGameButton();	// before the return row, which stands under it
	createReturnMatchButton();
	updateReturnMatchButton();

	initialHide();

	showSelectiveButtons(SHOW_NONE);
	// Set up the version number
#if defined(RTS_DEBUG) || defined RTS_PROFILE_LEGACY
	WinInstanceData instData;
#ifdef TEST_COMPRESSION
	instData.init();
	BitSet( instData.m_style, GWS_PUSH_BUTTON | GWS_MOUSE_TRACK );
	instData.m_textLabelString = "Debug: Compress/Decompress Maps";
	instData.setTooltipText(L"Only Used in Debug and Internal!");
	buttonCompressTest = TheWindowManager->gogoGadgetPushButton( parentMainMenu,
																									 WIN_STATUS_ENABLED | WIN_STATUS_IMAGE,
																									 25, 175,
																									 400, 400,
																									 &instData, nullptr, TRUE );
#endif // TEST_COMPRESSION

	instData.init();
	BitSet( instData.m_style, GWS_PUSH_BUTTON | GWS_MOUSE_TRACK );
	instData.m_textLabelString = "Debug: Load Map";

	instData.setTooltipText(L"Only Used in Debug and Internal!");
	buttonCampaign = TheWindowManager->gogoGadgetPushButton( parentMainMenu,
																									 WIN_STATUS_ENABLED,
																									 25, 54,
																									 180, 26,
																									 &instData, nullptr, TRUE );
#endif

	initLabelVersion();

	//TheShell->registerWithAnimateManager(buttonCampaign, WIN_ANIMATION_SLIDE_LEFT, TRUE, 800);
	//TheShell->registerWithAnimateManager(buttonSkirmish, WIN_ANIMATION_SLIDE_LEFT, TRUE, 600);
//	TheShell->registerWithAnimateManager(buttonSinglePlayer, WIN_ANIMATION_SLIDE_LEFT, TRUE, 400);
//	TheShell->registerWithAnimateManager(buttonMultiPlayer, WIN_ANIMATION_SLIDE_LEFT, TRUE, 200);
//	TheShell->registerWithAnimateManager(buttonOptions, WIN_ANIMATION_SLIDE_LEFT, TRUE, 1);
//	TheShell->registerWithAnimateManager(buttonExit, WIN_ANIMATION_SLIDE_RIGHT, TRUE, 1);
//
	layout->hide( FALSE );

	/*
	if (!checkedForUpdate)
	{
		DWORD state = 0;
		Bool isConnected = InternetGetConnectedState(&state, 0);
		if (isConnected && !(state & INTERNET_CONNECTION_MODEM_BUSY))
		{
			// wohoo - we're connected!  fire off a check for updates
			checkedForUpdate = TRUE;
			DEBUG_LOG(("Looking for a patch for productID=%d, versionStr=%s, distribution=%d",
				gameProductID, gameVersionUniqueIDStr, gameDistributionID));
			ptCheckForPatch( gameProductID, gameVersionUniqueIDStr, gameDistributionID, patchAvailableCallback, PTFalse, nullptr );
			//ptCheckForPatch( productID, versionUniqueIDStr, distributionID, mapPackAvailableCallback, PTFalse, nullptr );
		}
	}
	if (getUpdate != nullptr)
	{
		getUpdate->winHide( TRUE );
		//getUpdate->winEnable( FALSE );
	}
	/**/

	if (TheGameSpyPeerMessageQueue && !TheGameSpyPeerMessageQueue->isConnected())
	{
		DEBUG_LOG(("Tearing down GameSpy from MainMenuInit()"));
		TearDownGameSpy();
	}
	if (TheMapCache)
		TheMapCache->updateCache();

	/*
	if (MOTDBuffer && buttonMOTD)
	{
		buttonMOTD->winHide(FALSE);
	}
	*/

	TheShell->loadScheme("MainMenu");
	raiseMessageBoxes = TRUE;

//	if(!localAnimateWindowManager)
//		localAnimateWindowManager = NEW AnimateWindowManager;

	//pendingDropDown =DROPDOWN_MAIN;


	GameWindow *rule = TheWindowManager->winGetWindowFromId( parentMainMenu, TheNameKeyGenerator->nameToKey( "MainMenu.wnd:MainMenuRuler" ) );
	if(rule)
		rule->winHide(TRUE);
	campaignSelected = FALSE;
//	dropDownWindows[DROPDOWN_MAIN]->winHide(FALSE);
	if(FirstTimeRunningTheGame)
	{
		TheMouse->setVisibility(FALSE);

		TheTransitionHandler->reverse("FadeWholeScreen");
		FirstTimeRunningTheGame  = FALSE;
	}
	else
	{
		showFade = TRUE;
		justEntered = TRUE;
		initialGadgetDelay = 2;
		if(rule)
		rule->winHide(FALSE);
	}

	if (s_styled)
		styleMainMenu();

	layout->bringForward();
	// set keyboard focus to main parent
	TheWindowManager->winSetFocus( parentMainMenu );


}

//-------------------------------------------------------------------------------------------------
/** Main menu shutdown method */
//-------------------------------------------------------------------------------------------------
void MainMenuShutdown( WindowLayout *layout, void *userData )
{
	if (!startGame)
		isShuttingDown = TRUE;

	CancelPatchCheckCallback();

	// if we are shutting down for an immediate pop, skip the animations
	Bool popImmediate = *(Bool *)userData;

//	if(winVidManager)
	//		delete winVidManager;
	//	winVidManager = nullptr;


	if( popImmediate )
	{
//		if(localAnimateWindowManager)
//		{
//			delete localAnimateWindowManager;
//			localAnimateWindowManager = nullptr;
//		}
		shutdownComplete( layout );
		return;

	}

	if (!startGame)
		TheShell->reverseAnimatewindow();
	//TheShell->reverseAnimatewindow();
//	if(localAnimateWindowManager && dropDown != DROPDOWN_NONE)
//		localAnimateWindowManager->reverseAnimateWindow();
}

extern Bool DontShowMainMenu;

////////////////////////////////////////////////////////////////////////////
//Allows the user to confirm the change, goes back to the previous mode
//if the time to change expires. Nothing is stored before the user confirms it.
////////////////////////////////////////////////////////////////////////////

//-------------------------------------------------------------------------------------------------
// Accept Resolution callback method
//-------------------------------------------------------------------------------------------------
void AcceptResolution()
{
	//Keep new settings and bail with setting the display changed flag
	//set to off
	oldDispSettings = newDispSettings;
	dispChanged = FALSE;
	resAcceptMenu = nullptr;

	AsciiString prefString;
	prefString.format("%d %d", newDispSettings.xRes, newDispSettings.yRes);

	OptionPreferences optionPref;
	optionPref["Resolution"] = prefString;
	optionPref.write();
	MatchLog::event("resolution: the player keeps %dx%d", newDispSettings.xRes, newDispSettings.yRes);
}

//-------------------------------------------------------------------------------------------------
// Decline Resolution callback method
//-------------------------------------------------------------------------------------------------
void DeclineResolution()
{
	//Revert back to old resolution and reset all necessary
	//parts of the shell. The options still have the old one.

	dispChanged = FALSE;
	resAcceptMenu = nullptr;
	MatchLog::event("resolution: %dx%d is not kept, %dx%d returns", newDispSettings.xRes, newDispSettings.yRes, oldDispSettings.xRes, oldDispSettings.yRes);
	if (!SwitchResolution(oldDispSettings))
	{
		// The other one is still shown. It is not stored, the player did not confirm it.
		oldDispSettings = newDispSettings;
		TellResolutionFailed();
		return;
	}
	newDispSettings = oldDispSettings;
}

//-------------------------------------------------------------------------------------------------
/** Windows refused a resolution, the one before stays */
//-------------------------------------------------------------------------------------------------
void TellResolutionFailed()
{
	UnicodeString text;
	text.format(MenuText::get(MenuText::RESOLUTION_FAILED), TheDisplay->getWidth(), TheDisplay->getHeight());
	MessageBoxOk(TheGameText->fetch("GUI:Resolution"), text, nullptr);
}

//-------------------------------------------------------------------------------------------------
// Accept/Decline Resolution dialog method
//-------------------------------------------------------------------------------------------------
static UnicodeString getResolutionQuestion(Int seconds)
{
	UnicodeString text, line;
	if (MenuStyle::isActive())
		text.format(MenuText::get(MenuText::RESOLUTION_ASK), newDispSettings.xRes, newDispSettings.yRes);
	else
	{
		text = TheGameText->fetch("GUI:Resolution");
		line.format(L": %dx%d", newDispSettings.xRes , newDispSettings.yRes);
		text.concat(line);
	}
	line.format(MenuText::get(MenuText::RESOLUTION_COUNTDOWN), seconds);
	text.concat(L"\n");
	text.concat(line);
	return text;
}

static void startResolutionCountdown()
{
	s_resAskStarted = timeGetTime();
	s_resAskFront = TheGameEngine->getActiveChanges();
	s_resAskShown = 0;
}

void DoResolutionDialog()
{
	//Bring up a dialog to accept the resolution chosen in the options menu
	resAcceptMenu = TheWindowManager->gogoMessageBox( CORNER, CORNER, -1, -1,MSG_BOX_OK | MSG_BOX_CANCEL ,
																									 TheGameText->fetch("GUI:Resolution"),
																									 getResolutionQuestion(TIME_OUT), nullptr, nullptr, AcceptResolution,
																									 DeclineResolution);
	startResolutionCountdown();
}

//-------------------------------------------------------------------------------------------------
/** TheSuperHackers @feature DarBaala 30/12/2026 Without an answer the previous resolution returns, because the player may see
	* nothing in the new one. It is real time. While the game is not in front nothing happens, and the player gets the whole time
	* again after the return: the resolution must not change behind another program. Not from an update of a screen of the shell,
	* the return builds them all again. */
//-------------------------------------------------------------------------------------------------
extern bool DX8Wrapper_Is_Display_Mode_Refused();

void UpdateResolutionDialog()
{
	if (!dispChanged)
		return;
	GameWindow *box = TheWindowManager->winGetWindowList();
	while (box != nullptr && box != resAcceptMenu)
		box = box->winGetNext();
	if (box == nullptr)
	{
		// Nobody can answer any more. Not before the box is there, the options build it right after the change.
		if (resAcceptMenu != nullptr)
			DeclineResolution();
		return;
	}
	if (!TheGameEngine->isActive() || s_resAskFront != TheGameEngine->getActiveChanges())
		startResolutionCountdown();
	const Int left = TIME_OUT - (Int)((timeGetTime() - s_resAskStarted) / 1000);
	// Windows can refuse the size when the player comes back to the game, although it took it before.
	const Bool isRefused = DX8Wrapper_Is_Display_Mode_Refused();
	if (left <= 0 || isRefused)
	{
		if (isRefused)
			MatchLog::event("resolution: refused by Windows at the return to the game");
		else
			MatchLog::event("resolution: no answer for %d s", TIME_OUT);
		TheWindowManager->winDestroy(box);
		DeclineResolution();
	}
	else if (left != s_resAskShown)
	{
		s_resAskShown = left;
		GameWindow *message = TheWindowManager->winGetWindowFromId(box, TheNameKeyGenerator->nameToKey("MessageBox.wnd:StaticTextMessage"));
		if (message != nullptr)
			GadgetStaticTextSetText(message, getResolutionQuestion(left));
	}
}

//-------------------------------------------------------------------------------------------------
// TheSuperHackers @feature DarBaala 26/12/2026 The main menu asks once per start of the game when a usable return file
// is there: Yes does what the return button of the menu does, No leaves that button.
//-------------------------------------------------------------------------------------------------
static Bool s_returnAsked = FALSE;

static void returnAskYes()
{
	// a match of a room: the rooms screen enters the room again and then starts the return
	AsciiString roomCode;
	if (MatchReturn::getRoomCode(&roomCode))
	{
		buttonPushed = TRUE;
		openRoomsScreen(roomCode);
		return;
	}
	UnicodeString why;
	Bool canRetry = FALSE;
	if (MatchReturn::start(&why, &canRetry))
		return;
	const UnicodeString title(MatchReturn::getText(MatchReturn::TEXT_BUTTON));
	if (canRetry)
	{
		UnicodeString body = why;
		body.concat(L"\n\n");
		body.concat(MenuText::get(MenuText::RETURN_AGAIN));
		MessageBoxYesNo(title, body, returnAskYes, nullptr);
	}
	else
		MessageBoxOk(title, why, nullptr);
}

/// A match to go back to in the other game: the menu says so and offers to go there. An update waits, as with a match of this game.
static Bool isMatchInOtherGame()
{
	static UnsignedInt s_nextCheck = 0;
	static Bool s_waits = FALSE;
	const UnsignedInt now = timeGetTime();
	if (s_nextCheck == 0 || (Int)(now - s_nextCheck) >= 0)
	{
		s_nextCheck = (now + 1000) | 1;
		s_waits = buttonSwitchGame != nullptr && MatchReturn::isUnfinished(!GameChoice::isContra());
	}
	return s_waits;
}

static void askOtherGameOnce()
{
	if (!isMatchInOtherGame())
		return;
	MatchLog::event("ui: the main menu asks about the match in the other game");
	UnicodeString body;
	body.format(MenuText::get(MenuText::OTHER_GAME_WAITS), getOtherGameName(), getOtherGameName());
	MessageBoxYesNo(UnicodeString(MenuText::get(MenuText::RETURN_TITLE)), body, switchGameYes, nullptr);
}

static void askReturnOnce()
{
	if (s_returnAsked)
		return;
	if (TheTransitionHandler == nullptr || !TheTransitionHandler->isFinished())
		return;
	s_returnAsked = TRUE;
	// test copies never ask unless -returnAsk says so
	extern Bool TheTestLanLobby;
	extern Bool TheTestReturnAsk;
	const Bool isTestCopy = CommandLine::getUserDataDirOverride() != nullptr || FrameShots::getLanTestSlot() >= 0
		|| TheTestLanLobby || TheGlobalData->m_headless;
	if (isTestCopy && !TheTestReturnAsk)
		return;
	if (MatchReturn::isStarting())
		return;
	if (!MatchReturn::isOffered(nullptr))
	{
		askOtherGameOnce();
		return;
	}
	MatchLog::event("ui: the main menu asks about the running match");
	// a short title of its own: the text of the button takes two lines here and was cut
	GameWindow *box = MessageBoxYesNo(UnicodeString(MenuText::get(MenuText::RETURN_TITLE)),
		UnicodeString(MatchReturn::getText(MatchReturn::TEXT_QUESTION)), returnAskYes, nullptr);
	GameWindow *yes = box ? TheWindowManager->winGetWindowFromId(box, TheNameKeyGenerator->nameToKey("MessageBox.wnd:ButtonYes")) : nullptr;
	if (yes != nullptr)
	{
		Int x = 0, y = 0, w = 0, h = 0;
		yes->winGetScreenPosition(&x, &y);
		yes->winGetSize(&w, &h);
		MatchLog::event("ui: return question Yes at %d,%d size %d,%d", x, y, w, h);
	}
}

/// Once per run: without it a player only notices that every start forgets the settings.
static void tellSettingsNotSaved()
{
	const AsciiString file = UserPreferences::takeFailedFile();
	if (file.isEmpty())
		return;
	WideChar path[_MAX_PATH] = L"";	// in the code page of Windows, not UTF-8
	MultiByteToWideChar(CP_ACP, 0, file.str(), -1, path, ARRAY_SIZE(path));
	UnicodeString text;
	text.format(MenuText::get(MenuText::SETTINGS_NOT_SAVED), path);
	MessageBoxOk(UnicodeString(MenuText::get(MenuText::SETTINGS_NOT_SAVED_TITLE)), text, nullptr);
	MatchLog::event("settings: %s could not be written", file.str());
}

//-------------------------------------------------------------------------------------------------
/** Main menu update method */
//-------------------------------------------------------------------------------------------------
void DownloadMenuUpdate( WindowLayout *layout, void *userData );
void MainMenuUpdate( WindowLayout *layout, void *userData )
{
	if( TheGameLogic->isInGame() && !TheGameLogic->isInShellGame() )
	{
		return;
	}
	// the start went well when the scene behind the menu is loaded too
	if (!TheGlobalData->m_shellMapOn || TheGameLogic->isInShellGame())
		GameChoice::setStarted();
	updateRoomsButton();
	if (buttonSwitchGame != nullptr)
		followExitButton(buttonSwitchGame, TRUE);
	updateReturnMatchButton();
	updateSupportersCard();
	if (s_styled && buttonUpdate != nullptr && s_updateShown != UpdateCheck::getNewerVersion())
		showMenuPart(s_part);
	// not when another screen is on top: this function runs for all screens of the shell
	if (s_styled && !layout->isHidden())
		hideMenuUnderOptions();
	// TheSuperHackers @feature The reason why the lost player flow ended the last match, once.
	{
		const UnicodeString matchEndReason = DisconnectManager::takeMatchEndReason();
		if (!matchEndReason.isEmpty())
			MessageBoxOk(UnicodeString(MenuText::get(MenuText::MATCH_ENDED)), MenuText::getOwnPart(matchEndReason), nullptr);
	}

	tellSettingsNotSaved();

	if(DontShowMainMenu && justEntered)
		justEntered = FALSE;

	if (TheDownloadManager && !TheDownloadManager->isDone())
	{
		TheDownloadManager->update();
		DownloadMenuUpdate(layout, userData);
	}

	if(justEntered)
	{
		if(initialGadgetDelay == 1)
		{
			startMenuEffect("MainMenuDefaultMenuLogoFade");
			TheWindowManager->winSetFocus( parentMainMenu );
			initialGadgetDelay = 2;
			justEntered = FALSE;
		}
		else
			initialGadgetDelay--;
	}

	if(dontAllowTransitions && TheTransitionHandler->isFinished())
		dontAllowTransitions = FALSE;

	if (!justEntered && !DontShowMainMenu && !dontAllowTransitions)
	{
		askReturnOnce();
		// a match to go back to comes first: another version could not enter it. Never over the options or another screen.
		const WindowLayout *options = TheShell->getOptionsLayout(FALSE);
		if (s_returnAsked && !s_returnRowShown && !isMatchInOtherGame() && !buttonPushed && layout == TheShell->top() && (options == nullptr || options->isHidden()))
			UpdateCheck::ask();
	}

	if(showLogo && dontAllowTransitions == FALSE)
	{
//		if(showFrames == SHOW_FRAMES_LIMIT)
//		{
//			removeMenuEffect("MainMenuSinglePlayerMenu");
			switch (showSide) {
			case SHOW_TRAINING:
				startMenuEffect("MainMenuFactionTraining");
				break;
			case SHOW_CHINA:
				startMenuEffect("MainMenuFactionChina");
				break;
			case SHOW_GLA:
				startMenuEffect("MainMenuFactionGLA");
				break;
			case SHOW_USA:
				startMenuEffect("MainMenuFactionUS");
				break;
			case SHOW_SKIRMISH:
				startMenuEffect("MainMenuFactionSkirmish");
				break;
			}
			showLogo = FALSE;
//			showFrames = 0;
//			logoIsShown = TRUE;
//		}
//		else
//			showFrames++;
	}

//	if(showFade)
//	{
//		showFade = FALSE;
//		TheTransitionHandler->reverse("FadeWholeScreen");
//	}
////
//	if (notShown)
//	{
//		if(initialGadgetDelay == 1)
//		{
//			dropDownWindows[DROPDOWN_MAIN]->winHide(FALSE);
//			startMenuEffect("MainMenuFade", TRUE);
//			startMenuEffect("MainMenuDefaultMenu");
//			TheMouse->setVisibility(TRUE);
//			initialGadgetDelay = 2;
//			notShown = FALSE;
//		}
//		else
//			initialGadgetDelay--;
//	}

	if (raiseMessageBoxes)
	{
		RaiseGSMessageBox();
		raiseMessageBoxes = FALSE;
	}

	HTTPThinkWrapper();
	GameSpyUpdateOverlays();
//	if(localAnimateWindowManager)
//		localAnimateWindowManager->update();
//	if(localAnimateWindowManager && pendingDropDown != DROPDOWN_NONE && localAnimateWindowManager->isFinished())
//	{
//		localAnimateWindowManager->reset();
//		if(dropDown != DROPDOWN_NONE)
//			dropDownWindows[dropDown]->winHide(TRUE);
//		dropDown = pendingDropDown;
//		dropDownWindows[dropDown]->winHide(FALSE);
//		localAnimateWindowManager->registerGameWindow(dropDownWindows[dropDown],WIN_ANIMATION_SLIDE_TOP_FAST,TRUE,1,1);
//		//buttonPushed = FALSE;
//		pendingDropDown = DROPDOWN_NONE;
//	}
//	else if(localAnimateWindowManager && dropDown == DROPDOWN_NONE && pendingDropDown == DROPDOWN_NONE && localAnimateWindowManager->isReversed() && localAnimateWindowManager->isFinished())
//	{
//		localAnimateWindowManager->reset();
//		for(Int i = 1; i < DROPDOWN_COUNT; ++i)
//			dropDownWindows[i]->winHide(TRUE);
//	}





	if (startGame && TheShell->isAnimFinished() && TheTransitionHandler->isFinished())
	{
		doGameStart();
	}

	// We'll only be successful if we've requested to
	if(isShuttingDown && TheShell->isAnimFinished() && TheTransitionHandler->isFinished())
	{
		shutdownComplete(layout);
	}


	// We'll only be successful if we've requested to
//	if(TheShell->isAnimReversed() && TheShell->isAnimFinished())
//		shutdownComplete( layout );

//	if(winVidManager)
//		winVidManager->update();

}

//-------------------------------------------------------------------------------------------------
/** Main menu input callback */
//-------------------------------------------------------------------------------------------------
WindowMsgHandledType MainMenuInput( GameWindow *window, UnsignedInt msg,
																		WindowMsgData mData1, WindowMsgData mData2 )
{
	if(!notShown)
		return MSG_IGNORED;

	switch( msg )
	{
		// --------------------------------------------------------------------------------------------
		case GWM_MOUSE_POS:
		{
			// TheSuperHackers @tweak 26/02/2026 Show mouse and menu immediately when shellmap is disabled.
			Bool doShow = !TheGlobalData->m_shellMapOn;

			if (!doShow)
			{
				ICoord2D mouse;
				mouse.x = mData1 & 0xFFFF;
				mouse.y = mData1 >> 16;

				static Int mousePosX = mouse.x;
				static Int mousePosY = mouse.y;

				doShow = abs(mouse.x - mousePosX) > 20 || abs(mouse.y - mousePosY) > 20;
			}

			if (doShow)
			{
				initialGadgetDelay = 1;
				showDropDown(DROPDOWN_MAIN);
				startMenuEffect("MainMenuFade", TRUE);
				startMenuEffect("MainMenuDefaultMenu");
				TheMouse->setVisibility(TRUE);
				notShown = FALSE;
				return MSG_HANDLED;
			}

			break;
		}

		// --------------------------------------------------------------------------------------------
		case GWM_CHAR:
		{
			initialGadgetDelay = 1;
			showDropDown(DROPDOWN_MAIN);
			startMenuEffect("MainMenuFade", TRUE);
			startMenuEffect("MainMenuDefaultMenu");
			TheMouse->setVisibility(TRUE);
			notShown = FALSE;
			return MSG_HANDLED;
		}
	}

	return MSG_IGNORED;
}

void PrintOffsetsFromControlBarParent();
//-------------------------------------------------------------------------------------------------
/** Main menu window system callback */
//-------------------------------------------------------------------------------------------------
WindowMsgHandledType MainMenuSystem( GameWindow *window, UnsignedInt msg,
										 WindowMsgData mData1, WindowMsgData mData2 )
{
	static Bool triedToInitWOLAPI = FALSE;
	static Bool canInitWOLAPI = FALSE;

	switch( msg )
	{

		//---------------------------------------------------------------------------------------------
		case GWM_CREATE:
		{
			ghttpStartup();
			break;
		}

		//---------------------------------------------------------------------------------------------
		case GWM_DESTROY:
		{
			ghttpCleanup();
			DEBUG_LOG(("Tearing down GameSpy from MainMenuSystem(GWM_DESTROY)"));
			TearDownGameSpy();
			StopAsyncDNSCheck(); // kill off the async DNS check thread in case it is still running
			break;

		}

		// --------------------------------------------------------------------------------------------
		case GWM_INPUT_FOCUS:
		{

			// if we're givin the opportunity to take the keyboard focus we must say we want it
			if( mData1 == TRUE )
				*(Bool *)mData2 = TRUE;

			break;

		}
		//---------------------------------------------------------------------------------------------
		case GBM_MOUSE_ENTERING:
		{
			GameWindow *control = (GameWindow *)mData1;
			Int controlID = control->winGetWindowId();
			if(controlID == onlineID)
			{
				TheScriptEngine->signalUIInteract(TheShellHookNames[SHELL_SCRIPT_HOOK_MAIN_MENU_ONLINE_HIGHLIGHTED]);
			}
			else if(controlID == networkID)
			{
				TheScriptEngine->signalUIInteract(TheShellHookNames[SHELL_SCRIPT_HOOK_MAIN_MENU_NETWORK_HIGHLIGHTED]);
			}
			else if(controlID == optionsID)
			{
				TheScriptEngine->signalUIInteract(TheShellHookNames[SHELL_SCRIPT_HOOK_MAIN_MENU_OPTIONS_HIGHLIGHTED]);
			}
			else if(controlID == exitID)
			{
				TheScriptEngine->signalUIInteract(TheShellHookNames[SHELL_SCRIPT_HOOK_MAIN_MENU_EXIT_HIGHLIGHTED]);
			}
			else if(controlID == buttonChallengeID)
			{
				if(dontAllowTransitions && !campaignSelected)
				{
					showLogo = TRUE;
					showSide = SHOW_TRAINING;
				}

				if(campaignSelected || dontAllowTransitions)
					break;

				startMenuEffect("MainMenuFactionTraining");
			}
/*			else if(controlID == buttonTRAININGID)
			{
				if(dontAllowTransitions && !campaignSelected)
				{
					showLogo = TRUE;
					showSide = SHOW_TRAINING;
				}

				if(campaignSelected || dontAllowTransitions)
					break;
				//removeMenuEffect("MainMenuSinglePlayerMenu");

				startMenuEffect("MainMenuFactionTraining");

				//showSelectiveButtons(SHOW_NONE);
			}
*/			else if(controlID == skirmishID)
			{
				if(dontAllowTransitions && !campaignSelected)
				{
					showLogo = TRUE;
					showSide = SHOW_SKIRMISH;
				}

				if(campaignSelected || dontAllowTransitions)
					break;
				//removeMenuEffect("MainMenuSinglePlayerMenu");

				startMenuEffect("MainMenuFactionSkirmish");
				//showSelectiveButtons(SHOW_NONE);
			}

			else if(controlID == buttonUSAID)
			{
				if(dontAllowTransitions && !campaignSelected)
				{
					showLogo = TRUE;
					showSide = SHOW_USA;
				}

				if(campaignSelected || dontAllowTransitions)
					break;
				//removeMenuEffect("MainMenuSinglePlayerMenu");

				startMenuEffect("MainMenuFactionUS");
//				showLogo = TRUE;
//				showFrames = 0;
//				showSide = SHOW_USA;

			}
			else if(controlID == buttonGLAID)
			{
				if(dontAllowTransitions && !campaignSelected)
				{
					showLogo = TRUE;
					showSide = SHOW_GLA;
				}

				if(campaignSelected || dontAllowTransitions)
					break;
				//removeMenuEffect("MainMenuSinglePlayerMenu");
				startMenuEffect("MainMenuFactionGLA");
//				showLogo = TRUE;
//				showFrames = 0;
//				showSide = SHOW_GLA;
			}
			else if(controlID == buttonChinaID)
			{
				if(dontAllowTransitions && !campaignSelected)
				{
					showLogo = TRUE;
					showSide = SHOW_CHINA;
				}
				if(campaignSelected || dontAllowTransitions)
					break;
				//removeMenuEffect("MainMenuSinglePlayerMenu");
				startMenuEffect("MainMenuFactionChina");
//				showLogo = TRUE;
//				showFrames = 0;
//				showSide = SHOW_CHINA;
			}

		break;
		}
		//---------------------------------------------------------------------------------------------
		case GBM_MOUSE_LEAVING:
		{
			GameWindow *control = (GameWindow *)mData1;
			Int controlID = control->winGetWindowId();

			if(controlID == onlineID)
			{
				TheScriptEngine->signalUIInteract(TheShellHookNames[SHELL_SCRIPT_HOOK_MAIN_MENU_ONLINE_UNHIGHLIGHTED]);
			}
			else if(controlID == networkID)
			{
				TheScriptEngine->signalUIInteract(TheShellHookNames[SHELL_SCRIPT_HOOK_MAIN_MENU_NETWORK_UNHIGHLIGHTED]);
			}
			else if(controlID == optionsID)
			{
				TheScriptEngine->signalUIInteract(TheShellHookNames[SHELL_SCRIPT_HOOK_MAIN_MENU_OPTIONS_UNHIGHLIGHTED]);
			}
			else if(controlID == exitID)
			{
				TheScriptEngine->signalUIInteract(TheShellHookNames[SHELL_SCRIPT_HOOK_MAIN_MENU_EXIT_UNHIGHLIGHTED]);
			}
			else if(controlID == buttonChallengeID)
			{
				if(dontAllowTransitions && !campaignSelected && showLogo)
				{
					showLogo = FALSE;
					showSide = SHOW_NONE;
				}

				if(campaignSelected || dontAllowTransitions)
					break;

				// we'll just use the training logo anim for now
				reverseMenuEffect("MainMenuFactionTraining");
			}
/*			else if(controlID == buttonTRAININGID)
			{
				if(dontAllowTransitions && !campaignSelected && showLogo)
				{
					showLogo = FALSE;
					showSide = SHOW_NONE;
				}

				if(campaignSelected || dontAllowTransitions)
					break;
				reverseMenuEffect("MainMenuFactionTraining");

				//showSelectiveButtons(SHOW_NONE);
			}
*/			else if(controlID == skirmishID)
			{
				if(dontAllowTransitions && !campaignSelected && showLogo)
				{
					showLogo = FALSE;
					showSide = SHOW_NONE;
				}
				if(campaignSelected || dontAllowTransitions)
					break;
				reverseMenuEffect("MainMenuFactionSkirmish");
				//showSelectiveButtons(SHOW_NONE);
			}
			else if(controlID == buttonUSAID)
			{
				if(dontAllowTransitions && !campaignSelected && showLogo)
				{
					showLogo = FALSE;
					showSide = SHOW_NONE;
				}
				if(campaignSelected || dontAllowTransitions)
					break;
				reverseMenuEffect("MainMenuFactionUS");

				//showSelectiveButtons(SHOW_NONE);
			}
			else if(controlID == buttonGLAID)
			{
				if(dontAllowTransitions && !campaignSelected && showLogo)
				{
					showLogo = FALSE;
					showSide = SHOW_NONE;
				}
				if(campaignSelected || dontAllowTransitions)
					break;
				reverseMenuEffect("MainMenuFactionGLA");
				//showSelectiveButtons(SHOW_NONE);
			}
			else if(controlID == buttonChinaID)
			{
				if(dontAllowTransitions && !campaignSelected && showLogo)
				{
					showLogo = FALSE;
					showSide = SHOW_NONE;
				}
				if(campaignSelected || dontAllowTransitions)
					break;
				reverseMenuEffect("MainMenuFactionChina");
				//showSelectiveButtons(SHOW_NONE);
			}
		break;
		}
		//---------------------------------------------------------------------------------------------
		case GBM_SELECTED:
		{

			GameWindow *control = (GameWindow *)mData1;
			Int controlID = control->winGetWindowId();

			if(buttonPushed)
				break;
#if defined(RTS_DEBUG) || defined RTS_PROFILE_LEGACY
			if( control == buttonCampaign )
			{
				buttonPushed = TRUE;
				TheShell->push("Menus/MapSelectMenu.wnd");
				// As soon as we have a campaign, add it in here!;
			}
#ifdef TEST_COMPRESSION
			else if( control == buttonCompressTest )
			{
				DoCompressTest();
			}
#endif // TEST_COMPRESSION
			else
#endif

			// don't allow mouse click slop that occurs during transitions to unset this flag
			// In the own look the other buttons stay beside the difficulties (settings, exit, the other game): the
			// list is still open after them, so the choice stays too. It ends in handleStyledButton with the list.
			if (TheTransitionHandler->isFinished() && !(s_styled && s_part == PART_DIFFICULTY) &&
				controlID != buttonEasyID && controlID != buttonMediumID && controlID != buttonHardID)
			{
				// this toggle must only be reset if one of these buttons have not been pressed
				// ...the difficulty selection behavior must have a chance to act upon this toggle
				launchChallengeMenu = FALSE;
			}


			if( s_styled && !dontAllowTransitions && handleStyledButton(control) )
				break;

			if( controlID == buttonSinglePlayerID )
			{
				if(dontAllowTransitions)
					break;
				dontAllowTransitions = TRUE;
				//buttonPushed = TRUE;
				buttonPushed = FALSE;
				showDropDown(DROPDOWN_SINGLE);
				removeMenuEffect("MainMenuDefaultMenu");
				reverseMenuEffect("MainMenuDefaultMenuBack");
				startMenuEffect("MainMenuSinglePlayerMenu");
			}
			else if( controlID == buttonSingleBackID )
			{
				if(campaignSelected || dontAllowTransitions)
					break;
				buttonPushed = FALSE;
				showDropDown(DROPDOWN_MAIN);
				removeMenuEffect("MainMenuSinglePlayerMenu");
				reverseMenuEffect("MainMenuSinglePlayerMenuBack");
				startMenuEffect("MainMenuDefaultMenu");
				dontAllowTransitions = TRUE;
			}
			else if( controlID == buttonMultiBackID )
			{
				if(dontAllowTransitions)
					break;
				dontAllowTransitions = TRUE;
				buttonPushed = FALSE;
				showDropDown(DROPDOWN_MAIN);
				removeMenuEffect("MainMenuMultiPlayerMenu");
				reverseMenuEffect("MainMenuMultiPlayerMenuReverse");
				startMenuEffect("MainMenuDefaultMenu");
			}
			else if( controlID == buttonLoadReplayBackID )
			{
				if(dontAllowTransitions)
					break;
				dontAllowTransitions = TRUE;
				buttonPushed = FALSE;
				showDropDown(DROPDOWN_MAIN);
				removeMenuEffect("MainMenuLoadReplayMenu");
				reverseMenuEffect("MainMenuLoadReplayMenuBack");
				startMenuEffect("MainMenuDefaultMenu");
			}

			else if( control == buttonCredits )
			{
				if(dontAllowTransitions)
					break;
				dontAllowTransitions = TRUE;
				buttonPushed = TRUE;
				TheShell->push("Menus/CreditsMenu.wnd" );
				showDropDown(DROPDOWN_MAIN);
				reverseMenuEffect("MainMenuDefaultMenu");
			}
			else if( controlID == buttonMultiPlayerID)
			{
				if(dontAllowTransitions)
					break;
				dontAllowTransitions = TRUE;
				//buttonPushed = TRUE;
				buttonPushed = FALSE;
				showDropDown(DROPDOWN_MULTIPLAYER);
				removeMenuEffect("MainMenuDefaultMenu");
				reverseMenuEffect("MainMenuDefaultMenuBack");
				startMenuEffect("MainMenuMultiPlayerMenu");
			}
			else if( controlID == buttonLoadReplayID)
			{
				if(dontAllowTransitions)
					break;
				dontAllowTransitions = TRUE;
				//buttonPushed = TRUE;
				buttonPushed = FALSE;
				showDropDown(DROPDOWN_LOADREPLAY);
				removeMenuEffect("MainMenuDefaultMenu");
				reverseMenuEffect("MainMenuDefaultMenuBack");
				startMenuEffect("MainMenuLoadReplayMenu");
			}
			else if( controlID == buttonLoadID )
			{
				if(dontAllowTransitions)
					break;
				dontAllowTransitions = TRUE;
//				SaveLoadLayoutType layoutType = SLLT_LOAD_ONLY;
//        WindowLayout *saveLoadMenuLayout = TheShell->getSaveLoadMenuLayout();
//				DEBUG_ASSERTCRASH( saveLoadMenuLayout, ("Unable to get save load menu layout.") );
//				saveLoadMenuLayout->runInit( &layoutType );
//				saveLoadMenuLayout->hide( FALSE );
//				saveLoadMenuLayout->bringForward();
				buttonPushed = TRUE;
				showDropDown(DROPDOWN_LOADREPLAY);
				reverseMenuEffect("MainMenuLoadReplayMenuBackTransition");
				TheShell->push("Menus/SaveLoad.wnd");

			}
			else if( controlID == buttonReplayID )
			{
				if(dontAllowTransitions)
					break;
				dontAllowTransitions = TRUE;
				buttonPushed = TRUE;
				showDropDown(DROPDOWN_LOADREPLAY);
				reverseMenuEffect("MainMenuLoadReplayMenuBackTransition");
				TheShell->push("Menus/ReplayMenu.wnd");
			}
			else if( controlID == skirmishID )
			{
				if(campaignSelected || dontAllowTransitions)
					break;
				buttonPushed = TRUE;
				campaignSelected = TRUE;
				showDropDown(DROPDOWN_SINGLE);
				removeMenuEffect("MainMenuFactionSkirmish");

				reverseMenuEffect("MainMenuSinglePlayerMenuBackSkirmish");
#ifdef _CAMPEA_DEMO
				TheCampaignManager->setCampaign( "MD_CAMPEA_DEMO" );
/*
				startMenuEffect("MainMenuDifficultyMenuUS");
				showMenuPart(PART_DIFFICULTY);
				logoIsShown = FALSE;
				showLogo = FALSE;
				showSide = SHOW_USA;
*/
				prepareCampaignGame(DIFFICULTY_NORMAL);
				break;
#endif
				TheShell->push( "Menus/SkirmishGameOptionsMenu.wnd" );
				TheScriptEngine->signalUIInteract(TheShellHookNames[SHELL_SCRIPT_HOOK_MAIN_MENU_SKIRMISH_SELECTED]);
			}
			else if( controlID == onlineID )
			{
				if(dontAllowTransitions)
					break;
				dontAllowTransitions = TRUE;
				buttonPushed = TRUE;
				showDropDown(DROPDOWN_MULTIPLAYER);
				reverseMenuEffect("MainMenuMultiPlayerMenuTransitionToNext");

				StartPatchCheck();
//				localAnimateWindowManager->reverseAnimateWindow();
				dropDown = DROPDOWN_NONE;

			}
			else if( controlID == networkID )
			{
				if(dontAllowTransitions)
					break;
				dontAllowTransitions = TRUE;
				buttonPushed = TRUE;
				showDropDown(DROPDOWN_MULTIPLAYER);
				reverseMenuEffect("MainMenuMultiPlayerMenuTransitionToNext");
				TheShell->push( "Menus/LanLobbyMenu.wnd" );

				TheScriptEngine->signalUIInteract(TheShellHookNames[SHELL_SCRIPT_HOOK_MAIN_MENU_NETWORK_SELECTED]);
			}
			else if( buttonRooms != nullptr && control == buttonRooms )
			{
				if(dontAllowTransitions)
					break;
				dontAllowTransitions = TRUE;
				buttonPushed = TRUE;
				showDropDown(DROPDOWN_MULTIPLAYER);
				reverseMenuEffect("MainMenuMultiPlayerMenuTransitionToNext");
				MatchLog::event("ui: rooms button pressed");
				openRoomsScreen(AsciiString::TheEmptyString);
			}
			else if( buttonSwitchGame != nullptr && control == buttonSwitchGame )
			{
				if(dontAllowTransitions)
					break;
				MatchLog::event("ui: main menu switch button pressed");
				askSwitchGame();
			}
			else if( buttonUpdate != nullptr && control == buttonUpdate )
			{
				if(dontAllowTransitions)
					break;
				UpdateCheck::checkByHand();
			}
			else if( buttonSupport != nullptr && control == buttonSupport )
			{
				if(dontAllowTransitions)
					break;
				SupportPage::ask(SupportPage::SUPPORT);
			}
			else if( buttonChannel != nullptr && control == buttonChannel )
			{
				if(dontAllowTransitions)
					break;
				SupportPage::ask(SupportPage::CHANNEL);
			}
			else if( buttonReturnMatch != nullptr && control == buttonReturnMatch )
			{
				if(dontAllowTransitions)
					break;
				MatchLog::event("ui: main menu return button pressed");
				s_returnNextCheck = 0;	// a try that failed for good takes the button away at once
				returnAskYes();
			}
			else if( controlID == optionsID )
			{
				if(dontAllowTransitions)
					break;
				dontAllowTransitions = TRUE;
				//buttonPushed = TRUE;
				TheScriptEngine->signalUIInteract(TheShellHookNames[SHELL_SCRIPT_HOOK_MAIN_MENU_OPTIONS_SELECTED]);

				// load the options menu
				WindowLayout *optLayout = TheShell->getOptionsLayout(TRUE);
				DEBUG_ASSERTCRASH(optLayout != nullptr, ("unable to get options menu layout"));
				optLayout->runInit();
				optLayout->hide(FALSE);
				optLayout->bringForward();
			}
			else if( controlID == worldBuilderID )
			{
				const char *editor = findMapEditor();
				if (editor == nullptr || _spawnl(_P_NOWAIT, editor, editor, nullptr) < 0)
					MessageBoxOk(TheGameText->fetch("GUI:WorldBuilder"), TheGameText->fetch("GUI:WorldBuilderLoadFailed"),nullptr);
			}
			else if( controlID == getUpdateID )
			{
				StartDownloadingPatches();
			}
			else if( controlID == exitID )
			{
				// If we ever want to add a dialog before we exit out of the game, uncomment this line and kill the quitCallback() line below.
//#if defined(RTS_DEBUG)
				if (TheGlobalData->m_windowed)
				{
					quitCallback();
//#else
				}
				else
				{
					QuitMessageBoxYesNo(TheGameText->fetch("GUI:QuitPopupTitle"), TheGameText->fetch("GUI:QuitPopupMessage"),quitCallback,nullptr);
				}
//#endif

			}
			else if(controlID == buttonChallengeID)
			{
				if(campaignSelected || dontAllowTransitions)
					break;

				// set up for the difficulty select into challenge menu
				startMenuEffect("MainMenuFactionTraining");
				GameWindow *win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionTraining"));
				if(win)
					win->winHide(TRUE);
				reverseMenuEffect("MainMenuSinglePlayerMenuBackTraining");
				startMenuEffect("MainMenuDifficultyMenuTraining");
				showMenuPart(PART_DIFFICULTY);
				campaignSelected = TRUE;
				showLogo = FALSE;
				showSide = SHOW_TRAINING;
				launchChallengeMenu = TRUE;
			}


// This button has been removed for the mission disk -June 2003
/*			else if(controlID == buttonTRAININGID)
			{
				if(campaignSelected || dontAllowTransitions)
					break;
				TheCampaignManager->setCampaign( "TRAINING" );
				startMenuEffect("MainMenuFactionTraining");
				removeMenuEffect("MainMenuFactionTraining", TRUE);
				GameWindow *win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionTraining"));
				if(win)
					win->winHide(TRUE);
				reverseMenuEffect("MainMenuSinglePlayerMenuBackTraining");
				startMenuEffect("MainMenuDifficultyMenuTraining");
				showMenuPart(PART_DIFFICULTY);
				campaignSelected = TRUE;
				showLogo = FALSE;
				showSide = SHOW_TRAINING;

//				setupGameStart(TheCampaignManager->getCurrentMap());
			}
*/			else if(controlID == buttonUSAID)
			{
				if(campaignSelected || dontAllowTransitions)
					break;
				TheCampaignManager->setCampaign( "USA" );
#ifdef _CAMPEA_DEMO
				TheCampaignManager->setCampaign( "MD_USA_1_DEMO" );
#endif
				startMenuEffect("MainMenuFactionUS");
				removeMenuEffect("MainMenuFactionUS", TRUE);
				GameWindow *win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionUS"));
				if(win)
					win->winHide(TRUE);
				reverseMenuEffect("MainMenuSinglePlayerMenuBackUS");
				startMenuEffect("MainMenuDifficultyMenuUS");
				showMenuPart(PART_DIFFICULTY);
				campaignSelected = TRUE;
				logoIsShown = FALSE;
				showLogo = FALSE;
				showSide = SHOW_USA;
//				launchChallengeMenu = FALSE;
//				WindowLayout *layout = nullptr;
//				layout = TheWindowManager->winCreateLayout( "Menus/DifficultySelect.wnd" );
//				layout->runInit();
//				layout->hide( FALSE );
//				layout->bringForward();

//				setupGameStart(TheCampaignManager->getCurrentMap());
			}
			else if(controlID == buttonGLAID)
			{
				if(campaignSelected || dontAllowTransitions)
					break;
				TheCampaignManager->setCampaign( "GLA" );
#ifdef _CAMPEA_DEMO
				TheCampaignManager->setCampaign( "MD_USA_2_DEMO" );
#endif
				startMenuEffect("MainMenuFactionGLA");
				removeMenuEffect("MainMenuFactionGLA", TRUE);
				GameWindow *win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionGLA"));
				if(win)
					win->winHide(TRUE);
				reverseMenuEffect("MainMenuSinglePlayerMenuBackGLA");
				startMenuEffect("MainMenuDifficultyMenuGLA");
				showMenuPart(PART_DIFFICULTY);
				campaignSelected = TRUE;
				logoIsShown = FALSE;
				showLogo = FALSE;
				showSide = SHOW_GLA;
//				launchChallengeMenu = FALSE;
//				WindowLayout *layout = nullptr;
//				layout = TheWindowManager->winCreateLayout( "Menus/DifficultySelect.wnd" );
//				layout->runInit();
//				layout->hide( FALSE );
//				layout->bringForward();

//				setupGameStart(TheCampaignManager->getCurrentMap());
			}
			else if(controlID == buttonChinaID)
			{
				if(campaignSelected || dontAllowTransitions)
					break;
				TheCampaignManager->setCampaign( "China" );
#ifdef _CAMPEA_DEMO
				TheCampaignManager->setCampaign( "MD_GLA_3_DEMO" );
#endif
				startMenuEffect("MainMenuFactionChina");
				removeMenuEffect("MainMenuFactionChina", TRUE);
				GameWindow *win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionChina"));
				if(win)
					win->winHide(TRUE);
				reverseMenuEffect("MainMenuSinglePlayerMenuBackChina");
				startMenuEffect("MainMenuDifficultyMenuChina");
				showMenuPart(PART_DIFFICULTY);
				campaignSelected = TRUE;
				logoIsShown = FALSE;
				showLogo = FALSE;
				showSide = SHOW_CHINA;
//				launchChallengeMenu = FALSE;
//				WindowLayout *layout = nullptr;
//				layout = TheWindowManager->winCreateLayout( "Menus/DifficultySelect.wnd" );
//				layout->runInit();
//				layout->hide( FALSE );
//				layout->bringForward();

//				setupGameStart(TheCampaignManager->getCurrentMap());
			}
			else if(controlID == buttonEasyID)
			{
				if(dontAllowTransitions)
					break;

				prepareCampaignGame(DIFFICULTY_EASY);
			}
			else if(controlID == buttonMediumID)
			{
				if(dontAllowTransitions)
					break;

				prepareCampaignGame(DIFFICULTY_NORMAL);
			}
			else if(controlID == buttonHardID)
			{
				if(dontAllowTransitions)
					break;

				prepareCampaignGame(DIFFICULTY_HARD);
			}
			else if(controlID == buttonDiffBackID)
			{
				if(dontAllowTransitions)
					break;
				dontAllowTransitions = TRUE;
				TheCampaignManager->setCampaign( AsciiString::TheEmptyString );
				diffReverseSide();
				campaignSelected = FALSE;
			}


			break;

		}

		//---------------------------------------------------------------------------------------------
		default:
			return MSG_IGNORED;

	}

	return MSG_HANDLED;

}

void diffReverseSide()
{
	switch (showSide) {
	case SHOW_TRAINING:
		reverseMenuEffect("MainMenuDifficultyMenuTrainingBack");
		startMenuEffect("MainMenuSinglePlayerTrainingMenuFromDiff");
		break;
	case SHOW_USA:
		reverseMenuEffect("MainMenuDifficultyMenuUSBack");
		startMenuEffect("MainMenuSinglePlayerUSAMenuFromDiff");
		break;
	case SHOW_GLA:
		reverseMenuEffect("MainMenuDifficultyMenuGLABack");
		startMenuEffect("MainMenuSinglePlayerGLAMenuFromDiff");
		break;
	case SHOW_CHINA:
		reverseMenuEffect("MainMenuDifficultyMenuChinaBack");
		startMenuEffect("MainMenuSinglePlayerChinaMenuFromDiff");

		break;
	}
}
