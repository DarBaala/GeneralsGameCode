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

// FILE: DisconnectControls.cpp ///////////////////////////////////////////////////////////////////////
// Author: Bryan Cleveland - March 2001
// Desc: GUI menu for network disconnects
///////////////////////////////////////////////////////////////////////////////////////////////////

// INCLUDES ///////////////////////////////////////////////////////////////////////////////////////
#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameClient/GameWindow.h"
#include "GameClient/GameText.h"
#include "GameClient/MenuText.h"
#include "GameClient/Gadget.h"
#include "GameClient/GadgetStaticText.h"
#include "GameClient/Display.h"
#include "GameClient/GlobalLanguage.h"
#include "GameClient/GadgetPushButton.h"
#include "Common/GlobalData.h"
#include "GameClient/GameClient.h"
#include "GameClient/DisconnectMenu.h"
#include "GameClient/GUICallbacks.h"
#include "Common/MatchLog.h"
#include "GameClient/GameWindowManager.h"
#include "Common/NameKeyGenerator.h"

// TheSuperHackers @feature DarBaala 27/12/2026 A narrow strip at the top of the screen instead of the big window with the votes: one text
// (who is waited for and how long) and the button to leave. The battlefield stays visible and the camera can be moved. The strip is
// made of the parent and the Quit button of the old layout; its other controls stay hidden.

// Private Data -----------------------------
static WindowLayout *disconnectMenuLayout;
static GameWindow *stripWindow = nullptr;
static GameWindow *stripTextWindow = nullptr;
static GameWindow *buttonQuitWindow = nullptr;
static UnicodeString stripText;
static Bool stripMouseWasDown = TRUE;

static void DisconnectStripDraw(GameWindow *window, WinInstanceData *instData)
{
	Int x = 0, y = 0, width = 0, height = 0;
	window->winGetScreenPosition(&x, &y);
	window->winGetSize(&width, &height);
	TheDisplay->drawFillRect(x, y, width, height, GameMakeColor(8, 12, 24, 210));
	TheDisplay->drawOpenRect(x, y, width, height, 1.0f, GameMakeColor(70, 110, 200, 255));
}

static void InitDisconnectWindow()
{
	stripWindow = TheWindowManager->winGetWindowFromId(nullptr, TheNameKeyGenerator->nameToKey("DisconnectScreen.wnd:DisconnectWindow"));
	buttonQuitWindow = TheWindowManager->winGetWindowFromId(nullptr, TheNameKeyGenerator->nameToKey("DisconnectScreen.wnd:ButtonQuitGame"));
	if (stripWindow == nullptr || TheGlobalData->m_headless)
		return;

	for (GameWindow *child = stripWindow->winGetChild(); child != nullptr; child = child->winGetNext())
	{
		if (child != buttonQuitWindow)
		{
			child->winHide(TRUE);
			child->winEnable(FALSE);
		}
	}
	stripWindow->winSetDrawFunc(DisconnectStripDraw);

	WinInstanceData instData;
	instData.init();
	BitSet(instData.m_style, GWS_STATIC_TEXT);
	TextData textData;
	memset(&textData, 0, sizeof(textData));
	textData.centered = TRUE;
	stripTextWindow = TheWindowManager->gogoGadgetStaticText(stripWindow, WIN_STATUS_ENABLED | WIN_STATUS_NO_INPUT | WIN_STATUS_NO_FOCUS,
		0, 0, 100, 20, &instData, &textData, nullptr, FALSE);
	if (stripTextWindow != nullptr)
		stripTextWindow->winSetEnabledTextColors(GameMakeColor(255, 230, 160, 255), GameMakeColor(0, 0, 0, 255));
	if (buttonQuitWindow != nullptr)
		GadgetButtonSetText(buttonQuitWindow, UnicodeString(MenuText::get(MenuText::ESC_LEAVE)));
}

/// Two lines of text and the button, in the middle of the top edge, for the current size of the screen.
static void LayoutDisconnectStrip()
{
	if (stripWindow == nullptr || stripTextWindow == nullptr || buttonQuitWindow == nullptr)
		return;
	GameFont *font = TheWindowManager->winFindFont("Arial", TheGlobalLanguageData->adjustFontSize(11), TRUE);
	if (font == nullptr)
		return;
	const Int screenWidth = TheDisplay->getWidth();
	const Int pad = max(6, font->height / 2);
	const Int buttonWidth = min(screenWidth / 5, font->height * 9);
	const Int width = min(screenWidth * 9 / 10, font->height * 48);
	const Int height = font->height * 2 + pad * 2;
	stripWindow->winSetSize(width, height);
	stripWindow->winSetPosition((screenWidth - width) / 2, pad);
	stripTextWindow->winSetFont(font);
	stripTextWindow->winSetPosition(pad, pad / 2);
	stripTextWindow->winSetSize(width - buttonWidth - pad * 3, height - pad);
	buttonQuitWindow->winSetFont(font);
	buttonQuitWindow->winSetPosition(width - buttonWidth - pad, pad);
	buttonQuitWindow->winSetSize(buttonWidth, height - pad * 2);
	Int x = 0, y = 0;
	buttonQuitWindow->winGetScreenPosition(&x, &y);
	MatchLog::event("ui: leave button of the waiting strip at %d,%d size %d,%d", x, y, buttonWidth, height - pad * 2);
}

static void LoadDisconnectWindow()
{
	if (disconnectMenuLayout != nullptr)
		return;
	disconnectMenuLayout = TheWindowManager->winCreateLayout("Menus/DisconnectScreen.wnd");
	InitDisconnectWindow();
}

//------------------------------------------------------
/** Show the waiting strip */
//------------------------------------------------------
void ShowDisconnectWindow()
{
	LoadDisconnectWindow();
	SetDisconnectWindowText(UnicodeString::TheEmptyString);
	LayoutDisconnectStrip();
	disconnectMenuLayout->hide(FALSE);
	stripMouseWasDown = TRUE;	// a button held since before does not count as a click
	if (buttonQuitWindow != nullptr)
		buttonQuitWindow->winEnable(TRUE);
	disconnectMenuLayout->bringForward();
}

void SetDisconnectWindowText(const UnicodeString &text)
{
	if (stripTextWindow == nullptr || stripText.compare(text) == 0)
		return;
	stripText = text;
	GadgetStaticTextSetText(stripTextWindow, text);
}

// TheSuperHackers @feature DarBaala 27/12/2026 A repair holds the game loop, so the Quit button gets no messages there. A press that
// begins on the button of the visible strip, with the game in front, counts as its click.
Bool IsDisconnectQuitClicked()
{
	extern HWND ApplicationHWnd;
	if (TheGlobalData->m_headless || buttonQuitWindow == nullptr || ApplicationHWnd == nullptr)
		return FALSE;
	const Bool down = (GetAsyncKeyState(GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON) & 0x8000) != 0;
	const Bool pressed = down && !stripMouseWasDown;
	stripMouseWasDown = down;
	if (!pressed || GetForegroundWindow() != ApplicationHWnd)
		return FALSE;

	POINT p;
	RECT client;
	if (!GetCursorPos(&p) || !ScreenToClient(ApplicationHWnd, &p) || !GetClientRect(ApplicationHWnd, &client) || client.right <= 0 || client.bottom <= 0)
		return FALSE;
	const Int mouseX = p.x * TheDisplay->getWidth() / client.right;
	const Int mouseY = p.y * TheDisplay->getHeight() / client.bottom;
	Int x = 0, y = 0, width = 0, height = 0;
	buttonQuitWindow->winGetScreenPosition(&x, &y);
	buttonQuitWindow->winGetSize(&width, &height);
	return mouseX >= x && mouseX < x + width && mouseY >= y && mouseY < y + height;
}

//------------------------------------------------------
/** Hide the waiting strip */
//------------------------------------------------------
void HideDisconnectWindow()
{
	LoadDisconnectWindow();
	disconnectMenuLayout->hide(TRUE);
}

Int GetDisconnectWindowBottom()
{
	if (disconnectMenuLayout == nullptr || stripWindow == nullptr || stripWindow->winIsHidden())
		return 0;
	Int x = 0, y = 0, width = 0, height = 0;
	stripWindow->winGetScreenPosition(&x, &y);
	stripWindow->winGetSize(&width, &height);
	return y + height;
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
			if (control == buttonQuitWindow)
			{
				TheDisconnectMenu->quitGame();
				buttonQuitWindow->winEnable(FALSE);
			}

			break;

		}

		//---------------------------------------------------------------------------------------------
		default:
			return MSG_IGNORED;

	}

	return MSG_HANDLED;

}

