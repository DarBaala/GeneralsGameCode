/*
**	Command & Conquer Generals(tm)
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

// FILE: DisconnectControls.cpp ///////////////////////////////////////////////////////////////////////
// Author: Bryan Cleveland - March 2001
// Desc: GUI menu for network disconnects
///////////////////////////////////////////////////////////////////////////////////////////////////

// INCLUDES ///////////////////////////////////////////////////////////////////////////////////////
#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameClient/GameWindow.h"
#include "GameClient/GameText.h"
#include "GameClient/Gadget.h"
#include "GameClient/GadgetTextEntry.h"
#include "GameClient/GadgetListBox.h"
#include "GameClient/GadgetPushButton.h"
#include "Common/GlobalData.h"
#include "GameClient/GameClient.h"
#include "GameClient/DisconnectMenu.h"
#include "GameClient/GameWindowManager.h"
#include "Common/NameKeyGenerator.h"
#include "GameNetwork/GameInfo.h"

// Private Data -----------------------------
static WindowLayout *disconnectMenuLayout;

static NameKeyType textEntryID = NAMEKEY_INVALID;
static NameKeyType textDisplayID = NAMEKEY_INVALID;

static GameWindow *textEntryWindow = nullptr;
static GameWindow *textDisplayWindow = nullptr;

static NameKeyType buttonQuitID = NAMEKEY_INVALID;
static GameWindow *buttonQuitWindow = nullptr;
static GameWindow *buttonReconnectWindow = nullptr;

static NameKeyType buttonVotePlayer1ID = NAMEKEY_INVALID;
static NameKeyType buttonVotePlayer2ID = NAMEKEY_INVALID;
static NameKeyType buttonVotePlayer3ID = NAMEKEY_INVALID;
static NameKeyType buttonVotePlayer4ID = NAMEKEY_INVALID;
static NameKeyType buttonVotePlayer5ID = NAMEKEY_INVALID;
static NameKeyType buttonVotePlayer6ID = NAMEKEY_INVALID;
static NameKeyType buttonVotePlayer7ID = NAMEKEY_INVALID;

static GameWindow *buttonVotePlayer1Window = nullptr;
static GameWindow *buttonVotePlayer2Window = nullptr;
static GameWindow *buttonVotePlayer3Window = nullptr;
static GameWindow *buttonVotePlayer4Window = nullptr;
static GameWindow *buttonVotePlayer5Window = nullptr;
static GameWindow *buttonVotePlayer6Window = nullptr;
static GameWindow *buttonVotePlayer7Window = nullptr;

static void InitDisconnectWindow() {
	textEntryID = TheNameKeyGenerator->nameToKey( "DisconnectScreen.wnd:TextEntry");
	textDisplayID = TheNameKeyGenerator->nameToKey( "DisconnectScreen.wnd:ListboxTextDisplay");

	textEntryWindow = TheWindowManager->winGetWindowFromId(nullptr, textEntryID);
	textDisplayWindow = TheWindowManager->winGetWindowFromId(nullptr, textDisplayID);

	if (textEntryWindow != nullptr) {
		GadgetTextEntrySetText(textEntryWindow, UnicodeString::TheEmptyString);
		TheWindowManager->winSetFocus(textEntryWindow);
	}

	buttonQuitID = TheNameKeyGenerator->nameToKey( "DisconnectScreen.wnd:ButtonQuitGame");
	buttonQuitWindow = TheWindowManager->winGetWindowFromId(nullptr, buttonQuitID);

	buttonVotePlayer1ID = TheNameKeyGenerator->nameToKey( "DisconnectScreen.wnd:ButtonKickPlayer1");
	buttonVotePlayer2ID = TheNameKeyGenerator->nameToKey( "DisconnectScreen.wnd:ButtonKickPlayer2");
	buttonVotePlayer3ID = TheNameKeyGenerator->nameToKey( "DisconnectScreen.wnd:ButtonKickPlayer3");
	buttonVotePlayer4ID = TheNameKeyGenerator->nameToKey( "DisconnectScreen.wnd:ButtonKickPlayer4");
	buttonVotePlayer5ID = TheNameKeyGenerator->nameToKey( "DisconnectScreen.wnd:ButtonKickPlayer5");
	buttonVotePlayer6ID = TheNameKeyGenerator->nameToKey( "DisconnectScreen.wnd:ButtonKickPlayer6");
	buttonVotePlayer7ID = TheNameKeyGenerator->nameToKey( "DisconnectScreen.wnd:ButtonKickPlayer7");

	buttonVotePlayer1Window = TheWindowManager->winGetWindowFromId(nullptr, buttonVotePlayer1ID);
	buttonVotePlayer2Window = TheWindowManager->winGetWindowFromId(nullptr, buttonVotePlayer2ID);
	buttonVotePlayer3Window = TheWindowManager->winGetWindowFromId(nullptr, buttonVotePlayer3ID);
	buttonVotePlayer4Window = TheWindowManager->winGetWindowFromId(nullptr, buttonVotePlayer4ID);
	buttonVotePlayer5Window = TheWindowManager->winGetWindowFromId(nullptr, buttonVotePlayer5ID);
	buttonVotePlayer6Window = TheWindowManager->winGetWindowFromId(nullptr, buttonVotePlayer6ID);
	buttonVotePlayer7Window = TheWindowManager->winGetWindowFromId(nullptr, buttonVotePlayer7ID);
}

//------------------------------------------------------
/** Show the Disconnect Screen */
//------------------------------------------------------
void ShowDisconnectWindow()
{

	// load the quit menu from the layout file if needed
	if( disconnectMenuLayout == nullptr )
	{

		// load layout from disk
		disconnectMenuLayout = TheWindowManager->winCreateLayout( "Menus/DisconnectScreen.wnd" );

		// init it
		InitDisconnectWindow();

		// show it
		disconnectMenuLayout->hide( FALSE );

	}
	else
	{

		disconnectMenuLayout->hide( FALSE );

	}

	// Disallow voting for 2-player games.  Cheating punk.
	if ( TheGameInfo && TheGameInfo->getNumPlayers() < 3 )
	{
		buttonVotePlayer1Window->winEnable(FALSE);
		buttonVotePlayer2Window->winEnable(FALSE);
		buttonVotePlayer3Window->winEnable(FALSE);
		buttonVotePlayer4Window->winEnable(FALSE);
		buttonVotePlayer5Window->winEnable(FALSE);
		buttonVotePlayer6Window->winEnable(FALSE);
		buttonVotePlayer7Window->winEnable(FALSE);
	}
	else
	{
		buttonVotePlayer1Window->winEnable(TRUE);
		buttonVotePlayer2Window->winEnable(TRUE);
		buttonVotePlayer3Window->winEnable(TRUE);
		buttonVotePlayer4Window->winEnable(TRUE);
		buttonVotePlayer5Window->winEnable(TRUE);
		buttonVotePlayer6Window->winEnable(TRUE);
		buttonVotePlayer7Window->winEnable(TRUE);
	}
	buttonQuitWindow->winEnable(TRUE);
	disconnectMenuLayout->bringForward();

	GadgetListBoxReset(textDisplayWindow);
	GadgetListBoxAddEntryText(textDisplayWindow, TheGameText->fetch("GUI:InternetDisconnectionMenuBody1"),
		GameMakeColor(255,255,255,255), -1);

}

//------------------------------------------------------
/** TheSuperHackers @feature DarBaala 26/12/2026 The button "Reconnect" of a lost computer, next to Quit. The layout file has no
    such button: it is made at run time with the look of Quit. */
//------------------------------------------------------
void ShowDisconnectReconnectButton(Bool show)
{
	if (TheGlobalData->m_headless || disconnectMenuLayout == nullptr || buttonQuitWindow == nullptr)
		return;

	if (show && buttonReconnectWindow == nullptr)
	{
		Int x = 0, y = 0, width = 0, height = 0;
		buttonQuitWindow->winGetPosition(&x, &y);
		buttonQuitWindow->winGetSize(&width, &height);
		const WinInstanceData *quitData = buttonQuitWindow->winGetInstanceData();

		WinInstanceData instData;
		instData.init();
		BitSet(instData.m_style, GWS_PUSH_BUTTON | GWS_MOUSE_TRACK);
		memcpy(instData.m_enabledDrawData, quitData->m_enabledDrawData, sizeof(instData.m_enabledDrawData));
		memcpy(instData.m_disabledDrawData, quitData->m_disabledDrawData, sizeof(instData.m_disabledDrawData));
		memcpy(instData.m_hiliteDrawData, quitData->m_hiliteDrawData, sizeof(instData.m_hiliteDrawData));
		instData.m_enabledText = quitData->m_enabledText;
		instData.m_disabledText = quitData->m_disabledText;
		instData.m_hiliteText = quitData->m_hiliteText;
		instData.m_font = quitData->m_font;

		// as wide as Quit, at least for its text; left of Quit, or above it if there is no room
		const Int buttonWidth = max(width, 180);
		Int buttonX = x - buttonWidth - 8;
		Int buttonY = y;
		if (buttonX < 0)
		{
			buttonX = x;
			buttonY = y - height - 6;
		}
		buttonReconnectWindow = TheWindowManager->gogoGadgetPushButton(buttonQuitWindow->winGetParent(),
			buttonQuitWindow->winGetStatus() | WIN_STATUS_ENABLED, buttonX, buttonY, buttonWidth, height, &instData, quitData->m_font, FALSE);
		if (buttonReconnectWindow != nullptr)
			GadgetButtonSetText(buttonReconnectWindow, UnicodeString(L"\x041F\x0435\x0440\x0435\x043F\x043E\x0434\x043A\x043B\x044E\x0447\x0438\x0442\x044C\x0441\x044F"));
	}

	if (buttonReconnectWindow != nullptr)
	{
		buttonReconnectWindow->winHide(!show);
		buttonReconnectWindow->winEnable(show);
	}
}

//------------------------------------------------------
/** Hide the Disconnect Screen */
//------------------------------------------------------
void HideDisconnectWindow()
{

	// load the quit menu from the layout file if needed
	if( disconnectMenuLayout == nullptr )
	{

		// load layout from disk
		disconnectMenuLayout = TheWindowManager->winCreateLayout( "Menus/DisconnectScreen.wnd" );

		// init it
		InitDisconnectWindow();

		// show it
		disconnectMenuLayout->hide( TRUE );

	}
	else
	{

		disconnectMenuLayout->hide( TRUE );

	}

}

//-------------------------------------------------------------------------------------------------
/** Input callback for the control bar parent */
//-------------------------------------------------------------------------------------------------
WindowMsgHandledType DisconnectControlInput( GameWindow *window, UnsignedInt msg,
																						WindowMsgData mData1, WindowMsgData mData2 )
{

	return MSG_IGNORED;

}

//-------------------------------------------------------------------------------------------------
/** System callback for the control bar parent */
//-------------------------------------------------------------------------------------------------
WindowMsgHandledType DisconnectControlSystem( GameWindow *window, UnsignedInt msg,
																			 WindowMsgData mData1, WindowMsgData mData2 )
{
	switch( msg )
	{

		//---------------------------------------------------------------------------------------------
		case GBM_SELECTED:
		{

			GameWindow *control = (GameWindow *) mData1;
			Int controlID = control->winGetWindowId();

			if (controlID == buttonQuitID) {
				TheDisconnectMenu->quitGame();
				buttonQuitWindow->winEnable(FALSE);
			} else if ((buttonReconnectWindow != nullptr) && (control == buttonReconnectWindow)) {
				// a request goes out; the button comes back for another try if no answer comes
				TheDisconnectMenu->reconnect();
			} else if (controlID == buttonVotePlayer1ID) {
				TheDisconnectMenu->voteForPlayer(0);
				buttonVotePlayer1Window->winEnable(FALSE);
			} else if (controlID == buttonVotePlayer2ID) {
				TheDisconnectMenu->voteForPlayer(1);
				buttonVotePlayer2Window->winEnable(FALSE);
			} else if (controlID == buttonVotePlayer3ID) {
				TheDisconnectMenu->voteForPlayer(2);
				buttonVotePlayer3Window->winEnable(FALSE);
			} else if (controlID == buttonVotePlayer4ID) {
				TheDisconnectMenu->voteForPlayer(3);
				buttonVotePlayer4Window->winEnable(FALSE);
			} else if (controlID == buttonVotePlayer5ID) {
				TheDisconnectMenu->voteForPlayer(4);
				buttonVotePlayer5Window->winEnable(FALSE);
			} else if (controlID == buttonVotePlayer6ID) {
				TheDisconnectMenu->voteForPlayer(5);
				buttonVotePlayer6Window->winEnable(FALSE);
			} else if (controlID == buttonVotePlayer7ID) {
				TheDisconnectMenu->voteForPlayer(6);
				buttonVotePlayer7Window->winEnable(FALSE);
			}

			break;

		}

		case GEM_EDIT_DONE:
		{
//			DEBUG_LOG(("DisconnectControlSystem - got GEM_EDIT_DONE."));
			GameWindow *control = (GameWindow *)mData1;
			Int controlID = control->winGetWindowId();

			// Take the user's input and echo it into the chat window as well as
			// send it to the other clients on the lan
			if ( controlID == textEntryID )
			{
				UnicodeString txtInput;

//				DEBUG_LOG(("DisconnectControlSystem - GEM_EDIT_DONE was from the text entry control."));

				// read the user's input
				txtInput.set(GadgetTextEntryGetText( textEntryWindow ));
				// Clear the text entry line
				GadgetTextEntrySetText(textEntryWindow, UnicodeString::TheEmptyString);
				// Clean up the text (remove leading/trailing chars, etc)
				txtInput.trim();
				// Echo the user's input to the chat window
				if (!txtInput.isEmpty()) {
//					DEBUG_LOG(("DisconnectControlSystem - sending string %ls", txtInput.str()));
					TheDisconnectMenu->sendChat(txtInput);
				}

			}
			break;
		}

		//---------------------------------------------------------------------------------------------
		default:
			return MSG_IGNORED;

	}

	return MSG_HANDLED;

}

