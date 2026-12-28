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

// FILE: ReplayMenu.cpp /////////////////////////////////////////////////////////////////////
// Author: Chris The masta Huybregts, December 2001
// Description: Replay Menus
///////////////////////////////////////////////////////////////////////////////////////////////////

// INCLUDES ///////////////////////////////////////////////////////////////////////////////////////
#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine


#include "Common/FileSystem.h"
#include "Common/GameEngine.h"
#include "Common/GameState.h"
#include "Common/Recorder.h"
#include "Common/version.h"
#include "GameClient/WindowLayout.h"
#include "GameClient/Gadget.h"
#include "GameClient/GadgetListBox.h"
#include "GameClient/Shell.h"
#include "GameClient/KeyDefs.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/MenuStyle.h"
#include "GameClient/MenuText.h"
#include "GameClient/MessageBox.h"
#include "GameClient/MapUtil.h"
#include "GameClient/Mouse.h"
#include "GameClient/GameText.h"
#include "GameClient/GameWindowTransitions.h"

typedef UnicodeString ReplayName;
typedef UnicodeString TooltipString;
typedef std::map<ReplayName, TooltipString> ReplayTooltipMap;

static ReplayTooltipMap replayTooltipCache;

// The lines of the list in the look of MenuStyle.
struct ReplayEntry
{
	AsciiString file;
	UnicodeString name, date, map, players, length, tooltip;
	ULONGLONG time;
	Bool isLast, hasMap, isSameVersion;

	Bool operator<(const ReplayEntry &other) const
	{
		return time != other.time ? time > other.time : isLast && !other.isLast;
	}
};
static std::vector<ReplayEntry> s_replays;	///< the lines of the list
static Int s_copiedReplay = -1;							///< the line that was copied last, until another one is chosen

// window ids -------------------------------------------------------------------------------------
static NameKeyType parentReplayMenuID = NAMEKEY_INVALID;
static NameKeyType buttonLoadID = NAMEKEY_INVALID;
static NameKeyType buttonBackID = NAMEKEY_INVALID;
static NameKeyType listboxReplayFilesID = NAMEKEY_INVALID;
static NameKeyType buttonDeleteID = NAMEKEY_INVALID;
static NameKeyType buttonCopyID = NAMEKEY_INVALID;

static Bool isShuttingDown = false;

// window pointers --------------------------------------------------------------------------------
static GameWindow *parentReplayMenu = nullptr;
static GameWindow *buttonLoad = nullptr;
static GameWindow *buttonBack = nullptr;
static GameWindow *listboxReplayFiles = nullptr;
static GameWindow *buttonDelete = nullptr;
static GameWindow *buttonCopy = nullptr;
static Int	initialGadgetDelay = 2;
static Bool justEntered = FALSE;


#if defined(RTS_DEBUG)
static GameWindow *buttonAnalyzeReplay = nullptr;
#endif

void deleteReplay();
void copyReplay();
static Bool callCopy = FALSE;
static Bool callDelete = FALSE;
void deleteReplayFlag() { callDelete = TRUE;}
void copyReplayFlag() { callCopy = TRUE;}

UnicodeString GetReplayFilenameFromListbox(GameWindow *listbox, Int index)
{
	UnicodeString fname = GadgetListBoxGetText(listbox, index);

	if (fname == TheGameText->fetch("GUI:LastReplay"))
	{
		fname.translate(TheRecorder->getLastReplayFileName());
	}

	UnicodeString ext;
	ext.translate(TheRecorder->getReplayExtention());
	fname.concat(ext);

	return fname;
}

//-------------------------------------------------------------------------------------------------

static Bool readReplayMapInfo(const AsciiString& filename, RecorderClass::ReplayHeader &header, ReplayGameInfo &info, const MapMetaData *&mapData)
{
	if (TheRecorder != nullptr && TheRecorder->readReplayHeader(header, filename, FALSE))
	{
		if (ParseAsciiStringToGameInfo(&info, header.gameOptions))
		{
			if (TheMapCache != nullptr)
				mapData = TheMapCache->findMap(info.getMap());
			else
				mapData = nullptr;

			return true;
		}
	}
	return false;
}

//-------------------------------------------------------------------------------------------------

static void removeReplayExtension(UnicodeString& replayName)
{
	const Int extensionLength = TheRecorder->getReplayExtention().getLength();
	replayName.truncateBy(extensionLength);
}

//-------------------------------------------------------------------------------------------------

static UnicodeString createReplayName(const AsciiString& filename)
{
	AsciiString lastReplayFName = TheRecorder->getLastReplayFileName();
	lastReplayFName.concat(TheRecorder->getReplayExtention());
	UnicodeString replayName;

	if (lastReplayFName.compareNoCase(filename) == 0)
	{
		replayName = TheGameText->fetch("GUI:LastReplay");
	}
	else
	{
		replayName.translate(filename);
		removeReplayExtension(replayName);
	}
	return replayName;
}

//-------------------------------------------------------------------------------------------------

static UnicodeString createMapName(const AsciiString& filename, const ReplayGameInfo& info, const MapMetaData *mapData)
{
	UnicodeString mapName;
	if (!mapData)
	{
		// TheSuperHackers @bugfix helmutbuhler 08/03/2025 Just use the filename.
		// Displaying a long map path string would break the map list gui.
		mapName.translate(getFileName(info.getMap().str()));
	}
	else
	{
		mapName = mapData->m_displayName;
	}
	return mapName;
}

//-------------------------------------------------------------------------------------------------
// TheSuperHackers @feature Stubbjax 21/10/2025 Show extra info tooltip when hovering over a replay.

static void showReplayTooltip(GameWindow* window, WinInstanceData* instData, UnsignedInt mouse)
{
	Int x, y, row, col;
	x = LOLONGTOSHORT(mouse);
	y = HILONGTOSHORT(mouse);

	GadgetListBoxGetEntryBasedOnXY(window, x, y, row, col);

	if (row == -1 || col == -1)
	{
		TheMouse->setCursorTooltip(UnicodeString::TheEmptyString);
		return;
	}

	if (MenuStyle::isActive())
	{
		TheMouse->setCursorTooltip(row < (Int)s_replays.size() ? s_replays[row].tooltip : UnicodeString::TheEmptyString, -1, nullptr, 1.5f);
		return;
	}

	UnicodeString replayFileName = GetReplayFilenameFromListbox(window, row);

	ReplayTooltipMap::const_iterator it = replayTooltipCache.find(replayFileName);
	if (it != replayTooltipCache.end())
		TheMouse->setCursorTooltip(it->second, -1, nullptr, 1.5f);
	else
		TheMouse->setCursorTooltip(UnicodeString::TheEmptyString);
}

static UnicodeString buildReplayTooltip(RecorderClass::ReplayHeader header, ReplayGameInfo info)
{
	UnicodeString tooltipStr;

	if (header.endTime < header.startTime)
		header.startTime = header.endTime;

	time_t totalSeconds = header.endTime - header.startTime;
	UnsignedInt hours = totalSeconds / 3600;
	UnsignedInt mins = (totalSeconds % 3600) / 60;
	UnsignedInt secs = totalSeconds % 60;
	Real fps = totalSeconds > 0 ? header.frameCount / totalSeconds : 0;
	tooltipStr.format(L"%02u:%02u:%02u (%g fps)", hours, mins, secs, fps);

	if (header.localPlayerIndex >= 0)
	{
		// MP game
		for (Int i = 0; i < MAX_SLOTS; ++i)
		{
			const GameSlot* slot = info.getConstSlot(i);
			if (slot && slot->isHuman())
			{
				tooltipStr.concat(L"\n");
				tooltipStr.concat(info.getConstSlot(i)->getName());
			}
		}
	}

	return tooltipStr;
}

//-------------------------------------------------------------------------------------------------
/** Populate the listbox with the names of the available replay files */
//-------------------------------------------------------------------------------------------------
void PopulateReplayFileListbox(GameWindow *listbox)
{
	replayTooltipCache.clear();

	if (!TheMapCache)
		return;

	GadgetListBoxReset(listbox);
	const Int listboxLength = GadgetListBoxGetListLength(listbox);
	const Int columns = GadgetListBoxGetNumColumns(listbox);

	// TheSuperHackers @tweak xezon 08/06/2025 Now shows missing maps in red color.
	enum {
		COLOR_SP = 0,
		COLOR_SP_CRC_MISMATCH,
		COLOR_MP,
		COLOR_MP_CRC_MISMATCH,
		COLOR_MISSING_MAP,
		COLOR_MISSING_MAP_CRC_MISMATCH,
		COLOR_MAX
	};
	Color colors[] = {
		GameMakeColor( 255, 255, 255, 255 ),
		GameMakeColor( 128, 128, 128, 255 ),
		GameMakeColor( 255, 255, 255, 255 ),
		GameMakeColor( 128, 128, 128, 255 ),
		GameMakeColor( 243,  24,  24, 255 ),
		GameMakeColor( 128,  32,  32, 255 )
	};
	static_assert(ARRAY_SIZE(colors) == COLOR_MAX, "Mismatch between colors array size and COLOR_MAX");

	AsciiString asciistr;
	AsciiString asciisearch;
	asciisearch = "*";
	asciisearch.concat(TheRecorder->getReplayExtention());

	FilenameList replayFilenames;
	FilenameListIter it;

	TheFileSystem->getFileListInDirectory(TheRecorder->getReplayDir(), asciisearch, replayFilenames, FALSE);

	TheMapCache->updateCache();

	for (it = replayFilenames.begin(); it != replayFilenames.end(); ++it)
	{
		// just want the filename
		asciistr.set(getFileName((*it).str()));

		RecorderClass::ReplayHeader header;
		ReplayGameInfo info;
		const MapMetaData *mapData;

		if (readReplayMapInfo(asciistr, header, info, mapData))
		{
			// columns are: name, date, version, map, extra

			// name
			UnicodeString replayNameToShow = createReplayName(asciistr);

			// TheSuperHackers @tweak Caball009 07/02/2026 Display both time and date instead of only time.
			const UnicodeString displayTimeBuffer = getUnicodeTimeBuffer(header.timeVal);
			const UnicodeString displayDateBuffer = getUnicodeDateBuffer(header.timeVal);

			// version (no-op)

			// map
			UnicodeString mapStr = createMapName(asciistr, info, mapData);

			// tooltip
			UnicodeString tooltipStr = buildReplayTooltip(header, info);

			UnicodeString key;
			key.translate(asciistr);
			replayTooltipCache[key] = tooltipStr;

			// pick a color
			Color color;
			Color mapColor;

			const Bool hasMap = mapData != nullptr;

			const Bool isCrcCompatible = RecorderClass::replayMatchesGameVersion(header);

			if (isCrcCompatible)
			{
				if (header.localPlayerIndex >= 0)
				{
					// MP
					color = colors[COLOR_MP];
				}
				else
				{
					// SP
					color = colors[COLOR_SP];
				}

				if (hasMap)
					mapColor = color;
				else
					mapColor = colors[COLOR_MISSING_MAP];
			}
			else
			{
				if (header.localPlayerIndex >= 0)
				{
					// MP
					color = colors[COLOR_MP_CRC_MISMATCH];
				}
				else
				{
					// SP
					color = colors[COLOR_SP_CRC_MISMATCH];
				}

				if (hasMap)
					mapColor = color;
				else
					mapColor = colors[COLOR_MISSING_MAP_CRC_MISMATCH];
			}

			const Int insertionIndex = GadgetListBoxAddEntryText(listbox, replayNameToShow, color, -1, 0);
			DEBUG_ASSERTCRASH(insertionIndex >= 0, ("Expects valid index"));

			// TheSuperHackers @info Caball009 09/02/2026 Original replay menu has 4 columns; the code now supports a future 5-column layout.
			// If there aren't two columns for time and date, concatenate them for a single column.
			if (columns == 4)
			{
				UnicodeString displayDateTimeBuffer;
				displayDateTimeBuffer.format(L"%s %s", displayTimeBuffer.str(), displayDateBuffer.str());

				GadgetListBoxAddEntryText(listbox, displayDateTimeBuffer, color, insertionIndex, 1);
				GadgetListBoxAddEntryText(listbox, header.versionString, color, insertionIndex, 2);
				GadgetListBoxAddEntryText(listbox, mapStr, mapColor, insertionIndex, 3);
			}
			else if (columns == 5)
			{
				GadgetListBoxAddEntryText(listbox, displayTimeBuffer, color, insertionIndex, 1);
				GadgetListBoxAddEntryText(listbox, displayDateBuffer, color, insertionIndex, 2);
				GadgetListBoxAddEntryText(listbox, header.versionString, color, insertionIndex, 3);
				GadgetListBoxAddEntryText(listbox, mapStr, mapColor, insertionIndex, 4);
			}
			else
			{
				DEBUG_CRASH(("Replay menu uses %d columns; expected either 4 or 5", columns));
			}

			// TheSuperHackers @performance Now stops processing when the list is full.
			if (insertionIndex == listboxLength - 1)
				break;
		}
	}
	GadgetListBoxSetSelected(listbox, 0);
}

// TheSuperHackers @feature DarBaala 28/12/2026 The look of MenuStyle: own columns, the newest replay first, and what is wrong with
// the chosen one in a line below the list. The windows of the layout file and their handlers stay.
static const Real REPLAYS_LEFT = 96.0f;
static const Real REPLAYS_WIDTH = 1728.0f;
static const Real REPLAYS_TOP = 184.0f;
static const Real REPLAYS_ROW = 44.0f;
static const Real REPLAYS_FOOTER = 132.0f;	///< from the lower edge
static const Real REPLAYS_BUTTON = 72.0f;
static const Real REPLAYS_NOTE = 48.0f;
static const Color REPLAYS_MISSING = (Color)0xFFE58A7C;
static const Int REPLAYS_COLUMNS[] = { 30, 14, 20, 26, 10 };
static const Int REPLAYS_MAX = 5000;

static UnicodeString getReplayText(MenuText::Id id)
{
	return UnicodeString(MenuText::get(id));
}

static Int getChosenReplay()
{
	Int selected = -1;
	GadgetListBoxGetSelected(listboxReplayFiles, &selected);
	return selected >= 0 && selected < (Int)s_replays.size() ? selected : -1;
}

static Real getReplaysHeight(const MenuStyle::Page &page)
{
	return floorf((page.height() - REPLAYS_FOOTER - 24.0f - REPLAYS_NOTE - REPLAYS_TOP) / REPLAYS_ROW) * REPLAYS_ROW;
}

static void paintReplays(GameWindow *, const MenuStyle::Page &)
{
	const MenuStyle::Page page(MenuStyle::PAGE_WIDTH);
	const Real height = getReplaysHeight(page);
	page.shade(0.955f);
	page.text(getReplayText(MenuText::REPLAY_LIST), REPLAYS_LEFT, 52.0f, 1200.0f, 76.0f, 50.0f, MenuStyle::LIGHT, MenuStyle::WHITE);
	page.fill(REPLAYS_LEFT, REPLAYS_TOP, REPLAYS_WIDTH, height, (Color)0x0DFFFFFF);
	if (s_replays.empty())
	{
		page.text(getReplayText(MenuText::REPLAY_NONE), REPLAYS_LEFT + 20.0f, REPLAYS_TOP, REPLAYS_WIDTH - 40.0f, REPLAYS_ROW + 16.0f, 23.0f,
			MenuStyle::REGULAR, MenuStyle::TEXT_DIM);
		return;
	}

	static const MenuText::Id titles[] = { MenuText::SAVES_NAME, MenuText::REPLAY_DATE, MenuText::REPLAY_MAP, MenuText::REPLAY_PLAYERS, MenuText::REPLAY_LENGTH };
	static_assert(ARRAY_SIZE(titles) == ARRAY_SIZE(REPLAYS_COLUMNS), "A title for each column");
	Int pixels = 0, unused = 0;
	listboxReplayFiles->winGetSize(&pixels, &unused);
	Real x = REPLAYS_LEFT;
	for (Int i = 0; i < ARRAY_SIZE(titles); ++i)
	{
		const Real width = GadgetListBoxGetColumnWidth(listboxReplayFiles, i) * REPLAYS_WIDTH / max(1, pixels);
		page.text(getReplayText(titles[i]), x + 10.0f, REPLAYS_TOP - 40.0f, width - 16.0f, 36.0f, 20.0f, MenuStyle::REGULAR, MenuStyle::TEXT_DIM);
		x += width;
	}

	const Int chosen = getChosenReplay();
	if (chosen != s_copiedReplay)
		s_copiedReplay = -1;
	if (chosen < 0)
		return;
	const ReplayEntry &replay = s_replays[chosen];
	UnicodeString note;
	if (s_copiedReplay >= 0)
		note = getReplayText(MenuText::REPLAY_COPIED);
	else if (!replay.hasMap)
		note = getReplayText(MenuText::REPLAY_NO_MAP);
	else if (!replay.isSameVersion)
		note = getReplayText(MenuText::REPLAY_OTHER_VERSION);
	page.text(note, REPLAYS_LEFT + 10.0f, REPLAYS_TOP + height + 8.0f, REPLAYS_WIDTH - 20.0f, REPLAYS_NOTE - 8.0f, 21.0f, MenuStyle::REGULAR, MenuStyle::TEXT_SOFT);
}

static GameWindow *showReplaysControl(const MenuStyle::Page &page, GameWindow *control, Real x, Real y, Real width, Real height)
{
	if (control->winGetParent() != parentReplayMenu)
	{
		control->winSetParent(parentReplayMenu);
		control->winSetOwner(parentReplayMenu);
	}
	page.place(control, x, y, width, height);
	control->winHide(FALSE);
	return control;
}

/// Before the list is filled.
static void openLook()
{
	const MenuStyle::Page page(MenuStyle::PAGE_WIDTH);
	MenuStyle::hideAll(parentReplayMenu);
	MenuStyle::Page::placeFullScreen(parentReplayMenu);
	MenuStyle::dress(parentReplayMenu, MenuStyle::PAGE).paint = paintReplays;

	showReplaysControl(page, listboxReplayFiles, REPLAYS_LEFT, REPLAYS_TOP, REPLAYS_WIDTH, getReplaysHeight(page));
	listboxReplayFiles->winSetStatus(WIN_STATUS_ONE_LINE);
	MenuStyle::dress(listboxReplayFiles, MenuStyle::LIST).arrow = TRUE;
	MenuStyle::setRowHeight(listboxReplayFiles, REPLAYS_ROW);
	MenuStyle::setColumns(listboxReplayFiles, REPLAYS_COLUMNS, ARRAY_SIZE(REPLAYS_COLUMNS));

	struct Button { GameWindow *window; MenuText::Id title; };
	const Button buttons[] = { { buttonBack, MenuText::BACK }, { buttonDelete, MenuText::SAVES_DELETE }, { buttonCopy, MenuText::REPLAY_COPY } };
	const Real top = page.height() - REPLAYS_FOOTER;
	Real x = REPLAYS_LEFT;
	for (Int i = 0; i < ARRAY_SIZE(buttons); ++i)
	{
		const UnicodeString title = getReplayText(buttons[i].title);
		const Real width = page.textWidth(title, 26.0f, MenuStyle::REGULAR) + 76.0f;
		MenuStyle::dress(showReplaysControl(page, buttons[i].window, x, top, width, REPLAYS_BUTTON), MenuStyle::BUTTON).title = title;
		x += width + 16.0f;
	}
	const Real main = 300.0f;
	MenuStyle::dress(showReplaysControl(page, buttonLoad, REPLAYS_LEFT + REPLAYS_WIDTH - main, top, main, REPLAYS_BUTTON), MenuStyle::PRIMARY).title
		= getReplayText(MenuText::REPLAY_WATCH);
}

/// The game writes the names of its files as UTF-8. A file that was named in Windows has the letters of the code page.
static UnicodeString getReadableFileName(const AsciiString &file)
{
	UnicodeString name;
	name.translate(file);
	AsciiString back;
	back.translate(name);
	WideChar buffer[MAX_PATH];
	if (back != file && MultiByteToWideChar(CP_ACP, 0, file.str(), -1, buffer, ARRAY_SIZE(buffer)) != 0)
		name.set(buffer);
	return name;
}

static UnicodeString getReplayPlayers(const ReplayGameInfo &info, const WideChar *between, Bool eachComputer)
{
	UnicodeString text;
	Int computers = 0;
	for (Int i = 0; i < MAX_SLOTS; ++i)
	{
		const GameSlot *slot = info.getConstSlot(i);
		if (slot == nullptr || !slot->isOccupied())
			continue;
		if (!slot->isHuman() && !eachComputer)
		{
			++computers;
			continue;
		}
		if (!text.isEmpty())
			text.concat(between);
		text.concat(slot->getName());
	}
	if (computers > 0)
	{
		UnicodeString number;
		number.format(MenuText::get(MenuText::REPLAY_COMPUTERS), computers);
		if (!text.isEmpty())
			text.concat(between);
		text.concat(number);
	}
	return text;
}

static void readReplays()
{
	s_replays.clear();
	if (!TheMapCache)
		return;
	AsciiString search = "*";
	search.concat(TheRecorder->getReplayExtention());
	AsciiString last = TheRecorder->getLastReplayFileName();
	last.concat(TheRecorder->getReplayExtention());
	FilenameList files;
	TheFileSystem->getFileListInDirectory(TheRecorder->getReplayDir(), search, files, FALSE);
	TheMapCache->updateCache();
	for (FilenameListIter it = files.begin(); it != files.end() && s_replays.size() < REPLAYS_MAX; ++it)
	{
		const AsciiString file = getFileName(it->str());
		RecorderClass::ReplayHeader header;
		ReplayGameInfo info;
		const MapMetaData *mapData = nullptr;
		if (!readReplayMapInfo(file, header, info, mapData))
			continue;
		ReplayEntry replay;
		replay.file = file;
		replay.isLast = last.compareNoCase(file) == 0;
		if (replay.isLast)
			replay.name = getReplayText(MenuText::REPLAY_LAST);
		else
		{
			replay.name = getReadableFileName(file);
			removeReplayExtension(replay.name);
		}
		FILETIME time = {};
		SystemTimeToFileTime(&header.timeVal, &time);
		replay.time = ((ULONGLONG)time.dwHighDateTime << 32) | time.dwLowDateTime;
		replay.date.format(L"%ls  %ls", getUnicodeDateBuffer(header.timeVal).str(), getUnicodeTimeBuffer(header.timeVal).str());
		replay.map = createMapName(file, info, mapData);
		replay.hasMap = mapData != nullptr;
		if (!replay.hasMap && replay.map.getLength() > 4)
			replay.map.truncateBy(4);	// the .map of its file
		replay.isSameVersion = RecorderClass::replayMatchesGameVersion(header);
		replay.players = getReplayPlayers(info, L", ", FALSE);
		// the time of the battle as its clock shows it. A game that ended by a crash has no length in its file
		const UnsignedInt seconds = header.frameCount / LOGICFRAMES_PER_SECOND;
		if (seconds == 0)
			replay.length = L"\x2013";
		else if (seconds >= 3600)
			replay.length.format(L"%u:%02u:%02u", seconds / 3600, seconds / 60 % 60, seconds % 60);
		else
			replay.length.format(L"%02u:%02u", seconds / 60, seconds % 60);
		replay.tooltip.format(L"%ls\n%ls\n%ls", replay.name.str(), replay.map.str(), getReplayPlayers(info, L"\n", TRUE).str());
		s_replays.push_back(replay);
	}
	std::stable_sort(s_replays.begin(), s_replays.end());
}

/// Fills the list and chooses this line, or the last one when there are fewer.
static void fillReplays(Int chosen)
{
	s_copiedReplay = -1;
	GadgetListBoxReset(listboxReplayFiles);
	readReplays();
	const Int count = (Int)s_replays.size();
	if (count > GadgetListBoxGetListLength(listboxReplayFiles))
		GadgetListBoxSetListLength(listboxReplayFiles, count);
	for (Int i = 0; i < count; ++i)
	{
		const ReplayEntry &replay = s_replays[i];
		const Color color = replay.isSameVersion ? MenuStyle::TEXT_SOFT : MenuStyle::fade(MenuStyle::TEXT_DIM, 0.7f);
		const Int row = GadgetListBoxAddEntryText(listboxReplayFiles, replay.name, replay.isSameVersion ? MenuStyle::WHITE : MenuStyle::TEXT_DIM, -1, 0);
		GadgetListBoxAddEntryText(listboxReplayFiles, replay.date, color, row, 1);
		GadgetListBoxAddEntryText(listboxReplayFiles, replay.map, replay.hasMap ? color : REPLAYS_MISSING, row, 2);
		GadgetListBoxAddEntryText(listboxReplayFiles, replay.players, color, row, 3);
		GadgetListBoxAddEntryText(listboxReplayFiles, replay.length, color, row, 4);
	}
	GadgetListBoxSetSelected(listboxReplayFiles, count > 0 ? min(chosen, count - 1) : -1);
	buttonLoad->winEnable(count > 0);
	buttonDelete->winEnable(count > 0);
	buttonCopy->winEnable(count > 0);
}

static AsciiString getReplayFile(Int index)
{
	AsciiString file;
	if (!MenuStyle::isActive())
		file.translate(GetReplayFilenameFromListbox(listboxReplayFiles, index));
	else if (index >= 0 && index < (Int)s_replays.size())
		file = s_replays[index].file;
	return file;
}

static void refreshReplays(Int chosen)
{
	if (MenuStyle::isActive())
	{
		fillReplays(chosen);
		return;
	}
	GadgetListBoxReset(listboxReplayFiles);
	PopulateReplayFileListbox(listboxReplayFiles);
}

static void showNoReplayChosen()
{
	if (MenuStyle::isActive())
		MessageBoxOk(getReplayText(MenuText::REPLAY_CHOOSE), getReplayText(MenuText::REPLAY_CHOOSE_TEXT), nullptr);
	else
		MessageBoxOk(TheGameText->fetch("GUI:NoFileSelected"),TheGameText->fetch("GUI:PleaseSelectAFile"), nullptr);
}

/// The arrows and Enter belong to the list, also after a message box took the keyboard.
static void keepFocusOnList()
{
	static const NameKeyType messageBox = TheNameKeyGenerator->nameToKey("MessageBox.wnd:MessageBoxParent");
	if (MenuStyle::isActive() && !isShuttingDown && !parentReplayMenu->winIsHidden() && TheWindowManager->winGetFocus() == nullptr
		&& TheWindowManager->winGetWindowFromId(nullptr, messageBox) == nullptr)
		TheWindowManager->winSetFocus(listboxReplayFiles);
}

//-------------------------------------------------------------------------------------------------
/** Initialize the single player menu */
//-------------------------------------------------------------------------------------------------
void ReplayMenuInit( WindowLayout *layout, void *userData )
{
	TheShell->showShellMap(TRUE);

	// get ids for our children controls
	parentReplayMenuID = TheNameKeyGenerator->nameToKey( "ReplayMenu.wnd:ParentReplayMenu" );
	buttonLoadID = TheNameKeyGenerator->nameToKey( "ReplayMenu.wnd:ButtonLoadReplay" );
	buttonBackID = TheNameKeyGenerator->nameToKey( "ReplayMenu.wnd:ButtonBack" );
	listboxReplayFilesID = TheNameKeyGenerator->nameToKey( "ReplayMenu.wnd:ListboxReplayFiles" );
	buttonDeleteID = TheNameKeyGenerator->nameToKey( "ReplayMenu.wnd:ButtonDeleteReplay" );
	buttonCopyID = TheNameKeyGenerator->nameToKey( "ReplayMenu.wnd:ButtonCopyReplay" );

	parentReplayMenu = TheWindowManager->winGetWindowFromId( nullptr, parentReplayMenuID );
	buttonLoad = TheWindowManager->winGetWindowFromId( parentReplayMenu, buttonLoadID );
	buttonBack = TheWindowManager->winGetWindowFromId( parentReplayMenu, buttonBackID );
	listboxReplayFiles = TheWindowManager->winGetWindowFromId( parentReplayMenu, listboxReplayFilesID );
	listboxReplayFiles->winSetTooltipFunc(showReplayTooltip);
	buttonDelete = TheWindowManager->winGetWindowFromId( parentReplayMenu, buttonDeleteID );
	buttonCopy = TheWindowManager->winGetWindowFromId( parentReplayMenu, buttonCopyID );

#if ENABLE_GUI_HACKS
	// TheSuperHackers @tweak Caball009 07/02/2026 The version column is wider than the time / date column.
	// Switch them so that there's enough space to show both time and date without a line break.
	ListboxData* list = static_cast<ListboxData*>(listboxReplayFiles->winGetUserData());

	if (list->columns == 4 && list->columnWidth[1] < list->columnWidth[2])
		std::swap(list->columnWidth[1], list->columnWidth[2]);
#endif

	if (MenuStyle::isActive())
		openLook();

	//Load the listbox shiznit
	refreshReplays(0);

#if defined(RTS_DEBUG)
	WinInstanceData instData;
	instData.init();
	BitSet( instData.m_style, GWS_PUSH_BUTTON | GWS_MOUSE_TRACK );
	instData.m_textLabelString = "Debug: Analyze Replay";
	instData.setTooltipText(L"Only Used in Debug and Internal!");
	buttonAnalyzeReplay = TheWindowManager->gogoGadgetPushButton( parentReplayMenu,
																									 WIN_STATUS_ENABLED | WIN_STATUS_IMAGE,
																									 4, 4,
																									 180, 26,
																									 &instData, nullptr, TRUE );
#endif

	// show menu
	layout->hide( FALSE );

	// set keyboard focus to main parent
	TheWindowManager->winSetFocus( MenuStyle::isActive() ? listboxReplayFiles : parentReplayMenu );
	justEntered = !MenuStyle::isActive();
	initialGadgetDelay = 2;
	GameWindow *win = TheWindowManager->winGetWindowFromId(nullptr, TheNameKeyGenerator->nameToKey("ReplayMenu.wnd:GadgetParent"));
	if(win)
		win->winHide(TRUE);
	isShuttingDown = FALSE;

}

//-------------------------------------------------------------------------------------------------
/** single player menu shutdown method */
//-------------------------------------------------------------------------------------------------
void ReplayMenuShutdown( WindowLayout *layout, void *userData )
{

	Bool popImmediate = *(Bool *)userData;
	if( popImmediate || MenuStyle::isActive() )
	{

		layout->hide( TRUE );
		TheShell->shutdownComplete( layout );
		return;

	}

	// our shutdown is complete
	TheTransitionHandler->reverse("ReplayMenuFade");
	isShuttingDown = TRUE;
}

//-------------------------------------------------------------------------------------------------
/** single player menu update method */
//-------------------------------------------------------------------------------------------------
void ReplayMenuUpdate( WindowLayout *layout, void *userData )
{
	if(justEntered)
	{
		if(initialGadgetDelay == 1)
		{
			TheTransitionHandler->remove("MainMenuDefaultMenuLogoFade");
			TheTransitionHandler->setGroup("ReplayMenuFade");
			initialGadgetDelay = 2;
			justEntered = FALSE;
		}
		else
			initialGadgetDelay--;
	}

	if(callCopy)
		copyReplay();
	if(callDelete)
		deleteReplay();
	keepFocusOnList();
		// We'll only be successful if we've requested to
	if(isShuttingDown && TheShell->isAnimFinished()&& TheTransitionHandler->isFinished())
		TheShell->shutdownComplete( layout );

}

//-------------------------------------------------------------------------------------------------
/** Replay menu input callback */
//-------------------------------------------------------------------------------------------------
WindowMsgHandledType ReplayMenuInput( GameWindow *window, UnsignedInt msg,
																						WindowMsgData mData1, WindowMsgData mData2 )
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

static void handleReplayLoadFailure()
{
	UnicodeString title = TheGameText->FETCH_OR_SUBSTITUTE("GUI:ReplayLoadFailedTitle", L"REPLAY CANNOT BE LOADED");
	UnicodeString body = TheGameText->FETCH_OR_SUBSTITUTE("GUI:ReplayLoadFailed", L"The replay file could not be opened or is invalid.");
	if (MenuStyle::isActive())
	{
		title = getReplayText(MenuText::REPLAY_FAILED);
		body = getReplayText(MenuText::REPLAY_FAILED_TEXT);
	}

	MessageBoxOk(title, body, nullptr);

	refreshReplays(max(0, getChosenReplay()));
}

static void showReplayMapNotFound()
{
	UnicodeString title = TheGameText->FETCH_OR_SUBSTITUTE("GUI:ReplayMapNotFoundTitle", L"MAP NOT FOUND");
	UnicodeString body = TheGameText->FETCH_OR_SUBSTITUTE("GUI:ReplayMapNotFound", L"This replay cannot be loaded because the map was not found on this device.");
	if (MenuStyle::isActive())
	{
		title = getReplayText(MenuText::REPLAY_NO_MAP_TITLE);
		body = getReplayText(MenuText::REPLAY_NO_MAP);
	}

	MessageBoxOk(title, body, nullptr);
}

//-------------------------------------------------------------------------------------------------

void reallyLoadReplay()
{
	Int selected;
	GadgetListBoxGetSelected( listboxReplayFiles,  &selected );
	if(selected < 0)
	{
		showNoReplayChosen();
		return;
	}

	const AsciiString asciiFilename = getReplayFile(selected);

	// TheSuperHackers @bugfix bobtista 25/07/2026 Re-validate the replay before starting playback.
	// The user can delete the file while the version mismatch prompt is open, in which case the
	// listbox entry is stale. Prompts the same message box as loadReplay and refreshes the list.
	RecorderClass::ReplayHeader header;
	ReplayGameInfo info;
	const MapMetaData *mapData;

	if(!readReplayMapInfo(asciiFilename, header, info, mapData))
	{
		handleReplayLoadFailure();
		return;
	}

	if(mapData == nullptr)
	{
		showReplayMapNotFound();
		return;
	}

	if(TheRecorder->playbackFile(asciiFilename))
	{
		if(parentReplayMenu != nullptr)
		{
			parentReplayMenu->winHide(TRUE);
		}
	}
	else
	{
		handleReplayLoadFailure();
	}
}

static void loadReplay(const AsciiString &asciiFilename)
{
	RecorderClass::ReplayHeader header;
	ReplayGameInfo info;
	const MapMetaData *mapData;

	if(!readReplayMapInfo(asciiFilename, header, info, mapData))
	{
		// TheSuperHackers @bugfix Prompts a message box when the replay was deleted by the user while the Replay Menu was opened.

		handleReplayLoadFailure();
	}
	else if(mapData == nullptr)
	{
		// TheSuperHackers @bugfix Prompts a message box when the map used by the replay was not found.

		showReplayMapNotFound();
	}
	else if(!TheRecorder->replayMatchesGameVersion(header))
	{
		// Pressing OK loads the replay.

		if (MenuStyle::isActive())
			MessageBoxOkCancel(getReplayText(MenuText::REPLAY_OLD_ASK), getReplayText(MenuText::REPLAY_OLD_TEXT), reallyLoadReplay, nullptr);
		else
			MessageBoxOkCancel(TheGameText->fetch("GUI:OlderReplayVersionTitle"), TheGameText->fetch("GUI:OlderReplayVersion"), reallyLoadReplay, nullptr);
	}
	else
	{
		// TheSuperHackers @bugfix bobtista 25/07/2026 Keep the Replay Menu open when the playback
		// could not be started, for example when the replay was deleted after it was validated above.
		if(TheRecorder->playbackFile(asciiFilename))
		{
			if(parentReplayMenu != nullptr)
			{
				parentReplayMenu->winHide(TRUE);
			}
		}
		else
		{
			handleReplayLoadFailure();
		}
	}
}

//-------------------------------------------------------------------------------------------------
/** single player menu window system callback */
//-------------------------------------------------------------------------------------------------
WindowMsgHandledType ReplayMenuSystem( GameWindow *window, UnsignedInt msg,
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

		// --------------------------------------------------------------------------------------------
		case GWM_INPUT_FOCUS:
		{

			// if we're given the opportunity to take the keyboard focus we must say we want it
			if( mData1 == TRUE )
				*(Bool *)mData2 = TRUE;

			return MSG_HANDLED;

		}
		//---------------------------------------------------------------------------------------------
		case GLM_DOUBLE_CLICKED:
			{
				GameWindow *control = (GameWindow *)mData1;
				Int controlID = control->winGetWindowId();
				if( controlID == listboxReplayFilesID )
				{
					int rowSelected = mData2;

					if (rowSelected >= 0)
					{
						loadReplay(getReplayFile(rowSelected));
					}
				}
				break;
			}
		//---------------------------------------------------------------------------------------------
		case GBM_SELECTED:
		{
			GameWindow *control = (GameWindow *)mData1;
			Int controlID = control->winGetWindowId();

#if defined(RTS_DEBUG)
			if( controlID == buttonAnalyzeReplay->winGetWindowId() )
			{
				if(listboxReplayFiles)
				{
					Int selected;
					GadgetListBoxGetSelected( listboxReplayFiles,  &selected );
					if(selected < 0)
					{
						MessageBoxOk(L"Blah Blah",L"Please select something munkee boy", nullptr);
						break;
					}

					if (TheRecorder->analyzeReplay(getReplayFile(selected)))
					{
						do
						{
							TheRecorder->update();
						} while (TheRecorder->isPlaybackInProgress());
					}
				}
			}
			else
#endif
			if( controlID == buttonLoadID )
			{
				if(listboxReplayFiles)
				{
					Int selected;
					GadgetListBoxGetSelected( listboxReplayFiles,  &selected );
					if(selected < 0)
					{
						showNoReplayChosen();
						break;
					}

					loadReplay(getReplayFile(selected));
				}
			}
			else if( controlID == buttonBackID )
			{

				// thou art directed to return to thy known solar system immediately!
				TheShell->pop();

			}
			else if( controlID == buttonDeleteID )
			{
				Int selected;
				GadgetListBoxGetSelected( listboxReplayFiles,  &selected );
				if(selected < 0)
				{
					showNoReplayChosen();
					break;
				}
				if (MenuStyle::isActive())
				{
					UnicodeString text;
					text.format(MenuText::get(MenuText::SAVES_DELETE_TEXT), GadgetListBoxGetText(listboxReplayFiles, selected).str());
					MessageBoxYesNo(getReplayText(MenuText::REPLAY_DELETE_ASK), text, deleteReplayFlag, nullptr);
				}
				else
					MessageBoxYesNo(TheGameText->fetch("GUI:DeleteFile"), TheGameText->fetch("GUI:AreYouSureDelete"), deleteReplayFlag, nullptr);
			}
			else if( controlID == buttonCopyID )
			{
				Int selected;
				GadgetListBoxGetSelected( listboxReplayFiles,  &selected );
				if(selected < 0)
				{
					showNoReplayChosen();
					break;
				}
				if (MenuStyle::isActive())
				{
					UnicodeString text;
					text.format(MenuText::get(MenuText::REPLAY_COPY_TEXT), getReadableFileName(getReplayFile(selected)).str());
					MessageBoxYesNo(getReplayText(MenuText::REPLAY_COPY_ASK), text, copyReplayFlag, nullptr);
				}
				else
					MessageBoxYesNo(TheGameText->fetch("GUI:CopyReplay"), TheGameText->fetch("GUI:AreYouSureCopy"), copyReplayFlag, nullptr);
			}
			break;
		}

		default:
			return MSG_IGNORED;
	}

	return MSG_HANDLED;
}

static void showSystemError()
{
	WideChar buffer[1024] = L"";
	FormatMessageW( FORMAT_MESSAGE_FROM_SYSTEM, nullptr, GetLastError(), 0, buffer, ARRAY_SIZE(buffer), nullptr);
	UnicodeString errorStr;
	errorStr.set(buffer);
	errorStr.trim();
	MessageBoxOk(TheGameText->fetch("GUI:Error"),errorStr, nullptr);
}

void deleteReplay()
{
	callDelete = FALSE;
	Int selected;
	GadgetListBoxGetSelected( listboxReplayFiles,  &selected );
	if(selected < 0)
	{
		showNoReplayChosen();
		return;
	}
	AsciiString filename = TheRecorder->getReplayDir();
	filename.concat(getReplayFile(selected));
	if(DeleteFile(filename.str()) == 0)
		showSystemError();
	//Load the listbox shiznit
	refreshReplays(selected);
}


void copyReplay()
{
	callCopy = FALSE;
	Int selected;
	GadgetListBoxGetSelected( listboxReplayFiles,  &selected );
	if(selected < 0)
	{
		showNoReplayChosen();
		return;
	}
	AsciiString filename = TheRecorder->getReplayDir();
	filename.concat(getReplayFile(selected));

	// The copy gets the name that the list shows, also when the player wrote it with Russian letters.
	WideChar source[MAX_PATH] = L"";
	WideChar path[MAX_PATH] = L"";
	MultiByteToWideChar(CP_ACP, 0, filename.str(), -1, source, ARRAY_SIZE(source));
	SHGetSpecialFolderPathW(nullptr, path, CSIDL_DESKTOPDIRECTORY, FALSE);
	UnicodeString newFilename;
	newFilename.format(L"%ls\\%ls", path, getReadableFileName(getReplayFile(selected)).str());
	if(CopyFileW(source, newFilename.str(), FALSE) == 0)
		showSystemError();
	else
		s_copiedReplay = selected;

}
