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

// FILE: PopupSaveLoad.cpp /////////////////////////////////////////////////////////
//-----------------------------------------------------------------------------
//
//                       Electronic Arts Pacific.
//
//                       Confidential Information
//                Copyright (C) 2002 - All Rights Reserved
//
//-----------------------------------------------------------------------------
//
// Project:   RTS3
//
// File name: PopupSaveLoad.cpp
//
// Created:   Chris Brue, June 2002
//
// Desc:      the Save/Load window control
//
//-----------------------------------------------------------------------------
///////////////////////////////////////////////////////////////////////////////

// INCLUDES ///////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "Common/GameEngine.h"
#include "Common/GameState.h"
#include "Common/MessageStream.h"
#include "GameClient/CampaignManager.h"
#include "GameClient/GadgetListBox.h"
#include "GameClient/GadgetTextEntry.h"
#include "GameClient/GameText.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/GUICallbacks.h"
#include "GameClient/MessageBox.h"
#include "GameClient/SaveLoadFeedback.h"
#include "GameClient/Shell.h"
#include "GameLogic/GameLogic.h"
#include "GameClient/GameWindowTransitions.h"
#include "GameClient/MenuStyle.h"
#include "GameClient/MenuText.h"

// PRIVATE DATA ///////////////////////////////////////////////////////////////////////////////////
static NameKeyType buttonBackKey					= NAMEKEY_INVALID;
static NameKeyType buttonSaveKey					= NAMEKEY_INVALID;
static NameKeyType buttonLoadKey					= NAMEKEY_INVALID;
static NameKeyType buttonDeleteKey				= NAMEKEY_INVALID;
static NameKeyType listboxGamesKey				= NAMEKEY_INVALID;
static NameKeyType buttonOverwriteCancel	= NAMEKEY_INVALID;
static NameKeyType buttonOverwriteConfirm = NAMEKEY_INVALID;
static NameKeyType buttonLoadCancel				= NAMEKEY_INVALID;
static NameKeyType buttonLoadConfirm			= NAMEKEY_INVALID;
static NameKeyType buttonSaveDescCancel		= NAMEKEY_INVALID;
static NameKeyType buttonSaveDescConfirm	= NAMEKEY_INVALID;
static NameKeyType buttonDeleteConfirm		= NAMEKEY_INVALID;
static NameKeyType buttonDeleteCancel			= NAMEKEY_INVALID;

static GameWindow *buttonFrame = nullptr;
static GameWindow *overwriteConfirm = nullptr;
static GameWindow *loadConfirm = nullptr;
static GameWindow *saveDesc = nullptr;
static GameWindow *listboxGames = nullptr;
static GameWindow *editDesc = nullptr;
static GameWindow *deleteConfirm = nullptr;

static GameWindow *parent = nullptr;
static SaveLoadLayoutType currentLayoutType = SLLT_INVALID;
static Bool isPopup = FALSE;
static Int	initialGadgetDelay = 2;
static Bool justEntered = FALSE;
static Bool isShuttingDown = false;

// PUBLIC FUNCTIONS ///////////////////////////////////////////////////////////////////////////////
extern Bool DontShowMainMenu; //KRIS
extern Bool ReplayWasPressed;
extern void SetQuitMenuBehindSettings(Bool behind);

static AvailableGameInfo *getSelectedSaveFileInfo( GameWindow *window );

// TheSuperHackers @feature DarBaala 28/12/2026 The look of MenuStyle, the same page over the main menu and over a match. The windows
// of the layout files and their handlers stay, also the ones of the four questions.
static const Real SAVES_LEFT = 96.0f;
static const Real SAVES_WIDTH = 1128.0f;
static const Real SAVES_TOP = 176.0f;
static const Real SAVES_ROW = 44.0f;
static const Real SAVES_FOOTER = 132.0f;	///< from the lower edge
static const Real SAVES_BUTTON = 72.0f;
static const Real QUESTION_WIDTH = 760.0f;
static const Real QUESTION_PADDING = 44.0f;

static UnicodeString getSavesText(MenuText::Id id)
{
	return UnicodeString(MenuText::get(id));
}

static Real getSavesListHeight(const MenuStyle::Page &page)
{
	return floorf((page.height() - SAVES_FOOTER - 40.0f - SAVES_TOP) / SAVES_ROW) * SAVES_ROW;
}

static void paintSaves(GameWindow *, const MenuStyle::Page &)
{
	const MenuStyle::Page page(MenuStyle::PAGE_WIDTH);
	page.shade(0.955f);
	page.text(getSavesText(currentLayoutType == SLLT_LOAD_ONLY ? MenuText::LOAD_GAME : MenuText::ESC_SAVE), SAVES_LEFT, 52.0f, 1200.0f, 76.0f, 50.0f,
		MenuStyle::LIGHT, MenuStyle::WHITE);
	page.fill(SAVES_LEFT, SAVES_TOP, SAVES_WIDTH, getSavesListHeight(page), (Color)0x0DFFFFFF);
	if (GadgetListBoxGetNumEntries(listboxGames) == 0)
		page.text(getSavesText(MenuText::SAVES_NONE), SAVES_LEFT + 20.0f, SAVES_TOP, SAVES_WIDTH - 40.0f, SAVES_ROW + 16.0f, 23.0f, MenuStyle::REGULAR, MenuStyle::TEXT_DIM);
}

/// The name of the chosen save as it stands in the list.
static UnicodeString getChosenName()
{
	Int selected = -1;
	GadgetListBoxGetSelected(listboxGames, &selected);
	return selected >= 0 ? GadgetListBoxGetText(listboxGames, selected, 0) : UnicodeString();
}

/// Puts the buttons of a question under its text, so it is called before each picture. Looks like a message box.
static void paintQuestion(GameWindow *window, const MenuStyle::Page &page)
{
	UnicodeString text;
	MenuText::Id title = MenuText::SAVES_NEW;
	NameKeyType yes = buttonSaveDescConfirm, no = buttonSaveDescCancel;
	if (window == loadConfirm)
	{
		title = MenuText::SAVES_LOAD_ASK;
		text = getSavesText(MenuText::SAVES_LOAD_TEXT);
		yes = buttonLoadConfirm;
		no = buttonLoadCancel;
	}
	else if (window == overwriteConfirm)
	{
		title = MenuText::SAVES_REPLACE_ASK;
		text.format(MenuText::get(MenuText::SAVES_REPLACE_TEXT), getChosenName().str());
		yes = buttonOverwriteConfirm;
		no = buttonOverwriteCancel;
	}
	else if (window == deleteConfirm)
	{
		title = MenuText::SAVES_DELETE_ASK;
		text.format(MenuText::get(MenuText::SAVES_DELETE_TEXT), getChosenName().str());
		yes = buttonDeleteConfirm;
		no = buttonDeleteCancel;
	}
	const Real inner = QUESTION_WIDTH - 2.0f * QUESTION_PADDING;
	const Real textHeight = window == saveDesc ? 52.0f : page.paragraphHeight(text, inner, 23.0f, MenuStyle::REGULAR);
	const Real height = 94.0f + textHeight + 40.0f + 60.0f + QUESTION_PADDING;
	const Real left = (page.width() - QUESTION_WIDTH) * 0.5f;
	const Real top = (page.height() - height) * 0.45f;
	page.shade(0.6f);
	page.fill(left, top, QUESTION_WIDTH, height, MenuStyle::LIST_BACK);
	page.frame(left, top, QUESTION_WIDTH, height, 1.0f, MenuStyle::LINE);
	page.text(getSavesText(title), left + QUESTION_PADDING, top + 32.0f, inner, 46.0f, 31.0f, MenuStyle::SEMIBOLD, MenuStyle::WHITE);
	if (window == saveDesc)
		page.place(editDesc, left + QUESTION_PADDING, top + 94.0f, inner, 52.0f);
	else
		page.paragraph(text, left + QUESTION_PADDING, top + 94.0f, inner, 23.0f, MenuStyle::REGULAR, MenuStyle::TEXT);

	Real x = left + QUESTION_PADDING;
	const NameKeyType buttons[] = { yes, no };
	for (Int i = 0; i < ARRAY_SIZE(buttons); ++i)
	{
		GameWindow *button = TheWindowManager->winGetWindowFromId(window, buttons[i]);
		const Real width = max(150.0f, page.textWidth(MenuStyle::getLook(button)->title, 25.0f, MenuStyle::SEMIBOLD) + 76.0f);
		page.place(button, x, top + height - QUESTION_PADDING - 60.0f, width, 60.0f);
		x += width + 16.0f;
	}
}

static void openQuestionLook(GameWindow *window, NameKeyType yes, MenuText::Id yesTitle, NameKeyType no)
{
	if (window->winGetParent() != parent)
		window->winSetParent(parent);
	MenuStyle::hideAll(window);
	MenuStyle::Page::placeFullScreen(window);
	MenuStyle::dress(window, MenuStyle::PAGE).paint = paintQuestion;
	const NameKeyType keys[] = { yes, no };
	for (Int i = 0; i < ARRAY_SIZE(keys); ++i)
	{
		GameWindow *button = TheWindowManager->winGetWindowFromId(window, keys[i]);
		MenuStyle::Look &look = MenuStyle::dress(button, i == 0 ? MenuStyle::PRIMARY : MenuStyle::BUTTON);
		look.title = getSavesText(i == 0 ? yesTitle : MenuText::CANCEL);
		look.size = 25.0f;
		button->winHide(FALSE);
	}
	if (window == saveDesc)
	{
		MenuStyle::dress(editDesc, MenuStyle::ENTRY).hint = getSavesText(MenuText::SAVES_NAME);
		editDesc->winHide(FALSE);
	}
	paintQuestion(window, MenuStyle::Page());	// the buttons have their place before the first picture
	window->winHide(TRUE);
}

static GameWindow *showSavesControl(const MenuStyle::Page &page, NameKeyType key, Real x, Real y, Real width, Real height)
{
	GameWindow *control = TheWindowManager->winGetWindowFromId(parent, key);
	if (control->winGetParent() != parent)
	{
		control->winSetParent(parent);
		control->winSetOwner(parent);
	}
	page.place(control, x, y, width, height);
	control->winHide(FALSE);
	return control;
}

/// Before the list is filled.
static void openLook()
{
	if (!MenuStyle::isActive() || parent == nullptr)
		return;
	const MenuStyle::Page page(MenuStyle::PAGE_WIDTH);
	if (GameWindow *outer = parent->winGetParent())
	{
		MenuStyle::Page::placeFullScreen(outer);
		MenuStyle::dress(outer, MenuStyle::PAGE);
	}
	MenuStyle::hideAll(parent);
	MenuStyle::Page::placeFullScreen(parent);
	MenuStyle::dress(parent, MenuStyle::PAGE).paint = paintSaves;

	GameWindow *list = showSavesControl(page, listboxGamesKey, SAVES_LEFT, SAVES_TOP, SAVES_WIDTH, getSavesListHeight(page));
	MenuStyle::dress(list, MenuStyle::LIST).arrow = TRUE;
	MenuStyle::setRowHeight(list, SAVES_ROW);

	const Bool canSave = currentLayoutType != SLLT_LOAD_ONLY;
	const Real top = page.height() - SAVES_FOOTER;
	const Real right = SAVES_LEFT + SAVES_WIDTH;
	const Real main = 300.0f;
	struct Button { NameKeyType key; MenuText::Id title; MenuStyle::Kind kind; };
	const Button left[] = { { buttonBackKey, MenuText::BACK, MenuStyle::BUTTON }, { buttonDeleteKey, MenuText::SAVES_DELETE, MenuStyle::BUTTON } };
	Real x = SAVES_LEFT;
	for (Int i = 0; i < ARRAY_SIZE(left); ++i)
	{
		const Real width = page.textWidth(getSavesText(left[i].title), 26.0f, MenuStyle::REGULAR) + 76.0f;
		MenuStyle::dress(showSavesControl(page, left[i].key, x, top, width, SAVES_BUTTON), left[i].kind).title = getSavesText(left[i].title);
		x += width + 16.0f;
	}
	if (canSave)
	{
		MenuStyle::dress(showSavesControl(page, buttonSaveKey, right - main, top, main, SAVES_BUTTON), MenuStyle::PRIMARY).title = getSavesText(MenuText::SAVE);
		const Real width = page.textWidth(getSavesText(MenuText::SAVES_LOAD), 26.0f, MenuStyle::REGULAR) + 76.0f;
		MenuStyle::dress(showSavesControl(page, buttonLoadKey, right - main - 16.0f - width, top, width, SAVES_BUTTON), MenuStyle::BUTTON).title = getSavesText(MenuText::SAVES_LOAD);
	}
	else
		MenuStyle::dress(showSavesControl(page, buttonLoadKey, right - main, top, main, SAVES_BUTTON), MenuStyle::PRIMARY).title = getSavesText(MenuText::SAVES_LOAD);

	openQuestionLook(loadConfirm, buttonLoadConfirm, MenuText::SAVES_LOAD, buttonLoadCancel);
	openQuestionLook(overwriteConfirm, buttonOverwriteConfirm, MenuText::SAVES_REPLACE, buttonOverwriteCancel);
	openQuestionLook(deleteConfirm, buttonDeleteConfirm, MenuText::SAVES_DELETE, buttonDeleteCancel);
	openQuestionLook(saveDesc, buttonSaveDescConfirm, MenuText::SAVE, buttonSaveDescCancel);
}

static void fillSaves()
{
	TheGameState->populateSaveGameListbox( listboxGames, currentLayoutType );
	if (!MenuStyle::isActive())
		return;
	const Int count = GadgetListBoxGetNumEntries(listboxGames);
	for (Int row = 0; row < count; ++row)
	{
		void *info = GadgetListBoxGetItemData(listboxGames, row);
		for (Int column = 0; column < GadgetListBoxGetNumColumns(listboxGames); ++column)
		{
			const UnicodeString text = info == nullptr && column == 0 ? getSavesText(MenuText::SAVES_NEW) : GadgetListBoxGetText(listboxGames, row, column);
			if (!text.isEmpty())
				GadgetListBoxAddEntryText(listboxGames, text, info == nullptr ? MenuStyle::ACCENT : column == 0 ? MenuStyle::WHITE : MenuStyle::TEXT_DIM, row, column);
		}
		GadgetListBoxSetItemData(listboxGames, info, row);
	}
}
// ------------------------------------------------------------------------------------------------
/** Given the current layout and selection in the game listbox, update the main save/load
	* menu buttons to be enabled or disabled */
// ------------------------------------------------------------------------------------------------
static void updateMenuActions()
{

	// for loading only, disable the save button, otherwise enable it
	GameWindow *saveButton = TheWindowManager->winGetWindowFromId( nullptr, buttonSaveKey );
	DEBUG_ASSERTCRASH( saveButton, ("SaveLoadMenuInit: Unable to find save button") );
	if( currentLayoutType == SLLT_LOAD_ONLY )
		saveButton->winEnable( FALSE );
	else
		saveButton->winEnable( TRUE );

	// get the games listbox
	//GameWindow *listboxGames = TheWindowManager->winGetWindowFromId( nullptr, NAMEKEY( "PopupSaveLoad.wnd:ListboxGames" ) );

	// if something with a game file is selected we can use load and delete
	Int selected;
	GadgetListBoxGetSelected( listboxGames, &selected );
	AvailableGameInfo *selectedGameInfo;
	selectedGameInfo = (AvailableGameInfo *)GadgetListBoxGetItemData( listboxGames, selected );
	GameWindow *buttonLoad = TheWindowManager->winGetWindowFromId( nullptr, buttonLoadKey );
	buttonLoad->winEnable( selectedGameInfo != nullptr );
	GameWindow *buttonDelete = TheWindowManager->winGetWindowFromId( nullptr, buttonDeleteKey );
	buttonDelete->winEnable( selectedGameInfo != nullptr );

}

//-------------------------------------------------------------------------------------------------
/** Initialize the SaveLoad menu */
//-------------------------------------------------------------------------------------------------
void SaveLoadMenuInit( WindowLayout *layout, void *userData )
{

	// set default behavior for this menu
	currentLayoutType = SLLT_SAVE_AND_LOAD;
	isPopup = TRUE;
	// get layout type if present
	if( userData )
		currentLayoutType = *((SaveLoadLayoutType *)userData);

  // get ids for our children controls
	buttonBackKey					 = NAMEKEY( "PopupSaveLoad.wnd:ButtonBack" );
	buttonSaveKey					 = NAMEKEY( "PopupSaveLoad.wnd:ButtonSave" );
	buttonLoadKey					 = NAMEKEY( "PopupSaveLoad.wnd:ButtonLoad" );
	buttonDeleteKey        = NAMEKEY( "PopupSaveLoad.wnd:ButtonDelete" );
	listboxGamesKey				 = NAMEKEY( "PopupSaveLoad.wnd:ListboxGames" );
	buttonOverwriteCancel	 = NAMEKEY( "PopupSaveLoad.wnd:ButtonOverwriteCancel" );
	buttonOverwriteConfirm = NAMEKEY( "PopupSaveLoad.wnd:ButtonOverwriteConfirm" );
	buttonLoadCancel			 = NAMEKEY( "PopupSaveLoad.wnd:ButtonLoadCancel" );
	buttonLoadConfirm      = NAMEKEY( "PopupSaveLoad.wnd:ButtonLoadConfirm" );
	buttonSaveDescCancel   = NAMEKEY( "PopupSaveLoad.wnd:ButtonSaveDescCancel" );
	buttonSaveDescConfirm  = NAMEKEY( "PopupSaveLoad.wnd:ButtonSaveDescConfirm" );
	buttonDeleteConfirm		 = NAMEKEY( "PopupSaveLoad.wnd:ButtonDeleteConfirm" );
	buttonDeleteCancel		 = NAMEKEY( "PopupSaveLoad.wnd:ButtonDeleteCancel" );

	//set keyboard focus to main parent and set modal
	NameKeyType parentID = TheNameKeyGenerator->nameToKey("PopupSaveLoad.wnd:SaveLoadMenu");
	parent = TheWindowManager->winGetWindowFromId( nullptr, parentID );
	TheWindowManager->winSetFocus( parent );
	TheWindowManager->winSetModal( parent );

	// enable the menu action buttons
	buttonFrame = TheWindowManager->winGetWindowFromId( parent, NAMEKEY( "PopupSaveLoad.wnd:MenuButtonFrame" ) );
	buttonFrame->winEnable( TRUE );

	// get confirmation windows and hide
	overwriteConfirm = TheWindowManager->winGetWindowFromId( parent, NAMEKEY( "PopupSaveLoad.wnd:OverwriteConfirmParent" ) );
	overwriteConfirm->winHide( TRUE );
	loadConfirm = TheWindowManager->winGetWindowFromId( parent, NAMEKEY( "PopupSaveLoad.wnd:LoadConfirmParent" ) );
	loadConfirm->winHide( TRUE );
	saveDesc = TheWindowManager->winGetWindowFromId( parent, NAMEKEY( "PopupSaveLoad.wnd:SaveDescParent" ) );
	saveDesc->winHide( TRUE );
	deleteConfirm = TheWindowManager->winGetWindowFromId( parent, NAMEKEY( "PopupSaveLoad.wnd:DeleteConfirmParent" ) );
	editDesc = TheWindowManager->winGetWindowFromId( parent, NAMEKEY( "PopupSaveLoad.wnd:EntryDesc" ) );
	// get the listbox that will have the save games in it
	listboxGames = TheWindowManager->winGetWindowFromId( nullptr, listboxGamesKey );
	DEBUG_ASSERTCRASH( listboxGames != nullptr, ("SaveLoadMenuInit - Unable to find games listbox") );

	openLook();

	// populate the listbox with the save games on disk
	fillSaves();

	// update the availability of the menu buttons
	updateMenuActions();

	if (MenuStyle::isActive())
		SetQuitMenuBehindSettings(TRUE);

}

//-------------------------------------------------------------------------------------------------
/** Initialize the SaveLoad menu */
//-------------------------------------------------------------------------------------------------
void SaveLoadMenuFullScreenInit( WindowLayout *layout, void *userData )
{

	TheShell->showShellMap(TRUE);

	isPopup = FALSE;
	// set default behavior for this menu
	currentLayoutType = SLLT_LOAD_ONLY;

	// get layout type if present
	if( userData )
		currentLayoutType = *((SaveLoadLayoutType *)userData);

  // get ids for our children controls
	buttonBackKey					 = NAMEKEY( "SaveLoad.wnd:ButtonBack" );
	buttonSaveKey					 = NAMEKEY( "SaveLoad.wnd:ButtonSave" );
	buttonLoadKey					 = NAMEKEY( "SaveLoad.wnd:ButtonLoad" );
	buttonDeleteKey        = NAMEKEY( "SaveLoad.wnd:ButtonDelete" );
	listboxGamesKey				 = NAMEKEY( "SaveLoad.wnd:ListboxGames" );
	buttonOverwriteCancel	 = NAMEKEY( "SaveLoad.wnd:ButtonOverwriteCancel" );
	buttonOverwriteConfirm = NAMEKEY( "SaveLoad.wnd:ButtonOverwriteConfirm" );
	buttonLoadCancel			 = NAMEKEY( "SaveLoad.wnd:ButtonLoadCancel" );
	buttonLoadConfirm      = NAMEKEY( "SaveLoad.wnd:ButtonLoadConfirm" );
	buttonSaveDescCancel   = NAMEKEY( "SaveLoad.wnd:ButtonSaveDescCancel" );
	buttonSaveDescConfirm  = NAMEKEY( "SaveLoad.wnd:ButtonSaveDescConfirm" );
	buttonDeleteConfirm		 = NAMEKEY( "SaveLoad.wnd:ButtonDeleteConfirm" );
	buttonDeleteCancel		 = NAMEKEY( "SaveLoad.wnd:ButtonDeleteCancel" );

	//set keyboard focus to main parent and set modal
	NameKeyType parentID = TheNameKeyGenerator->nameToKey("SaveLoad.wnd:SaveLoadMenu");
	parent = TheWindowManager->winGetWindowFromId( nullptr, parentID );
	TheWindowManager->winSetFocus( parent );
//	TheWindowManager->winSetModal( parent );

	// enable the menu action buttons
	buttonFrame = TheWindowManager->winGetWindowFromId( parent, NAMEKEY( "SaveLoad.wnd:MenuButtonFrame" ) );
	buttonFrame->winEnable( TRUE );

	// get confirmation windows and hide
	overwriteConfirm = TheWindowManager->winGetWindowFromId( parent, NAMEKEY( "SaveLoad.wnd:OverwriteConfirmParent" ) );
	overwriteConfirm->winHide( TRUE );
	loadConfirm = TheWindowManager->winGetWindowFromId( parent, NAMEKEY( "SaveLoad.wnd:LoadConfirmParent" ) );
	loadConfirm->winHide( TRUE );
	saveDesc = TheWindowManager->winGetWindowFromId( parent, NAMEKEY( "SaveLoad.wnd:SaveDescParent" ) );
	saveDesc->winHide( TRUE );

	editDesc = TheWindowManager->winGetWindowFromId( parent, NAMEKEY( "SaveLoad.wnd:EntryDesc" ) );
	deleteConfirm = TheWindowManager->winGetWindowFromId( parent, NAMEKEY( "SaveLoad.wnd:DeleteConfirmParent" ) );
	// get the listbox that will have the save games in it
	listboxGames = TheWindowManager->winGetWindowFromId( nullptr, listboxGamesKey );
	DEBUG_ASSERTCRASH( listboxGames != nullptr, ("SaveLoadMenuInit - Unable to find games listbox") );

	openLook();

	// populate the listbox with the save games on disk
	fillSaves();

	// update the availability of the menu buttons
	updateMenuActions();

	layout->hide(FALSE);
	justEntered = !MenuStyle::isActive();
	initialGadgetDelay = 2;
	if(parent)
		parent->winHide(justEntered);
	isShuttingDown = false;
}

//-------------------------------------------------------------------------------------------------
/** SaveLoad menu shutdown method */
//-------------------------------------------------------------------------------------------------
void SaveLoadMenuShutdown( WindowLayout *layout, void *userData )
{

	Bool popImmediate = *(Bool *)userData;
	if( popImmediate || MenuStyle::isActive() )
	{

		layout->hide( TRUE );
		TheShell->shutdownComplete( layout );
		return;

	}

	// our shutdown is complete
	TheTransitionHandler->reverse("SaveLoadMenuFade");
	isShuttingDown = TRUE;
}

//-------------------------------------------------------------------------------------------------
/** SaveLoad menu update method */
//-------------------------------------------------------------------------------------------------
void SaveLoadMenuUpdate( WindowLayout *layout, void *userData )
{

	if(DontShowMainMenu && justEntered)
		justEntered = FALSE;
	if(ReplayWasPressed && justEntered)
	{
		justEntered = FALSE;
		ReplayWasPressed = FALSE;
	}
	if(justEntered)
	{
		if(initialGadgetDelay == 1)
		{
			TheTransitionHandler->remove("MainMenuDefaultMenuLogoFade");
			TheTransitionHandler->setGroup("SaveLoadMenuFade");
			initialGadgetDelay = 2;
			justEntered = FALSE;
		}
		else
			initialGadgetDelay--;
	}

	if(isShuttingDown && TheShell->isAnimFinished()&& TheTransitionHandler->isFinished())
		TheShell->shutdownComplete( layout );

}

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
WindowMsgHandledType SaveLoadMenuInput( GameWindow *window, UnsignedInt msg, WindowMsgData mData1, WindowMsgData mData2 )
{
	switch( msg )
	{

		// --------------------------------------------------------------------------------------------
		case GWM_CHAR:
		{
			UnsignedByte key = mData1;
			UnsignedByte state = mData2;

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
						// An open question is answered with Cancel first.
						GameWindow *const questions[] = { loadConfirm, overwriteConfirm, deleteConfirm, saveDesc };
						const NameKeyType cancels[] = { buttonLoadCancel, buttonOverwriteCancel, buttonDeleteCancel, buttonSaveDescCancel };
						for( Int i = 0; i < ARRAY_SIZE( questions ); ++i )
						{
							if( !questions[i]->winIsHidden() )
							{
								GameWindow *cancel = TheWindowManager->winGetWindowFromId( questions[i], cancels[i] );
								TheWindowManager->winSendSystemMsg( window, GBM_SELECTED, (WindowMsgData)cancel, cancels[i] );
								return MSG_HANDLED;
							}
						}

						GameWindow *button = TheWindowManager->winGetWindowFromId( parent, buttonBackKey );

						//Kris: Patch 1.01 - November 12, 2003
						//If you are in the game, then bring up the popup save menu, select a save game, click delete,
						//hit ESC (brings you back to menu), then hit save/load again, the delete confirmation is still up
						//and clicking on yes causes it to crash. So whenever we hit esc to leave this interface, kill
						//the confirmation, and re-enable the listbox and buttonFrame.
						deleteConfirm->winHide( TRUE );
						listboxGames->winEnable( TRUE );
						buttonFrame->winEnable( TRUE );

						TheWindowManager->winSendSystemMsg( window, GBM_SELECTED,
																								(WindowMsgData)button, buttonBackKey );

					}

					// don't let key fall through anywhere else
					return MSG_HANDLED;

				}

			}

		}

	}

	return MSG_IGNORED;
}

// ------------------------------------------------------------------------------------------------
/** Get the file info of the selected savegame file in the listbox */
// ------------------------------------------------------------------------------------------------
static AvailableGameInfo *getSelectedSaveFileInfo( GameWindow *window )
{

	// get the listbox
	//GameWindow *listboxGames = TheWindowManager->winGetWindowFromId( window, listboxGamesKey );
	DEBUG_ASSERTCRASH( listboxGames != nullptr, ("SaveLoadMenuInit - Unable to find games listbox") );

	// which item is selected
	Int selected;
	GadgetListBoxGetSelected( listboxGames, &selected );

	// get the item data of the selection
	AvailableGameInfo *selectedGameInfo;
	selectedGameInfo = (AvailableGameInfo *)GadgetListBoxGetItemData( listboxGames, selected );

	return selectedGameInfo;

}

// ---------------------------------------------------con------------------------------------------
// ------------------------------------------------------------------------------------------------				// close the save/load menu
static void doLoadGame()
{

	// get listbox of games
	//GameWindow *listboxGames = TheWindowManager->winGetWindowFromId( parent, NAMEKEY( "PopupSaveLoad.wnd:ListboxGames" ) );
	DEBUG_ASSERTCRASH( listboxGames, ("doLoadGame: Unable to find game listbox") );

	AsciiString filename;
	SaveCode result = SC_INVALID;
	{
		// get selected game info
		AvailableGameInfo *selectedGameInfo = getSelectedSaveFileInfo( listboxGames );
		DEBUG_ASSERTCRASH( selectedGameInfo, ("doLoadGame: No selected game info found") );

		// when loading a game we also close the quit/esc menu for the user when in-game
		if( TheShell->isShellActive() == FALSE )
		{
			destroyQuitMenu();
//		ToggleQuitMenu();
//		TheTransitionHandler->remove("QuitNoSave");
//		TheTransitionHandler->remove("QuitFull");
		}
		else
		{
			TheTransitionHandler->remove("MainMenuLoadReplayMenu");
			TheTransitionHandler->remove("MainMenuLoadReplayMenuBack");
			TheGameLogic->prepareNewGame( GAME_SINGLE_PLAYER, DIFFICULTY_NORMAL, 0 );
		}

		//
		// load game, note the *copy* of the selected game info is passed here because we will
		// loose these allocated user data pointers attached as listbox item data when the
		// engine resets
		//
		filename = selectedGameInfo->filename;
		result = TheGameState->loadGame( *selectedGameInfo );
	}

	presentLoadResult( result, filename );
	if (result != SC_OK)
	{
		if (TheGameLogic->isInGame())
			TheGameLogic->clearGameData( FALSE );
		TheGameEngine->reset();
		TheShell->showShell(TRUE);
	}

}

// ------------------------------------------------------------------------------------------------
/** Close the save/load menu */
// ------------------------------------------------------------------------------------------------
static void closeSaveMenu( GameWindow *window )
{

	if(isPopup)
	{
		SetQuitMenuBehindSettings(FALSE);
		WindowLayout *saveLoadMenuLayout = window->winGetLayout();
		if( saveLoadMenuLayout )
			saveLoadMenuLayout->hide( TRUE );
	}
	else
		TheShell->hideShell();

}

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
static void setEditDescription( GameWindow *editControl )
{
	UnicodeString defaultDesc;
	Campaign *campaign = TheCampaignManager->getCurrentCampaign();

	//
	// if we have a campaign we will use a default description that describes the
	// location and map in the campaign nicely, otherwise we will default to just
	// the map name (which is really only used in debug)
	//
	if( campaign )
		defaultDesc.format( L"%s %d",
												TheGameText->fetch( campaign->m_campaignNameLabel ).str(),
												TheCampaignManager->getCurrentMissionNumber() + 1 );
	else
	{
		defaultDesc.format( L"%S", getFileName( TheGlobalData->m_mapName.str() ) );

		//Keep the extension out of the descriptive name.
		if( (defaultDesc.getLength() >= 4)  &&  (defaultDesc.getCharAt(defaultDesc.getLength()-4) == '.') )
		{
			defaultDesc.truncateBy(4);
		}

	}

	// set into edit control
	GadgetTextEntrySetText( editControl, defaultDesc );

}

//----------------------------------------------------------------------------------------------
static void processLoadButtonPress(GameWindow *window)
{
	// get the filename of the selected savegame in the listbox
	AvailableGameInfo *selectedGameInfo = getSelectedSaveFileInfo( window );
	if( selectedGameInfo && TheGameState->isSaveOfOldContraRules( selectedGameInfo->filename ) )
	{
		// The list and a running match stay as they are.
		MessageBoxOk( getSavesText( MenuText::SAVES_OLD_CONTRA ), getSavesText( MenuText::SAVES_OLD_CONTRA_TEXT ), nullptr );
	}
	else if( selectedGameInfo )
	{

		//
		// if we're in the shell we do not need a confirmation dialog that states we will
		// lose the current loaded game data cause we're not in a game
		//
		if( TheShell->isShellActive() == TRUE )
		{

			// just close the menu and do the load game logic
			closeSaveMenu( window );
			doLoadGame();

		}
		else
		{

			//GameWindow *buttonFrame  = TheWindowManager->winGetWindowFromId( parent, NAMEKEY( "PopupSaveLoad.wnd:MenuButtonFrame" ) );
			//GameWindow *listboxGames = TheWindowManager->winGetWindowFromId( parent, NAMEKEY( "PopupSaveLoad.wnd:ListboxGames" ) );
			//GameWindow *loadConfirm  = TheWindowManager->winGetWindowFromId( parent, NAMEKEY( "PopupSaveLoad.wnd:LoadConfirmParent" ) );

			// disable listbox and buttons
			listboxGames->winEnable( FALSE );
			buttonFrame->winEnable( FALSE );

			// show the load confirm dialog
			loadConfirm->winHide( FALSE );

		}

	}
}

//-------------------------------------------------------------------------------------------------
/** SaveLoad menu system callback */
//-------------------------------------------------------------------------------------------------
WindowMsgHandledType SaveLoadMenuSystem( GameWindow *window, UnsignedInt msg,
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

    //----------------------------------------------------------------------------------------------
    case GWM_INPUT_FOCUS:
		{

			// if we're givin the opportunity to take the keyboard focus we must say we want it
			if( mData1 == TRUE )
				*(Bool *)mData2 = TRUE;

			break;

		}

    //----------------------------------------------------------------------------------------------
		case GLM_DOUBLE_CLICKED:
			{
				GameWindow *control = (GameWindow *)mData1;
				GameWindow *listboxGames = TheWindowManager->winGetWindowFromId( window, listboxGamesKey );
				DEBUG_ASSERTCRASH( listboxGames != nullptr, ("SaveLoadMenuInit - Unable to find games listbox") );

				if (listboxGames != nullptr) {
					int rowSelected = mData2;
					GadgetListBoxSetSelected(listboxGames, rowSelected);

					if (control == listboxGames)
					{
						processLoadButtonPress(window);
					}
				}
				break;
			}

		// --------------------------------------------------------------------------------------------
		case GLM_SELECTED:
		{
			GameWindow *control = (GameWindow *)mData1;

			GameWindow *listboxGames = TheWindowManager->winGetWindowFromId( window, listboxGamesKey );
			DEBUG_ASSERTCRASH( listboxGames != nullptr, ("SaveLoadMenuInit - Unable to find games listbox") );

			//
			// handle games listbox, when certain items are selected in the listbox only some
			// commands are available
			//
			if( control == listboxGames )
				updateMenuActions();

			break;

		}

    //---------------------------------------------------------------------------------------------
		case GBM_SELECTED:
		{
			GameWindow *control = (GameWindow *)mData1;
			Int controlID = control->winGetWindowId();

      if( controlID == buttonLoadKey )
      {
				processLoadButtonPress(window);
      }
      else if( controlID == buttonSaveKey )
      {

				// sanity
				DEBUG_ASSERTCRASH( currentLayoutType == SLLT_SAVE_AND_LOAD ||
													 currentLayoutType == SLLT_SAVE_ONLY,
													 ("SaveLoadMenuSystem - layout type '%d' does not allow saving",
													 currentLayoutType) );

				// get save file info
				AvailableGameInfo *selectedGameInfo = getSelectedSaveFileInfo( window );

				// if there is no file info, this is a new game
				if( selectedGameInfo == nullptr )
				{

					// show the save description window
					//GameWindow *saveDesc = TheWindowManager->winGetWindowFromId( parent, NAMEKEY( "PopupSaveLoad.wnd:SaveDescParent" ) );
					saveDesc->winHide( FALSE );

					// set the description text entry field to default value
					//GameWindow *editDesc = TheWindowManager->winGetWindowFromId( saveDesc, NAMEKEY( "PopupSaveLoad.wnd:EntryDesc" ) );
					setEditDescription( editDesc );

					// disable the listbox of games
					//GameWindow *listboxGames = TheWindowManager->winGetWindowFromId( parent, NAMEKEY( "PopupSaveLoad.wnd:ListboxGames" ) );
					listboxGames->winEnable( FALSE );

					// disable the frame window of buttons for the main save/load menu
					//GameWindow *buttonFrame  = TheWindowManager->winGetWindowFromId( parent, NAMEKEY( "PopupSaveLoad.wnd:MenuButtonFrame" ) );
					//buttonFrame->winEnable( FALSE );

					TheWindowManager->winSetFocus(editDesc);

				}
				else
				{

					// disable listbox of games
					//GameWindow *listboxGames = TheWindowManager->winGetWindowFromId( parent, NAMEKEY( "PopupSaveLoad.wnd:ListboxGames" ) );
					listboxGames->winEnable( FALSE );

					// disable and therefore lock out main save/load menu buttons
					//GameWindow *buttonFrame  = TheWindowManager->winGetWindowFromId( parent, NAMEKEY( "PopupSaveLoad.wnd:MenuButtonFrame" ) );
					buttonFrame->winEnable( FALSE );

					// show the save save confirm
					//GameWindow *overwriteConfirm  = TheWindowManager->winGetWindowFromId( parent, NAMEKEY( "PopupSaveLoad.wnd:OverwriteConfirmParent" ) );
					overwriteConfirm->winHide( FALSE );

				}

      }
			else if( controlID == buttonDeleteKey )
			{

				// which item is selected in the game listbox
				//GameWindow *listboxGames = TheWindowManager->winGetWindowFromId( parent, NAMEKEY( "PopupSaveLoad.wnd:ListboxGames" ) );
				Int selected;
				GadgetListBoxGetSelected( listboxGames, &selected );
				AvailableGameInfo *selectedGameInfo;
				selectedGameInfo = (AvailableGameInfo *)GadgetListBoxGetItemData( listboxGames, selected );

				// delete file
				if( selectedGameInfo )
				{

					// disable games listbox
					listboxGames->winEnable( FALSE );

					// disable menu buttons
					//GameWindow *buttonFrame = TheWindowManager->winGetWindowFromId( parent, NAMEKEY( "PopupSaveLoad.wnd:MenuButtonFrame" ) );
					buttonFrame->winEnable( FALSE );

					// unhide confirmation dialog
					//GameWindow *deleteConfirm = TheWindowManager->winGetWindowFromId( parent, NAMEKEY( "PopupSaveLoad.wnd:DeleteConfirmParent" ) );
					deleteConfirm->winHide( FALSE );

				}

			}
			else if( controlID == buttonBackKey )
			{
				if(isPopup)
				{
					// close the save/load menu
					closeSaveMenu( window );
				}
				else
				{
					TheShell->pop();
				}

			}
			else if( controlID == buttonDeleteConfirm || controlID == buttonDeleteCancel )
			{
				//GameWindow *listboxGames = TheWindowManager->winGetWindowFromId( parent, NAMEKEY( "PopupSaveLoad.wnd:ListboxGames" ) );

				// delete if confirm
				if( controlID == buttonDeleteConfirm )
				{

					// which item is selected in the game listbox
					Int selected;
					GadgetListBoxGetSelected( listboxGames, &selected );
					AvailableGameInfo *selectedGameInfo;
					selectedGameInfo = (AvailableGameInfo *)GadgetListBoxGetItemData( listboxGames, selected );

					// construct path to filename
					AsciiString filepath = TheGameState->getFilePathInSaveDirectory(selectedGameInfo->filename);

					// delete the file
					DeleteFile( filepath.str() );

					// repopulate the listbox
					fillSaves();

				}

				// hide the confirm dialog
				//GameWindow *deleteConfirm = TheWindowManager->winGetWindowFromId( parent, NAMEKEY( "PopupSaveLoad.wnd:DeleteConfirmParent" ) );
				deleteConfirm->winHide( TRUE );

				// enable listbox of games
				listboxGames->winEnable( TRUE );

				// enable menu actions pane
				//GameWindow *buttonFrame = TheWindowManager->winGetWindowFromId( parent, NAMEKEY( "PopupSaveLoad.wnd:MenuButtonFrame" ) );
				buttonFrame->winEnable( TRUE );
				updateMenuActions();

			}
			else if( controlID == buttonOverwriteCancel || controlID == buttonOverwriteConfirm )
			{
				//GameWindow *listboxGames = TheWindowManager->winGetWindowFromId( parent, NAMEKEY( "PopupSaveLoad.wnd:ListboxGames" ) );

				// hide save confirm dialog
				//GameWindow *overwriteConfirm  = TheWindowManager->winGetWindowFromId( parent, NAMEKEY( "PopupSaveLoad.wnd:OverwriteConfirmParent" ) );
				overwriteConfirm->winHide( TRUE );

				// if saving, do the save for the selected listbox item
				if( controlID == buttonOverwriteConfirm )
				{

					// show the save description window
//					GameWindow *saveDesc = TheWindowManager->winGetWindowFromId( parent, NAMEKEY( "PopupSaveLoad.wnd:SaveDescParent" ) );
//					saveDesc->winHide( FALSE );

					// get save game info for the currently selected game in the listbox
					Int selected;
					GadgetListBoxGetSelected( listboxGames, &selected );

					// get the item data of the selection
					AvailableGameInfo *selectedGameInfo;
					selectedGameInfo = (AvailableGameInfo *)GadgetListBoxGetItemData( listboxGames, selected );
					DEBUG_ASSERTCRASH( selectedGameInfo, ("SaveLoadMenuSystem: Internal error, listbox entry to overwrite game has no item data set into listbox element") );

					// enable the listbox of games
					//GameWindow *listboxGames = TheWindowManager->winGetWindowFromId( parent, NAMEKEY( "PopupSaveLoad.wnd:ListboxGames" ) );
					listboxGames->winEnable( TRUE );

					// enable the frame window of buttons for the main save/load menu
					//GameWindow *buttonFrame  = TheWindowManager->winGetWindowFromId( parent, NAMEKEY( "PopupSaveLoad.wnd:MenuButtonFrame" ) );
					buttonFrame->winEnable( TRUE );
					updateMenuActions();

					// close save menu
					closeSaveMenu( window );

					//
					// given the context of this menu figure out which type of save game we're actually
					// saving right now.  As it turns out, when this menu is used in the save only
					// mode it means that the save is a mission save between maps because you can only
					// save the game between maps and can of course not load one
					//
					SaveFileType fileType;
					if( currentLayoutType == SLLT_SAVE_AND_LOAD )
						fileType = SAVE_FILE_TYPE_NORMAL;
					else
						fileType = SAVE_FILE_TYPE_MISSION;

					// save the game
					AsciiString filename;
					filename = selectedGameInfo->filename;
					presentSaveResult( TheGameState->saveGame( filename, selectedGameInfo->saveGameInfo.description, fileType ) );

/*
					// set the description text entry field to default value
					GameWindow *editDesc = TheWindowManager->winGetWindowFromId( saveDesc, NAMEKEY( "PopupSaveLoad.wnd:EntryDesc" ) );
					setEditDescription( editDesc );
*/
				}
				else if( controlID == buttonOverwriteCancel )
				{
					//GameWindow *buttonFrame  = TheWindowManager->winGetWindowFromId( parent, NAMEKEY( "PopupSaveLoad.wnd:MenuButtonFrame" ) );

					// enable buttons and list box on main parent
					buttonFrame->winEnable( TRUE );
					updateMenuActions();
					listboxGames->winEnable( TRUE );

				}

			}
			else if( controlID == buttonSaveDescConfirm )
			{

				// get description window
				//GameWindow *saveDesc = TheWindowManager->winGetWindowFromId( parent, NAMEKEY( "PopupSaveLoad.wnd:SaveDescParent" ) );

				// get description text
				//GameWindow *entryDesc = TheWindowManager->winGetWindowFromId( saveDesc, NAMEKEY( "PopupSaveLoad.wnd:EntryDesc" ) );
				UnicodeString desc = GadgetTextEntryGetText( editDesc );

				// hide desc window
				saveDesc->winHide( TRUE );

				// enable the listbox of games
				//GameWindow *listboxGames = TheWindowManager->winGetWindowFromId( parent, NAMEKEY( "PopupSaveLoad.wnd:ListboxGames" ) );
				listboxGames->winEnable( TRUE );

				// enable the frame window of buttons for the main save/load menu
				//GameWindow *buttonFrame  = TheWindowManager->winGetWindowFromId( parent, NAMEKEY( "PopupSaveLoad.wnd:MenuButtonFrame" ) );
				buttonFrame->winEnable( TRUE );
				updateMenuActions();

				// close save menu
				closeSaveMenu( window );

				// get save filename
				AvailableGameInfo *selectedGameInfo = getSelectedSaveFileInfo( listboxGames );

				//
				// given the context of this menu figure out which type of save game we're actually
				// saving right now.  As it turns out, when this menu is used in the save only
				// mode it means that the save is a mission save between maps because you can only
				// save the game between maps and can of course not load one
				//
				SaveFileType fileType;
				if( currentLayoutType == SLLT_SAVE_AND_LOAD )
					fileType = SAVE_FILE_TYPE_NORMAL;
				else
					fileType = SAVE_FILE_TYPE_MISSION;

				// save the game
				AsciiString filename;
				if( selectedGameInfo )
					filename = selectedGameInfo->filename;
				presentSaveResult( TheGameState->saveGame( filename, desc, fileType ) );

			}
			else if( controlID == buttonSaveDescCancel )
			{

				// hide the desc window
				//GameWindow *saveDesc = TheWindowManager->winGetWindowFromId( parent, NAMEKEY( "PopupSaveLoad.wnd:SaveDescParent" ) );
				saveDesc->winHide( TRUE );

				// enable the listbox of games
				//GameWindow *listboxGames = TheWindowManager->winGetWindowFromId( parent, NAMEKEY( "PopupSaveLoad.wnd:ListboxGames" ) );
				listboxGames->winEnable( TRUE );

				// enable the frame window of buttons for the main save/load menu
				//GameWindow *buttonFrame  = TheWindowManager->winGetWindowFromId( parent, NAMEKEY( "PopupSaveLoad.wnd:MenuButtonFrame" ) );
				buttonFrame->winEnable( TRUE );
				updateMenuActions();

			}
			else if( controlID == buttonLoadConfirm || controlID == buttonLoadCancel )
			{

				// hide confirm dialog
				//GameWindow *loadConfirm  = TheWindowManager->winGetWindowFromId( parent, NAMEKEY( "PopupSaveLoad.wnd:LoadConfirmParent" ) );
				loadConfirm->winHide( TRUE );

				// enable the listbox of games again
				//GameWindow *listboxGames = TheWindowManager->winGetWindowFromId( parent, NAMEKEY( "PopupSaveLoad.wnd:ListboxGames" ) );
				listboxGames->winEnable( TRUE );

				// enable the main save/load menu button controls
				//GameWindow *buttonFrame  = TheWindowManager->winGetWindowFromId( parent, NAMEKEY( "PopupSaveLoad.wnd:MenuButtonFrame" ) );
				buttonFrame->winEnable( TRUE );
				updateMenuActions();

				// do the load game
				if( controlID == buttonLoadConfirm )
				{
					closeSaveMenu( window );
					doLoadGame();
				}

			}

			break;

		}

		default:
			return MSG_IGNORED;

	}

	return MSG_HANDLED;

}
