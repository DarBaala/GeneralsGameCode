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

// FILE: MessageBox.cpp /////////////////////////////////////////////////////////
//-----------------------------------------------------------------------------
//
//                       Westwood Studios Pacific.
//
//                       Confidential Information
//                Copyright (C) 2001 - All Rights Reserved
//
//-----------------------------------------------------------------------------
//
// Project:   RTS3
//
// File name: MessageBox.cpp
//
// Created:   Chris Huybregts, June 2001
//
// Desc:      the Message Box control
//
//-----------------------------------------------------------------------------
///////////////////////////////////////////////////////////////////////////////

// SYSTEM INCLUDES ////////////////////////////////////////////////////////////

// USER INCLUDES //////////////////////////////////////////////////////////////
#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "Common/GameEngine.h"
#include "Common/NameKeyGenerator.h"
#include "GameClient/WindowLayout.h"
#include "GameClient/Gadget.h"
#include "GameClient/Shell.h"
#include "GameClient/KeyDefs.h"
#include "GameClient/GUICallbacks.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/GadgetProgressBar.h"
#include "GameClient/GadgetPushButton.h"
#include "GameClient/GadgetStaticText.h"
#include "GameClient/MenuStyle.h"
#include "GameClient/MenuText.h"
#include "GameClient/MessageBox.h"
#include "GameLogic/GameLogic.h"

// TheSuperHackers @feature DarBaala 28/12/2026 The look of all message boxes, see MenuStyle. The windows of the layout file keep
// their names and handlers. The box takes its size from the text, also when somebody changes the text or a button later.
//-------------------------------------------------------------------------------------------------
static GameWindow *getBoxWindow( GameWindow *box, const char *name )
{
	static const char *const s_layouts[] = { "MessageBox.wnd:", "QuitMessageBox.wnd:" };
	for( Int i = 0; i < ARRAY_SIZE( s_layouts ); ++i )
	{
		AsciiString fullName( s_layouts[i] );
		fullName.concat( name );
		GameWindow *window = TheWindowManager->winGetWindowFromId( box, TheNameKeyGenerator->nameToKey( fullName ) );
		if( window != nullptr )
			return window;
	}
	return nullptr;
}

static const char *const s_boxButtons[] = { "ButtonOk", "ButtonYes", "ButtonNo", "ButtonCancel" };

static void paintMessageBox( GameWindow *box, const MenuStyle::Page &page )
{
	const Real PADDING = 44.0f;
	const Real TEXT_SIZE = 23.0f;
	const Real BUTTON_HEIGHT = 60.0f;
	const GameWindow *title = getBoxWindow( box, "StaticTextTitle" );
	const GameWindow *message = getBoxWindow( box, "StaticTextMessage" );
	const UnicodeString titleText = title ? GadgetStaticTextGetText( const_cast<GameWindow *>( title ) ) : UnicodeString::TheEmptyString;
	const UnicodeString text = message ? GadgetStaticTextGetText( const_cast<GameWindow *>( message ) ) : UnicodeString::TheEmptyString;
	GameWindow *bar = nullptr;
	for( GameWindow *child = box->winGetChild(); child != nullptr && bar == nullptr; child = child->winGetNext() )
	{
		if( BitIsSet( child->winGetStyle(), GWS_PROGRESS_BAR ) )
			bar = child;
	}

	Real width = 760.0f;
	Real textHeight = page.paragraphHeight( text, width - 2.0f * PADDING, TEXT_SIZE, MenuStyle::REGULAR );
	if( textHeight > 420.0f )
	{
		width = 1200.0f;
		textHeight = page.paragraphHeight( text, width - 2.0f * PADDING, TEXT_SIZE, MenuStyle::REGULAR );
	}
	const Real barHeight = bar ? 42.0f : 0.0f;
	const Real height = 100.0f + textHeight + barHeight + 34.0f + BUTTON_HEIGHT + PADDING;
	Real left = (page.width() - width) * 0.5f;
	// beside the menu of the match, not on its lines
	const Real menuEnd = 660.0f;
	if( GetQuitMenuCover() != 0 )
		left = max( left, min( menuEnd, page.width() - width - 20.0f ) );
	const Real top = max( 10.0f, (page.height() - height) * 0.45f );

	// not over a match, it goes on behind the box
	if( !TheGameLogic->isInGame() || TheGameLogic->isInShellGame() )
		page.shade( 0.6f );
	page.fill( left, top, width, height, (Color)0xFF111B27 );
	page.frame( left, top, width, height, 1.0f, MenuStyle::LINE );
	page.text( titleText, left + PADDING, top + 32.0f, width - 2.0f * PADDING, 46.0f, 31.0f, MenuStyle::SEMIBOLD, MenuStyle::WHITE );
	page.paragraph( text, left + PADDING, top + 94.0f, width - 2.0f * PADDING, TEXT_SIZE, MenuStyle::REGULAR, MenuStyle::TEXT );
	if( bar )
		page.place( bar, left + PADDING, top + 100.0f + textHeight + 22.0f, width - 2.0f * PADDING, 8.0f );

	Real x = left + PADDING;
	for( Int i = 0; i < ARRAY_SIZE( s_boxButtons ); ++i )
	{
		GameWindow *button = getBoxWindow( box, s_boxButtons[i] );
		if( button == nullptr || button->winIsHidden() )
			continue;
		const Real buttonWidth = max( 150.0f, page.textWidth( button->winGetText(), 25.0f, MenuStyle::SEMIBOLD ) + 76.0f );
		page.place( button, x, top + height - PADDING - BUTTON_HEIGHT, buttonWidth, BUTTON_HEIGHT );
		x += buttonWidth + 16.0f;
	}
}

void MessageBoxSetStyle( GameWindow *box )
{
	if( box == nullptr || !MenuStyle::isActive() )
		return;
	GameWindow *parent = getBoxWindow( box, "MessageBoxParent" );
	if( parent == nullptr )
		return;
	MenuStyle::Page::placeFullScreen( box );
	if( parent != box )
	{
		MenuStyle::dress( box, MenuStyle::PAGE );
		MenuStyle::Page::placeFullScreen( parent );
	}
	static const MenuText::Id s_titles[] = { MenuText::OK, MenuText::YES, MenuText::NO, MenuText::CANCEL };
	Bool isUsed[ ARRAY_SIZE( s_boxButtons ) ];
	Int i = 0;
	for( ; i < ARRAY_SIZE( s_boxButtons ); ++i )
	{
		const GameWindow *button = getBoxWindow( box, s_boxButtons[i] );
		isUsed[i] = button != nullptr && !const_cast<GameWindow *>( button )->winIsHidden();
	}
	MenuStyle::hideAll( parent );
	for( i = 0; i < ARRAY_SIZE( s_boxButtons ); ++i )
	{
		if( !isUsed[i] )
			continue;
		GameWindow *button = getBoxWindow( box, s_boxButtons[i] );
		GadgetButtonSetText( button, UnicodeString( MenuText::get( s_titles[i] ) ) );
		MenuStyle::dress( button, i < 2 ? MenuStyle::PRIMARY : MenuStyle::BUTTON ).size = 25.0f;
		button->winHide( FALSE );
	}
	MenuStyle::dress( parent, MenuStyle::PAGE ).paint = paintMessageBox;
	paintMessageBox( parent, MenuStyle::Page() );	// the buttons have their place before the first picture
}


GameWindow *MessageBoxYesNo(UnicodeString titleString,UnicodeString bodyString,GameWinMsgBoxFunc yesCallback,GameWinMsgBoxFunc noCallback)  ///< convenience function for displaying a Message box with Yes and No buttons
{
	return TheWindowManager->gogoMessageBox(-1,-1,-1,-1,MSG_BOX_NO | MSG_BOX_YES , titleString, bodyString, yesCallback, noCallback, nullptr, nullptr);
}
GameWindow *QuitMessageBoxYesNo(UnicodeString titleString,UnicodeString bodyString,GameWinMsgBoxFunc yesCallback,GameWinMsgBoxFunc noCallback)  ///< convenience function for displaying a Message box with Yes and No buttons
{
	return TheWindowManager->gogoMessageBox(-1,-1,-1,-1,MSG_BOX_NO | MSG_BOX_YES , titleString, bodyString, yesCallback, noCallback, nullptr, nullptr, TRUE);
}


GameWindow *MessageBoxYesNoCancel(UnicodeString titleString,UnicodeString bodyString, GameWinMsgBoxFunc yesCallback, GameWinMsgBoxFunc noCallback, GameWinMsgBoxFunc cancelCallback)///< convenience function for displaying a Message box with Yes,No and Cancel buttons
{
	return TheWindowManager->gogoMessageBox(-1,-1,-1,-1,MSG_BOX_NO | MSG_BOX_YES | MSG_BOX_CANCEL , titleString, bodyString, yesCallback, noCallback, nullptr, cancelCallback);
}


GameWindow *MessageBoxOkCancel(UnicodeString titleString,UnicodeString bodyString,GameWinMsgBoxFunc okCallback,GameWinMsgBoxFunc cancelCallback)///< convenience function for displaying a Message box with Ok and Cancel buttons
{
	return TheWindowManager->gogoMessageBox(-1,-1,-1,-1,MSG_BOX_OK | MSG_BOX_CANCEL , titleString, bodyString, nullptr, nullptr, okCallback, cancelCallback);
}

GameWindow *MessageBoxOk(UnicodeString titleString,UnicodeString bodyString,GameWinMsgBoxFunc okCallback)///< convenience function for displaying a Message box with Ok button
{
	return TheWindowManager->gogoMessageBox(-1,-1,-1,-1,MSG_BOX_OK, titleString, bodyString, nullptr, nullptr, okCallback, nullptr);
}


GameWindow *MessageBoxCancel(UnicodeString titleString,UnicodeString bodyString,GameWinMsgBoxFunc cancelCallback)///< convenience function for displaying a Message box with Cancel button
{
	return TheWindowManager->gogoMessageBox(-1,-1,-1,-1, MSG_BOX_CANCEL, titleString, bodyString, nullptr, nullptr, nullptr, cancelCallback);
}


// PRIVATE DATA ///////////////////////////////////////////////////////////////////////////////////



//-------------------------------------------------------------------------------------------------
/** Message Box window system callback */
//-------------------------------------------------------------------------------------------------
WindowMsgHandledType MessageBoxSystem( GameWindow *window, UnsignedInt msg,
										 WindowMsgData mData1, WindowMsgData mData2 )
{


	switch( msg )
	{

		//---------------------------------------------------------------------------------------------
		case GWM_DESTROY:
		{
			delete (WindowMessageBoxData *)window->winGetUserData();
			window->winSetUserData( nullptr );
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
		case GBM_SELECTED:
		{
			GameWindow *control = (GameWindow *)mData1;
			Int controlID = control->winGetWindowId();
			static NameKeyType buttonOkID = TheNameKeyGenerator->nameToKey( "MessageBox.wnd:ButtonOk" );
			static NameKeyType buttonYesID = TheNameKeyGenerator->nameToKey( "MessageBox.wnd:ButtonYes" );
			static NameKeyType buttonNoID = TheNameKeyGenerator->nameToKey( "MessageBox.wnd:ButtonNo" );
			static NameKeyType buttonCancelID = TheNameKeyGenerator->nameToKey( "MessageBox.wnd:ButtonCancel" );
			WindowMessageBoxData *MsgBoxCallbacks = (WindowMessageBoxData *)window->winGetUserData();

			if( controlID == buttonOkID )
			{
				//simple enough,if we have a callback, call it, if not, then just destroy the window
				if (MsgBoxCallbacks->okCallback)
					MsgBoxCallbacks->okCallback();

				TheWindowManager->winDestroy(window);

			}
			else if( controlID == buttonYesID )
			{
				if (MsgBoxCallbacks->yesCallback)
					MsgBoxCallbacks->yesCallback();
				TheWindowManager->winDestroy(window);
			}
			else if( controlID == buttonNoID )
			{
				if (MsgBoxCallbacks->noCallback)
					MsgBoxCallbacks->noCallback();
				TheWindowManager->winDestroy(window);
			}
			else if( controlID == buttonCancelID )
			{
				if (MsgBoxCallbacks->cancelCallback)
					MsgBoxCallbacks->cancelCallback();
				TheWindowManager->winDestroy(window);
			}

			break;

		}

		//---------------------------------------------------------------------------------------------
		default:
			return MSG_IGNORED;

	}

	return MSG_HANDLED;

}
//-------------------------------------------------------------------------------------------------
/** Message Box window system callback */
//-------------------------------------------------------------------------------------------------
WindowMsgHandledType QuitMessageBoxSystem( GameWindow *window, UnsignedInt msg,
										 WindowMsgData mData1, WindowMsgData mData2 )
{


	switch( msg )
	{

		//---------------------------------------------------------------------------------------------
		case GWM_DESTROY:
		{
			delete (WindowMessageBoxData *)window->winGetUserData();
			window->winSetUserData( nullptr );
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
		case GBM_SELECTED:
		{
			GameWindow *control = (GameWindow *)mData1;
			Int controlID = control->winGetWindowId();
			static NameKeyType buttonOkID = TheNameKeyGenerator->nameToKey( "QuitMessageBox.wnd:ButtonOk" );
			static NameKeyType buttonYesID = TheNameKeyGenerator->nameToKey( "QuitMessageBox.wnd:ButtonYes" );
			static NameKeyType buttonNoID = TheNameKeyGenerator->nameToKey( "QuitMessageBox.wnd:ButtonNo" );
			static NameKeyType buttonCancelID = TheNameKeyGenerator->nameToKey( "QuitMessageBox.wnd:ButtonCancel" );
			WindowMessageBoxData *MsgBoxCallbacks = (WindowMessageBoxData *)window->winGetUserData();

			if( controlID == buttonOkID )
			{
				//simple enough,if we have a callback, call it, if not, then just destroy the window
				if (MsgBoxCallbacks->okCallback)
					MsgBoxCallbacks->okCallback();

				TheWindowManager->winDestroy(window);

			}
			else if( controlID == buttonYesID )
			{
				if (MsgBoxCallbacks->yesCallback)
					MsgBoxCallbacks->yesCallback();
				TheWindowManager->winDestroy(window);
			}
			else if( controlID == buttonNoID )
			{
				if (MsgBoxCallbacks->noCallback)
					MsgBoxCallbacks->noCallback();
				TheWindowManager->winDestroy(window);
			}
			else if( controlID == buttonCancelID )
			{
				if (MsgBoxCallbacks->cancelCallback)
					MsgBoxCallbacks->cancelCallback();
				TheWindowManager->winDestroy(window);
			}

			break;

		}

		//---------------------------------------------------------------------------------------------
		default:
			return MSG_IGNORED;

	}

	return MSG_HANDLED;

}
