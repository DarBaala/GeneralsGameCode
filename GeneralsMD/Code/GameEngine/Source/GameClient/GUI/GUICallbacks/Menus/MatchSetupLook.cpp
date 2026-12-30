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

#include "GameClient/MatchSetupLook.h"

#include "Common/GameChoice.h"
#include "Common/MultiplayerSettings.h"
#include "Common/NameKeyGenerator.h"
#include "Common/PlayerTemplate.h"
#include "GameClient/Display.h"
#include "GameClient/Gadget.h"
#include "GameClient/GadgetComboBox.h"
#include "GameClient/GadgetListBox.h"
#include "GameClient/GadgetStaticText.h"
#include "GameClient/GameText.h"
#include "GameClient/GameWindow.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/Image.h"
#include "GameClient/MapUtil.h"
#include "GameClient/MenuStyle.h"
#include "GameClient/MenuText.h"
#include "GameNetwork/GameInfo.h"
#include "GameNetwork/RoomLink.h"

using MenuStyle::Page;

extern TechAndSupplyImages TheSupplyAndTechImageLocations;
extern Bool NetworkDirectConnectCopyCode();

namespace
{
	const Real LEFT = 96.0f;
	const Real TABLE_WIDTH = 1276.0f;
	const Real TABLE_HEADER = 36.0f;
	const Real ROW = 58.0f;
	const Real CELL_HEIGHT = 44.0f;
	const Real SIDE_LEFT = 1414.0f;
	const Real SIDE_WIDTH = 410.0f;
	const Real SPEED_WIDTH = 216.0f;
	const Real FOOTER = 114.0f;				// from its top to the lower edge of the page
	const Real FOOTER_HEIGHT = 72.0f;
	const Real SPOT = 38.0f;
	const Color GRAY = (Color)0xFF93A4B5;
	const Color ROW_LINE = (Color)0x21FFFFFF;
	const Color FREE_SPOT = (Color)0x40FFFFFF;
	const Color SPOT_RING = (Color)0xFF10161E;
	const char *const COPY_BUTTON = "MatchSetup:ButtonCopyCodeNMTEG";
	const UnsignedInt COPIED_MS = 2000;

	struct Column
	{
		Real x, width;
	};
	enum { COLUMN_PLAYER, COLUMN_COLOR, COLUMN_ARMY, COLUMN_TEAM, COLUMN_READY, COLUMN_COUNT };

	MatchSetupLook::Setup s_setup;
	Bool s_isOpen = FALSE;
	Bool s_roomLayout = FALSE;					///< with the line of the code
	UnsignedInt s_copiedTime = 0;
	MatchSetupLook::MapChoice s_choice;
	Bool s_isChoiceOpen = FALSE;

	UnicodeString getText(MenuText::Id id)
	{
		return UnicodeString(MenuText::get(id));
	}

	Page getPage()
	{
		return Page(MenuStyle::PAGE_WIDTH);
	}

	Column getColumn(Int column)
	{
		// without the column of the signs the armies take its room
		static const Column s_withReady[COLUMN_COUNT] = { { 130, 300 }, { 459, 214 }, { 702, 434 }, { 1165, 120 }, { 1314, 58 } };
		static const Column s_withoutReady[COLUMN_COUNT] = { { 130, 300 }, { 459, 214 }, { 702, 521 }, { 1252, 120 }, { 1372, 0 } };
		return s_setup.readySign != nullptr ? s_withReady[column] : s_withoutReady[column];
	}

	GameInfo *getGame()
	{
		return s_setup.getGame != nullptr ? s_setup.getGame() : nullptr;
	}

	Bool isRoom()
	{
		return s_setup.readySign != nullptr && RoomLink::isInRoom() && RoomLink::getCode().isNotEmpty();
	}

	Real getTop()
	{
		return s_roomLayout ? 212.0f : 154.0f;
	}

	Real getRowTop(Int slot)
	{
		return getTop() + TABLE_HEADER + slot * ROW;
	}

	Real getBelowTable()
	{
		return getTop() + 532.0f;
	}

	/// The page of a room begins lower. With the speed its map is a bit lower too, so that the settings and their open lists end above
	/// the start button.
	Real getMapHeight()
	{
		return s_roomLayout && s_setup.speedCombo != nullptr ? 366.0f : SIDE_WIDTH;
	}

	/// The settings below the map. With the speed there are three: a bit closer together.
	Real getSettingRow()
	{
		return s_setup.speedCombo != nullptr ? 54.0f : ROW;
	}

	Real getChooseMapTop()
	{
		return getTop() + getMapHeight() + (s_setup.speedCombo != nullptr ? 86.0f : 100.0f);
	}

	Real getSettingsTop()
	{
		return getTop() + getMapHeight() + (s_setup.speedCombo != nullptr ? 146.0f : 174.0f);
	}

	Real getFooterTop(const Page &page)
	{
		return page.height() - FOOTER;
	}

	/// The sides of a mission are fixed: there is no table then.
	Bool hasTable(const GameInfo *game)
	{
		if (s_setup.readySign != nullptr)
			return TRUE;
		const MapMetaData *map = TheMapCache->findMap(game->getMap());
		return map == nullptr || map->m_isMultiplayer;
	}

	Color getSlotColor(const GameSlot *slot)
	{
		const MultiplayerColorDefinition *color = slot->getColor() >= 0 ? TheMultiplayerSettings->getColor(slot->getColor()) : nullptr;
		return color != nullptr ? (Color)(color->getColor() | 0xFF000000) : (Color)MenuStyle::TEXT;
	}

	Int findSlot(GameWindow *window, GameWindow *const *windows)
	{
		for (Int i = 0; windows != nullptr && i < MAX_SLOTS; ++i)
		{
			if (windows[i] == window)
				return i;
		}
		return -1;
	}

	//-----------------------------------------------------------------------------------------------
	// Values of the table. They come from the game and not from the lists: a list that cannot be used is not kept up to date.
	//-----------------------------------------------------------------------------------------------
	const GameSlot *getSlotOf(GameWindow *window, GameWindow *const *windows)
	{
		const GameInfo *game = getGame();
		const Int index = findSlot(window, windows);
		return game != nullptr && index >= 0 ? game->getConstSlot(index) : nullptr;
	}

	void paintPlayer(GameWindow *window, const Page &)
	{
		const GameSlot *slot = getSlotOf(window, s_setup.playerCombo);
		if (slot == nullptr)
			return;
		const Page page = getPage();
		Real x, y, width, height;
		page.getPlace(window, x, y, width, height);
		page.text(GadgetComboBoxGetText(window), x + 14.0f, y, width - 54.0f, height, 22.0f, MenuStyle::REGULAR,
			slot->isOccupied() ? MenuStyle::WHITE : (Color)0xFF8B9BAB);
	}

	void paintColor(GameWindow *window, const Page &)
	{
		const GameSlot *slot = getSlotOf(window, s_setup.colorCombo);
		if (slot == nullptr)
			return;
		const Page page = getPage();
		Real x, y, width, height;
		page.getPlace(window, x, y, width, height);
		const Real top = y + (height - 22.0f) * 0.5f;
		UnicodeString name;
		if (slot->getPlayerTemplate() == PLAYERTEMPLATE_OBSERVER)
			name = TheGameText->fetch("GUI:None");
		else if (slot->getColor() < 0 || TheMultiplayerSettings->getColor(slot->getColor()) == nullptr)
		{
			page.frame(x + 14.0f, top, 22.0f, 22.0f, 2.0f, GRAY);
			name = getText(MenuText::RANDOM);
		}
		else
		{
			page.fill(x + 14.0f, top, 22.0f, 22.0f, getSlotColor(slot));
			name = TheGameText->fetch(TheMultiplayerSettings->getColor(slot->getColor())->getTooltipName().str());
		}
		page.text(name, x + 48.0f, y, width - 88.0f, height, 22.0f, MenuStyle::REGULAR, MenuStyle::WHITE);
	}

	void paintArmy(GameWindow *window, const Page &)
	{
		const GameSlot *slot = getSlotOf(window, s_setup.armyCombo);
		if (slot == nullptr)
			return;
		const Page page = getPage();
		Real x, y, width, height;
		page.getPlace(window, x, y, width, height);
		const PlayerTemplate *army = slot->getPlayerTemplate() >= 0 ? ThePlayerTemplateStore->getNthPlayerTemplate(slot->getPlayerTemplate()) : nullptr;
		const Image *emblem = army != nullptr ? army->getSideIconImage() : nullptr;
		if (emblem != nullptr)
			page.image(emblem, x + 14.0f, y + (height - 40.0f) * 0.5f, 40.0f, 40.0f, TRUE);
		else if (slot->getPlayerTemplate() == PLAYERTEMPLATE_RANDOM)
			page.text(UnicodeString(L"?"), x + 14.0f, y, 40.0f, height, 26.0f, MenuStyle::REGULAR, GRAY, MenuStyle::CENTER);
		page.text(GadgetComboBoxGetText(window), x + 66.0f, y, width - 106.0f, height, 22.0f, MenuStyle::REGULAR, MenuStyle::WHITE);
	}

	//-----------------------------------------------------------------------------------------------
	// The map with its buildings and start places.
	//-----------------------------------------------------------------------------------------------
	void paintMap(GameWindow *window, const Page &)
	{
		Int x = 0, y = 0, width = 0, height = 0;
		window->winGetScreenPosition(&x, &y);
		window->winGetSize(&width, &height);
		// visible beside a map that is not square: the box keeps the edges of the column
		TheDisplay->drawFillRect(x, y, width, height, (Color)0x24FFFFFF);
		const MapMetaData *map = (const MapMetaData *)window->winGetUserData();
		ICoord2D from, to;
		from.x = x;
		from.y = y;
		to.x = x + width;
		to.y = y + height;
		if (map != nullptr)
			findDrawPositions(x, y, width, height, map->m_extent, &from, &to);
		const Image *image = BitIsSet(window->winGetStatus(), WIN_STATUS_IMAGE) ? window->winGetEnabledImage(0) : nullptr;
		if (image != nullptr)
			TheDisplay->drawImage(image, from.x, from.y, to.x, to.y);
		if (map == nullptr)
			return;

		const Image *images[2] = { TheMappedImageCollection->findImageByName("TecBuilding"), TheMappedImageCollection->findImageByName("Cash") };
		const ICoord2DList *places[2] = { &TheSupplyAndTechImageLocations.m_techPosList, &TheSupplyAndTechImageLocations.m_supplyPosList };
		for (Int i = 0; i < 2; ++i)
		{
			if (images[i] == nullptr)
				continue;
			for (ICoord2DList::const_iterator it = places[i]->begin(); it != places[i]->end(); ++it)
				TheDisplay->drawImage(images[i], x + it->x, y + it->y, x + it->x + SUPPLY_TECH_SIZE, y + it->y + SUPPLY_TECH_SIZE);
		}
	}

	/// Without a number nobody starts there.
	void drawSpot(const Page &page, GameWindow *window, const UnicodeString &number, Color color, Color ring)
	{
		Real x, y, width, height;
		page.getPlace(window, x, y, width, height);
		page.icon(MenuStyle::ICON_DISC, x, y, width, height, color);
		page.icon(MenuStyle::ICON_RING, x, y, width, height, ring);
		// dark letters on light colors, white ones on dark colors
		const Int light = ((color >> 16) & 0xFF) * 3 + ((color >> 8) & 0xFF) * 6 + (color & 0xFF);
		page.text(number, x, y, width, height, 21.0f, MenuStyle::SEMIBOLD, light > 1000 ? (Color)0xFF10161E : (Color)MenuStyle::WHITE, MenuStyle::CENTER);
	}

	void paintSpot(GameWindow *window, const Page &)
	{
		const Page page = getPage();
		const Int index = findSlot(window, s_setup.startSpot);
		const GameInfo *game = index >= 0 ? getGame() : nullptr;
		const Bool hot = BitIsSet(window->winGetStatus(), WIN_STATUS_ENABLED) && BitIsSet(window->winGetInstanceData()->getState(), WIN_STATE_HILITED);
		const Color ring = hot ? (Color)MenuStyle::ACCENT : SPOT_RING;
		for (Int i = 0; game != nullptr && i < MAX_SLOTS; ++i)
		{
			const GameSlot *slot = game->getConstSlot(i);
			if (slot == nullptr || slot->getStartPos() != index || !slot->isOccupied())
				continue;
			UnicodeString number;
			number.format(L"%d", i + 1);
			drawSpot(page, window, number, getSlotColor(slot), ring);
			return;
		}
		drawSpot(page, window, UnicodeString::TheEmptyString, hot ? (Color)0x80FFFFFF : FREE_SPOT, ring);
	}

	void placeMap(GameWindow *parent, GameWindow *map, GameWindow **spots, Real x, Real y, Real width, Real height)
	{
		const Page page = getPage();
		page.place(map, x, y, width, height);
		MenuStyle::dress(map, MenuStyle::PAGE).paint = paintMap;
		map->winHide(FALSE);
		for (Int i = 0; i < MAX_SLOTS; ++i)
		{
			if (spots[i] == nullptr)
				continue;
			if (spots[i]->winGetParent() != map)
				spots[i]->winSetParent(map);	// their places are measured from the map
			spots[i]->winSetOwner(parent);
			spots[i]->winSetSize(page.pixels(SPOT), page.pixels(SPOT));
			MenuStyle::dress(spots[i], MenuStyle::LINK).paint = paintSpot;
			MenuStyle::getLook(spots[i])->kind = MenuStyle::PAGE;	// only its own picture
		}
	}

	UnicodeString getPlayerCountText(const MapMetaData *map)
	{
		UnicodeString text;
		if (map != nullptr && map->m_isMultiplayer)
			text.format(MenuText::get(MenuText::UP_TO_PLAYERS), map->m_numPlayers);
		return text;
	}

	/// The line below the name tells the number of players: without the " (2)" of the lists.
	UnicodeString getShownMapName(UnicodeString name, const MapMetaData *map)
	{
		if (getPlayerCountText(map).isEmpty())
			return name;
		UnicodeString count;
		count.format(L" (%d)", map->m_numPlayers);
		if (name.endsWith(count))
			name.truncateTo(name.getLength() - count.getLength());
		return name;
	}

	//-----------------------------------------------------------------------------------------------
	// The page.
	//-----------------------------------------------------------------------------------------------
	void paintTable(const Page &page, const GameInfo *game)
	{
		static const MenuText::Id s_titles[COLUMN_COUNT] = { MenuText::PLAYER, MenuText::COLOR, MenuText::ARMY, MenuText::TEAM, MenuText::READY };
		const Int columns = s_setup.readySign != nullptr ? COLUMN_COUNT : COLUMN_READY;
		for (Int column = 0; column < columns; ++column)
		{
			const Column c = getColumn(column);
			if (column == COLUMN_READY)
				page.text(getText(s_titles[column]), c.x - 20.0f, getTop(), c.width + 40.0f, TABLE_HEADER, 20.0f, MenuStyle::REGULAR, GRAY, MenuStyle::CENTER);
			else
				page.text(getText(s_titles[column]), c.x + 14.0f, getTop(), c.width, TABLE_HEADER, 20.0f, MenuStyle::REGULAR, GRAY);
		}
		for (Int i = 0; i < MAX_SLOTS; ++i)
		{
			const Real y = getRowTop(i);
			page.line(LEFT, y, TABLE_WIDTH, ROW_LINE);
			UnicodeString number;
			number.format(L"%d", i + 1);
			page.text(number, LEFT, y, 30.0f, ROW, 20.0f, MenuStyle::REGULAR, GRAY);
			const GameSlot *slot = game->getConstSlot(i);
			if (s_setup.readySign == nullptr || slot == nullptr || !slot->isOccupied())
				continue;
			const Column c = getColumn(COLUMN_READY);
			if (i == 0 || !slot->isHuman() || slot->isAccepted())
				page.icon(MenuStyle::ICON_CHECK, c.x + (c.width - 26.0f) * 0.5f, y + (ROW - 20.0f) * 0.5f, 26.0f, 20.0f, MenuStyle::ACCENT);
			else
				page.fill(c.x + (c.width - 24.0f) * 0.5f, y + ROW * 0.5f - 1.5f, 24.0f, 3.0f, (Color)0xFF8292A2);
		}
	}

	void paintCode(const Page &page)
	{
		const UnicodeString label = getText(MenuText::FRIENDS_CODE);
		page.text(label, LEFT, 138.0f, 500.0f, 46.0f, 24.0f, MenuStyle::REGULAR, MenuStyle::TEXT_SOFT);
		UnicodeString code;
		code.translate(RoomLink::getCode());
		Real x = LEFT + page.textWidth(label, 24.0f, MenuStyle::REGULAR) + 12.0f;
		for (Int i = 0; i < code.getLength(); ++i)
		{
			UnicodeString letter;
			letter.concat(code.getCharAt(i));
			x += page.text(letter, x, 138.0f, 60.0f, 46.0f, 28.0f, MenuStyle::SEMIBOLD, MenuStyle::ACCENT) + 2.8f;
		}
	}

	/// The places after the code depend on its letters.
	Real getCodeWidth(const Page &page)
	{
		UnicodeString code;
		code.translate(RoomLink::getCode());
		Real width = page.textWidth(getText(MenuText::FRIENDS_CODE), 24.0f, MenuStyle::REGULAR) + 12.0f;
		for (Int i = 0; i < code.getLength(); ++i)
		{
			UnicodeString letter;
			letter.concat(code.getCharAt(i));
			width += page.textWidth(letter, 28.0f, MenuStyle::SEMIBOLD) + 2.8f;
		}
		return width;
	}

	void paintReadyLine(const Page &page, const GameInfo *game)
	{
		UnicodeString names;
		Int humans = 0;
		for (Int i = 0; i < MAX_SLOTS; ++i)
		{
			const GameSlot *slot = game->getConstSlot(i);
			if (slot == nullptr || !slot->isHuman())
				continue;
			++humans;
			if (i == 0 || slot->isAccepted())
				continue;
			if (!names.isEmpty())
				names.concat(L", ");
			names.concat(slot->getName());
		}
		if (humans < 2)
			return;
		UnicodeString text = getText(MenuText::ALL_READY);
		if (!names.isEmpty())
			text.format(MenuText::get(MenuText::WAIT_FOR), names.str());
		page.text(text, LEFT + 340.0f, getFooterTop(page), TABLE_WIDTH - 340.0f, FOOTER_HEIGHT, 22.0f, MenuStyle::REGULAR, MenuStyle::TEXT_SOFT, MenuStyle::RIGHT);
	}

	const Real HONORS_LEFT = 760.0f;

	void paintSkirmishPart(const Page &page)
	{
		const Real y = getBelowTable();
		const Real width = HONORS_LEFT - LEFT - 60.0f;
		page.line(LEFT, y, width, ROW_LINE);
		page.text(getText(MenuText::GAME_SPEED), LEFT, y, 240.0f, ROW, 23.0f, MenuStyle::REGULAR, MenuStyle::TEXT_SOFT);
		page.line(LEFT, y + ROW, width, ROW_LINE);
		static const MenuText::Id s_titles[4] = { MenuText::WINS, MenuText::LOSSES, MenuText::WIN_STREAK, MenuText::BEST_STREAK };
		const Real step = width / 4.0f;
		for (Int i = 0; i < 4; ++i)
		{
			if (s_setup.statistics[i] == nullptr)
				continue;
			page.text(GadgetStaticTextGetText(s_setup.statistics[i]), LEFT + i * step, y + ROW + 14.0f, step, 46.0f, 34.0f, MenuStyle::LIGHT, MenuStyle::WHITE);
			page.text(getText(s_titles[i]), LEFT + i * step, y + ROW + 60.0f, step - 6.0f, 28.0f, 19.0f, MenuStyle::REGULAR, MenuStyle::TEXT_DIM);
		}
		page.line(HONORS_LEFT, y, LEFT + TABLE_WIDTH - HONORS_LEFT, ROW_LINE);
		page.text(getText(MenuText::HONORS), HONORS_LEFT, y + 6.0f, 400.0f, 40.0f, 23.0f, MenuStyle::REGULAR, MenuStyle::TEXT_SOFT);
	}

	void paintSetup(GameWindow *, const Page &)
	{
		const Page page = getPage();
		page.shade(0.93f);
		page.text(getText(MenuText::MATCH_SETUP), LEFT, 52.0f, 1200.0f, 76.0f, 50.0f, MenuStyle::LIGHT, MenuStyle::WHITE);
		const GameInfo *game = getGame();
		if (game == nullptr)
			return;
		if (s_roomLayout && isRoom())
			paintCode(page);
		if (hasTable(game))
			paintTable(page, game);
		else
		{
			page.line(LEFT, getRowTop(0), TABLE_WIDTH, ROW_LINE);
			page.text(getText(MenuText::MISSION_MAP), LEFT, getRowTop(0), TABLE_WIDTH, 80.0f, 24.0f, MenuStyle::REGULAR, MenuStyle::TEXT_SOFT);
		}

		// the map
		Real y = getTop() + getMapHeight() + 10.0f;
		const MapMetaData *map = TheMapCache->findMap(game->getMap());
		page.text(getShownMapName(GadgetStaticTextGetText(s_setup.mapName), map), SIDE_LEFT, y, SIDE_WIDTH, 42.0f, 29.0f, MenuStyle::SEMIBOLD, MenuStyle::WHITE);
		page.text(getPlayerCountText(map), SIDE_LEFT, y + 42.0f, SIDE_WIDTH, 30.0f, 21.0f, MenuStyle::REGULAR, MenuStyle::TEXT_SOFT);
		const Real row = getSettingRow();
		y = getSettingsTop();
		page.line(SIDE_LEFT, y, SIDE_WIDTH, ROW_LINE);
		page.text(getText(MenuText::START_CASH), SIDE_LEFT, y, SIDE_WIDTH - 166.0f, row, 23.0f, MenuStyle::REGULAR, MenuStyle::TEXT_SOFT);
		page.line(SIDE_LEFT, y + row, SIDE_WIDTH, ROW_LINE);
		if (s_setup.speedCombo != nullptr)
		{
			page.text(getText(MenuText::GAME_SPEED), SIDE_LEFT, y + row, SIDE_WIDTH - SPEED_WIDTH - 8.0f, row, 23.0f, MenuStyle::REGULAR, MenuStyle::TEXT_SOFT);
			page.line(SIDE_LEFT, y + row * 2.0f, SIDE_WIDTH, ROW_LINE);
		}

		if (s_setup.readySign != nullptr)
			paintReadyLine(page, game);
		else
			paintSkirmishPart(page);
	}

	void takeControl(GameWindow *parent, GameWindow *control)
	{
		if (control == nullptr || control->winGetParent() == parent)
			return;
		control->winSetParent(parent);
		control->winSetOwner(parent);
	}

	void show(const Page &page, GameWindow *control, Real x, Real y, Real width, Real height)
	{
		takeControl(s_setup.parent, control);
		page.place(control, x, y, width, height);
		if (control != nullptr)
			control->winHide(FALSE);
	}

	void paintSendSign(GameWindow *window, const Page &)
	{
		const Page page = getPage();
		Real x, y, width, height;
		page.getPlace(window, x, y, width, height);
		page.icon(MenuStyle::ICON_CHEVRON_RIGHT, x + (width - 11.0f) * 0.5f, y + (height - 20.0f) * 0.5f, 11.0f, 20.0f, MenuStyle::ACCENT);
	}

	void placeCopyButton(const Page &page)
	{
		GameWindow *button = MenuStyle::createButton(s_setup.parent, COPY_BUTTON);
		const Bool copied = s_copiedTime != 0 && timeGetTime() - s_copiedTime < COPIED_MS;
		const Real width = 40.0f + max(page.textWidth(getText(MenuText::COPY), 22.0f, MenuStyle::REGULAR), page.textWidth(getText(MenuText::COPIED), 22.0f, MenuStyle::REGULAR));
		page.place(button, LEFT + getCodeWidth(page) + 18.0f, 138.0f, width, 46.0f);
		MenuStyle::Look &look = MenuStyle::dress(button, MenuStyle::BUTTON);
		look.title = getText(copied ? MenuText::COPIED : MenuText::COPY);
		look.size = 22.0f;
		button->winHide(FALSE);
	}

	void placeAll()
	{
		const Page page = getPage();
		s_roomLayout = isRoom();
		const Bool resetIsHidden = s_setup.resetHonors == nullptr || s_setup.resetHonors->winIsHidden();
		MenuStyle::hideAll(s_setup.parent);
		MenuStyle::Page::placeFullScreen(s_setup.parent);
		MenuStyle::dress(s_setup.parent, MenuStyle::PAGE).paint = paintSetup;

		for (Int i = 0; i < MAX_SLOTS; ++i)
		{
			const Real y = getRowTop(i) + (ROW - CELL_HEIGHT) * 0.5f;
			GameWindow *const cells[4] = { s_setup.playerCombo[i], s_setup.colorCombo[i], s_setup.armyCombo[i], s_setup.teamCombo[i] };
			void (*const paints[4])(GameWindow *, const Page &) = { paintPlayer, paintColor, paintArmy, nullptr };
			for (Int column = 0; column < 4; ++column)
			{
				if (cells[column] == nullptr)
					continue;
				const Column c = getColumn(column);
				show(page, cells[column], c.x, y, c.width, CELL_HEIGHT);
				MenuStyle::dress(cells[column], MenuStyle::COMBO_CELL).paint = paints[column];
			}
			if (s_setup.readySign != nullptr && s_setup.readySign[i] != nullptr)
			{
				// draws nothing, but keeps its tooltip
				const Column c = getColumn(COLUMN_READY);
				const Bool isHidden = i != 0;
				show(page, s_setup.readySign[i], c.x, y, c.width, CELL_HEIGHT);
				MenuStyle::dress(s_setup.readySign[i], MenuStyle::NONE);
				s_setup.readySign[i]->winHide(isHidden);
			}
		}
		if (s_setup.playerName != nullptr)
		{
			const Column c = getColumn(COLUMN_PLAYER);
			show(page, s_setup.playerName, c.x, getRowTop(0) + (ROW - CELL_HEIGHT) * 0.5f, c.width, CELL_HEIGHT);
			MenuStyle::dress(s_setup.playerName, MenuStyle::ENTRY).size = 22.0f;
		}

		takeControl(s_setup.parent, s_setup.map);
		placeMap(s_setup.parent, s_setup.map, s_setup.startSpot, SIDE_LEFT, getTop(), SIDE_WIDTH, getMapHeight());
		show(page, s_setup.chooseMap, SIDE_LEFT, getChooseMapTop(), SIDE_WIDTH, 46.0f);
		MenuStyle::Look &choose = MenuStyle::dress(s_setup.chooseMap, MenuStyle::BUTTON);
		choose.title = getText(MenuText::CHOOSE_MAP);
		choose.size = 22.0f;

		const Real settings = getSettingsTop();
		const Real row = getSettingRow();
		show(page, s_setup.cash, SIDE_LEFT + SIDE_WIDTH - 158.0f, settings + (row - CELL_HEIGHT) * 0.5f, 158.0f, CELL_HEIGHT);
		MenuStyle::dress(s_setup.cash, MenuStyle::COMBO_CELL);
		Real limitTop = settings + row;
		if (s_setup.speedCombo != nullptr)
		{
			show(page, s_setup.speedCombo, SIDE_LEFT + SIDE_WIDTH - SPEED_WIDTH, settings + row + (row - CELL_HEIGHT) * 0.5f, SPEED_WIDTH, CELL_HEIGHT);
			MenuStyle::dress(s_setup.speedCombo, MenuStyle::COMBO_CELL);
			s_setup.speedCombo->winSetTooltip(getText(MenuText::GAME_SPEED_HINT));
			limitTop += row;
		}
		const Bool contra = GameChoice::isContra();
		show(page, s_setup.limitSuperweapons, SIDE_LEFT, limitTop, SIDE_WIDTH, contra ? (s_setup.speedCombo != nullptr ? 72.0f : 76.0f) : row);
		MenuStyle::Look &limit = MenuStyle::dress(s_setup.limitSuperweapons, MenuStyle::SWITCH);
		limit.title = getText(MenuText::LIMIT_SUPERWEAPONS);
		if (contra)
			limit.hint = getText(MenuText::LIMIT_SUPERWEAPONS_HINT);
		else
			s_setup.limitSuperweapons->winSetTooltip(TheGameText->fetch("TOOLTIP:LimitSuperweapons"));
		limit.size = 23.0f;
		limit.quiet = TRUE;

		const Real footer = getFooterTop(page);
		show(page, s_setup.back, LEFT, footer, page.textWidth(getText(MenuText::BACK), 26.0f, MenuStyle::REGULAR) + 76.0f, FOOTER_HEIGHT);
		MenuStyle::dress(s_setup.back, MenuStyle::BUTTON).title = getText(MenuText::BACK);
		show(page, s_setup.start, SIDE_LEFT, footer, SIDE_WIDTH, FOOTER_HEIGHT);
		const GameInfo *game = getGame();
		const Bool isGuest = s_setup.readySign != nullptr && game != nullptr && !game->amIHost();
		MenuStyle::Look &start = MenuStyle::dress(s_setup.start, MenuStyle::PRIMARY);
		start.title = getText(isGuest ? MenuText::READY : MenuText::START_MATCH);
		start.size = 31.0f;

		if (s_setup.chatList != nullptr)
		{
			const Real entryTop = footer - 72.0f;
			show(page, s_setup.chatList, LEFT, getBelowTable(), TABLE_WIDTH, entryTop - 12.0f - getBelowTable());
			MenuStyle::dress(s_setup.chatList, MenuStyle::LIST).quiet = TRUE;
			show(page, s_setup.chatEntry, LEFT, entryTop, TABLE_WIDTH - 56.0f, 46.0f);
			MenuStyle::Look &entry = MenuStyle::dress(s_setup.chatEntry, MenuStyle::ENTRY);
			entry.hint = getText(MenuText::MESSAGE);
			show(page, s_setup.chatSend, LEFT + TABLE_WIDTH - 46.0f, entryTop, 46.0f, 46.0f);
			MenuStyle::Look &send = MenuStyle::dress(s_setup.chatSend, MenuStyle::BUTTON);
			send.title = UnicodeString(L" ");
			send.paint = paintSendSign;
		}
		if (s_setup.speed != nullptr)
		{
			const Real right = HONORS_LEFT - 60.0f;
			show(page, s_setup.speed, right - 340.0f, getBelowTable() + 7.0f, 340.0f, 44.0f);
			MenuStyle::dress(s_setup.speed, MenuStyle::SLIDER_SMALL).value = s_setup.getSpeedText;
		}
		if (s_setup.honors != nullptr)
		{
			const Real width = LEFT + TABLE_WIDTH - HONORS_LEFT;
			show(page, s_setup.honors, HONORS_LEFT, getBelowTable() + 46.0f, width, 212.0f);
			MenuStyle::Look &honors = MenuStyle::dress(s_setup.honors, MenuStyle::LIST);
			honors.quiet = TRUE;
			honors.selected = TRUE;
		}
		if (!resetIsHidden)
		{
			const Real width = page.textWidth(getText(MenuText::RESET_HONORS), 22.0f, MenuStyle::REGULAR) + 40.0f;
			show(page, s_setup.resetHonors, LEFT, getBelowTable() + ROW + 108.0f, width, 46.0f);
			MenuStyle::Look &reset = MenuStyle::dress(s_setup.resetHonors, MenuStyle::BUTTON);
			reset.title = getText(MenuText::RESET_HONORS);
			reset.size = 22.0f;
		}
		if (s_roomLayout)
			placeCopyButton(page);
		s_copiedTime = 0;
	}

	void setHidden(GameWindow *window, Bool hide)
	{
		if (window != nullptr && window->winIsHidden() != hide)
			window->winHide(hide);
	}

	const Real MAP_ROW = 42.0f;

	/// Whole lines only.
	Real getMapListHeight(const Page &page)
	{
		// counted in whole pixels, so that the last line is never cut
		const Int row = page.pixels(MAP_ROW);
		const Int rows = page.pixels(getFooterTop(page) - 236.0f) / row;
		return rows * row * 10000.0f / page.pixels(10000.0f);
	}

	void paintChoice(GameWindow *, const Page &)
	{
		const Page page = getPage();
		page.shade(0.93f);
		page.text(getText(MenuText::MAP_CHOICE), LEFT, 52.0f, 1200.0f, 76.0f, 50.0f, MenuStyle::LIGHT, MenuStyle::WHITE);
		page.fill(LEFT, 212.0f, 1128.0f, getMapListHeight(page), (Color)0x0DFFFFFF);
		Int selected = -1;
		GadgetListBoxGetSelected(s_choice.list, &selected);
		if (selected < 0)
			return;
		const MapMetaData *map = (const MapMetaData *)s_choice.map->winGetUserData();
		Real y = 212.0f + 540.0f + 12.0f;
		const UnicodeString name = GadgetListBoxGetText(s_choice.list, selected, GadgetListBoxGetNumColumns(s_choice.list) - 1);
		page.text(getShownMapName(name, map), 1284.0f, y, 540.0f, 42.0f, 29.0f, MenuStyle::SEMIBOLD, MenuStyle::WHITE);
		page.text(getPlayerCountText(map), 1284.0f, y + 42.0f, 540.0f, 30.0f, 21.0f, MenuStyle::REGULAR, MenuStyle::TEXT_SOFT);
		if (s_choice.notes != nullptr)
		{
			UnicodeString notes;
			const UnicodeString text = GadgetStaticTextGetText(s_choice.notes);
			for (Int i = 0; i < text.getLength(); ++i)
			{
				const WideChar c = text.getCharAt(i) == L'\n' ? L' ' : text.getCharAt(i);
				if (c != L' ' || (!notes.isEmpty() && notes.getCharAt(notes.getLength() - 1) != L' '))
					notes.concat(c);
			}
			page.paragraph(notes, 1284.0f, y + 84.0f, 540.0f, 18.0f, MenuStyle::REGULAR, MenuStyle::TEXT_DIM);
		}
	}
}

void MatchSetupLook::paintMapPreview(GameWindow *window, const MenuStyle::Page &page)
{
	paintMap(window, page);
}

void MatchSetupLook::drawStartSpot(const MenuStyle::Page &page, GameWindow *window, Int player, Color color)
{
	UnicodeString number;
	if (player > 0)
		number.format(L"%d", player);
	drawSpot(page, window, number, player > 0 ? color : FREE_SPOT, SPOT_RING);
}

UnicodeString MatchSetupLook::getMapNameWithoutCount(const UnicodeString &name, const MapMetaData *map)
{
	return getShownMapName(name, map);
}

MatchSetupLook::Setup::Setup()
{
	memset(this, 0, sizeof(*this));
}

Bool MatchSetupLook::isOpen()
{
	return s_isOpen;
}

void MatchSetupLook::open(const Setup &setup)
{
	s_isOpen = FALSE;
	if (!MenuStyle::isActive() || setup.parent == nullptr)
		return;
	s_setup = setup;
	s_isOpen = TRUE;
	placeAll();
}

void MatchSetupLook::close(GameWindow *parent)
{
	if (!s_isOpen || s_setup.parent != parent)
		return;
	s_isOpen = FALSE;
	s_setup = Setup();
}

void MatchSetupLook::update()
{
	const GameInfo *game = s_isOpen ? getGame() : nullptr;
	if (game == nullptr)
		return;
	const Bool table = hasTable(game);
	for (Int i = 0; i < MAX_SLOTS; ++i)
	{
		const GameSlot *slot = game->getConstSlot(i);
		const Bool hide = !table || slot == nullptr || !slot->isOccupied();
		setHidden(s_setup.playerCombo[i], !table);
		setHidden(s_setup.colorCombo[i], hide);
		setHidden(s_setup.armyCombo[i], hide);
		setHidden(s_setup.teamCombo[i], hide);
		// a player is a name and not a choice; the host still may put somebody else there
		MenuStyle::Look *look = MenuStyle::getLook(s_setup.playerCombo[i]);
		if (look != nullptr)
			look->quiet = slot != nullptr && slot->isHuman();
	}
	if (s_setup.playerName != nullptr)
		setHidden(s_setup.playerName, !table);
	if (s_copiedTime != 0 && timeGetTime() - s_copiedTime >= COPIED_MS)
	{
		s_copiedTime = 0;
		if (s_roomLayout)
			placeCopyButton(getPage());
	}
}

Bool MatchSetupLook::handleButton(Int controlID)
{
	if (!s_isOpen || !s_roomLayout || controlID != (Int)TheNameKeyGenerator->nameToKey(COPY_BUTTON))
		return FALSE;
	if (NetworkDirectConnectCopyCode())
	{
		s_copiedTime = timeGetTime();
		if (s_copiedTime == 0)
			s_copiedTime = 1;
		placeCopyButton(getPage());
	}
	return TRUE;
}

void MatchSetupLook::openMapChoice(const MapChoice &choice)
{
	s_isChoiceOpen = FALSE;
	if (!s_isOpen || choice.parent == nullptr)
		return;
	s_choice = choice;
	s_isChoiceOpen = TRUE;
	s_setup.parent->winHide(TRUE);	// this page stands in its place

	const Page page = getPage();
	GameWindow *const controls[] = { choice.list, choice.map, choice.gameMaps, choice.ownMaps, choice.choose, choice.back };
	for (Int i = 0; i < (Int)ARRAY_SIZE(controls); ++i)
		takeControl(choice.parent, controls[i]);
	MenuStyle::hideAll(choice.parent);
	MenuStyle::Page::placeFullScreen(choice.parent);
	MenuStyle::dress(choice.parent, MenuStyle::PAGE).paint = paintChoice;

	page.place(choice.gameMaps, LEFT, 146.0f, 230.0f, 46.0f);
	MenuStyle::dress(choice.gameMaps, MenuStyle::SEGMENT).title = getText(MenuText::GAME_MAPS);
	page.place(choice.ownMaps, LEFT + 230.0f, 146.0f, 230.0f, 46.0f);
	MenuStyle::dress(choice.ownMaps, MenuStyle::SEGMENT).title = getText(MenuText::OWN_MAPS);
	const Real footer = getFooterTop(page);
	page.place(choice.list, LEFT, 212.0f, 1128.0f, getMapListHeight(page));
	MenuStyle::dress(choice.list, MenuStyle::LIST).arrow = TRUE;
	MenuStyle::setRowHeight(choice.list, MAP_ROW);
	placeMap(choice.parent, choice.map, choice.startSpot, 1284.0f, 212.0f, 540.0f, 540.0f);
	page.place(choice.back, LEFT, footer, page.textWidth(getText(MenuText::BACK), 26.0f, MenuStyle::REGULAR) + 76.0f, FOOTER_HEIGHT);
	MenuStyle::dress(choice.back, MenuStyle::BUTTON).title = getText(MenuText::BACK);
	page.place(choice.choose, SIDE_LEFT, footer, SIDE_WIDTH, FOOTER_HEIGHT);
	MenuStyle::Look &choose = MenuStyle::dress(choice.choose, MenuStyle::PRIMARY);
	choose.title = getText(MenuText::CHOOSE);
	choose.size = 31.0f;
	for (Int i = 0; i < (Int)ARRAY_SIZE(controls); ++i)
		controls[i]->winHide(FALSE);
}

void MatchSetupLook::closeMapChoice()
{
	if (!s_isChoiceOpen)
		return;
	s_isChoiceOpen = FALSE;
	if (s_isOpen)
	{
		s_setup.parent->winHide(FALSE);
		TheWindowManager->winSetFocus(s_setup.parent);
	}
}
