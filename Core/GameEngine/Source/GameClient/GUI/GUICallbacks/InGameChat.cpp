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

// FILE: InGameChat.cpp ///////////////////////////////////////////////////////////////////////
// Author: Matthew D. Campbell - June 2002
// Desc: GUI callbacks for the in-game chat entry
///////////////////////////////////////////////////////////////////////////////////////////////////

// INCLUDES ///////////////////////////////////////////////////////////////////////////////////////
#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "GameClient/BattlePanel.h"
#include "GameClient/BattleSigns.h"
#include "GameClient/DisconnectMenu.h"
#include "GameClient/Display.h"
#include "GameClient/GameWindow.h"
#include "GameClient/Gadget.h"
#include "GameClient/GadgetTextEntry.h"
#include "GameClient/GadgetStaticText.h"
#include "GameClient/GameClient.h"
#include "GameClient/GameText.h"
#include "GameClient/GUICallbacks.h"
#include "GameClient/InGameUI.h"
#include "GameClient/LanguageFilter.h"
#include "GameClient/MenuStyle.h"
#include "GameClient/MenuText.h"
#include "GameLogic/GameLogic.h"
#include "GameNetwork/GameInfo.h"
#include "GameNetwork/NetworkInterface.h"

static GameWindow *chatWindow = nullptr;
static GameWindow *chatTextEntry = nullptr;
static GameWindow *chatTypeStaticText = nullptr;
static UnicodeString s_savedChat;
static InGameChatType inGameChatType;

// TheSuperHackers @feature DarBaala 28/12/2026 The chat line in the look of the battle panel. The windows of InGameChat.wnd and their
// handlers stay, only their places and their drawing are other ones. It stands beside the description of a button, not over it.
namespace
{
	using MenuStyle::Page;

	const Real CHAT_WIDTH = 740.0f;
	const Real CHAT_HEIGHT = 98.0f;
	const Real CHAT_PADDING = 14.0f;
	const Real CHAT_HEAD_HEIGHT = 40.0f;

	/// The lower edge, in units of the page.
	Real getChatBottom( const Page &page )
	{
		// the metal panel is as high as in the layout file of the chat: the lower 30 percent of the screen
		return BattlePanel::isOn() ? BattlePanel::getTopEdge() - 14.0f : page.height() * 0.69f;
	}

	void drawChat( GameWindow *window, WinInstanceData * )
	{
		const Page page = BattlePanel::getPage();
		Real x, y, width, height;
		page.getPlace( window, x, y, width, height );
		page.fill( x, y, width, height, (Color)0xF0060C14 );
		page.frame( x, y, width, height, 1.0f, (Color)0x33FFFFFF );
	}

	void drawReceivers( GameWindow *window, WinInstanceData * )
	{
		const Page page = BattlePanel::getPage();
		Real x, y, width, height;
		page.getPlace( window, x, y, width, height );

		// who reads it must be clear at a glance: a word for the allies only has another color
		MenuText::Id text = MenuText::CHAT_TO_ALL;
		Color color = MenuStyle::ACCENT;
		if (inGameChatType == INGAME_CHAT_ALLIES)
		{
			text = MenuText::CHAT_TO_ALLIES;
			color = (Color)0xFF8FDB95;
		}
		else
		{
			const Player *player = ThePlayerList->getLocalPlayer();
			if (player != nullptr && !player->isPlayerActive())
				text = MenuText::CHAT_TO_OBSERVERS;
		}
		BattleSigns::draw( page, BattleSigns::CHAT, x, y + (height - 20.0f) * 0.5f, 20.0f, color );
		const Real used = 30.0f + page.text( MenuText::get( text ), x + 30.0f, y, 190.0f, height, 19.0f, MenuStyle::SEMIBOLD, color );
		page.text( MenuText::get( MenuText::CHAT_KEYS ), x + used + 18.0f, y + 1.0f, width - used - 18.0f, height, 15.0f, MenuStyle::REGULAR, MenuStyle::TEXT_DIM );
	}

	void drawClear( GameWindow *window, WinInstanceData *instance )
	{
		const Page page = BattlePanel::getPage();
		Real x, y, width, height;
		page.getPlace( window, x, y, width, height );
		const Bool hasText = chatTextEntry != nullptr && !GadgetTextEntryGetText( chatTextEntry ).isEmpty();
		const Bool hilited = hasText && BitIsSet( instance->getState(), WIN_STATE_HILITED );
		if (hilited)
			page.fill( x, y + 5.0f, width, height - 10.0f, MenuStyle::FIELD );
		page.text( MenuText::get( MenuText::CHAT_CLEAR ), x, y, width, height, 16.0f, MenuStyle::REGULAR,
			hilited ? MenuStyle::WHITE : hasText ? MenuStyle::TEXT_SOFT : MenuStyle::fade( MenuStyle::TEXT_DIM, 0.5f ), MenuStyle::CENTER );
	}

	void arrangeChat()
	{
		if (!MenuStyle::isActive() || chatWindow == nullptr || chatTextEntry == nullptr || chatTypeStaticText == nullptr)
			return;
		static const NameKeyType clearID = TheNameKeyGenerator->nameToKey( "InGameChat.wnd:ButtonClear" );
		GameWindow *clearButton = TheWindowManager->winGetWindowFromId( chatWindow, clearID );

		const Page page = BattlePanel::getPage();
		// the description of a button stands at the right edge of the new panel and at the left edge of the old one
		const Real x = BattlePanel::isOn() ? 24.0f : max( page.width() * 0.29f, BattlePanel::getOldDescriptionEnd() + 12.0f );
		const Real y = getChatBottom( page ) - CHAT_HEIGHT;
		const Real inside = CHAT_WIDTH - 2.0f * CHAT_PADDING;
		const Real clearWidth = 100.0f;
		page.place( chatWindow, x, y, CHAT_WIDTH, CHAT_HEIGHT );
		page.place( chatTypeStaticText, x + CHAT_PADDING, y + 4.0f, inside - clearWidth, CHAT_HEAD_HEIGHT );
		page.place( chatTextEntry, x + CHAT_PADDING, y + CHAT_HEAD_HEIGHT + 4.0f, inside, CHAT_HEIGHT - CHAT_HEAD_HEIGHT - 4.0f - CHAT_PADDING );
		MenuStyle::dress( chatTextEntry, MenuStyle::ENTRY );
		// a dressed field has the letters of the menus, which are smaller than those of the panel on a narrow screen
		chatTextEntry->winSetFont( TheFontLibrary->getFont( "Segoe UI", max( 7, REAL_TO_INT( page.pixels( 20.0f ) * 0.75f + 0.5f ) ), FALSE ) );
		chatWindow->winSetDrawFunc( drawChat );
		chatTypeStaticText->winSetDrawFunc( drawReceivers );
		if (clearButton != nullptr)
		{
			page.place( clearButton, x + CHAT_WIDTH - CHAT_PADDING - clearWidth, y + 4.0f, clearWidth, CHAT_HEAD_HEIGHT );
			clearButton->winSetDrawFunc( drawClear );
		}
	}
}

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
void ShowInGameChat( Bool immediate )
{
	if (TheGameLogic->isInReplayGame())
		return;

	if (TheInGameUI->isQuitMenuVisible())
		return;

	if (TheDisconnectMenu && TheDisconnectMenu->isScreenVisible())
		return;

	if (chatWindow)
	{
		chatWindow->winHide(FALSE);
		chatWindow->winEnable(TRUE);
		chatTextEntry->winHide(FALSE);
		chatTextEntry->winEnable(TRUE);
		GadgetTextEntrySetText( chatTextEntry, s_savedChat );
		s_savedChat.clear();
	}
	else
	{
		chatWindow = TheWindowManager->winCreateFromScript( "InGameChat.wnd" );

		static NameKeyType textEntryChatID = TheNameKeyGenerator->nameToKey( "InGameChat.wnd:TextEntryChat" );
		chatTextEntry = TheWindowManager->winGetWindowFromId( nullptr, textEntryChatID );
		GadgetTextEntrySetText( chatTextEntry, UnicodeString::TheEmptyString );

		static NameKeyType chatTypeStaticTextID = TheNameKeyGenerator->nameToKey( "InGameChat.wnd:StaticTextChatType" );
		chatTypeStaticText = TheWindowManager->winGetWindowFromId( nullptr, chatTypeStaticTextID );
	}
	arrangeChat();
	TheWindowManager->winSetFocus( chatTextEntry );
	SetInGameChatType( INGAME_CHAT_EVERYONE );
}

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
void ResetInGameChat()
{
	if(chatWindow)
		TheWindowManager->winDestroy( chatWindow );
	chatWindow = nullptr;
	chatTextEntry = nullptr;
	chatTypeStaticText = nullptr;
	s_savedChat.clear();
}

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
void HideInGameChat( Bool immediate )
{
	if (chatWindow)
	{
		s_savedChat = GadgetTextEntryGetText( chatTextEntry );
		chatWindow->winHide(TRUE);
		chatWindow->winEnable(FALSE);
		chatTextEntry->winHide(TRUE);
		chatTextEntry->winEnable(FALSE);
		TheWindowManager->winSetFocus( nullptr );
	}
	TheWindowManager->winSetFocus( nullptr );
}

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
void SetInGameChatType( InGameChatType chatType )
{
	inGameChatType = chatType;
	if (chatTypeStaticText)
	{
		switch (inGameChatType)
		{
		case INGAME_CHAT_EVERYONE:
			if (ThePlayerList->getLocalPlayer()->isPlayerActive())
				GadgetStaticTextSetText( chatTypeStaticText, TheGameText->fetch("Chat:Everyone") );
			else
				GadgetStaticTextSetText( chatTypeStaticText, TheGameText->fetch("Chat:Observers") );
			break;
		case INGAME_CHAT_ALLIES:
			GadgetStaticTextSetText( chatTypeStaticText, TheGameText->fetch("Chat:Allies") );
			break;
		case INGAME_CHAT_PLAYERS:
			GadgetStaticTextSetText( chatTypeStaticText, TheGameText->fetch("Chat:Players") );
			break;
		}
	}
}

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
Bool IsInGameChatActive() {
	if (chatWindow != nullptr) {
		if (chatWindow->winIsHidden() == FALSE) {
			return TRUE;
		}
	}
	return FALSE;
}

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
Int GetInGameChatTop()
{
	if (IsInGameChatActive())
	{
		Int x = 0, y = 0;
		chatWindow->winGetScreenPosition( &x, &y );
		return y - 8;
	}
	const Page page = BattlePanel::getPage();
	return page.pixelY( getChatBottom( page ) );
}

// Slash commands -------------------------------------------------------------------------
extern "C" {
int getQR2HostingStatus();
}
extern int isThreadHosting;

Bool handleInGameSlashCommands(UnicodeString uText)
{
	AsciiString message;
	message.translate(uText);

	if (message.getCharAt(0) != '/')
	{
		return FALSE; // not a slash command
	}

	AsciiString remainder = message.str() + 1;
	AsciiString token;
	remainder.nextToken(&token);
	token.toLower();

	if (token == "host")
	{
		UnicodeString s;
		s.format(L"Hosting qr2:%d thread:%d", getQR2HostingStatus(), isThreadHosting);
		TheInGameUI->message(s);
		return TRUE; // was a slash command
	}

	return FALSE; // not a slash command
}

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
void ToggleInGameChat( Bool immediate )
{
	static Bool justHid = false;
	if (justHid)
	{
		justHid = false;
		return;
	}

	if (TheGameLogic->isInReplayGame())
		return;

	if (!TheGameInfo->isMultiPlayer() && TheGlobalData->m_netMinPlayers)
		return;

	if (chatWindow)
	{
		Bool show = chatWindow->winIsHidden();
		if (show)
			ShowInGameChat( immediate );
		else
		{
			if (chatTextEntry)
			{
				// Send what is there, clear it out, and hide the window
				UnicodeString msg = GadgetTextEntryGetText( chatTextEntry );
				msg.trim();
				if (!msg.isEmpty() && !handleInGameSlashCommands(msg))
				{
					const Player *localPlayer = ThePlayerList->getLocalPlayer();
					Int playerMask = 0;

					for (Int i=0; i<MAX_SLOTS; ++i)
					{
						const Player *player = ThePlayerList->getPlayerFromSlotIndex(i);
						if (player && localPlayer)
						{
							switch (inGameChatType)
							{
							case INGAME_CHAT_EVERYONE:
								if (!TheGameInfo->getConstSlot(i)->isMuted())
									playerMask |= (1<<i);
								break;
							case INGAME_CHAT_ALLIES:
								if ( (player->getRelationship(localPlayer->getDefaultTeam()) == ALLIES &&
									localPlayer->getRelationship(player->getDefaultTeam()) == ALLIES) || player==localPlayer )
									playerMask |= (1<<i);
								break;
							case INGAME_CHAT_PLAYERS:
								if ( player == localPlayer )
									playerMask |= (1<<i);
								break;
							}
						}
					}
					TheLanguageFilter->filterLine(msg);
					TheNetwork->sendChat(msg, playerMask);
				}
				GadgetTextEntrySetText( chatTextEntry, UnicodeString::TheEmptyString );
				HideInGameChat( immediate );
				justHid = true;
			}
		}
	}
	else
	{
		ShowInGameChat( immediate );
	}
}


//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
WindowMsgHandledType InGameChatInput( GameWindow *window, UnsignedInt msg,
																			WindowMsgData mData1, WindowMsgData mData2 )
{

	switch( msg )
	{

		// --------------------------------------------------------------------------------------------
		case GWM_CHAR:
		{
			UnsignedByte key = mData1;
//			UnsignedByte state = mData2;

			switch( key )
			{

				// ----------------------------------------------------------------------------------------
				case KEY_ESC:
				{
					HideInGameChat();
					return MSG_HANDLED;
					//return MSG_IGNORED;
				}

			}

			return MSG_HANDLED;

		}

	}

	return MSG_IGNORED;

}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
WindowMsgHandledType InGameChatSystem( GameWindow *window, UnsignedInt msg,
																			 WindowMsgData mData1, WindowMsgData mData2 )
{
	switch( msg )
	{
		//---------------------------------------------------------------------------------------------
		case GGM_FOCUS_CHANGE:
		{
//			Bool focus = (Bool) mData1;
			//if (focus)
				//TheWindowManager->winSetGrabWindow( chatTextEntry );
			break;
		}

		//---------------------------------------------------------------------------------------------
		case GWM_INPUT_FOCUS:
		{
			// if we're givin the opportunity to take the keyboard focus we must say we want it
			if( mData1 == TRUE )
				*(Bool *)mData2 = TRUE;

			return MSG_HANDLED;
		}

		//---------------------------------------------------------------------------------------------
		case GEM_EDIT_DONE:
		{
			ToggleInGameChat();
			//HideInGameChat();

			break;

		}

		//---------------------------------------------------------------------------------------------
		case GBM_SELECTED:
		{
			GameWindow *control = (GameWindow *)mData1;
			static NameKeyType buttonClearID = TheNameKeyGenerator->nameToKey( "InGameChat.wnd:ButtonClear" );
			if (control && control->winGetWindowId() == buttonClearID)
			{
				if (chatTextEntry)
					GadgetTextEntrySetText( chatTextEntry, UnicodeString::TheEmptyString );
				s_savedChat.clear();
			}
			break;

		}

		//---------------------------------------------------------------------------------------------
		default:
			return MSG_IGNORED;

	}

	return MSG_HANDLED;

}

