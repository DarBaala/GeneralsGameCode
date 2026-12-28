/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2026 TheSuperHackers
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

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameClient/MenuBack.h"

#include "Common/MatchLog.h"
#include "Common/NameKeyGenerator.h"
#include "GameClient/CampaignManager.h"
#include "GameClient/Display.h"
#include "GameClient/Gadget.h"
#include "GameClient/GadgetComboBox.h"
#include "GameClient/GadgetTextEntry.h"
#include "GameClient/GameWindow.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/GUICallbacks.h"
#include "GameClient/KeyDefs.h"
#include "GameClient/MenuStyle.h"
#include "GameClient/Shell.h"
#include "GameLogic/GameLogic.h"

namespace MenuBack
{

namespace
{

/// The answers of a message box that change nothing. A box with one button only has that one.
const char *const s_boxButtons[] =
{
	"MessageBox.wnd:ButtonCancel", "MessageBox.wnd:ButtonNo", "MessageBox.wnd:ButtonOk",
	"QuitMessageBox.wnd:ButtonCancel", "QuitMessageBox.wnd:ButtonNo", "QuitMessageBox.wnd:ButtonOk",
};
const char *const s_boxes[] = { "MessageBox.wnd:MessageBoxParent", "QuitMessageBox.wnd:MessageBoxParent" };

/// The buttons that lead one step back. What lies over another page comes first.
const char *const s_backButtons[] =
{
	"PopupReplay.wnd:ButtonBack",
	"PopupSaveLoad.wnd:ButtonOverwriteCancel", "PopupSaveLoad.wnd:ButtonLoadCancel", "PopupSaveLoad.wnd:ButtonSaveDescCancel",
	"PopupSaveLoad.wnd:ButtonDeleteCancel", "PopupSaveLoad.wnd:ButtonBack",
	"SaveLoad.wnd:ButtonOverwriteCancel", "SaveLoad.wnd:ButtonLoadCancel", "SaveLoad.wnd:ButtonSaveDescCancel",
	"SaveLoad.wnd:ButtonDeleteCancel", "SaveLoad.wnd:ButtonBack",
	"KeyboardOptionsMenu.wnd:ButtonBack", "OptionsMenu.wnd:ButtonBack",
	"SkirmishMapSelectMenu.wnd:ButtonBack", "LanMapSelectMenu.wnd:ButtonBack", "MapSelectMenu.wnd:ButtonBack",
	"SkirmishGameOptionsMenu.wnd:ButtonBack", "LanGameOptionsMenu.wnd:ButtonBack",
	"NetworkDirectConnect.wnd:ButtonBack", "LanLobbyMenu.wnd:ButtonBack",
	"ReplayMenu.wnd:ButtonBack", "ChallengeMenu.wnd:ButtonBack", "CreditsMenu:ButtonBackNMTEG", "ScoreScreen.wnd:ButtonOk",
};

Bool s_isDown = FALSE;	///< pressed in the menus: a release that belongs to a battle does nothing here

GameWindow *findShown(const char *name)
{
	GameWindow *window = TheWindowManager->winGetWindowFromId(nullptr, TheNameKeyGenerator->nameToKey(name));
	for (GameWindow *holder = window; holder != nullptr; holder = holder->winGetParent())
	{
		if (holder->winIsHidden())
			return nullptr;
	}
	return window;
}

/// The same message as after a click. A gray button does nothing.
void press(GameWindow *button)
{
	if (!BitIsSet(button->winGetStatus(), WIN_STATUS_ENABLED))
		return;
	MatchLog::event("ui: esc -> %s", TheNameKeyGenerator->keyToName((NameKeyType)button->winGetWindowId()).str());
	TheWindowManager->winSendSystemMsg(button->winGetOwner(), GBM_SELECTED, (WindowMsgData)button, 0);
}

/// A combo box with its list open.
GameWindow *findOpenList(GameWindow *window)
{
	for (; window != nullptr; window = window->winGetNext())
	{
		if (window->winIsHidden())
			continue;
		if (BitIsSet(window->winGetStyle(), GWS_COMBO_BOX))
		{
			GameWindow *list = GadgetComboBoxGetListBox(window);
			if (list != nullptr && !list->winIsHidden())
				return window;
			continue;
		}
		if (GameWindow *found = findOpenList(window->winGetChild()))
			return found;
	}
	return nullptr;
}

/// Somebody writes: the first Esc only leaves the field. The chat of the lobby has the focus without a click, there an empty field
/// does not count.
Bool leaveTextField()
{
	GameWindow *field = TheWindowManager->winGetFocus();
	if (field == nullptr || !BitIsSet(field->winGetStyle(), GWS_ENTRY_FIELD))
		return FALSE;
	const Bool isEmptyChat = field->winGetWindowId() == (Int)TheNameKeyGenerator->nameToKey("LanLobbyMenu.wnd:TextEntryChat")
		&& GadgetTextEntryGetText(field).isEmpty();
	TheWindowManager->winSetFocus(nullptr);
	return !isEmptyChat;
}

/// FALSE: a page that is not known here.
Bool goBack()
{
	for (Int i = 0; i < ARRAY_SIZE(s_boxes); ++i)
	{
		if (findShown(s_boxes[i]) == nullptr)
			continue;
		for (Int n = 0; n < ARRAY_SIZE(s_boxButtons); ++n)
		{
			if (GameWindow *button = findShown(s_boxButtons[n]))
			{
				press(button);
				return TRUE;
			}
		}
		return TRUE;	// it has to be waited for
	}
	if (GameWindow *combo = findOpenList(TheWindowManager->winGetWindowList()))
	{
		GadgetComboBoxHideList(combo);
		return TRUE;
	}
	if (leaveTextField())
		return TRUE;
	// The way to the next mission is only saved by the button that continues. An Esc too many after the film must not lose it.
	if (TheCampaignManager->isVictorious() && findShown("ScoreScreen.wnd:ButtonContinue") != nullptr)
		return TRUE;
	for (Int i = 0; i < ARRAY_SIZE(s_backButtons); ++i)
	{
		if (GameWindow *button = findShown(s_backButtons[i]))
		{
			press(button);
			return TRUE;
		}
	}
	return MainMenuGoBack();
}

}	// namespace

Bool handleEscape(UnsignedByte keyState)
{
	if (!MenuStyle::isActive() || TheWindowManager == nullptr || TheShell == nullptr || !TheShell->isShellActive() || TheDisplay->isMoviePlaying()
		|| (TheGameLogic->isInGame() && !TheGameLogic->isInShellGame()))
	{
		s_isDown = FALSE;
		return FALSE;
	}
	if (!BitIsSet(keyState, KEY_STATE_UP))
	{
		s_isDown = TRUE;
		return TRUE;
	}
	if (!s_isDown)
		return FALSE;
	s_isDown = FALSE;
	return goBack();
}

}	// namespace MenuBack
