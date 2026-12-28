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

// FILE: QuitMenu.cpp /////////////////////////////////////////////////////////////////////////////
// Author: Colin Day, October 2001
// Description: Quit menu window callbacks
///////////////////////////////////////////////////////////////////////////////////////////////////

// INCLUDES ///////////////////////////////////////////////////////////////////////////////////////
#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "Common/FramePacer.h"
#include "Common/GameEngine.h"
#include "Common/GameState.h"
#include "Common/MessageStream.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/RandomValue.h"
#include "Common/Recorder.h"
#include "GameClient/GUICallbacks.h"
#include "GameClient/WindowLayout.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/Gadget.h"
#include "GameClient/GadgetPushButton.h"
#include "GameClient/GameText.h"
#include "GameClient/MessageBox.h"
#include "GameClient/Shell.h"
#include "GameClient/InGameUI.h"
#include "GameClient/Display.h"
#include "GameClient/MenuStyle.h"
#include "GameClient/MenuText.h"
#include "GameClient/View.h"
#include "Common/GameChoice.h"
#include "Common/NmtegVersion.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/VictoryConditions.h"
#include "GameClient/ControlBar.h"
#include "GameClient/GameWindowTransitions.h"
#include "GameClient/DisconnectMenu.h"
#include "GameLogic/ScriptEngine.h"



// PRIVATE DATA ///////////////////////////////////////////////////////////////////////////////////
static WindowLayout *quitMenuLayout = nullptr;
static WindowLayout *fullQuitMenuLayout = nullptr;
static WindowLayout *noSaveLoadQuitMenuLayout = nullptr;

static Bool isVisible = FALSE;

static GameWindow *quitConfirmationWindow = nullptr;

//external declarations of the Gadgets the callbacks can use
static WindowLayout *saveLoadMenuLayout = nullptr;

static GameWindow *buttonRestartWin	= nullptr;
static GameWindow *buttonSaveLoadWin = nullptr;
static GameWindow *buttonOptionsWin = nullptr;
static GameWindow *buttonExitWin = nullptr;

static NameKeyType buttonExit = NAMEKEY_INVALID;
static NameKeyType buttonRestart = NAMEKEY_INVALID;
static NameKeyType buttonReturn = NAMEKEY_INVALID;
static NameKeyType buttonOptions = NAMEKEY_INVALID;
static NameKeyType buttonSaveLoad = NAMEKEY_INVALID;

static void initGadgetsFullQuit()
{
	buttonExit = TheNameKeyGenerator->nameToKey( "QuitMenu.wnd:ButtonExit" );
	buttonRestart = TheNameKeyGenerator->nameToKey( "QuitMenu.wnd:ButtonRestart" );
	buttonReturn = TheNameKeyGenerator->nameToKey( "QuitMenu.wnd:ButtonReturn" );
	buttonOptions = TheNameKeyGenerator->nameToKey( "QuitMenu.wnd:ButtonOptions" );
	buttonSaveLoad = TheNameKeyGenerator->nameToKey( "QuitMenu.wnd:ButtonSaveLoad" );

	buttonRestartWin	= TheWindowManager->winGetWindowFromId( nullptr, buttonRestart );
	buttonSaveLoadWin = TheWindowManager->winGetWindowFromId( nullptr, buttonSaveLoad );
	buttonOptionsWin = TheWindowManager->winGetWindowFromId( nullptr, buttonOptions );
	buttonExitWin = TheWindowManager->winGetWindowFromId( nullptr, buttonExit );
}

static void initGadgetsNoSaveQuit()
{
	buttonExit = TheNameKeyGenerator->nameToKey( "QuitNoSave.wnd:ButtonExit" );
	buttonRestart = TheNameKeyGenerator->nameToKey( "QuitNoSave.wnd:ButtonRestart" );
	buttonReturn = TheNameKeyGenerator->nameToKey( "QuitNoSave.wnd:ButtonReturn" );
	buttonOptions = TheNameKeyGenerator->nameToKey( "QuitNoSave.wnd:ButtonOptions" );
	buttonSaveLoad = NAMEKEY_INVALID;

	buttonRestartWin	= TheWindowManager->winGetWindowFromId( nullptr, buttonRestart );
	buttonOptionsWin = TheWindowManager->winGetWindowFromId( nullptr, buttonOptions );
	buttonSaveLoadWin = nullptr;
	buttonExitWin = TheWindowManager->winGetWindowFromId( nullptr, buttonExit );

}

//-------------------------------------------------------------------------------------------------
// TheSuperHackers @feature DarBaala 28/12/2026 The menu in the look of the main menu, see MenuStyle. The buttons of the layout
// files stay and do what they did. In a battle that stands still the panel makes room for it, in a network match it is a
// column beside the battle, which goes on: panel, map and messages stay in sight.
//-------------------------------------------------------------------------------------------------
static const Real MENU_LEFT = 96.0f;
static const Real MENU_WIDTH = 480.0f;
static const Real MENU_TOP = 330.0f;
static const Real BACK_HEIGHT = 84.0f;
static const Real ROW_HEIGHT = 72.0f;
static const Real COLUMN_WIDTH = 620.0f;

static Bool s_isPanelPutAway = FALSE;
static Int s_viewHeight = 0;					///< of the battle, before the panel was put away
static GameWindow *s_askedButton = nullptr;	///< the button whose question is open

struct QuitMenuRow
{
	GameWindow *button;
	MenuStyle::Look *look;
};
static QuitMenuRow s_rows[4];
static Int s_rowCount = 0;

static GameWindow *getPanel()
{
	return TheWindowManager ? TheWindowManager->winGetWindowFromId(nullptr, TheNameKeyGenerator->nameToKey("ControlBar.wnd:ControlBarParent")) : nullptr;
}

static void putPanelAway()
{
	GameWindow *panel = getPanel();
	if (s_isPanelPutAway || panel == nullptr || panel->winIsHidden() || TheControlBar == nullptr)
		return;
	s_isPanelPutAway = TRUE;
	s_viewHeight = TheTacticalView->getHeight();
	TheInGameUI->hideReplayControls();
	TheControlBar->hideSpecialPowerShortcut();
	TheControlBar->setFullViewportHeight();
	panel->winHide(TRUE);
}

static void bringPanelBack()
{
	if (!s_isPanelPutAway)
		return;
	s_isPanelPutAway = FALSE;
	GameWindow *panel = getPanel();
	if (panel == nullptr || TheControlBar == nullptr || !TheGameLogic->isInGame())
		return;
	panel->winHide(FALSE);
	TheTacticalView->setHeight(s_viewHeight);
	TheInGameUI->showReplayControls();
	TheControlBar->showSpecialPowerShortcut();
	TheControlBar->markUIDirty();
}

/// The column ends above the panel, or at the lower edge when that is hidden.
static Real getColumnHeight(const MenuStyle::Page &page)
{
	GameWindow *panel = getPanel();
	if (panel == nullptr || panel->winIsHidden())
		return page.height();
	Int x, y;
	panel->winGetScreenPosition(&x, &y);
	const Real top = (Real)y / (Real)TheDisplay->getHeight() * page.height() - 5.0f;
	return clamp(MENU_TOP + BACK_HEIGHT + 22.0f + 3.0f * ROW_HEIGHT, top, page.height());
}

static void paintQuitMenu(GameWindow *window, const MenuStyle::Page &page)
{
	const Bool isColumn = TheGameLogic->isInMultiplayerGame();
	if (isColumn)
	{
		const Real height = getColumnHeight(page);
		page.place(window, 0.0f, 0.0f, COLUMN_WIDTH, height);
		page.glass(0.0f, 0.0f, COLUMN_WIDTH, height);
		page.fill(COLUMN_WIDTH - 1.0f, 0.0f, 1.0f, height, MenuStyle::LINE);
	}
	else
	{
		page.shade(0.3f);
		page.shadeLeft();
		UnicodeString footer;
		footer.format(L"  \x00B7  %ls %hs  \x00B7  t.me/nmteg", MenuText::get(MenuText::VERSION), NMTEG_VERSION);
		const Real y = page.height() - 78.0f;
		const Real nameWidth = page.text(UnicodeString(L"NMTEG GAMES"), MENU_LEFT, y, 400.0f, 28.0f, 20.0f, MenuStyle::SEMIBOLD, MenuStyle::WHITE);
		page.text(footer, MENU_LEFT + nameWidth, y, 700.0f, 28.0f, 20.0f, MenuStyle::REGULAR, (Color)0xFFA9B8C6);
	}
	if (GameChoice::isContra())
		page.image(MenuStyle::getLogo(), 1.0f, 44.0f, 500.0f, 400.0f, FALSE);
	else
		page.image(MenuStyle::getLogo(), 70.0f, 64.0f, 390.0f, 400.0f, FALSE);
	page.text(UnicodeString(MenuText::get(isColumn ? MenuText::ESC_RUNNING : MenuText::ESC_PAUSE)), MENU_LEFT, 226.0f, MENU_WIDTH, 46.0f, 34.0f,
		MenuStyle::SEMIBOLD, MenuStyle::WHITE);

	// the bar stands at the line under the mouse, or at the one whose question is open
	for (Int i = 0; i < s_rowCount; ++i)
	{
		GameWindow *button = s_rows[i].button;
		s_rows[i].look->selected = quitConfirmationWindow != nullptr ? button == s_askedButton :
			button->winGetEnabled() && BitIsSet(button->winGetInstanceData()->getState(), WIN_STATE_HILITED);
	}
}

static void addRow(const MenuStyle::Page &page, GameWindow *button, MenuText::Id title)
{
	if (button == nullptr)
		return;
	page.place(button, MENU_LEFT, MENU_TOP + BACK_HEIGHT + 22.0f + (Real)s_rowCount * ROW_HEIGHT, MENU_WIDTH, ROW_HEIGHT);
	MenuStyle::Look &look = MenuStyle::dress(button, MenuStyle::MENU_ITEM);
	look.title = UnicodeString(MenuText::get(title));
	button->winHide(FALSE);
	s_rows[s_rowCount].button = button;
	s_rows[s_rowCount].look = &look;
	++s_rowCount;
}

static Bool isInMission()
{
	return !TheGameLogic->isInMultiplayerGame() && !TheGameLogic->isInSkirmishGame() && !TheGameLogic->isInReplayGame();
}

static void styleQuitMenu()
{
	GameWindow *parent = quitMenuLayout->getFirstWindow();
	GameWindow *buttonReturnWin = TheWindowManager->winGetWindowFromId(nullptr, buttonReturn);
	const MenuStyle::Page page;
	const Bool isReplay = TheGameLogic->isInReplayGame();
	MenuStyle::hideAll(parent);
	if (TheGameLogic->isInMultiplayerGame())
		page.place(parent, 0.0f, 0.0f, COLUMN_WIDTH, getColumnHeight(page));
	else
		MenuStyle::Page::placeFullScreen(parent);
	MenuStyle::dress(parent, MenuStyle::PAGE).paint = paintQuitMenu;

	page.place(buttonReturnWin, MENU_LEFT, MENU_TOP, MENU_WIDTH, BACK_HEIGHT);
	MenuStyle::Look &back = MenuStyle::dress(buttonReturnWin, MenuStyle::PRIMARY);
	back.title = UnicodeString(MenuText::get(isReplay ? MenuText::ESC_BACK_REPLAY : MenuText::ESC_BACK));
	back.hint = UnicodeString(L"Esc");
	if (buttonReturnWin != nullptr)
		buttonReturnWin->winHide(FALSE);

	s_rowCount = 0;
	addRow(page, buttonSaveLoadWin, MenuText::ESC_SAVE);
	addRow(page, buttonOptionsWin, MenuText::SETTINGS);
	addRow(page, buttonRestartWin, TheGameLogic->isInMultiplayerGame() ? MenuText::ESC_SURRENDER : MenuText::ESC_RESTART);
	addRow(page, buttonExitWin, isReplay ? MenuText::ESC_LEAVE_REPLAY : isInMission() ? MenuText::ESC_LEAVE_MISSION : MenuText::ESC_LEAVE);
}

static void addSentence(UnicodeString &text, MenuText::Id sentence)
{
	if (!text.isEmpty())
		text.concat(L" ");
	text.concat(MenuText::get(sentence));
}

static Bool isFighting(Player *player)
{
	return player->isPlayableSide() && player->isPlayerActive() && !TheVictoryConditions->hasSinglePlayerBeenDefeated(player);
}

static Bool areAllies(const Player *a, const Player *b)
{
	return a->getRelationship(b->getDefaultTeam()) == ALLIES && b->getRelationship(a->getDefaultTeam()) == ALLIES;
}

/// What becomes of the army and of the others when the local player leaves a network match or surrenders, see
/// GameLogic::onSelfDestruct.
static UnicodeString describeEndOfMatch(Bool leaves)
{
	UnicodeString text;
	Player *local = ThePlayerList->getLocalPlayer();
	std::vector<Player *> others;
	Bool hasAlly = FALSE;
	for (Int i = 0; i < ThePlayerList->getPlayerCount(); ++i)
	{
		Player *player = ThePlayerList->getNthPlayer(i);
		if (player == local || !isFighting(player))
			continue;
		others.push_back(player);
		hasAlly = hasAlly || areAllies(local, player);
	}
	Bool goesOn = FALSE;
	for (size_t i = 1; i < others.size(); ++i)
		goesOn = goesOn || !areAllies(others[0], others[i]);

	if (isFighting(local) && !TheVictoryConditions->isLocalAlliedVictory())
		addSentence(text, hasAlly ? MenuText::ESC_ARMY : MenuText::ESC_ARMY_LOST);
	addSentence(text, goesOn ? MenuText::ESC_GOES_ON : MenuText::ESC_ENDS);
	if (leaves)
		addSentence(text, MenuText::ESC_NO_RETURN);
	else if (goesOn)
		addSentence(text, MenuText::ESC_WATCH);
	return text;
}

/// A question whose yellow button keeps everything as it is. No key answers it.
static GameWindow *askQuitMenu(GameWindow *button, MenuText::Id title, const UnicodeString &text, MenuText::Id stay, MenuText::Id go, GameWinMsgBoxFunc goCallback, GameWinMsgBoxFunc stayCallback)
{
	GameWindow *box = QuitMessageBoxYesNo(UnicodeString(MenuText::get(title)), text, stayCallback, goCallback);
	if (box == nullptr)
		return nullptr;
	s_askedButton = button;
	GameWindow *stayButton = TheWindowManager->winGetWindowFromId(box, TheNameKeyGenerator->nameToKey("QuitMessageBox.wnd:ButtonYes"));
	GameWindow *goButton = TheWindowManager->winGetWindowFromId(box, TheNameKeyGenerator->nameToKey("QuitMessageBox.wnd:ButtonNo"));
	if (stayButton != nullptr)
		GadgetButtonSetText(stayButton, UnicodeString(MenuText::get(stay)));
	if (goButton != nullptr)
		GadgetButtonSetText(goButton, UnicodeString(MenuText::get(go)));
	return box;
}

Int GetQuitMenuCover()
{
	if (!isVisible || quitMenuLayout == nullptr || !MenuStyle::isActive())
		return 0;
	const GameWindow *parent = quitMenuLayout->getFirstWindow();
	if (parent == nullptr || const_cast<GameWindow *>(parent)->winIsHidden())
		return QUIT_MENU_COVERS_ALL;
	if (!TheGameLogic->isInMultiplayerGame())
		return QUIT_MENU_COVERS_LEFT;
	return MenuStyle::Page().pixelX(COLUMN_WIDTH);
}

// PUBLIC FUNCTIONS ///////////////////////////////////////////////////////////////////////////////

/// The settings cover the whole screen, so the menu behind them is hidden as long as they are open. Only the windows hidden here
/// are shown again. It is also called whenever this menu opens or closes, so that it can never stay hidden.
static std::vector<GameWindow *> s_windowsBehindSettings;

void SetQuitMenuBehindSettings(Bool behind)
{
	for (size_t i = 0; i < s_windowsBehindSettings.size(); ++i)
		s_windowsBehindSettings[i]->winHide(FALSE);
	s_windowsBehindSettings.clear();
	if (!behind || quitMenuLayout == nullptr)
		return;
	for (GameWindow *window = quitMenuLayout->getFirstWindow(); window != nullptr; window = window->winGetNextInLayout())
	{
		if (window->winIsHidden())
			continue;
		window->winHide(TRUE);
		s_windowsBehindSettings.push_back(window);
	}
}

void destroyQuitMenu()
{
	s_windowsBehindSettings.clear();
  // destroy the quit menu
	quitConfirmationWindow = nullptr;
	if(fullQuitMenuLayout)
	{
		fullQuitMenuLayout->destroyWindows();
		deleteInstance(fullQuitMenuLayout);
		fullQuitMenuLayout = nullptr;
	}
	if(noSaveLoadQuitMenuLayout)
	{
		noSaveLoadQuitMenuLayout->destroyWindows();
		deleteInstance(noSaveLoadQuitMenuLayout);
		noSaveLoadQuitMenuLayout = nullptr;
	}
	quitMenuLayout = nullptr;
	isVisible = FALSE;
	s_rowCount = 0;
	bringPanelBack();

	TheInGameUI->setQuitMenuVisible(FALSE);
}

/**
 *  quits the program
 */
static void exitQuitMenu()
{
	TheGameLogic->quit(FALSE);
  // destroy the quit menu
	destroyQuitMenu();
}
static void noExitQuitMenu()
{
	quitConfirmationWindow = nullptr;
}

static void quitToDesktopQuitMenu()
{
	TheGameLogic->quit(TRUE);
  // destroy the quit menu
	destroyQuitMenu();
}

static void surrenderQuitMenu()
{
  // destroy the quit menu
	destroyQuitMenu();

	if (TheVictoryConditions->isLocalAlliedVictory())
		return;

	GameMessage *msg = TheMessageStream->appendMessage(GameMessage::MSG_SELF_DESTRUCT);
	msg->appendBooleanArgument(TRUE);

	TheInGameUI->setClientQuiet( TRUE );
}

static void restartMissionMenu()
{
	// destroy the quit menu
	destroyQuitMenu();

	GameMode gameMode = TheGameLogic->getGameMode();
	AsciiString mapName = TheGlobalData->m_mapName;

	// TheSuperHackers @bugfix Caball009 07/02/2026 Reuse the previous seed value for the new skirmish match to prevent mismatches.
	// Campaign, challenge, and skirmish single-player scenarios all use GAME_SINGLE_PLAYER and are expected to use 0 as seed value.
	DEBUG_ASSERTCRASH((TheSkirmishGameInfo != nullptr) == (gameMode == GAME_SKIRMISH), ("Unexpected game mode on map / mission restart"));
	const Int seed = TheSkirmishGameInfo ? TheSkirmishGameInfo->getSeed() : 0;

	//
	// if the map name was from a save game it will have "Save/" at the front of it,
	// we want to go back to the original pristine map string for the map name when restarting
	//
	if (TheGameState->isInSaveDirectory(mapName))
		mapName = TheGameState->getPristineMapName();

	// End the current game
	AsciiString replayFile = TheRecorder->getCurrentReplayFilename();
	if (TheRecorder->getMode() == RECORDERMODETYPE_RECORD)
	{
		TheRecorder->stopRecording();
	}

	Int rankPointsStartedWith = TheGameLogic->getRankPointsToAddAtGameStart();// must write down before reset
	GameDifficulty diff = TheScriptEngine->getGlobalDifficulty();
	// TheSuperHackers @tweak Keep the current game speed on restart. It no longer is the render FPS limit.
	Int gameSpeedFps = TheFramePacer->getLogicTimeScaleFps();

	TheGameLogic->clearGameData(FALSE);
	TheGameEngine->setQuitting(FALSE);

	if (replayFile.isNotEmpty())
	{
		TheRecorder->playbackFile(replayFile);
	}
	else
	{
		// send a message to the logic for a new game
		TheWritableGlobalData->m_pendingFile = mapName;
		GameMessage *msg = TheMessageStream->appendMessage( GameMessage::MSG_NEW_GAME );
		msg->appendIntegerArgument((Int)gameMode);
		msg->appendIntegerArgument(diff);
		msg->appendIntegerArgument(rankPointsStartedWith);
		msg->appendIntegerArgument(gameSpeedFps);
		DEBUG_LOG(("Restarting game mode %d, Diff=%d, RankPoints=%d", (Int)gameMode,
																																		TheScriptEngine->getGlobalDifficulty(),
																																		rankPointsStartedWith)
							);

		InitRandom(seed);
	}
	//TheTransitionHandler->remove("QuitFull"); //KRISMORNESS ADD
	//quitMenuLayout = nullptr; //KRISMORNESS ADD
	//isVisible = TRUE; //KRISMORNESS ADD
	//HideQuitMenu();	//KRISMORNESS ADD
	TheInGameUI->setClientQuiet( TRUE );
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
void HideQuitMenu()
{
	// Note: This is called as a safety a lot, without checking for the presence of the quit menu.
	// So don't do anything that counts on that menu actually being here.
	if(!isVisible)
		return;
	SetQuitMenuBehindSettings(FALSE);
	if (MenuStyle::isActive())
	{
		if (quitMenuLayout)
			quitMenuLayout->hide(TRUE);
		bringPanelBack();
	}
	else if(quitMenuLayout && quitMenuLayout == noSaveLoadQuitMenuLayout)
		TheTransitionHandler->reverse("QuitNoSaveBack");
	else if( quitMenuLayout && quitMenuLayout == fullQuitMenuLayout)
		TheTransitionHandler->reverse("QuitFullBack");

	TheInGameUI->setQuitMenuVisible( FALSE );
	isVisible = FALSE;
	if (quitConfirmationWindow)
		TheWindowManager->winDestroy(quitConfirmationWindow);
	quitConfirmationWindow = nullptr;
	if ( !TheGameLogic->isInMultiplayerGame() )
			TheGameLogic->setGamePaused(FALSE);

}

Bool canOpenQuitMenu()
{
	return (TheGameEngine != nullptr && TheGameEngine->isActive() &&
		TheGameLogic != nullptr &&
		(!TheInGameUI || !TheInGameUI->isQuitMenuVisible()) &&
		!TheGameLogic->isLoadingMap() &&
		!TheGameLogic->isLoadingSave() &&
		!TheGameLogic->isIntroMoviePlaying() &&
		(TheScriptEngine == nullptr || !TheScriptEngine->isGameEnding()));
}

//-------------------------------------------------------------------------------------------------
/** Toggle visibility of the quit menu */
//-------------------------------------------------------------------------------------------------
void ToggleQuitMenu()
{
	if (!isVisible && !canOpenQuitMenu())
		return;

	// BGC- If we are currently in the disconnect screen, don't let the quit menu come up.
	if (TheDisconnectMenu != nullptr) {
		if (TheDisconnectMenu->isScreenVisible() == TRUE) {
			return;
		}
	}

	// BGC- this is kind of hackish, but its the safest way to do it I think.
	// Basically we're seeing if either the save/load window or the options window is up
	// and if one of them is, we quit out of them rather than toggle the quit menu.
	if (TheShell->getOptionsLayout(FALSE) != nullptr) {
		WindowLayout *optLayout = TheShell->getOptionsLayout(FALSE);
		GameWindow *optionsParent = optLayout->getFirstWindow();
		DEBUG_ASSERTCRASH(optionsParent != nullptr, ("Not able to get the options layout parent window"));
		GameWindow *optionsBack = TheWindowManager->winGetWindowFromId(optionsParent, TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:ButtonBack" ));
		DEBUG_ASSERTCRASH(optionsBack != nullptr, ("Not able to get the back button window from the options menu"));
		TheWindowManager->winSendSystemMsg(optLayout->getFirstWindow(), GBM_SELECTED, (WindowMsgData)optionsBack, 0);
		return;
	}
	if ((saveLoadMenuLayout != nullptr) && (saveLoadMenuLayout->isHidden() == FALSE))
	{
		GameWindow *saveLoadParent = saveLoadMenuLayout->getFirstWindow();
		DEBUG_ASSERTCRASH(saveLoadParent != nullptr, ("Not able to get the save/load layout parent window"));
		GameWindow *saveLoadBack = TheWindowManager->winGetWindowFromId(saveLoadParent, TheNameKeyGenerator->nameToKey( "PopupSaveLoad.wnd:ButtonBack" ));
		DEBUG_ASSERTCRASH(saveLoadBack != nullptr, ("Not able to get the back button window from the save/load menu"));
		TheWindowManager->winSendSystemMsg(saveLoadMenuLayout->getFirstWindow(), GBM_SELECTED, (WindowMsgData)saveLoadBack, 0);
		saveLoadMenuLayout = nullptr;
		return;
	}

	SetQuitMenuBehindSettings(FALSE);

	// if we're visible hide our quit menu
	if(isVisible && quitMenuLayout)
	{

		isVisible = FALSE;

		if (quitConfirmationWindow)
			TheWindowManager->winDestroy(quitConfirmationWindow);
		quitConfirmationWindow = nullptr;

		if ( !TheGameLogic->isInMultiplayerGame() )
			TheGameLogic->setGamePaused(FALSE);
		if (MenuStyle::isActive())
		{
			quitMenuLayout->hide(TRUE);
			bringPanelBack();
		}
		else if(quitMenuLayout && quitMenuLayout == noSaveLoadQuitMenuLayout)
			TheTransitionHandler->reverse("QuitNoSaveBack");
		else if( quitMenuLayout && quitMenuLayout == fullQuitMenuLayout )
		{
			TheTransitionHandler->reverse("QuitFullBack");
			//begin KRISMORNESS
			//TheTransitionHandler->reverse("QuitFull");
			//if( TheTransitionHandler->areTransitionsEnabled() )
			//else
			//{
			//	TheTransitionHandler->remove("QuitFull");
			//	quitMenuLayout = nullptr;
			//	isVisible = TRUE;
			//	HideQuitMenu();
			//}
			//end KRISMORNESS
		}
	}
	else
	{

		TheMouse->setCursor( Mouse::ARROW );

		TheControlBar->hidePurchaseScience();
		if ( TheGameLogic->isInMultiplayerGame()  || TheGameLogic->isInReplayGame() )
		{
			// we don't want to show the save load button.
			if(!noSaveLoadQuitMenuLayout)
				noSaveLoadQuitMenuLayout = TheWindowManager->winCreateLayout( "Menus/QuitNoSave.wnd" );
			quitMenuLayout = noSaveLoadQuitMenuLayout;
			initGadgetsNoSaveQuit();
			if (!MenuStyle::isActive())
			{
				TheTransitionHandler->remove("QuitNoSave");
				TheTransitionHandler->setGroup("QuitNoSave");
			}
		}
		else
		{
			if(!fullQuitMenuLayout)
				fullQuitMenuLayout= TheWindowManager->winCreateLayout( "Menus/QuitMenu.wnd" );
			quitMenuLayout = fullQuitMenuLayout;
			initGadgetsFullQuit();
			if (!MenuStyle::isActive())
			{
				TheTransitionHandler->remove("QuitFull");
				TheTransitionHandler->setGroup("QuitFull");
			}
		}

		// load the quit menu from the layout file if needed
		if( quitMenuLayout == nullptr )
		{
			DEBUG_CRASH(("Could not load a quit menu layout"));
			isVisible = FALSE;
			TheInGameUI->setQuitMenuVisible(FALSE);
			return;
		}

		//quitMenuLayout->hide(FALSE);

		// if we are watching a cinematic, we need to disable the save/load button
		// because the save load window doesn't fit in the screen in letterbox mode.
		if (TheInGameUI->getInputEnabled() == FALSE) {
			if(buttonSaveLoadWin)
				buttonSaveLoadWin->winEnable(FALSE);
			buttonOptionsWin->winEnable(FALSE);
		} else if (buttonSaveLoadWin)
		{
			if(buttonSaveLoadWin)
				buttonSaveLoadWin->winEnable(TRUE);
			buttonOptionsWin->winEnable(TRUE);
		}

		// Disable the restart, load, save, etc buttons in network games
		if ( TheGameLogic->isInMultiplayerGame() || TheGameLogic->isInSkirmishGame() )
		{
			buttonRestartWin->winEnable(TRUE);
			if (TheGameLogic->isInSkirmishGame() == FALSE) {
				GadgetButtonSetText(buttonRestartWin, TheGameText->fetch("GUI:Surrender"));

			}

			if (TheGameLogic->isInSkirmishGame() == TRUE) {
				TheGameLogic->setGamePaused(TRUE);
			}

			if ((!ThePlayerList->getLocalPlayer()->isPlayerActive() || TheVictoryConditions->isLocalAlliedVictory()) &&
						(TheGameLogic->isInSkirmishGame() == FALSE))
			{
				buttonRestartWin->winEnable(FALSE); // can't surrender when you're dead
			}
		}
		else
		{
			buttonRestartWin->winEnable(TRUE);
			if(!TheGameLogic->isInReplayGame())
			{
				GadgetButtonSetText(buttonRestartWin, TheGameText->fetch("GUI:RestartMission"));
				GadgetButtonSetText(buttonExitWin, TheGameText->fetch("GUI:ExitMission"));

			}
			//if we're not in a multiplayer game, pause the game
			TheGameLogic->setGamePaused(TRUE);
		}


		if (quitConfirmationWindow)
			TheWindowManager->winDestroy(quitConfirmationWindow);
		quitConfirmationWindow = nullptr;
		HideDiplomacy();
		HideInGameChat();
		TheControlBar->hidePurchaseScience();
		if (MenuStyle::isActive())
		{
			if (!TheGameLogic->isInMultiplayerGame())
				putPanelAway();
			quitMenuLayout->hide(FALSE);
			styleQuitMenu();
			quitMenuLayout->bringForward();
		}
		isVisible = TRUE;
	}

	TheInGameUI->setQuitMenuVisible(isVisible);

}

//-------------------------------------------------------------------------------------------------
/** Quit menu window system callback */
//-------------------------------------------------------------------------------------------------
WindowMsgHandledType QuitMenuSystem( GameWindow *window, UnsignedInt msg,
																		 WindowMsgData mData1, WindowMsgData mData2 )
{
	switch( msg )
	{

		// --------------------------------------------------------------------------------------------
		case GWM_CREATE:
		{

			break;

		}

		//---------------------------------------------------------------------------------------------
		case GWM_DESTROY:
		{

			break;

		}

		//---------------------------------------------------------------------------------------------
		case GBM_SELECTED:
		{
			GameWindow *control = (GameWindow *)mData1;
			Int controlID = control->winGetWindowId();

      if( controlID == buttonSaveLoad )
      {

				//
        // these commented lines (12-11-2002) will allow access to load only when were
        // viewing an in-game cinema ... but it's brittle, so I'm disableing it for
        // now and just using the grey button for the whole save/load button for now
        // during a cinema
        //

//				SaveLoadLayoutType layoutType = SLLT_SAVE_AND_LOAD;

				//
				// if input is disabled we are in an in-game cinematic and can load only, since we
				// are in the quit menu we are paused and therefore input is disabled all
				// the time ... in order to figure out if the *game* has input disabled we need
				// to query for the input enabled memory in the game logic which represents the
				// input enabled status of the game if we were not currently paused
				//
//				if( TheGameLogic->getInputEnabledMemory() == FALSE )
//					layoutType = SLLT_LOAD_ONLY;

        saveLoadMenuLayout = TheShell->getSaveLoadMenuLayout();
//				saveLoadMenuLayout->runInit( &layoutType );
				saveLoadMenuLayout->runInit();
				saveLoadMenuLayout->hide( FALSE );
				saveLoadMenuLayout->bringForward();
      }
			else if( controlID == buttonExit )
			{
				if (MenuStyle::isActive())
				{
					const Bool isReplay = TheGameLogic->isInReplayGame();
					quitConfirmationWindow = askQuitMenu(buttonExitWin,
						isReplay ? MenuText::ESC_LEAVE_REPLAY_ASK : isInMission() ? MenuText::ESC_LEAVE_MISSION_ASK : MenuText::ESC_LEAVE_ASK,
						TheGameLogic->isInMultiplayerGame() ? describeEndOfMatch(TRUE) : UnicodeString(MenuText::get(isReplay ? MenuText::ESC_REPLAY_KEPT : MenuText::ESC_UNSAVED)),
						MenuText::ESC_STAY, isReplay ? MenuText::ESC_CLOSE : MenuText::ESC_GO, exitQuitMenu, noExitQuitMenu);
				}
				else
					quitConfirmationWindow = QuitMessageBoxYesNo(TheGameText->fetch("GUI:QuitPopupTitle"), TheGameText->fetch("GUI:QuitPopupMessage"),/*quitCallback*/exitQuitMenu,noExitQuitMenu);
			}
			else if( controlID == buttonReturn )
			{

				// hide this menu
				ToggleQuitMenu();

			}
			else if( buttonOptions == controlID )
			{
				WindowLayout *optLayout = TheShell->getOptionsLayout(TRUE);
				DEBUG_ASSERTCRASH(optLayout != nullptr, ("options menu layout is null"));
				optLayout->runInit();
				optLayout->hide(FALSE);
				optLayout->bringForward();
			}
//			else if( controlID == buttonQuitToDesktop )
//			{
//				quitConfirmationWindow = MessageBoxYesNo(TheGameText->fetch("GUI:QuitPopupTitle"), TheGameText->fetch("GUI:QuitToDesktopConf"),/*quitCallback*/quitToDesktopQuitMenu,noExitQuitMenu);
//
//			}  // end else if
			else if( controlID == buttonRestart )
			{
				if ( TheGameLogic->isInMultiplayerGame() )
				{
					// we really want to surrender
					if (MenuStyle::isActive())
					{
						quitConfirmationWindow = askQuitMenu(buttonRestartWin, MenuText::ESC_SURRENDER_ASK, describeEndOfMatch(FALSE), MenuText::ESC_STAY,
							MenuText::ESC_SURRENDER, surrenderQuitMenu, noExitQuitMenu);
						break;
					}
					quitConfirmationWindow = MessageBoxYesNo(TheGameText->fetch("GUI:SurrenderConfirmationTitle"),
																			TheGameText->fetch("GUI:SurrenderConfirmation"),
																			/*quitCallback*/surrenderQuitMenu,noExitQuitMenu);
				}
				else
				{
					//we really want to restart
					if (MenuStyle::isActive())
					{
						quitConfirmationWindow = askQuitMenu(buttonRestartWin, MenuText::ESC_RESTART_ASK,
							UnicodeString(MenuText::get(TheGameLogic->isInReplayGame() ? MenuText::ESC_REPLAY_KEPT : MenuText::ESC_UNSAVED)), MenuText::ESC_STAY,
							MenuText::ESC_RESTART, restartMissionMenu, noExitQuitMenu);
						break;
					}
					quitConfirmationWindow = MessageBoxYesNo(TheGameText->fetch("GUI:RestartConfirmationTitle"),
																			TheGameText->fetch("GUI:RestartConfirmation"),
																			/*quitCallback*/restartMissionMenu,noExitQuitMenu);
				}
			}

			break;

		}

		default:
			return MSG_IGNORED;

	}

	return MSG_HANDLED;

}
