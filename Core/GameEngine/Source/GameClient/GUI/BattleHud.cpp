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

#include "GameClient/BattleHud.h"

#include "Common/GameUtility.h"
#include "Common/SpecialPower.h"
#include "GameClient/BattlePanel.h"
#include "GameClient/BattlePoints.h"
#include "GameClient/BattleSigns.h"
#include "GameClient/ControlBar.h"
#include "GameClient/Display.h"
#include "GameClient/GameFont.h"
#include "GameClient/GameText.h"
#include "GameClient/Image.h"
#include "GameClient/MenuStyle.h"
#include "GameClient/MenuText.h"

#include <algorithm>
#include <map>
#include <vector>

using MenuStyle::Page;

namespace BattleHud
{

static const Real MIN_PAGE_WIDTH = 1200.0f;	// two blocks and the space between them, so narrow screens keep readable letters
static const Real MARGIN = 24.0f;
static const Real GAP = 8.0f;
static const Real BLOCK_WIDTH = 460.0f;
static const Real ROW_HEIGHT = 44.0f;
static const Real MORE_HEIGHT = 34.0f;
static const Real TEXT_SIZE = 18.0f;
static const Real BAR_BRIGHTNESS = 60.0f;

/// Thinner than the glass of the menus, because the battle goes on behind it.
static void drawBlock(const Page &page, Real x, Real y, Real width, Real height, Real opacity = 1.0f)
{
	page.fill(x, y, width, height, MenuStyle::fade((Color)0xD6060C14, opacity));
	page.frame(x, y, width, height, 1.0f, MenuStyle::fade((Color)0x26FFFFFF, opacity));
}

Color getReadableColor(Color color, Real brightness)
{
	UnsignedByte red, green, blue, alpha;
	GameGetColorComponents(color, &red, &green, &blue, &alpha);
	const Real own = 0.299f * red + 0.587f * green + 0.114f * blue;
	if (own >= brightness)
		return color;
	const Real part = (brightness - own) / (255.0f - own);
	return GameMakeColor(red + REAL_TO_INT((255 - red) * part), green + REAL_TO_INT((255 - green) * part),
		blue + REAL_TO_INT((255 - blue) * part), alpha);
}

static void drawSign(const Page &page, Sign sign, Real x, Real y, Real size, Color color)
{
	static const BattleSigns::Sign signs[SIGN_COUNT] = { BattleSigns::WARNING, BattleSigns::WARNING, BattleSigns::DONE, BattleSigns::SPOTTED, BattleSigns::FLAG, BattleSigns::CHAT };
	if (sign != SIGN_NONE)
		BattleSigns::draw(page, signs[sign], x, y, size, color);
}

//-------------------------------------------------------------------------------------------------
// Time and superweapons
//-------------------------------------------------------------------------------------------------
namespace
{
	std::vector<Superweapon> s_weapons;
	Real s_listX = 0.0f;		///< where time and list were drawn the last time
	Real s_listEnd = 0.0f;
	Real s_eventsEnd = 0.0f;	///< where the events were drawn in this picture or the one before

	typedef std::map<const SpecialPowerTemplate *, const Image *> PowerImageMap;
	PowerImageMap s_powerImages;

	/// The picture of the button that fires this weapon.
	const Image *getPowerImage(const SpecialPowerTemplate *power)
	{
		const PowerImageMap::const_iterator found = s_powerImages.find(power);
		if (found != s_powerImages.end())
			return found->second;
		const Image *image = nullptr;
		for (const CommandButton *button = TheControlBar->getCommandButtons(); button != nullptr && image == nullptr; button = button->getNext())
		{
			const GUICommandType type = button->getCommandType();
			if (type != GUI_COMMAND_SPECIAL_POWER && type != GUI_COMMAND_SPECIAL_POWER_FROM_SHORTCUT)
				continue;
			const SpecialPowerTemplate *own = button->getSpecialPowerTemplate();
			if (own != nullptr && own->getName() == power->getName())
				image = button->getButtonImage();
		}
		s_powerImages[power] = image;
		return image;
	}

	Bool isEarlier(const Superweapon &a, const Superweapon &b)
	{
		if (a.side != b.side)
			return a.side < b.side;
		if (a.ready != b.ready)
			return a.ready;
		if (a.seconds != b.seconds)
			return a.seconds < b.seconds;
		return a.player < b.player;
	}

	/// Several weapons of the same kind of one player become one line, which shows the one that is ready first.
	void joinSame()
	{
		size_t kept = 0;
		for (size_t i = 0; i < s_weapons.size(); ++i)
		{
			size_t k = 0;
			while (k < kept && (s_weapons[k].player != s_weapons[i].player || s_weapons[k].power != s_weapons[i].power))
				++k;
			if (k < kept)
				++s_weapons[k].count;
			else
			{
				if (kept != i)
					s_weapons[kept] = s_weapons[i];
				++kept;
			}
		}
		s_weapons.resize(kept);
	}

	void drawWeaponText(const Page &page, const Superweapon &weapon, Real x, Real y)
	{
		UnicodeString time;
		if (weapon.ready)
			time = MenuText::get(MenuText::HUD_READY);
		else
			time.format(L"%d:%2.2d", weapon.seconds / 60, weapon.seconds % 60);
		const Real right = x + BLOCK_WIDTH - 16.0f;
		const Real timeWidth = page.textWidth(time, 20.0f, MenuStyle::SEMIBOLD) + 2.0f;
		page.text(time, right - timeWidth, y, timeWidth, ROW_HEIGHT, 20.0f, MenuStyle::SEMIBOLD, weapon.ready ? MenuStyle::ACCENT : MenuStyle::WHITE, MenuStyle::RIGHT);

		UnicodeString name = weapon.name;
		if (weapon.count > 1)
		{
			UnicodeString count;
			count.format(L" \x00D7 %d", weapon.count);
			name.concat(count);
		}
		const Bool own = weapon.side == OWN;
		const Real nameWidth = right - timeWidth - 12.0f - (x + 107.0f);
		const MenuStyle::Weight weight = own ? MenuStyle::SEMIBOLD : MenuStyle::REGULAR;
		const MenuStyle::FittedName fitted = page.fitName(name, nameWidth, ROW_HEIGHT, ROW_HEIGHT, TEXT_SIZE, 14.0f, 14.0f, weight);
		page.drawName(fitted, x + 107.0f, y + (ROW_HEIGHT - fitted.height) * 0.5f, nameWidth, weight, own ? MenuStyle::WHITE : (Color)0xFFC3CFDA);
	}
}

void beginSuperweapons()
{
	s_weapons.clear();
}

void addSuperweapon(const Superweapon &weapon)
{
	s_weapons.push_back(weapon);
}

/// In units of the page. top: first free pixel line.
static Real getFirstLine(const Page &page, Int top)
{
	return max(MARGIN, (Real)top / (Real)TheDisplay->getHeight() * page.height());
}

Int getHeight(Bool withTime, Int top)
{
	const Page page(0.0f, MIN_PAGE_WIDTH);
	return page.pixelY(getFirstLine(page, top) + (withTime ? ROW_HEIGHT + GAP : 0.0f) + (Real)s_weapons.size() * ROW_HEIGHT);
}

void drawTimeAndSuperweapons(Int seconds, Int bottom, Int right, Int top)
{
	if (!MenuStyle::isActive())
		return;
	const Page page(0.0f, MIN_PAGE_WIDTH);
	const Real x = page.width() - MARGIN - BLOCK_WIDTH - (Real)right / (Real)TheDisplay->getHeight() * page.height();
	const Real timeY = getFirstLine(page, top);
	const Real listY = timeY + (seconds >= 0 ? ROW_HEIGHT + GAP : 0.0f);

	Int shown = (Int)s_weapons.size();
	if (shown > 0)
	{
		// TheSuperHackers @bugfix DarBaala 01/01/2027 The list ends above the window of the points, its lines shone through that window.
		const Int free = BattlePoints::getFreeBottom(page.pixelX(x), page.pixelX(x + BLOCK_WIDTH), bottom);
		const Real room = (Real)free / (Real)TheDisplay->getHeight() * page.height() - listY - (free < bottom ? GAP : 0.0f);
		std::stable_sort(s_weapons.begin(), s_weapons.end(), isEarlier);
		if ((Real)shown * ROW_HEIGHT > room)
			joinSame();
		shown = (Int)s_weapons.size();
		if ((Real)shown * ROW_HEIGHT > room)
			shown = min(shown, max(1, (Int)((room - MORE_HEIGHT) / ROW_HEIGHT)));
	}
	const Int more = (Int)s_weapons.size() - shown;
	const Real moreY = listY + (Real)shown * ROW_HEIGHT;
	s_listX = x;
	s_listEnd = moreY + (more > 0 ? MORE_HEIGHT : 0.0f);

	// First all areas in one go, then the pictures, then the texts: each change costs a draw call.
	TheDisplay->beginBatch();
	if (seconds >= 0)
		drawBlock(page, x, timeY, BLOCK_WIDTH, ROW_HEIGHT);
	if (shown > 0)
		drawBlock(page, x, listY, BLOCK_WIDTH, (Real)shown * ROW_HEIGHT + (more > 0 ? MORE_HEIGHT : 0.0f));
	for (Int i = 0; i < shown; ++i)
	{
		const Real y = listY + (Real)i * ROW_HEIGHT;
		page.fill(x + 1.0f, y, 5.0f, ROW_HEIGHT, getReadableColor(s_weapons[i].color, BAR_BRIGHTNESS));
		if (i > 0)
			page.line(x + 6.0f, y, BLOCK_WIDTH - 7.0f, s_weapons[i - 1].side == OWN && s_weapons[i].side != OWN ? (Color)0x57FFFFFF : (Color)0x17FFFFFF);
	}
	if (more > 0)
		page.line(x + 6.0f, moreY, BLOCK_WIDTH - 7.0f, (Color)0x17FFFFFF);
	for (Int i = 0; i < shown; ++i)
		page.image(getPowerImage(s_weapons[i].power), x + 16.0f, listY + (Real)i * ROW_HEIGHT + 6.0f, 40.0f, 32.0f, TRUE);
	for (Int i = 0; i < shown; ++i)
		page.image(s_weapons[i].emblem, x + 63.0f, listY + (Real)i * ROW_HEIGHT + 7.0f, 38.0f, 30.0f, TRUE);
	TheDisplay->endBatch();

	if (seconds >= 0)
	{
		UnicodeString time;
		if (seconds >= 3600)
			time.format(L"%d:%2.2d:%2.2d", seconds / 3600, seconds / 60 % 60, seconds % 60);
		else
			time.format(L"%2.2d:%2.2d", seconds / 60, seconds % 60);
		page.text(MenuText::get(MenuText::HUD_TIME), x + 16.0f, timeY, 200.0f, ROW_HEIGHT, TEXT_SIZE, MenuStyle::REGULAR, MenuStyle::TEXT_SOFT);
		page.text(time, x + 216.0f, timeY, BLOCK_WIDTH - 232.0f, ROW_HEIGHT, 26.0f, MenuStyle::SEMIBOLD, MenuStyle::WHITE, MenuStyle::RIGHT);
	}
	for (Int i = 0; i < shown; ++i)
		drawWeaponText(page, s_weapons[i], x, listY + (Real)i * ROW_HEIGHT);
	if (more > 0)
	{
		UnicodeString text;
		text.format(MenuText::get(MenuText::HUD_MORE), more);
		page.text(text, x + 16.0f, moreY, BLOCK_WIDTH - 32.0f, MORE_HEIGHT, TEXT_SIZE, MenuStyle::REGULAR, MenuStyle::TEXT_SOFT);
	}
}

//-------------------------------------------------------------------------------------------------
// Events
//-------------------------------------------------------------------------------------------------
namespace
{
	struct EventKind
	{
		const char *label;
		Sign sign;
		MenuText::Id better;	///< says it better than the string file, COUNT: that one is good
	};

	const EventKind s_eventKinds[] =
	{
		{ "RADAR:HarvesterUnderAttack", SIGN_WARNING, MenuText::COUNT },
		{ "RADAR:UnitUnderAttack", SIGN_WARNING, MenuText::COUNT },
		{ "RADAR:StructureUnderAttack", SIGN_WARNING, MenuText::COUNT },
		{ "RADAR:UnderAttack", SIGN_WARNING, MenuText::COUNT },
		{ "RADAR:Infiltration", SIGN_SPOTTED, MenuText::COUNT },
		{ "MESSAGE:StealthDiscovered", SIGN_SPOTTED, MenuText::COUNT },
		{ "MESSAGE:StealthNeutralized", SIGN_SPOTTED, MenuText::COUNT },
		{ "DOZER:RepairComplete", SIGN_DONE, MenuText::COUNT },
		{ "GUI:GameSaveComplete", SIGN_DONE, MenuText::COUNT },
		// Some Russian string files put the name into the middle of a sentence, where its ending is wrong.
		{ "DOZER:ConstructionComplete", SIGN_DONE, MenuText::HUD_BUILT },
		{ "UPGRADE:UpgradeComplete", SIGN_DONE, MenuText::HUD_UPGRADED },
		{ "GUI:RallyPointSet", SIGN_FLAG, MenuText::HUD_RALLY },
	};

	/// Was the text made from this format? Then name is what stands at the place of its only %.
	Bool isMadeFrom(const UnicodeString &text, const UnicodeString &format, UnicodeString &name)
	{
		const WideChar *f = format.str();
		const WideChar *percent = wcschr(f, L'%');
		if (percent == nullptr)
			return text.compare(format) == 0;
		const WideChar *tail = percent + 1;
		while (*tail == L'l' || *tail == L'h' || *tail == L'w')
			++tail;
		if (*tail == 0)
			return FALSE;
		++tail;
		if (wcschr(tail, L'%') != nullptr)
			return FALSE;
		const Int before = (Int)(percent - f);
		const Int after = (Int)wcslen(tail);
		const Int length = text.getLength();
		if (before + after == 0 || length < before + after || wcsncmp(text.str(), f, before) != 0 || wcscmp(text.str() + length - after, tail) != 0)
			return FALSE;
		name.clear();
		for (Int i = before; i < length - after; ++i)
			name.concat(text.getCharAt(i));
		return TRUE;
	}
}

Sign prepareEvent(UnicodeString &text)
{
	for (Int i = 0; i < ARRAY_SIZE(s_eventKinds); ++i)
	{
		const EventKind &kind = s_eventKinds[i];
		Bool exists = FALSE;
		const UnicodeString format = TheGameText->fetch(kind.label, &exists);
		UnicodeString name;
		if (!exists || !isMadeFrom(text, format, name))
			continue;
		if (kind.better != MenuText::COUNT && !name.isEmpty() && MenuText::isRussian())
			text.format(MenuText::get(kind.better), name.str());
		return kind.sign;
	}
	return SIGN_NONE;
}

void drawEvents(const Event *events, Int count, Int top, Int left)
{
	s_eventsEnd = 0.0f;
	if (count <= 0 || !MenuStyle::isActive())
		return;
	const Page page(0.0f, MIN_PAGE_WIDTH);
	const Real unit = page.height() / (Real)TheDisplay->getHeight();
	const Real x = MARGIN + (Real)left * unit;
	const Real textX = x + 46.0f;
	const Real textWidth = BLOCK_WIDTH - 62.0f;
	const Real between = 10.0f;
	Real blockY = getFirstLine(page, top);
	if (left > 0 && x + BLOCK_WIDTH + GAP > s_listX)
		blockY = max(blockY, s_listEnd + GAP);	// a narrow screen has no room beside the list
	Real height = 12.0f + between * (Real)(count - 1);
	for (Int i = 0; i < count; ++i)
		height += page.paragraphHeight(events[i].text, textWidth, TEXT_SIZE, MenuStyle::REGULAR);

	Real opacity = 0.0f;
	for (Int i = 0; i < count; ++i)
		opacity = max(opacity, events[i].opacity);
	TheDisplay->beginBatch();
	drawBlock(page, x, blockY, BLOCK_WIDTH, height + 6.0f, opacity);
	s_eventsEnd = blockY + height + 6.0f;
	TheDisplay->endBatch();

	Real y = blockY + 9.0f;
	for (Int i = 0; i < count; ++i)
	{
		// each step of the opacity is a sentence of its own in the text store
		const Real shade = ceilf(events[i].opacity * 8.0f) / 8.0f;
		drawSign(page, events[i].sign, x + 15.0f, y + 3.0f, 20.0f, MenuStyle::fade(events[i].signColor, shade));
		y += page.paragraph(events[i].text, textX, y, textWidth, TEXT_SIZE, MenuStyle::REGULAR, MenuStyle::fade((Color)0xFFE6EDF3, shade)) + between;
	}
}

//-------------------------------------------------------------------------------------------------
// Building sites
//-------------------------------------------------------------------------------------------------
void drawConstruction(Int centerX, Int centerY, Real percent, Bool words)
{
	if (!MenuStyle::isActive())
		return;
	const Page page(0.0f, MIN_PAGE_WIDTH);
	const Real unit = page.height() / (Real)TheDisplay->getHeight();
	const Real size = 16.0f;
	const Int number = REAL_TO_INT(percent + 0.5f);
	UnicodeString text;
	if (words)
		text.format(MenuText::get(MenuText::HUD_CONSTRUCTION), number);
	else
		text.format(L"%d%%", number);
	const Real width = max(64.0f, page.textWidth(text, size, MenuStyle::SEMIBOLD) + 20.0f);
	const Real height = 34.0f;
	const Real x = (Real)centerX * unit - width * 0.5f;
	const Real y = (Real)centerY * unit - 4.0f;
	const Real barWidth = width - 16.0f;

	TheDisplay->beginBatch();
	page.fill(x, y, width, height, (Color)0xB8060C14);
	page.fill(x + 8.0f, y + 25.0f, barWidth, 3.0f, (Color)0x38FFFFFF);
	page.fill(x + 8.0f, y + 25.0f, barWidth * clamp(0.0f, percent / 100.0f, 1.0f), 3.0f, MenuStyle::ACCENT);
	TheDisplay->endBatch();
	page.text(text, x, y + 1.0f, width, 23.0f, size, MenuStyle::SEMIBOLD, MenuStyle::WHITE, MenuStyle::CENTER);
}

//-------------------------------------------------------------------------------------------------
// Texts of a map
//-------------------------------------------------------------------------------------------------
void drawCaption(const UnicodeString &text, Int centerX, Int y)
{
	if (text.isEmpty() || !MenuStyle::isActive())
		return;
	const Page page(0.0f, MIN_PAGE_WIDTH);
	const Real unit = page.height() / (Real)TheDisplay->getHeight();
	const Real size = 16.0f;
	Real textWidth = 0.0f;
	Int lines = 0;
	UnicodeString line;
	for (const WideChar *c = text.str(); ; ++c)
	{
		if (*c != 0 && *c != L'\n')
		{
			line.concat(*c);
			continue;
		}
		textWidth = max(textWidth, page.textWidth(line, size, MenuStyle::SEMIBOLD) + 4.0f);
		++lines;
		line.clear();
		if (*c == 0)
			break;
	}
	const Bool isLong = lines > 1 || textWidth > BLOCK_WIDTH;
	textWidth = min(textWidth, BLOCK_WIDTH);
	const Real width = textWidth + 20.0f;
	const Real height = isLong ? page.paragraphHeight(text, textWidth, size, MenuStyle::SEMIBOLD) + 10.0f : 28.0f;
	const Real x = (Real)centerX * unit - width * 0.5f;
	const Real top = (Real)y * unit;
	page.fill(x, top, width, height, (Color)0xB8060C14);
	if (isLong)
		page.paragraph(text, x + 10.0f, top + 4.0f, textWidth, size, MenuStyle::SEMIBOLD, MenuStyle::WHITE);
	else
		page.text(text, x, top, width, height, size, MenuStyle::SEMIBOLD, MenuStyle::WHITE, MenuStyle::CENTER);
}

void drawTimers(const Timer *timers, Int count, Int x, Bool isRightEdge, Int y)
{
	if (count <= 0 || !MenuStyle::isActive())
		return;
	const Page page(0.0f, MIN_PAGE_WIDTH);
	const Real unit = page.height() / (Real)TheDisplay->getHeight();
	const Real rowHeight = 38.0f;
	const Real valueSize = 20.0f;
	Real width = 200.0f;
	for (Int i = 0; i < count; ++i)
		width = max(width, page.textWidth(timers[i].name, TEXT_SIZE, MenuStyle::REGULAR) + page.textWidth(timers[i].value, valueSize, MenuStyle::SEMIBOLD) + 56.0f);
	width = min(ceilf(width / 20.0f) * 20.0f, page.width() * 0.5f);	// not with each digit another width
	const Real height = (Real)count * rowHeight;
	const Real left = clamp(MARGIN, (Real)x * unit - (isRightEdge ? width : 0.0f), page.width() - MARGIN - width);
	const Real top = max(MARGIN, (Real)y * unit + rowHeight - height);

	TheDisplay->beginBatch();
	drawBlock(page, left, top, width, height);
	for (Int i = 1; i < count; ++i)
		page.line(left + 1.0f, top + (Real)i * rowHeight, width - 2.0f, (Color)0x17FFFFFF);
	TheDisplay->endBatch();
	for (Int i = 0; i < count; ++i)
	{
		const Real rowY = top + height - (Real)(i + 1) * rowHeight;
		const Real valueWidth = page.textWidth(timers[i].value, valueSize, MenuStyle::SEMIBOLD) + 2.0f;
		page.text(timers[i].value, left + width - 16.0f - valueWidth, rowY, valueWidth, rowHeight, valueSize, MenuStyle::SEMIBOLD, timers[i].color, MenuStyle::RIGHT);
		page.text(timers[i].name, left + 16.0f, rowY, width - 44.0f - valueWidth, rowHeight, TEXT_SIZE, MenuStyle::REGULAR, (Color)0xFFC3CFDA);
	}
}

GameFont *getFont(Real size)
{
	const Page page(0.0f, MIN_PAGE_WIDTH);
	return TheFontLibrary->getFont("Segoe UI Semibold", max(7, REAL_TO_INT(page.pixels(size) * 0.75f + 0.5f)), FALSE);
}

//-------------------------------------------------------------------------------------------------
// The players for those who only watch
//-------------------------------------------------------------------------------------------------
void drawWatched(const Watched *players, Int count, Bool withMoneyPerMinute, Int left, Int middle, Int bottom)
{
	if (count <= 0 || !MenuStyle::isActive())
		return;
	enum Column { TEAM, MONEY, PER_MINUTE, RANK, EXPERIENCE, COLUMN_COUNT };
	static const Real widths[COLUMN_COUNT] = { 78.0f, 84.0f, 84.0f, 52.0f, 62.0f };
	static const MenuText::Id heads[COLUMN_COUNT] = { MenuText::TEAM, MenuText::WATCH_MONEY, MenuText::PANEL_PER_MINUTE, MenuText::WATCH_RANK, MenuText::WATCH_XP };
	const Real nameWidth = 190.0f;
	const Real headHeight = 28.0f;
	const Real rowHeight = 36.0f;

	const Page page(0.0f, MIN_PAGE_WIDTH);
	const Real unit = page.height() / (Real)TheDisplay->getHeight();
	Bool isUsed[COLUMN_COUNT] = { FALSE, TRUE, withMoneyPerMinute, TRUE, TRUE };
	for (Int i = 0; i < count; ++i)
		if (players[i].team > 0)
			isUsed[TEAM] = TRUE;
	Real width = 16.0f + nameWidth + 16.0f;
	for (Int column = 0; column < COLUMN_COUNT; ++column)
		if (isUsed[column])
			width += widths[column];
	const Real height = headHeight + (Real)count * rowHeight;
	const Real x = max(MARGIN, (Real)left * unit);
	Real y = max((Real)middle * unit - height * 0.5f, s_eventsEnd > 0.0f ? s_eventsEnd + GAP : MARGIN);
	y = max(MARGIN, min(y, (Real)bottom * unit - height));

	TheDisplay->beginBatch();
	drawBlock(page, x, y, width, height);
	for (Int i = 0; i < count; ++i)
	{
		const Real rowY = y + headHeight + (Real)i * rowHeight;
		page.fill(x + 1.0f, rowY, 5.0f, rowHeight, MenuStyle::fade(getReadableColor(players[i].color, BAR_BRIGHTNESS), players[i].isOut ? 0.4f : 1.0f));
		page.line(x + 6.0f, rowY, width - 7.0f, (Color)0x17FFFFFF);
	}
	TheDisplay->endBatch();

	page.text(MenuText::get(MenuText::WATCH_PLAYER), x + 16.0f, y, nameWidth, headHeight, 14.0f, MenuStyle::REGULAR, MenuStyle::TEXT_DIM);
	for (Int i = 0; i < count; ++i)
		page.text(players[i].name, x + 16.0f, y + headHeight + (Real)i * rowHeight, nameWidth, rowHeight, TEXT_SIZE, MenuStyle::SEMIBOLD,
			players[i].isOut ? MenuStyle::TEXT_DIM : MenuStyle::WHITE);
	Real right = x + 16.0f + nameWidth;
	for (Int column = 0; column < COLUMN_COUNT; ++column)
	{
		if (!isUsed[column])
			continue;
		const Real columnX = right;
		right += widths[column];
		page.text(MenuText::get(heads[column]), columnX, y, widths[column], headHeight, 14.0f, MenuStyle::REGULAR, MenuStyle::TEXT_DIM, MenuStyle::RIGHT);
		for (Int i = 0; i < count; ++i)
		{
			const Watched &player = players[i];
			UnicodeString text;
			switch (column)
			{
				case TEAM: if (player.team > 0) text.format(L"%d", player.team); break;
				case MONEY: text = BattlePanel::makeAmount(player.money); break;
				case PER_MINUTE: text = BattlePanel::makeAmount(player.moneyPerMinute); break;
				case RANK: text.format(L"%d", player.rank); break;
				default: text = BattlePanel::makeAmount(player.experience); break;
			}
			page.text(text, columnX, y + headHeight + (Real)i * rowHeight, widths[column], rowHeight, TEXT_SIZE, column == MONEY ? MenuStyle::SEMIBOLD : MenuStyle::REGULAR,
				player.isOut ? MenuStyle::TEXT_DIM : column == MONEY ? MenuStyle::WHITE : (Color)0xFFC3CFDA, MenuStyle::RIGHT);
		}
	}
}

void freeResources()
{
	BattleSigns::freeResources();
	s_powerImages.clear();
	s_weapons.clear();
}

}
