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

#include "GameClient/BattlePoints.h"

#include "Common/NameKeyGenerator.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/Science.h"
#include "GameClient/BattlePanel.h"
#include "GameClient/BattleSigns.h"
#include "GameClient/ControlBar.h"
#include "GameClient/Display.h"
#include "GameClient/GadgetPushButton.h"
#include "GameClient/GameText.h"
#include "GameClient/GameWindow.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/MenuStyle.h"
#include "GameClient/MenuText.h"
#include "GameClient/Mouse.h"
#include "GameLogic/RankInfo.h"

#include <vector>

using MenuStyle::Page;

namespace BattlePoints
{

// Measures in units of the page of the panel. Heights count from the lower edge, 1080 is the lower edge.
static const Real TOP = 166.0f;
static const Real BOTTOM = 752.0f;
static const Real HEAD_HEIGHT = 56.0f;
static const Real WIDE_WORDS = 296.0f;
static const Real NARROW_WORDS = 280.0f;	///< beside many columns
static const Real CELLS_X = 168.0f;				///< from the left edge of the window
static const Real CELL_WIDTH = 88.0f;
static const Real CELL_HEIGHT = 70.0f;
static const Real CELL_GAP = 8.0f;
static const Real NAME_HEIGHT = 34.0f;		///< the least one, for two lines
static const Real NAME_SIZE = 15.0f;
static const Real NAME_SIZE_LEAST = 12.5f;
static const Real EMBLEM_SIZE = 104.0f;
static const Real DONE_HEIGHT = 44.0f;

static const Color DIM = (Color)0xFF93A4B3;
static const Color NAME_COLOR = (Color)0xFFC3CFDA;
static const Color SIGN_OFF = (Color)0xFF5D6B79;

enum { ROWS = 3, MAX_COLUMNS = 9 };
static const Int s_ranks[ROWS] = { 1, 3, 5 };	///< the names of the windows say 1, 3 and 8, the last rank is 5

namespace
{

enum State { TAKEN, FREE, WAITS, SHORT, LOCKED };

struct Cell
{
	GameWindow *button;
	const CommandButton *command;
	ScienceType science;
	Int row;
	Int column;
	Int before;				///< the level before it, -1: none
	Int level;				///< from 1
	Int levels;
	Int line;					///< its place among the levels in the same row
	Int rank;					///< the needed one
	Real x, y;
	UnicodeString name;	///< over the first level
	Real nameWidth, nameHeight, nameSize;
};

std::vector<Cell> s_cells;
Bool s_isPrepared = FALSE;
Int s_shown = -1;							///< the cell whose words are shown
Int s_columns = 4;
Real s_columnStep = 0.0f;
Real s_wordsWidth = WIDE_WORDS;
Real s_rowY[ROWS];
Real s_nameHeights[ROWS];
Real s_rowGap = 0.0f;

Real getLeft()
{
	return BattlePanel::getLeftEdge();
}

Real getWordsX()
{
	return BattlePanel::getRightEdge() - s_wordsWidth;
}

Real down(const Page &page, Real y)
{
	return y + page.height() - 1080.0f;
}

const Player *getPlayer()
{
	return ThePlayerList->getLocalPlayer();
}

State getState(const Cell &cell)
{
	const Player *player = getPlayer();
	if (player->hasScience(cell.science))
		return TAKEN;
	if (cell.rank > player->getRankLevel())
		return LOCKED;
	if (!TheScienceStore->playerHasPrereqsForScience(player, cell.science))
		return WAITS;
	return cell.button->winGetEnabled() ? FREE : SHORT;
}

/// The needed rank is one of the conditions of a science.
Int getNeededRank(ScienceType science, Int rowRank)
{
	Int rank = rowRank;
	const ScienceVec &before = TheScienceStore->getPrereqSciences(science);
	for (size_t i = 0; i < before.size(); ++i)
	{
		Int number = 0;
		if (sscanf(TheScienceStore->getInternalNameForScience(before[i]).str(), "SCIENCE_Rank%d", &number) == 1)
			rank = max(rank, number);
	}
	return rank;
}

Int findCell(ScienceType science)
{
	for (size_t i = 0; i < s_cells.size(); ++i)
	{
		if (s_cells[i].science == science)
			return (Int)i;
	}
	return -1;
}

void collectCells(GameWindow *window)
{
	static const struct { const char *name; Int count; } rows[ROWS] =
	{
		{ "GeneralsExpPoints.wnd:ButtonRank1Number%d", MAX_PURCHASE_SCIENCE_RANK_1 },
		{ "GeneralsExpPoints.wnd:ButtonRank3Number%d", MAX_PURCHASE_SCIENCE_RANK_3 },
		{ "GeneralsExpPoints.wnd:ButtonRank8Number%d", MAX_PURCHASE_SCIENCE_RANK_8 },
	};
	s_cells.clear();
	for (Int row = 0; row < ROWS; ++row)
	{
		for (Int i = 0; i < rows[row].count; ++i)
		{
			AsciiString name;
			name.format(rows[row].name, i);
			GameWindow *button = TheWindowManager->winGetWindowFromId(window, TheNameKeyGenerator->nameToKey(name));
			if (button == nullptr || button->winIsHidden())
				continue;
			const CommandButton *command = (const CommandButton *)GadgetButtonGetData(button);
			if (command == nullptr || command->getScienceVec().empty())
				continue;
			Cell cell;
			cell.button = button;
			cell.command = command;
			cell.science = command->getScienceVec()[0];
			cell.row = row;
			cell.column = -1;
			cell.before = -1;
			cell.level = cell.levels = 1;
			cell.line = 0;
			cell.rank = getNeededRank(cell.science, s_ranks[row]);
			cell.x = cell.y = 0.0f;
			cell.nameWidth = cell.nameHeight = 0.0f;
			cell.nameSize = NAME_SIZE;
			s_cells.push_back(cell);
		}
	}
	for (size_t i = 0; i < s_cells.size(); ++i)
	{
		const ScienceVec &before = TheScienceStore->getPrereqSciences(s_cells[i].science);
		for (size_t k = 0; k < before.size() && s_cells[i].before < 0; ++k)
			s_cells[i].before = findCell(before[k]);
	}
}

/// The levels of one power, from the first on.
void getChain(Int first, std::vector<Int> &chain)
{
	chain.clear();
	for (Int current = first; current >= 0 && chain.size() < s_cells.size(); )
	{
		chain.push_back(current);
		Int next = -1;
		for (size_t i = 0; i < s_cells.size() && next < 0; ++i)
		{
			if (s_cells[i].before == current)
				next = (Int)i;
		}
		current = next;
	}
}

/// The words of the science itself. Without them those of its button.
void getScienceWords(const Cell &cell, UnicodeString &name, UnicodeString &description)
{
	if (!TheScienceStore->getNameAndDescription(cell.science, name, description) || name.isEmpty())
	{
		name = TheGameText->fetch(cell.command->getTextLabel());
		description = TheGameText->fetch(cell.command->getDescriptionLabel());
	}
}

/// The name of the power without the number of its level.
UnicodeString getName(const Cell &cell)
{
	UnicodeString name, description;
	getScienceWords(cell, name, description);
	name = BattlePanel::withoutKey(name);
	name.trim();
	Int length = name.getLength();
	if (length > 2 && iswdigit(name.getCharAt(length - 1)) && name.getCharAt(length - 2) == L' ')
		name.truncateBy(2);
	length = name.getLength();
	if (length > 1 && name.getCharAt(length - 1) == L'.')
		name.truncateBy(1);
	return name;
}

Real getLongestWord(const Page &page, const UnicodeString &text, Real size)
{
	Real longest = 0.0f;
	UnicodeString word;
	for (Int i = 0; i <= text.getLength(); ++i)
	{
		const WideChar c = i < text.getLength() ? text.getCharAt(i) : L' ';
		if (c != L' ' && c != L'\n')
		{
			word.concat(c);
			continue;
		}
		if (!word.isEmpty())
			longest = max(longest, page.textWidth(word, size, MenuStyle::SEMIBOLD));
		word.clear();
	}
	return longest;
}

/// A row with few powers in a window with many columns uses every second one: then their names have room.
void spreadRow(Int row)
{
	Int count = 0;
	std::vector<Int> chain;
	for (size_t i = 0; i < s_cells.size(); ++i)
	{
		const Cell &cell = s_cells[i];
		if (cell.row != row || cell.line > 0)
			continue;
		++count;
		if (cell.before >= 0)
			return;
		getChain((Int)i, chain);
		for (size_t k = 0; k < chain.size(); ++k)
		{
			if (s_cells[chain[k]].row != row && cell.column % 2 != 0)
				return;
		}
	}
	if (count < 2 || count * 2 > s_columns)
		return;
	for (size_t i = 0; i < s_cells.size(); ++i)
	{
		Cell &cell = s_cells[i];
		if (cell.row != row || cell.before >= 0)
			continue;
		getChain((Int)i, chain);
		Bool isSingle = TRUE;
		for (size_t k = 0; k < chain.size(); ++k)
			isSingle = isSingle && s_cells[chain[k]].row == row;
		if (!isSingle)
			continue;
		const Int column = cell.column * 2;
		for (size_t k = 0; k < chain.size(); ++k)
			s_cells[chain[k]].column = column;
	}
}

/// The names stand over the first levels, as wide as the next power allows.
void measureNames(const Page &page)
{
	for (Int row = 0; row < ROWS; ++row)
		s_nameHeights[row] = NAME_HEIGHT;
	for (size_t i = 0; i < s_cells.size(); ++i)
	{
		Cell &cell = s_cells[i];
		if (cell.before >= 0)
			continue;
		Int next = s_columns;
		for (size_t k = 0; k < s_cells.size(); ++k)
		{
			if (s_cells[k].row == cell.row && s_cells[k].column > cell.column)
				next = min(next, s_cells[k].column);
		}
		cell.name = getName(cell);
		cell.nameWidth = min(min((Real)(next - cell.column) * s_columnStep, 190.0f), getWordsX() - getLeft() - CELLS_X - (Real)cell.column * s_columnStep) - 5.0f;
		// The bold letters of the shown one are the widest.
		for (cell.nameSize = NAME_SIZE; ; cell.nameSize -= 0.5f)
		{
			cell.nameHeight = page.paragraphHeight(cell.name, cell.nameWidth, cell.nameSize, MenuStyle::SEMIBOLD);
			if (cell.nameSize <= NAME_SIZE_LEAST || (cell.nameHeight <= NAME_HEIGHT + 5.0f && getLongestWord(page, cell.name, cell.nameSize) <= cell.nameWidth))
				break;
		}
		s_nameHeights[cell.row] = max(s_nameHeights[cell.row], cell.nameHeight);
	}
}

void arrangeCells(const Page &page)
{
	Bool isUsed[MAX_COLUMNS][ROWS];
	memset(isUsed, 0, sizeof(isUsed));
	std::vector<Int> chain;
	// first the powers that go through several ranks: they need one column in all of them
	for (Int pass = 0; pass < 2; ++pass)
	{
		for (size_t i = 0; i < s_cells.size(); ++i)
		{
			if (s_cells[i].before >= 0)
				continue;
			getChain((Int)i, chain);
			Bool inRow[ROWS] = { FALSE, FALSE, FALSE };
			Int rowCount = 0;
			for (size_t k = 0; k < chain.size(); ++k)
			{
				if (!inRow[s_cells[chain[k]].row])
					++rowCount;
				inRow[s_cells[chain[k]].row] = TRUE;
			}
			if ((rowCount > 1) != (pass == 0))
				continue;
			Int column = 0;
			for (; column < MAX_COLUMNS - 1; ++column)
			{
				if (!(inRow[0] && isUsed[column][0]) && !(inRow[1] && isUsed[column][1]) && !(inRow[2] && isUsed[column][2]))
					break;
			}
			Int lines[ROWS] = { 0, 0, 0 };
			for (size_t k = 0; k < chain.size(); ++k)
			{
				Cell &cell = s_cells[chain[k]];
				cell.column = column;
				cell.level = (Int)k + 1;
				cell.levels = (Int)chain.size();
				cell.line = lines[cell.row]++;
				isUsed[column][cell.row] = TRUE;
			}
		}
	}

	s_columns = 4;
	Int lines[ROWS] = { 1, 1, 1 };
	for (size_t i = 0; i < s_cells.size(); ++i)
	{
		s_columns = max(s_columns, s_cells[i].column + 1);
		lines[s_cells[i].row] = max(lines[s_cells[i].row], s_cells[i].line + 1);
	}
	for (Int row = 0; row < ROWS; ++row)
		spreadRow(row);
	const Real cellsX = getLeft() + CELLS_X;
	s_wordsWidth = WIDE_WORDS;
	s_columnStep = (getWordsX() - 14.0f - cellsX) / (Real)s_columns;
	if (s_columnStep < 116.0f)
	{
		// the last column needs no room behind it
		s_wordsWidth = NARROW_WORDS;
		s_columnStep = (getWordsX() - 12.0f - cellsX - CELL_WIDTH) / (Real)(s_columns - 1);
	}
	measureNames(page);
	Real heights[ROWS];
	Real sum = 0.0f;
	for (Int row = 0; row < ROWS; ++row)
	{
		heights[row] = s_nameHeights[row] + (Real)lines[row] * (CELL_HEIGHT + CELL_GAP) - CELL_GAP;
		sum += heights[row];
	}
	s_rowGap = max(6.0f, (BOTTOM - 14.0f - TOP - HEAD_HEIGHT - 20.0f - sum) * 0.5f);
	Real y = TOP + HEAD_HEIGHT + 20.0f;
	for (Int row = 0; row < ROWS; ++row)
	{
		s_rowY[row] = y;
		y += heights[row] + s_rowGap;
	}
	for (size_t i = 0; i < s_cells.size(); ++i)
	{
		Cell &cell = s_cells[i];
		cell.x = cellsX + (Real)cell.column * s_columnStep;
		cell.y = s_rowY[cell.row] + s_nameHeights[cell.row] + (Real)cell.line * (CELL_HEIGHT + CELL_GAP);
	}
}

//-------------------------------------------------------------------------------------------------
// Words
//-------------------------------------------------------------------------------------------------

UnicodeString getExperience(MenuText::Id id, Int rank, Bool withRank)
{
	const RankInfo *info = TheRankInfoStore->getRankInfo(rank);
	const Int missing = info != nullptr ? max(0, info->m_skillPointsNeeded - getPlayer()->getSkillPoints()) : 0;
	const UnicodeString amount = BattlePanel::makeAmount(missing);
	UnicodeString text;
	if (withRank)
		text.format(MenuText::get(id), rank, amount.str());
	else
		text.format(MenuText::get(id), amount.str());
	return text;
}

UnicodeString getStateWords(const Cell &cell, State state)
{
	UnicodeString text;
	switch (state)
	{
		case TAKEN:
			text = MenuText::get(MenuText::RANK_TAKEN);
			break;
		case FREE:
			text = MenuText::get(MenuText::RANK_TAKE);
			text.concat(L", ");
			text.concat(BattlePanel::makeCost(TheScienceStore->getSciencePurchaseCost(cell.science)));
			break;
		case WAITS:
			text = MenuText::get(MenuText::RANK_LEVEL_FIRST);
			break;
		case SHORT:
			text = MenuText::get(MenuText::RANK_SHORT);
			break;
		case LOCKED:
			text.format(MenuText::get(MenuText::RANK_LOCKED), cell.rank);
			break;
	}
	return text;
}

struct Line
{
	UnicodeString text;
	Int level;	///< it describes this level of the power, 0: all
};

/// The lines of a description. "Level 2: ..." belongs to one level, in every language of the game.
void getLines(const UnicodeString &text, std::vector<Line> &lines)
{
	Line line;
	line.level = 0;
	for (Int i = 0; i <= text.getLength(); ++i)
	{
		const WideChar c = i < text.getLength() ? text.getCharAt(i) : L'\n';
		if (c != L'\n')
		{
			if (c != L'\r')
				line.text.concat(c);
			continue;
		}
		line.text.trim();
		if (!line.text.isEmpty())
		{
			const WideChar *space = wcschr(line.text.str(), L' ');
			if (space != nullptr && space - line.text.str() < 10 && iswdigit(space[1]) && (space[2] == L':' || space[2] == L' '))
				line.level = space[1] - L'0';
			lines.push_back(line);
		}
		line.text.clear();
		line.level = 0;
	}
}

/// Returns the height. The other levels of the power are left out where the words are too long.
Real drawWords(const Page &page, const Cell &cell, State state, Real x, Real y, Real width, Real size, Bool withOthers, Bool isDrawn)
{
	const Real start = y;
	const UnicodeString name = getName(cell);
	y += isDrawn ? page.paragraph(name, x, y, width, 20.0f, MenuStyle::SEMIBOLD, MenuStyle::WHITE) : page.paragraphHeight(name, width, 20.0f, MenuStyle::SEMIBOLD);
	if (cell.levels > 1)
	{
		UnicodeString level;
		level.format(MenuText::get(MenuText::RANK_LEVEL), cell.level, cell.levels);
		if (isDrawn)
			page.text(level, x, y, width, 22.0f, 16.0f, MenuStyle::REGULAR, DIM);
		y += 22.0f;
	}
	std::vector<Line> lines;
	UnicodeString scienceName, description;
	getScienceWords(cell, scienceName, description);
	getLines(description, lines);
	for (size_t i = 0; i < lines.size(); ++i)
	{
		const Bool isLevel = lines[i].level > 0 && cell.levels > 1;
		const Bool isThis = isLevel && lines[i].level == cell.level;
		if (isLevel && !isThis && !withOthers)
			continue;
		const Real indent = isLevel ? 12.0f : 0.0f;
		const MenuStyle::Weight weight = isThis ? MenuStyle::SEMIBOLD : MenuStyle::REGULAR;
		y += isLevel ? 4.0f : 7.0f;
		const Real height = page.paragraphHeight(lines[i].text, width - indent, size, weight);
		if (isDrawn)
		{
			if (isThis)
				page.fill(x, y + 1.0f, 3.0f, height, MenuStyle::ACCENT);
			page.paragraph(lines[i].text, x + indent, y, width - indent, size, weight, isThis ? MenuStyle::WHITE : isLevel ? (Color)0xFF7F8F9D : MenuStyle::TEXT_SOFT);
		}
		y += height;
	}
	y += 12.0f;
	const UnicodeString words = getStateWords(cell, state);
	y += isDrawn ? page.paragraph(words, x, y, width, 16.0f, MenuStyle::SEMIBOLD, state == FREE ? MenuStyle::ACCENT : MenuStyle::TEXT_SOFT)
		: page.paragraphHeight(words, width, 16.0f, MenuStyle::SEMIBOLD);
	return y - start;
}

//-------------------------------------------------------------------------------------------------
// Drawing
//-------------------------------------------------------------------------------------------------
void drawHead(const Page &page)
{
	const Player *player = getPlayer();
	const Real left = getLeft();
	const Real right = BattlePanel::getRightEdge();
	const Real axis = BattlePanel::getAxis();
	const Real top = down(page, TOP);
	const Int rank = player->getRankLevel();
	const Int ranks = BattlePanel::getRankCount();
	UnicodeString title;
	title.format(MenuText::get(MenuText::RANK_TITLE), rank);
	const Real width = page.text(title, left + 24.0f, top + 3.0f, 230.0f, HEAD_HEIGHT - 3.0f, 25.0f, MenuStyle::SEMIBOLD, MenuStyle::WHITE);
	const Real stars = max(left + 236.0f, left + 24.0f + width + 20.0f);
	for (Int i = 0; i < ranks; ++i)
		BattleSigns::draw(page, BattleSigns::STAR, stars + (Real)i * 27.0f, top + 17.0f, 22.0f, i < rank ? MenuStyle::ACCENT : (Color)0xFF43515F);
	if (rank < ranks)
		page.text(getExperience(MenuText::RANK_NEXT, rank + 1, TRUE), axis + 84.0f, top + 3.0f, right - 204.0f - axis - 90.0f, HEAD_HEIGHT - 3.0f, 17.0f, MenuStyle::REGULAR, DIM);

	const Int points = player->getSciencePurchasePoints();
	BattlePanel::drawPointsField(page, right - 204.0f, top + 3.0f, 204.0f, HEAD_HEIGHT - 3.0f, points, FALSE);
}

void drawRanks(const Page &page)
{
	const Player *player = getPlayer();
	const Real x = getLeft() + 44.0f;
	const Int rank = player->getRankLevel();
	Real middles[ROWS];
	for (Int row = 0; row < ROWS; ++row)
		middles[row] = down(page, s_rowY[row] + s_nameHeights[row] + CELL_HEIGHT * 0.5f);

	// the way of the experience from the first to the last rank
	page.fill(x - 2.0f, middles[0], 4.0f, middles[ROWS - 1] - middles[0], (Color)0x33FFFFFF);
	const Real reached = (Real)rank + (rank < BattlePanel::getRankCount() ? (Real)BattlePanel::getRankPercent() / 100.0f : 0.0f);
	for (Int row = 0; row + 1 < ROWS; ++row)
	{
		const Real part = clamp(0.0f, (reached - (Real)s_ranks[row]) / (Real)(s_ranks[row + 1] - s_ranks[row]), 1.0f);
		if (part > 0.0f)
			page.fill(x - 2.0f, middles[row], 4.0f, (middles[row + 1] - middles[row]) * part, MenuStyle::ACCENT);
	}
	for (Int row = 0; row < ROWS; ++row)
	{
		const Bool isOpen = rank >= s_ranks[row];
		page.icon(MenuStyle::ICON_DISC, x - 22.0f, middles[row] - 22.0f, 44.0f, 44.0f, isOpen ? MenuStyle::ACCENT : SIGN_OFF);
		if (!isOpen)
			page.icon(MenuStyle::ICON_DISC, x - 20.0f, middles[row] - 20.0f, 40.0f, 40.0f, (Color)0xFF1B2530);
		UnicodeString number;
		number.format(L"%d", s_ranks[row]);
		page.text(number, x - 20.0f, middles[row] - 21.0f, 40.0f, 40.0f, 21.0f, MenuStyle::SEMIBOLD, isOpen ? MenuStyle::ACCENT_TEXT : NAME_COLOR, MenuStyle::CENTER);
		UnicodeString name;
		name.format(MenuText::get(MenuText::RANK_ROW), s_ranks[row]);
		page.text(name, x + 30.0f, middles[row] - 23.0f, 100.0f, 24.0f, 18.0f, MenuStyle::SEMIBOLD, isOpen ? MenuStyle::WHITE : NAME_COLOR);
		page.paragraph(isOpen ? UnicodeString(MenuText::get(MenuText::RANK_OPEN)) : getExperience(MenuText::RANK_MORE, s_ranks[row], FALSE),
			x + 30.0f, middles[row] + 1.0f, 92.0f, 15.0f, MenuStyle::REGULAR, DIM);
		if (row > 0)
			page.fill(getLeft() + CELLS_X - 4.0f, down(page, s_rowY[row] - s_rowGap * 0.5f), getWordsX() - getLeft() - CELLS_X - 10.0f, 1.0f, (Color)0x21FFFFFF);
	}
}

void drawNames(const Page &page)
{
	for (size_t i = 0; i < s_cells.size(); ++i)
	{
		const Cell &cell = s_cells[i];
		if (cell.before >= 0)
			continue;
		Bool isShown = FALSE;
		for (Int current = s_shown; current >= 0; current = s_cells[current].before)
			isShown = isShown || current == (Int)i;
		const MenuStyle::Weight weight = isShown ? MenuStyle::SEMIBOLD : MenuStyle::REGULAR;
		const Real height = page.paragraphHeight(cell.name, cell.nameWidth, cell.nameSize, weight);
		page.paragraph(cell.name, cell.x, down(page, cell.y) - 3.0f - height, cell.nameWidth, cell.nameSize, weight, isShown ? MenuStyle::WHITE : NAME_COLOR);
	}
}

void updateShown()
{
	if (s_shown >= (Int)s_cells.size())
		s_shown = -1;
	// a disabled button does not know that the mouse is at it
	const ICoord2D mouse = TheMouse->getMouseStatus()->pos;
	for (size_t i = 0; i < s_cells.size(); ++i)
	{
		if (s_cells[i].button->winPointInWindow(mouse.x, mouse.y))
			s_shown = (Int)i;
	}
	// before the mouse has been at one: the first that can be taken
	for (size_t i = 0; i < s_cells.size() && s_shown < 0; ++i)
	{
		if (getState(s_cells[i]) == FREE)
			s_shown = (Int)i;
	}
	if (s_shown < 0 && !s_cells.empty())
		s_shown = 0;
}

void drawBack(GameWindow *, WinInstanceData *)
{
	const Page page = BattlePanel::getPage();
	updateShown();
	const Real left = getLeft();
	const Real right = BattlePanel::getRightEdge();
	const Real top = down(page, TOP);
	const Real bottom = down(page, BOTTOM);
	const Real words = getWordsX();
	const Real head = top + HEAD_HEIGHT;
	TheDisplay->beginBatch();
	page.fill(left, top, right - left, bottom - top, (Color)0xF0060C14);
	page.fill(words, head + 1.0f, right - words, bottom - head - 1.0f, (Color)0x0BFFFFFF);
	page.fill(left - 1.0f, top, 1.0f, bottom - top, (Color)0x33FFFFFF);
	page.fill(right, top, 1.0f, bottom - top, (Color)0x33FFFFFF);
	page.fill(left - 1.0f, bottom, right - left + 2.0f, 1.0f, (Color)0x33FFFFFF);
	page.fill(left, top, right - left, 3.0f, MenuStyle::ACCENT);
	page.fill(left, head, right - left, 1.0f, (Color)0x21FFFFFF);
	page.fill(words, head + 1.0f, 3.0f, bottom - head - 1.0f, MenuStyle::ACCENT);
	TheDisplay->endBatch();
	drawHead(page);
	drawRanks(page);
	drawNames(page);

	for (size_t i = 0; i < s_cells.size(); ++i)
	{
		const Cell &cell = s_cells[i];
		if (cell.before < 0)
			continue;
		const Cell &before = s_cells[cell.before];
		const State state = getState(cell);
		page.fill(cell.x + CELL_WIDTH * 0.5f - 1.5f, down(page, before.y + CELL_HEIGHT + 3.0f), 3.0f, max(1.0f, cell.y - before.y - CELL_HEIGHT - 6.0f),
			state == TAKEN ? MenuStyle::WHITE : state == FREE ? MenuStyle::ACCENT : (Color)0x47FFFFFF);
	}
	if (s_shown < 0)
		return;

	// a line leads from the power to its words
	const Cell &cell = s_cells[s_shown];
	const Real lineX = cell.x + CELL_WIDTH + 9.0f;
	const Real middle = down(page, cell.y + CELL_HEIGHT * 0.5f);
	const Real lineY = down(page, cell.row + 1 < ROWS ? s_rowY[cell.row + 1] - s_rowGap * 0.5f : BOTTOM - 7.0f);
	page.fill(cell.x + CELL_WIDTH + 4.0f, middle, 7.0f, 2.0f, MenuStyle::ACCENT);
	page.fill(lineX, middle, 2.0f, lineY - middle, MenuStyle::ACCENT);
	page.fill(lineX, lineY - 1.0f, words - lineX, 2.0f, MenuStyle::ACCENT);

	const Real room = bottom - 18.0f - DONE_HEIGHT - 10.0f - head - 20.0f;
	const State state = getState(cell);
	Real size = 16.0f;
	Bool withOthers = TRUE;
	while (size > 10.0f && drawWords(page, cell, state, words + 18.0f, head + 20.0f, s_wordsWidth - 34.0f, size, withOthers, FALSE) > room)
	{
		size -= 1.0f;
		if (size < 12.0f && withOthers)
		{
			withOthers = FALSE;
			size = 16.0f;
		}
	}
	drawWords(page, cell, state, words + 18.0f, head + 20.0f, s_wordsWidth - 34.0f, size, withOthers, TRUE);
}

void drawCell(GameWindow *window, WinInstanceData *instData)
{
	Int index = -1;
	for (size_t i = 0; i < s_cells.size(); ++i)
	{
		if (s_cells[i].button == window)
			index = (Int)i;
	}
	if (index < 0)
		return;
	const Page page = BattlePanel::getPage();
	const Cell &cell = s_cells[index];
	const Real x = cell.x;
	const Real y = down(page, cell.y);
	const State state = getState(cell);
	const Bool isDark = state == WAITS || state == SHORT || state == LOCKED;
	BattlePanel::drawPicture(page, window->winGetEnabledImage(0), x, y, CELL_WIDTH, CELL_HEIGHT, isDark ? (state == LOCKED ? 0.7f : 0.45f) : 0.0f, isDark);
	if (state == TAKEN)
	{
		page.frame(x, y, CELL_WIDTH, CELL_HEIGHT, 2.0f, MenuStyle::WHITE);
		page.fill(x + CELL_WIDTH - 26.0f, y, 26.0f, 22.0f, MenuStyle::WHITE);
		BattleSigns::draw(page, BattleSigns::DONE, x + CELL_WIDTH - 21.5f, y + 2.5f, 17.0f, MenuStyle::ACCENT_TEXT);
	}
	else if (state == FREE)
	{
		if (index == s_shown)
			page.frame(x - 7.0f, y - 7.0f, CELL_WIDTH + 14.0f, CELL_HEIGHT + 14.0f, 4.0f, MenuStyle::fade(MenuStyle::ACCENT, 0.28f));
		page.frame(x - 3.0f, y - 3.0f, CELL_WIDTH + 6.0f, CELL_HEIGHT + 6.0f, 3.0f, MenuStyle::ACCENT);
		if (BitIsSet(instData->getState(), WIN_STATE_SELECTED))
			page.fill(x, y, CELL_WIDTH, CELL_HEIGHT, MenuStyle::fade(MenuStyle::ACCENT, 0.25f));
	}
	else if (state == LOCKED)
		BattleSigns::draw(page, BattleSigns::LOCK, x + CELL_WIDTH * 0.5f - 13.0f, y + CELL_HEIGHT * 0.5f - 13.0f, 26.0f, MenuStyle::TEXT);
	if (index == s_shown && state != FREE)
		page.frame(x - 2.0f, y - 2.0f, CELL_WIDTH + 4.0f, CELL_HEIGHT + 4.0f, 2.0f, state == TAKEN ? MenuStyle::ACCENT : NAME_COLOR);

	const Color tile = (Color)0xDB060C14;
	if (cell.levels > 1)
	{
		UnicodeString level;
		level.format(L"%d/%d", cell.level, cell.levels);
		page.fill(x, y + CELL_HEIGHT - 21.0f, 34.0f, 21.0f, tile);
		page.text(level, x, y + CELL_HEIGHT - 21.0f, 34.0f, 20.0f, 15.0f, MenuStyle::SEMIBOLD, MenuStyle::WHITE, MenuStyle::CENTER);
	}
	if (state != TAKEN && cell.rank != s_ranks[cell.row])
	{
		// a level inside a row that needs a higher rank
		UnicodeString rank;
		rank.format(L"%d", cell.rank);
		page.fill(x, y, 34.0f, 21.0f, tile);
		page.text(rank, x + 5.0f, y, 12.0f, 20.0f, 15.0f, MenuStyle::SEMIBOLD, MenuStyle::WHITE);
		BattleSigns::draw(page, BattleSigns::STAR, x + 16.0f, y + 3.5f, 14.0f, state == LOCKED ? NAME_COLOR : MenuStyle::ACCENT);
	}
	const Int cost = TheScienceStore->getSciencePurchaseCost(cell.science);
	if (state != TAKEN && cost > 1)
	{
		const UnicodeString words = BattlePanel::makeCost(cost);
		const Real width = page.textWidth(words, 14.0f, MenuStyle::SEMIBOLD) + 10.0f;
		page.fill(x + CELL_WIDTH - width, y + (cell.levels > 1 ? 0.0f : CELL_HEIGHT - 21.0f), width, 21.0f, tile);
		page.text(words, x + CELL_WIDTH - width, y + (cell.levels > 1 ? 0.0f : CELL_HEIGHT - 21.0f), width, 20.0f, 14.0f, MenuStyle::SEMIBOLD, MenuStyle::WHITE, MenuStyle::CENTER);
	}
}

void drawDone(GameWindow *, WinInstanceData *instData)
{
	const Page page = BattlePanel::getPage();
	const Real x = getWordsX() + 18.0f;
	const Real y = down(page, BOTTOM - 18.0f - DONE_HEIGHT);
	const Real width = s_wordsWidth - 36.0f;
	const UnicodeString text = MenuText::get(MenuText::RANK_DONE);
	const UnicodeString key(L"Esc");
	page.fill(x, y, width, DONE_HEIGHT, BitIsSet(instData->getState(), WIN_STATE_HILITED) ? MenuStyle::FIELD_HOVER : MenuStyle::FIELD);
	const Real textWidth = page.textWidth(text, 20.0f, MenuStyle::SEMIBOLD);
	const Real keyWidth = page.textWidth(key, 16.0f, MenuStyle::REGULAR);
	const Real left = x + (width - textWidth - 12.0f - keyWidth) * 0.5f;
	page.text(text, left, y, textWidth + 2.0f, DONE_HEIGHT, 20.0f, MenuStyle::SEMIBOLD, MenuStyle::WHITE);
	page.text(key, left + textWidth + 12.0f, y + 1.0f, keyWidth + 2.0f, DONE_HEIGHT, 16.0f, MenuStyle::REGULAR, DIM);
}

/// Drawn with the last window, so that it stands over the line at the top.
void drawEmblem(GameWindow *, WinInstanceData *)
{
	const Page page = BattlePanel::getPage();
	BattlePanel::drawEmblem(page, BattlePanel::getAxis(), down(page, TOP + 16.0f), EMBLEM_SIZE, getPlayer());
}

void drawNothing(GameWindow *, WinInstanceData *)
{
}

}	// namespace

//-------------------------------------------------------------------------------------------------
void arrange(GameWindow *window)
{
	if (window == nullptr || !BattlePanel::isOn() || TheScienceStore == nullptr)
		return;
	const Page page = BattlePanel::getPage();
	GameWindow *done = TheWindowManager->winGetWindowFromId(window, NAMEKEY("GeneralsExpPoints.wnd:ButtonExit"));
	GameWindow *title = TheWindowManager->winGetWindowFromId(window, NAMEKEY("GeneralsExpPoints.wnd:StaticTextTitle"));
	const Real left = getLeft();
	const Real right = BattlePanel::getRightEdge();
	if (!s_isPrepared)
	{
		BattlePanel::saveWindow(window);
		for (GameWindow *child = window->winGetChild(); child != nullptr; child = child->winGetNext())
		{
			BattlePanel::saveWindow(child);
			child->winSetDrawFunc(drawNothing);
		}
		window->winSetDrawFunc(drawBack);
		s_isPrepared = TRUE;
		s_shown = -1;
	}
	page.place(window, left, down(page, TOP), right - left, BOTTOM - TOP);
	for (GameWindow *child = window->winGetChild(); child != nullptr; child = child->winGetNext())
		page.place(child, 0.0f, page.height() + 40.0f, 10.0f, 10.0f);

	const ScienceType shown = s_shown >= 0 && s_shown < (Int)s_cells.size() ? s_cells[s_shown].science : SCIENCE_INVALID;
	collectCells(window);
	arrangeCells(page);
	s_shown = shown != SCIENCE_INVALID ? findCell(shown) : -1;
	for (size_t i = 0; i < s_cells.size(); ++i)
	{
		s_cells[i].button->winSetDrawFunc(drawCell);
		page.place(s_cells[i].button, s_cells[i].x, down(page, s_cells[i].y), CELL_WIDTH, CELL_HEIGHT);
	}
	if (done != nullptr)
	{
		page.place(done, getWordsX() + 18.0f, down(page, BOTTOM - 18.0f - DONE_HEIGHT), s_wordsWidth - 36.0f, DONE_HEIGHT);
		done->winSetDrawFunc(drawDone);
	}
	if (title != nullptr)
		title->winSetDrawFunc(drawEmblem);
	if (window->winIsHidden())
		window->winBringToTop();	// on narrow screens the powers at the right edge stand in the same place
}

Bool isCovering(Int x, Int y)
{
	if (!TheControlBar->isPurchaseScienceVisible())
		return FALSE;
	GameWindow *window = TheWindowManager->winGetWindowFromId(nullptr, NAMEKEY("GeneralsExpPoints.wnd:GenExpParent"));
	return window != nullptr && window->winPointInWindow(x, y);
}

Int getFreeBottom(Int left, Int right, Int bottom)
{
	if (TheControlBar == nullptr || !TheControlBar->isPurchaseScienceVisible())
		return bottom;
	GameWindow *window = TheWindowManager->winGetWindowFromId(nullptr, NAMEKEY("GeneralsExpPoints.wnd:GenExpParent"));
	if (window == nullptr)
		return bottom;
	Int x, y, width, height;
	window->winGetScreenPosition(&x, &y);
	window->winGetSize(&width, &height);
	return right <= x || left >= x + width ? bottom : min(bottom, y);
}

void forget()
{
	s_isPrepared = FALSE;
	s_cells.clear();
	s_shown = -1;
}

}
