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

#include "PreRTS.h"

#include "GameClient/MatchLoadLook.h"

#include "Common/GameState.h"
#include "Common/MultiplayerSettings.h"
#include "Common/PlayerTemplate.h"
#include "GameClient/Display.h"
#include "GameClient/GameText.h"
#include "GameClient/GameWindow.h"
#include "GameClient/Image.h"
#include "GameClient/MapUtil.h"
#include "GameClient/MatchSetupLook.h"
#include "GameClient/MenuStyle.h"
#include "GameClient/MenuText.h"
#include "GameNetwork/GameInfo.h"
#include "GameNetwork/NetworkInterface.h"

#include <vector>

using MenuStyle::Page;

namespace
{
	const Real LEFT = 96.0f;
	const Real TABLE_TOP = 212.0f;
	const Real TABLE_WIDTH = 1276.0f;
	const Real TABLE_HEADER = 36.0f;
	const Real ROW = 58.0f;
	const Real NAME_LEFT = 130.0f;
	const Real ARMY_LEFT = 420.0f;
	const Real TEAM_LEFT = 890.0f;
	const Real PROGRESS_LEFT = 1030.0f;
	const Real PERCENT_WIDTH = 86.0f;
	const Real MAP_LEFT = 1414.0f;
	const Real MAP_SIZE = 410.0f;
	const Real SPOT = 38.0f;
	const Real BOTTOM = 60.0f;							///< below the general
	const Real PORTRAIT_MAX = 380.0f;
	const Color GRAY = (Color)0xFF93A4B5;
	const Color ROW_LINE = (Color)0x21FFFFFF;
	const Color BAR_BACK = (Color)0x2EFFFFFF;

	struct Row
	{
		Int slot;
		UnicodeString name;
		UnicodeString army;
		UnicodeString team;
		const Image *emblem;
		Color color;
		Bool hasColor;											///< FALSE: random, and not told before the match
		Bool isComputer;
		Bool isObserver;
		Bool isOwn;
		Int percent;
		UnsignedInt heard;									///< when the last progress came, in ms
	};

	struct Spot
	{
		GameWindow *window;
		Int player;													///< the number shown in it, 0: none
		Color color;
	};

	const UnsignedInt SILENT_MS = 5000;			///< a slow computer is quiet for some seconds as well

	std::vector<Row> s_rows;
	UnsignedInt s_ownDone = 0;							///< when the own loading was complete, 0: not yet
	Spot s_spots[MAX_SLOTS];
	UnicodeString s_mapName;
	UnicodeString s_generalName;
	UnicodeString s_generalFeatures;
	const Image *s_portrait = nullptr;
	const Image *s_background = nullptr;

	Page getPage()
	{
		return Page(MenuStyle::PAGE_WIDTH);
	}

	UnicodeString getText(MenuText::Id id)
	{
		return UnicodeString(MenuText::get(id));
	}

	/// Only what the player may know: a random color of an enemy stays random here.
	Bool getColor(const GameSlot *slot, Color &color)
	{
		const MultiplayerColorDefinition *definition = slot->getApparentColor() >= 0 ? TheMultiplayerSettings->getColor(slot->getApparentColor()) : nullptr;
		color = definition != nullptr ? (Color)(definition->getColor() | 0xFF000000) : (Color)MenuStyle::TEXT;
		return definition != nullptr;
	}

	void readRows(const GameInfo *game)
	{
		s_rows.clear();
		for (Int i = 0; i < MAX_SLOTS; ++i)
		{
			const GameSlot *slot = game->getConstSlot(i);
			if (slot == nullptr || !slot->isOccupied())
				continue;
			Row row;
			row.slot = i;
			row.name = slot->getName();
			row.army = slot->getApparentPlayerTemplateDisplayName();
			const Int army = slot->getApparentPlayerTemplate();
			row.emblem = army >= 0 ? ThePlayerTemplateStore->getNthPlayerTemplate(army)->getSideIconImage() : nullptr;
			row.isObserver = army == PLAYERTEMPLATE_OBSERVER;
			row.hasColor = getColor(slot, row.color);
			if (!row.isObserver)
			{
				AsciiString team;
				team.format("Team:%d", slot->getTeamNumber() + 1);
				row.team = TheGameText->fetch(team);
			}
			row.isComputer = slot->isAI();
			row.isOwn = i == game->getLocalSlotNum();
			row.percent = 0;
			row.heard = timeGetTime();
			s_rows.push_back(row);
		}
	}

	/// The same rule as updateMapStartSpots for the load screen: start places drawn by lot stay a secret.
	void readSpots(const GameInfo *game, const MapMetaData *map, GameWindow *const *windows)
	{
		for (Int i = 0; i < MAX_SLOTS; ++i)
		{
			s_spots[i].window = windows[i];
			s_spots[i].player = 0;
			s_spots[i].color = MenuStyle::TEXT;
		}
		for (Int i = 0; map != nullptr && i < MAX_SLOTS; ++i)
		{
			const GameSlot *slot = game->getConstSlot(i);
			if (slot == nullptr || slot->getPlayerTemplate() <= PLAYERTEMPLATE_MIN)
				continue;
			const Int position = slot->getApparentStartPos();
			if (position < 0 || position >= map->m_numPlayers || position >= MAX_SLOTS)
				continue;
			s_spots[position].player = i + 1;
			getColor(slot, s_spots[position].color);
		}
	}

	void paintSpot(GameWindow *window, const Page &)
	{
		for (Int i = 0; i < MAX_SLOTS; ++i)
		{
			if (s_spots[i].window == window)
				MatchSetupLook::drawStartSpot(getPage(), window, s_spots[i].player, s_spots[i].color);
		}
	}

	/// How many seconds this player has been silent while everybody waits for them, 0: all is well.
	/// The own loading reads no messages for a while, so the time counts only from its end.
	Int getSilentSeconds(const Row &row)
	{
		if (row.isOwn || row.isComputer || row.percent >= 100 || s_ownDone == 0)
			return 0;
		const UnsignedInt silent = timeGetTime() - (Int(row.heard - s_ownDone) > 0 ? row.heard : s_ownDone);
		return silent >= SILENT_MS ? (Int)(silent / 1000) : 0;
	}

	void paintProgress(const Page &page, const Row &row, Real y)
	{
		const Real right = LEFT + TABLE_WIDTH;
		if (row.isComputer)
		{
			page.text(getText(MenuText::LOADING_COMPUTER), PROGRESS_LEFT, y, right - PROGRESS_LEFT, ROW, 22.0f, MenuStyle::REGULAR, GRAY);
			return;
		}
		const Real width = right - PERCENT_WIDTH - PROGRESS_LEFT;
		const Int silent = getSilentSeconds(row);
		if (silent > 0)
		{
			UnicodeString text;
			text.format(MenuText::get(MenuText::LOADING_NO_ANSWER), silent);
			page.text(text, PROGRESS_LEFT, y, width, ROW, 22.0f, MenuStyle::REGULAR, MenuStyle::ACCENT);
		}
		else
		{
			page.fill(PROGRESS_LEFT, y + ROW * 0.5f - 3.0f, width, 6.0f, BAR_BACK);
			if (row.percent > 0)
				page.fill(PROGRESS_LEFT, y + ROW * 0.5f - 3.0f, width * (Real)row.percent / 100.0f, 6.0f, MenuStyle::ACCENT);
		}
		UnicodeString percent;
		percent.format(MenuText::isRussian() ? L"%d\u00A0%%" : L"%d%%", row.percent);
		page.text(percent, right - PERCENT_WIDTH, y, PERCENT_WIDTH, ROW, 22.0f, MenuStyle::REGULAR, MenuStyle::WHITE, MenuStyle::RIGHT);
	}

	void paintTable(const Page &page)
	{
		page.text(getText(MenuText::PLAYER), NAME_LEFT, TABLE_TOP, 300.0f, TABLE_HEADER, 20.0f, MenuStyle::REGULAR, GRAY);
		page.text(getText(MenuText::ARMY), ARMY_LEFT, TABLE_TOP, 300.0f, TABLE_HEADER, 20.0f, MenuStyle::REGULAR, GRAY);
		page.text(getText(MenuText::TEAM), TEAM_LEFT, TABLE_TOP, 130.0f, TABLE_HEADER, 20.0f, MenuStyle::REGULAR, GRAY);
		page.text(getText(MenuText::LOADING), PROGRESS_LEFT, TABLE_TOP, 300.0f, TABLE_HEADER, 20.0f, MenuStyle::REGULAR, GRAY);
		for (size_t i = 0; i < s_rows.size(); ++i)
		{
			const Row &row = s_rows[i];
			const Real y = TABLE_TOP + TABLE_HEADER + i * ROW;
			if (row.isOwn)
			{
				page.fill(LEFT - 28.0f, y, TABLE_WIDTH + 40.0f, ROW, MenuStyle::fade(MenuStyle::ACCENT, 0.12f));
				page.fill(LEFT - 28.0f, y, 5.0f, ROW, MenuStyle::ACCENT);
			}
			page.line(LEFT, y, TABLE_WIDTH, ROW_LINE);
			if (row.hasColor)
				page.fill(LEFT, y + (ROW - 22.0f) * 0.5f, 22.0f, 22.0f, row.color);
			else if (!row.isObserver)
				page.frame(LEFT, y + (ROW - 22.0f) * 0.5f, 22.0f, 22.0f, 2.0f, GRAY);
			page.text(row.name, NAME_LEFT, y, ARMY_LEFT - NAME_LEFT - 16.0f, ROW, 24.0f, row.isOwn ? MenuStyle::SEMIBOLD : MenuStyle::REGULAR, MenuStyle::WHITE);
			if (row.emblem != nullptr)
				page.image(row.emblem, ARMY_LEFT, y + 8.0f, 42.0f, ROW - 16.0f, TRUE);
			else if (!row.isObserver)
				page.text(UnicodeString(L"?"), ARMY_LEFT, y, 42.0f, ROW, 26.0f, MenuStyle::REGULAR, GRAY, MenuStyle::CENTER);
			page.text(row.army, ARMY_LEFT + 54.0f, y, TEAM_LEFT - ARMY_LEFT - 70.0f, ROW, 22.0f, MenuStyle::REGULAR, row.isObserver ? GRAY : (Color)MenuStyle::WHITE);
			page.text(row.team, TEAM_LEFT, y, PROGRESS_LEFT - TEAM_LEFT - 16.0f, ROW, 22.0f, MenuStyle::REGULAR, MenuStyle::WHITE);
			paintProgress(page, row, y);
		}
	}

	/// At the lower edge, as big as the table leaves room.
	void paintGeneral(const Page &page)
	{
		if (s_portrait == nullptr)
			return;
		const Real bottom = page.height() - BOTTOM;
		const Real tableBottom = TABLE_TOP + TABLE_HEADER + s_rows.size() * ROW;
		const Real size = min(PORTRAIT_MAX, bottom - tableBottom - 48.0f);
		const Real y = bottom - size;
		page.image(s_portrait, LEFT, y, size, size, FALSE);
		const Real x = LEFT + size + 34.0f;
		const Real width = LEFT + TABLE_WIDTH - x;
		page.text(s_generalName, x, y, width, 42.0f, 29.0f, MenuStyle::SEMIBOLD, MenuStyle::WHITE);
		if (page.paragraphHeight(s_generalFeatures, width, 20.0f, MenuStyle::REGULAR) <= size - 52.0f)
			page.paragraph(s_generalFeatures, x, y + 52.0f, width, 20.0f, MenuStyle::REGULAR, MenuStyle::TEXT_SOFT);
	}

	void paintScreen(GameWindow *, const Page &)
	{
		const Page page = getPage();
		const Int width = TheDisplay->getWidth();
		const Int height = TheDisplay->getHeight();
		TheDisplay->drawFillRect(0, 0, width, height, MenuStyle::SHADE);
		if (s_background != nullptr)
			TheDisplay->drawImage(s_background, 0, 0, width, height);
		page.shade(0.9f);
		// A network match also loads a save, when the players get the state of the host. That is still their match.
		const UnicodeString loading = getText(TheGameState->isInLoadGame() && TheNetwork == nullptr ? MenuText::LOADING_SAVE : MenuText::LOADING_MATCH);
		page.text(s_mapName.isEmpty() ? loading : s_mapName, LEFT, 52.0f, 1728.0f, 76.0f, 50.0f, MenuStyle::LIGHT, MenuStyle::WHITE);
		if (!s_mapName.isEmpty())
			page.text(loading, LEFT, 138.0f, 600.0f, 36.0f, 24.0f, MenuStyle::REGULAR, MenuStyle::TEXT_SOFT);
		paintTable(page);
		paintGeneral(page);
	}
}

MatchLoadLook::Screen::Screen() :
	parent(nullptr), map(nullptr), startSpot(nullptr), game(nullptr), portrait(nullptr)
{
}

void MatchLoadLook::open(const Screen &screen)
{
	close();
	if (!MenuStyle::isActive() || screen.parent == nullptr || screen.map == nullptr || screen.game == nullptr)
		return;
	const MapMetaData *map = TheMapCache->findMap(screen.game->getMap());
	readRows(screen.game);
	readSpots(screen.game, map, screen.startSpot);
	if (map != nullptr)
		s_mapName = MatchSetupLook::getMapNameWithoutCount(map->m_displayName, map);
	s_generalName = screen.generalName;
	s_generalFeatures = screen.generalFeatures;
	s_portrait = screen.portrait;
	s_background = TheMappedImageCollection->findImageByName("MainMenuBackdrop");	// the scene behind the menus

	const Page page = getPage();
	screen.map->winSetParent(screen.parent);	// out of the frame of the old look
	MenuStyle::hideAll(screen.parent);
	Page::placeFullScreen(screen.parent);
	MenuStyle::dress(screen.parent, MenuStyle::PAGE).paint = paintScreen;
	page.place(screen.map, MAP_LEFT, TABLE_TOP, MAP_SIZE, MAP_SIZE);
	MenuStyle::dress(screen.map, MenuStyle::PAGE).paint = MatchSetupLook::paintMapPreview;
	screen.map->winHide(FALSE);
	for (Int i = 0; i < MAX_SLOTS; ++i)
	{
		if (screen.startSpot[i] == nullptr)
			continue;
		if (screen.startSpot[i]->winGetParent() != screen.map)
			screen.startSpot[i]->winSetParent(screen.map);	// their places are measured from the map
		screen.startSpot[i]->winSetSize(page.pixels(SPOT), page.pixels(SPOT));
		MenuStyle::dress(screen.startSpot[i], MenuStyle::PAGE).paint = paintSpot;
	}
}

void MatchLoadLook::setProgress(Int slot, Int percent)
{
	for (size_t i = 0; i < s_rows.size(); ++i)
	{
		if (s_rows[i].slot == slot)
		{
			s_rows[i].percent = clamp(0, percent, 100);
			s_rows[i].heard = timeGetTime();
			if (s_rows[i].isOwn && percent >= 100 && s_ownDone == 0)
				s_ownDone = max(1u, s_rows[i].heard);
		}
	}
}

void MatchLoadLook::close()
{
	s_rows.clear();
	s_ownDone = 0;
	for (Int i = 0; i < MAX_SLOTS; ++i)
		s_spots[i].window = nullptr;
	s_mapName.clear();
	s_generalName.clear();
	s_generalFeatures.clear();
	s_portrait = nullptr;
	s_background = nullptr;
}
