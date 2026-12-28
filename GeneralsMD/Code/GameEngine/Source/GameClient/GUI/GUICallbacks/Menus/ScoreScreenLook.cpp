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

#include "GameClient/ScoreScreenLook.h"

#include "Common/NameKeyGenerator.h"
#include "GameClient/Display.h"
#include "GameClient/Gadget.h"
#include "GameClient/GadgetListBox.h"
#include "GameClient/GadgetStaticText.h"
#include "GameClient/GameWindow.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/Image.h"
#include "GameClient/MenuStyle.h"
#include "GameNetwork/NetworkDefs.h"

using MenuStyle::Page;

namespace
{
	const Real LEFT = 96.0f;
	const Real WIDTH = 1728.0f;
	const Real TITLE_MIDDLE = 90.0f;			// where the titles of the other screens have it
	const Real GROUP_TOP = 196.0f;
	const Real HEADER_BOTTOM = 344.0f;
	const Real ROW = 52.0f;
	const Real NAME_WIDTH = 520.0f;
	const Real COLUMN_WIDTH = 164.0f;
	const Real BELOW_TABLE = HEADER_BOTTOM + MAX_SLOTS * ROW + 16.0f;
	const Real FOOTER = 114.0f;						// from its top to the lower edge of the page
	const Real FOOTER_HEIGHT = 72.0f;
	const Real PRIMARY_LEFT = 1414.0f;
	const Real PRIMARY_WIDTH = 410.0f;
	const Color GRAY = (Color)0xFF93A4B5;
	const Color ROW_LINE = (Color)0x21FFFFFF;
	const Color DEFEAT = (Color)0xFFF0584C;

	enum { VALUE_COUNT = 7 };

	struct Row
	{
		UnicodeString name;
		Color color;
		const Image *army;
		Bool isObserver;
		UnicodeString values[VALUE_COUNT];
	};

	ScoreScreenLook::Screen s_screen;
	std::vector<Row> s_rows;
	std::vector<UnicodeString> s_advice;
	const Image *s_background = nullptr;
	const Image *s_portrait = nullptr;
	UnicodeString s_portraitTitle;
	UnicodeString s_portraitText;
	Bool s_isGameSaved = FALSE;
	Bool s_isAdviceHalf = FALSE;					///< the chat stands beside it

	UnicodeString getText(MenuText::Id id)
	{
		return UnicodeString(MenuText::get(id));
	}

	Page getPage()
	{
		return Page(MenuStyle::PAGE_WIDTH);
	}

	Real getFooterTop(const Page &page)
	{
		return page.height() - FOOTER;
	}

	Bool isShown(GameWindow *window)
	{
		return window != nullptr && !window->winIsHidden();
	}

	GameWindow *findCell(const char *name, Int row)
	{
		AsciiString full;
		full.format("ScoreScreen.wnd:%s%d", name, row);
		return TheWindowManager->winGetWindowFromId(s_screen.parent, TheNameKeyGenerator->nameToKey(full));
	}

	/// 1186450 -> 1 186 450
	UnicodeString groupDigits(const UnicodeString &number)
	{
		UnicodeString grouped;
		const Int length = number.getLength();
		for (Int i = 0; i < length; ++i)
		{
			if (i > 0 && (length - i) % 3 == 0 && number.getCharAt(i - 1) != L'-')
				grouped.concat(MenuText::isRussian() ? L'\u00A0' : L',');
			grouped.concat(number.getCharAt(i));
		}
		return grouped;
	}

	void readRows()
	{
		static const char *const s_values[VALUE_COUNT] = { "StaticTextUnitsBuilt", "StaticTextUnitsLost", "StaticTextUnitsDestroyed",
			"StaticTextBuildingsBuilt", "StaticTextBuildingsLost", "StaticTextBuildingsDestroyed", "StaticTextResources" };
		s_rows.clear();
		for (Int i = 0; i < MAX_SLOTS; ++i)
		{
			GameWindow *name = findCell("StaticTextPlayer", i);
			if (!isShown(name))
				continue;
			Row row;
			row.name = GadgetStaticTextGetText(name);
			row.color = (Color)(name->winGetEnabledTextColor() | 0xFF000000);
			GameWindow *army = findCell("GameWindowWinner", i);
			row.army = isShown(army) ? army->winGetEnabledImage(0) : nullptr;
			row.isObserver = isShown(findCell("StaticTextObserver", i));
			for (Int value = 0; value < VALUE_COUNT && !row.isObserver; ++value)
			{
				GameWindow *cell = findCell(s_values[value], i);
				if (cell != nullptr)
					row.values[value] = groupDigits(GadgetStaticTextGetText(cell));
			}
			s_rows.push_back(row);
		}
	}

	void readAdvice()
	{
		s_advice.clear();
		if (!isShown(s_screen.advice))
			return;
		for (Int i = 0; i < GadgetListBoxGetNumEntries(s_screen.advice); ++i)
		{
			UnicodeString text = GadgetListBoxGetText(s_screen.advice, i, 0);
			text.trim();	// they begin with empty lines
			if (!text.isEmpty())
				s_advice.push_back(text);
		}
	}

	UnicodeString getMatchLine()
	{
		UnicodeString length;
		const UnsignedInt seconds = s_screen.seconds;
		if (seconds >= 3600)
			length.format(L"%u:%02u:%02u", seconds / 3600, seconds / 60 % 60, seconds % 60);
		else
			length.format(L"%u:%02u", seconds / 60, seconds % 60);
		UnicodeString time;
		time.format(MenuText::get(MenuText::SCORE_TIME), length.str());

		UnicodeString line = s_screen.map;
		if (!line.isEmpty())
			line.concat(L"   \u00B7   ");
		line.concat(time);
		line.concat(L"   \u00B7   ");
		line.concat(MenuText::get(s_screen.mode));
		return line;
	}

	void paintHead(const Page &page)
	{
		const Bool isVictory = s_screen.result == ScoreScreenLook::RESULT_VICTORY;
		const Real top = TITLE_MIDDLE - 44.0f;
		if (s_screen.result == ScoreScreenLook::RESULT_UNKNOWN)
			page.text(getText(MenuText::SCORE_NEUTRAL), LEFT, 52.0f, 900.0f, 76.0f, 50.0f, MenuStyle::LIGHT, MenuStyle::WHITE);
		else
		{
			const Color color = isVictory ? (Color)MenuStyle::ACCENT : DEFEAT;
			page.glow(200.0f, -60.0f, 2000.0f, 660.0f, MenuStyle::fade(color, 0.28f));
			// the ring of the emblem is the middle 88 units of the picture, the wings reach out
			page.picture(isVictory ? MenuStyle::PICTURE_VICTORY : MenuStyle::PICTURE_DEFEAT, LEFT + 44.0f - 98.0f, TITLE_MIDDLE - 65.0f, 196.0f, 130.0f);
			page.text(getText(isVictory ? MenuText::SCORE_VICTORY : MenuText::SCORE_DEFEAT), LEFT + 154.0f, top, 700.0f, 88.0f, 64.0f, MenuStyle::SEMIBOLD, color);
		}
		page.text(getMatchLine(), LEFT + 700.0f, top, WIDTH - 700.0f, 88.0f, 24.0f, MenuStyle::REGULAR, MenuStyle::TEXT, MenuStyle::RIGHT);
	}

	/// The right edge of the numbers.
	Real getColumnRight(Int value)
	{
		return value == VALUE_COUNT - 1 ? LEFT + WIDTH : LEFT + NAME_WIDTH + (value + 1) * COLUMN_WIDTH;
	}

	void paintTable(const Page &page)
	{
		static const MenuText::Id s_titles[VALUE_COUNT] = { MenuText::SCORE_BUILT, MenuText::SCORE_LOST, MenuText::SCORE_DESTROYED,
			MenuText::SCORE_BUILT, MenuText::SCORE_LOST, MenuText::SCORE_DESTROYED, MenuText::SCORE_RESOURCES };
		static const Real s_groupLeft[2] = { 616.0f, 1140.0f };
		static const Real s_groupWidth[2] = { 492.0f, 460.0f };
		for (Int group = 0; group < 2; ++group)
		{
			page.text(getText(group == 0 ? MenuText::SCORE_UNITS : MenuText::SCORE_BUILDINGS), s_groupLeft[group], GROUP_TOP, s_groupWidth[group], 30.0f, 20.0f,
				MenuStyle::REGULAR, GRAY, MenuStyle::CENTER);
			page.line(s_groupLeft[group], GROUP_TOP + 34.0f, s_groupWidth[group], ROW_LINE);
		}
		page.text(getText(MenuText::PLAYER), LEFT, HEADER_BOTTOM - 34.0f, NAME_WIDTH, 28.0f, 20.0f, MenuStyle::REGULAR, GRAY);
		for (Int value = 0; value < VALUE_COUNT; ++value)
		{
			const Real right = getColumnRight(value);
			page.picture((MenuStyle::Picture)(MenuStyle::PICTURE_UNITS_BUILT + value), right - 70.0f, HEADER_BOTTOM - 109.0f, 80.0f, 80.0f);
			page.text(getText(s_titles[value]), right - 220.0f, HEADER_BOTTOM - 34.0f, 220.0f, 28.0f, 20.0f, MenuStyle::REGULAR, GRAY, MenuStyle::RIGHT);
		}

		for (size_t i = 0; i < s_rows.size(); ++i)
		{
			const Row &row = s_rows[i];
			const Real y = HEADER_BOTTOM + i * ROW;
			const Bool isOwn = (Int)i == s_screen.ownRow;
			if (isOwn)
			{
				page.fill(LEFT - 28.0f, y, WIDTH + 52.0f, ROW, MenuStyle::fade(MenuStyle::ACCENT, 0.12f));
				page.fill(LEFT - 28.0f, y, 5.0f, ROW, MenuStyle::ACCENT);
			}
			page.line(LEFT, y, WIDTH, ROW_LINE);
			if (!row.isObserver)
				page.fill(LEFT, y + (ROW - 22.0f) * 0.5f, 22.0f, 22.0f, row.color);
			page.image(row.army, LEFT + 36.0f, y + 6.0f, 40.0f, ROW - 12.0f, TRUE);
			page.text(row.name, LEFT + 90.0f, y, NAME_WIDTH - 100.0f, ROW, 24.0f, isOwn ? MenuStyle::SEMIBOLD : MenuStyle::REGULAR, MenuStyle::WHITE);
			if (row.isObserver)
				page.text(getText(MenuText::SCORE_OBSERVER), LEFT + NAME_WIDTH, y, COLUMN_WIDTH, ROW, 24.0f, MenuStyle::REGULAR, GRAY, MenuStyle::RIGHT);
			for (Int value = 0; value < VALUE_COUNT; ++value)
				page.text(row.values[value], getColumnRight(value) - COLUMN_WIDTH, y, COLUMN_WIDTH, ROW, 24.0f, MenuStyle::REGULAR, MenuStyle::WHITE, MenuStyle::RIGHT);
		}
	}

	void paintGeneral(const Page &page)
	{
		const Real right = LEFT + WIDTH;
		const Real pictureHeight = getFooterTop(page) - 48.0f - GROUP_TOP;
		page.image(s_portrait, right - 860.0f, GROUP_TOP, 860.0f, pictureHeight, TRUE);
		const Real textWidth = WIDTH - 860.0f - 60.0f;
		const Real y = GROUP_TOP + 60.0f;
		const Real titleHeight = page.paragraph(s_portraitTitle, LEFT, y, textWidth, 34.0f, MenuStyle::SEMIBOLD, MenuStyle::WHITE);
		page.paragraph(s_portraitText, LEFT, y + titleHeight + 28.0f, textWidth, 26.0f, MenuStyle::REGULAR, MenuStyle::TEXT);
	}

	void paintAdvice(const Page &page)
	{
		if (s_advice.empty())
			return;
		page.text(getText(MenuText::SCORE_ADVICE), LEFT, BELOW_TABLE, 800.0f, 28.0f, 20.0f, MenuStyle::REGULAR, GRAY);
		Real y = BELOW_TABLE + 36.0f;
		for (size_t i = 0; i < s_advice.size(); ++i)
			y += page.paragraph(s_advice[i], LEFT, y, s_isAdviceHalf ? 840.0f : 1500.0f, 22.0f, MenuStyle::REGULAR, MenuStyle::TEXT) + 10.0f;
	}

	void paintScreen(GameWindow *, const Page &)
	{
		const Page page = getPage();
		const Int width = TheDisplay->getWidth();
		const Int height = TheDisplay->getHeight();
		TheDisplay->drawFillRect(0, 0, width, height, (Color)0xFF000000);
		if (s_background != nullptr)
			TheDisplay->drawImage(s_background, 0, 0, width, height);
		page.shade(0.93f);
		paintHead(page);
		if (s_portrait != nullptr)
			paintGeneral(page);
		else
			paintTable(page);
		paintAdvice(page);
		if (s_isGameSaved)
			page.text(getText(MenuText::SCORE_SAVED), LEFT, getFooterTop(page), 500.0f, FOOTER_HEIGHT, 22.0f, MenuStyle::REGULAR, MenuStyle::TEXT_SOFT);
	}

	void paintSendSign(GameWindow *window, const Page &)
	{
		const Page page = getPage();
		Real x, y, width, height;
		page.getPlace(window, x, y, width, height);
		page.icon(MenuStyle::ICON_CHEVRON_RIGHT, x + (width - 11.0f) * 0.5f, y + (height - 20.0f) * 0.5f, 11.0f, 20.0f, MenuStyle::ACCENT);
	}

	void show(const Page &page, GameWindow *control, Real x, Real y, Real width, Real height)
	{
		if (control->winGetParent() != s_screen.parent)
		{
			control->winSetParent(s_screen.parent);
			control->winSetOwner(s_screen.parent);
		}
		page.place(control, x, y, width, height);
		control->winHide(FALSE);
	}

	Real getButtonWidth(const Page &page, const UnicodeString &title)
	{
		return page.textWidth(title, 26.0f, MenuStyle::REGULAR) + 76.0f;
	}
}

ScoreScreenLook::Screen::Screen() :
	parent(nullptr), exit(nullptr), next(nullptr), buddies(nullptr), saveReplay(nullptr), gameSaved(nullptr), chatList(nullptr), chatEntry(nullptr),
	chatSend(nullptr), advice(nullptr), portrait(nullptr), portraitTitle(nullptr), portraitText(nullptr), result(RESULT_UNKNOWN),
	mode(MenuText::SKIRMISH), nextTitle(MenuText::SCORE_CONTINUE), seconds(0), ownRow(-1)
{
}

void ScoreScreenLook::open(const Screen &screen)
{
	if (!MenuStyle::isActive() || screen.parent == nullptr)
		return;
	s_screen = screen;
	readRows();
	readAdvice();
	s_background = screen.parent->winGetEnabledImage(0);
	s_portrait = isShown(screen.portrait) ? screen.portrait->winGetEnabledImage(0) : nullptr;
	s_portraitTitle = screen.portraitTitle != nullptr ? GadgetStaticTextGetText(screen.portraitTitle) : UnicodeString::TheEmptyString;
	s_portraitText = screen.portraitText != nullptr ? GadgetStaticTextGetText(screen.portraitText) : UnicodeString::TheEmptyString;
	s_isGameSaved = isShown(screen.gameSaved);
	const Bool hasExit = isShown(screen.exit);
	const Bool hasNext = isShown(screen.next);
	const Bool hasBuddies = isShown(screen.buddies);
	const Bool hasSaveReplay = isShown(screen.saveReplay);
	const Bool hasChatList = isShown(screen.chatList);
	const Bool hasChatEntry = isShown(screen.chatEntry);
	s_isAdviceHalf = hasChatList && !s_advice.empty();

	const Page page = getPage();
	MenuStyle::hideAll(screen.parent);
	Page::placeFullScreen(screen.parent);
	MenuStyle::dress(screen.parent, MenuStyle::PAGE).paint = paintScreen;

	const Real footer = getFooterTop(page);
	Real left = LEFT;
	if (hasSaveReplay)
	{
		const UnicodeString title = getText(MenuText::SCORE_SAVE_REPLAY);
		show(page, screen.saveReplay, left, footer, getButtonWidth(page, title), FOOTER_HEIGHT);
		MenuStyle::dress(screen.saveReplay, MenuStyle::BUTTON).title = title;
		left += getButtonWidth(page, title) + 16.0f;
	}
	if (hasBuddies)
	{
		const UnicodeString title = getText(MenuText::SCORE_FRIENDS_LIST);
		show(page, screen.buddies, left, footer, getButtonWidth(page, title), FOOTER_HEIGHT);
		MenuStyle::dress(screen.buddies, MenuStyle::BUTTON).title = title;
	}
	if (hasNext)
	{
		show(page, screen.next, PRIMARY_LEFT, footer, PRIMARY_WIDTH, FOOTER_HEIGHT);
		MenuStyle::Look &look = MenuStyle::dress(screen.next, MenuStyle::PRIMARY);
		look.title = getText(screen.nextTitle);
		look.size = 28.0f;
	}
	if (hasExit)
	{
		const UnicodeString title = getText(MenuText::SCORE_EXIT);
		const Real width = hasNext ? getButtonWidth(page, title) : PRIMARY_WIDTH;
		show(page, screen.exit, hasNext ? PRIMARY_LEFT - 16.0f - width : PRIMARY_LEFT, footer, width, FOOTER_HEIGHT);
		MenuStyle::Look &look = MenuStyle::dress(screen.exit, hasNext ? MenuStyle::BUTTON : MenuStyle::PRIMARY);
		look.title = title;
		look.size = hasNext ? 26.0f : 31.0f;
	}

	if (hasChatList)
	{
		const Real entryTop = footer - 72.0f;
		const Real chatLeft = s_isAdviceHalf ? LEFT + 888.0f : LEFT;
		show(page, screen.chatList, chatLeft, BELOW_TABLE, LEFT + WIDTH - chatLeft, (hasChatEntry ? entryTop : footer) - 12.0f - BELOW_TABLE);
		MenuStyle::dress(screen.chatList, MenuStyle::LIST).quiet = TRUE;
		if (hasChatEntry)
		{
			show(page, screen.chatEntry, LEFT, entryTop, WIDTH - 56.0f, 46.0f);
			MenuStyle::dress(screen.chatEntry, MenuStyle::ENTRY).hint = getText(MenuText::MESSAGE);
			if (screen.chatSend != nullptr)
			{
				show(page, screen.chatSend, LEFT + WIDTH - 46.0f, entryTop, 46.0f, 46.0f);
				MenuStyle::Look &send = MenuStyle::dress(screen.chatSend, MenuStyle::BUTTON);
				send.title = UnicodeString(L" ");
				send.paint = paintSendSign;
			}
		}
	}
}
