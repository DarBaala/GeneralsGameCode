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
#include "GameClient/ControlBar.h"
#include "GameClient/Display.h"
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

/// Thinner than the glass of the menus, because the battle goes on behind it.
static void drawBlock(const Page &page, Real x, Real y, Real width, Real height, Real opacity = 1.0f)
{
	page.fill(x, y, width, height, MenuStyle::fade((Color)0xD6060C14, opacity));
	page.frame(x, y, width, height, 1.0f, MenuStyle::fade((Color)0x26FFFFFF, opacity));
}

//-------------------------------------------------------------------------------------------------
// Signs: lines on a field of 26 x 26, drawn once for each size with soft edges.
//-------------------------------------------------------------------------------------------------
namespace
{
	const Real SIGN_FIELD = 26.0f;
	const Real PEN_UP = -1.0f;
	const Real PEN_END = -2.0f;

	const Real s_warning[] = { 13,3, 24,22, 2,22, 13,3, PEN_UP,0, 13,10, 13,15, PEN_UP,0, 13,18.6f, 13,18.8f, PEN_END };
	const Real s_done[] = { 4,14, 10,20, 22,6, PEN_END };
	const Real s_spotted[] = { 2,13, 5,9.6f, 9,7.5f, 13,7, 17,7.5f, 21,9.6f, 24,13, 21,16.4f, 17,18.5f, 13,19, 9,18.5f, 5,16.4f, 2,13, PEN_UP,0, 13,12, 13,14, PEN_END };
	const Real s_flag[] = { 6,24, 6,4, 21,4, 17,9, 21,14, 6,14, PEN_END };
	const Real s_chat[] = { 3,4, 23,4, 23,18, 12,18, 7,23, 7,18, 3,18, 3,4, PEN_END };
	const Real *const s_signs[SIGN_COUNT] = { nullptr, s_warning, s_done, s_spotted, s_flag, s_chat };

	typedef std::map<std::pair<Int, Int>, Image *> SignMap;
	SignMap s_signImages;

	Real distanceToLine(Real x, Real y, const Real *a, const Real *b)
	{
		const Real dx = b[0] - a[0];
		const Real dy = b[1] - a[1];
		const Real part = clamp(0.0f, ((x - a[0]) * dx + (y - a[1]) * dy) / max(0.0001f, dx * dx + dy * dy), 1.0f);
		const Real ox = x - (a[0] + part * dx);
		const Real oy = y - (a[1] + part * dy);
		return sqrtf(ox * ox + oy * oy);
	}

	const Image *getSignImage(Sign sign, Int size)
	{
		const std::pair<Int, Int> key(sign, size);
		const SignMap::const_iterator found = s_signImages.find(key);
		if (found != s_signImages.end())
			return found->second;

		std::vector<UnsignedByte> opacity(size * size);
		const Real scale = SIGN_FIELD / (Real)size;
		const Real halfPen = max(1.2f, 0.65f * scale);
		for (Int y = 0; y < size; ++y)
		{
			for (Int x = 0; x < size; ++x)
			{
				Real distance = SIGN_FIELD;
				for (const Real *point = s_signs[sign]; point[2] != PEN_END; point += 2)
				{
					if (point[0] != PEN_UP && point[2] != PEN_UP)
						distance = min(distance, distanceToLine(((Real)x + 0.5f) * scale, ((Real)y + 0.5f) * scale, point, point + 2));
				}
				opacity[y * size + x] = (UnsignedByte)(255.0f * clamp(0.0f, (halfPen - distance) / scale + 0.5f, 1.0f));
			}
		}
		Image *image = TheDisplay->createMaskImage(size, size, &opacity[0]);
		s_signImages[key] = image;
		return image;
	}

	void drawSign(const Page &page, Sign sign, Real x, Real y, Real size, Color color)
	{
		if (sign == SIGN_NONE)
			return;
		const Int pixels = max(8, page.pixels(size));
		const Image *image = getSignImage(sign, pixels);
		const Int left = page.pixelX(x);
		const Int top = page.pixelY(y);
		if (image != nullptr)
			TheDisplay->drawImage(image, left, top, left + pixels, top + pixels, color);
	}
}

//-------------------------------------------------------------------------------------------------
// Time and superweapons
//-------------------------------------------------------------------------------------------------
namespace
{
	std::vector<Superweapon> s_weapons;
	Real s_listX = 0.0f;		///< where time and list were drawn the last time
	Real s_listEnd = 0.0f;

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
		page.text(name, x + 107.0f, y, right - timeWidth - 12.0f - (x + 107.0f), ROW_HEIGHT, TEXT_SIZE, own ? MenuStyle::SEMIBOLD : MenuStyle::REGULAR,
			own ? MenuStyle::WHITE : (Color)0xFFC3CFDA);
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

Int getHeight(Bool withTime)
{
	const Page page(0.0f, MIN_PAGE_WIDTH);
	return page.pixelY(MARGIN + (withTime ? ROW_HEIGHT + GAP : 0.0f) + (Real)s_weapons.size() * ROW_HEIGHT);
}

void drawTimeAndSuperweapons(Int seconds, Int bottom, Int right)
{
	if (!MenuStyle::isActive())
		return;
	const Page page(0.0f, MIN_PAGE_WIDTH);
	const Real x = page.width() - MARGIN - BLOCK_WIDTH - (Real)right / (Real)TheDisplay->getHeight() * page.height();
	const Real listY = MARGIN + (seconds >= 0 ? ROW_HEIGHT + GAP : 0.0f);

	Int shown = (Int)s_weapons.size();
	if (shown > 0)
	{
		const Real room = (Real)bottom / (Real)TheDisplay->getHeight() * page.height() - listY;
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
		drawBlock(page, x, MARGIN, BLOCK_WIDTH, ROW_HEIGHT);
	if (shown > 0)
		drawBlock(page, x, listY, BLOCK_WIDTH, (Real)shown * ROW_HEIGHT + (more > 0 ? MORE_HEIGHT : 0.0f));
	for (Int i = 0; i < shown; ++i)
	{
		const Real y = listY + (Real)i * ROW_HEIGHT;
		page.fill(x + 1.0f, y, 5.0f, ROW_HEIGHT, s_weapons[i].color);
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
		page.text(MenuText::get(MenuText::HUD_TIME), x + 16.0f, MARGIN, 200.0f, ROW_HEIGHT, TEXT_SIZE, MenuStyle::REGULAR, MenuStyle::TEXT_SOFT);
		page.text(time, x + 216.0f, MARGIN, BLOCK_WIDTH - 232.0f, ROW_HEIGHT, 26.0f, MenuStyle::SEMIBOLD, MenuStyle::WHITE, MenuStyle::RIGHT);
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
	if (count <= 0 || !MenuStyle::isActive())
		return;
	const Page page(0.0f, MIN_PAGE_WIDTH);
	const Real unit = page.height() / (Real)TheDisplay->getHeight();
	const Real x = MARGIN + (Real)left * unit;
	const Real textX = x + 46.0f;
	const Real textWidth = BLOCK_WIDTH - 62.0f;
	const Real between = 10.0f;
	Real blockY = max(MARGIN, (Real)top * unit);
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

void freeResources()
{
	if (TheDisplay != nullptr)
	{
		for (SignMap::iterator it = s_signImages.begin(); it != s_signImages.end(); ++it)
			TheDisplay->freeMaskImage(it->second);
	}
	s_signImages.clear();
	s_powerImages.clear();
	s_weapons.clear();
}

}
