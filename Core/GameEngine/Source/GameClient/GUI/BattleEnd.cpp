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

#include "GameClient/BattleEnd.h"

#include "Common/GameUtility.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "GameClient/GameWindow.h"
#include "GameClient/MenuStyle.h"
#include "GameClient/MenuText.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/VictoryConditions.h"

using MenuStyle::Page;

namespace
{
	enum Result { VICTORY, DEFEAT, BASE_LOST, MISMATCH, OVER };

	const Color RED = (Color)0xFFF05A4C;
	const Color DARK = (Color)0xFF05090E;
	/// On 4:3 the banner stays between the two lists of the battle.
	const Real MIN_WIDTH = 1440.0f;
	const Real EMBLEM_Y = 372.0f;
	/// The ring of the emblem is 716 of the 1536 units of its picture.
	const Real EMBLEM_WIDTH = 216.0f * 1536.0f / 716.0f;
	const Real EMBLEM_HEIGHT = 216.0f * 1024.0f / 716.0f;
	const UnsignedInt APPEAR_TIME = 350;

	Result s_result = OVER;
	Bool s_isMission = FALSE;
	Bool s_wonByAllies = FALSE;	///< or lost together with them
	Bool s_alliesFight = FALSE;
	UnsignedInt s_start = 0;

	Bool isMatch()
	{
		return TheGameLogic->isInSkirmishGame() || TheGameLogic->isInLanGame() || TheGameLogic->isInInternetGame();
	}

	Bool hasAlly(Bool mustBeAlive = FALSE)
	{
		const Player *local = ThePlayerList->getLocalPlayer();
		for (Int i = 0; i < MAX_SLOTS; ++i)
		{
			Player *player = ThePlayerList->getPlayerFromSlotIndex(i);
			if (player != nullptr && player != local && !player->isPlayerObserver() && local->getRelationship(player->getDefaultTeam()) == ALLIES
				&& !(mustBeAlive && TheVictoryConditions->hasSinglePlayerBeenDefeated(player)))
				return TRUE;
		}
		return FALSE;
	}

	/// 0 at the beginning, 1 after a short moment. It starts fast and ends softly.
	Real getAppearance()
	{
		const Real part = min(1.0f, (Real)(timeGetTime() - s_start) / (Real)APPEAR_TIME);
		return 1.0f - (1.0f - part) * (1.0f - part);
	}

	void drawDark(const Page &page, Real x, Real y, Real width, Real height, Real opacity)
	{
		// twice: dark enough for snow in the middle, and still without an edge
		page.glow(x, y, width, height, MenuStyle::fade(DARK, 0.92f * opacity));
		page.glow(x, y, width * 0.8f, height * 0.8f, MenuStyle::fade(DARK, 0.88f * opacity));
	}

	void drawResult(GameWindow *, WinInstanceData *)
	{
		const Page page(0.0f, MIN_WIDTH);
		const Real appearance = getAppearance();
		const Real x = page.width() * 0.5f;
		const Bool isVictory = s_result == VICTORY;
		const Color color = isVictory ? (Color)MenuStyle::ACCENT : RED;
		const MenuText::Id word = s_isMission ? (isVictory ? MenuText::END_MISSION_DONE : MenuText::END_MISSION_FAILED)
			: isVictory ? MenuText::SCORE_VICTORY : MenuText::SCORE_DEFEAT;

		drawDark(page, x, 485.0f, 2000.0f, 1040.0f, appearance);
		page.glow(x, EMBLEM_Y, 1040.0f, 520.0f, MenuStyle::fade(color, 0.22f * appearance));
		page.picture(isVictory ? MenuStyle::PICTURE_VICTORY : MenuStyle::PICTURE_DEFEAT, x - EMBLEM_WIDTH * 0.5f, EMBLEM_Y - EMBLEM_HEIGHT * 0.5f,
			EMBLEM_WIDTH, EMBLEM_HEIGHT, appearance);
		page.text(MenuText::get(word), x - 660.0f, 502.0f, 1320.0f, 136.0f, s_isMission ? 80.0f : 100.0f, MenuStyle::SEMIBOLD,
			MenuStyle::fade(color, appearance), MenuStyle::CENTER);
		if (!s_isMission)
		{
			const MenuText::Id line = isVictory ? (s_wonByAllies ? MenuText::END_ALLIES_WON : MenuText::END_ENEMIES_LOST)
				: s_wonByAllies ? MenuText::END_TEAM_LOST : MenuText::END_BASE_LOST;
			page.text(MenuText::get(line), x - 600.0f, 636.0f, 1200.0f, 38.0f, 28.0f, MenuStyle::REGULAR, MenuStyle::fade((Color)0xFFE3E9EE, appearance),
				MenuStyle::CENTER);
		}
	}

	void drawOver(GameWindow *, WinInstanceData *)
	{
		const Page page(0.0f, MIN_WIDTH);
		const Real appearance = getAppearance();
		const Real x = page.width() * 0.5f;
		drawDark(page, x, 430.0f, 1500.0f, 560.0f, appearance);
		page.text(MenuText::get(MenuText::END_OVER), x - 600.0f, 380.0f, 1200.0f, 100.0f, 64.0f, MenuStyle::REGULAR,
			MenuStyle::fade(MenuStyle::WHITE, appearance), MenuStyle::CENTER);
	}

	void drawBaseLost(GameWindow *, WinInstanceData *)
	{
		const Page page(0.0f, MIN_WIDTH);
		const Real appearance = getAppearance();
		const Real width = 440.0f;
		const Real x = (page.width() - width) * 0.5f;
		// without a living ally only the others fight on, and there is no second line
		const Real height = s_alliesFight ? 92.0f : 60.0f;
		page.fill(x, 24.0f, width, height, MenuStyle::fade((Color)0xF0090E15, appearance));
		page.fill(x, 24.0f, width, 3.0f, MenuStyle::fade(RED, appearance));
		page.text(MenuText::get(MenuText::END_BASE_LOST), x, 34.0f, width, 40.0f, 27.0f, MenuStyle::SEMIBOLD, MenuStyle::fade(MenuStyle::WHITE, appearance), MenuStyle::CENTER);
		if (s_alliesFight)
			page.text(MenuText::get(MenuText::END_ALLIES_FIGHT), x, 74.0f, width, 30.0f, 20.0f, MenuStyle::REGULAR, MenuStyle::fade(MenuStyle::TEXT_SOFT, appearance), MenuStyle::CENTER);
	}

	void drawMismatch(GameWindow *, WinInstanceData *)
	{
		const Page page(0.0f, MIN_WIDTH);
		const Real appearance = getAppearance();
		const Real width = 560.0f;
		const Real x = (page.width() - width) * 0.5f;
		const UnicodeString &text = MenuText::get(MenuText::END_MISMATCH_TEXT);
		const Real height = 62.0f + page.paragraphHeight(text, width - 48.0f, 20.0f, MenuStyle::REGULAR);
		page.fill(x, 24.0f, width, height, MenuStyle::fade((Color)0xF0090E15, appearance));
		page.fill(x, 24.0f, width, 3.0f, MenuStyle::fade(RED, appearance));
		page.text(MenuText::get(MenuText::END_MISMATCH), x + 24.0f, 34.0f, width - 48.0f, 36.0f, 27.0f, MenuStyle::SEMIBOLD, MenuStyle::fade(MenuStyle::WHITE, appearance));
		page.paragraph(text, x + 24.0f, 72.0f, width - 48.0f, 20.0f, MenuStyle::REGULAR, MenuStyle::fade(MenuStyle::TEXT_SOFT, appearance));
	}

	void take(GameWindow *window, Result result)
	{
		s_result = result;
		s_start = timeGetTime();
		MenuStyle::hideAll(window);
		Page::placeFullScreen(window);
		window->winSetStatus(WIN_STATUS_NO_INPUT);
		window->winSetDrawFunc(result == BASE_LOST ? drawBaseLost : result == MISMATCH ? drawMismatch : result == OVER ? drawOver : drawResult);
	}
}

namespace BattleEnd
{

void dress(GameWindow *window, Bool victorious)
{
	if (window == nullptr || !MenuStyle::isActive())
		return;

	s_isMission = !isMatch() && !TheGameLogic->isInReplayGame();
	s_wonByAllies = FALSE;
	if (!s_isMission)
	{
		// The same rules as for the score screen. For a player who has lost before the allies win, the scripts call both results.
		if (TheVictoryConditions->isLocalAlliedVictory())
			victorious = TRUE;
		s_wonByAllies = victorious ? TheVictoryConditions->isLocalDefeat() : hasAlly();
	}
	const Bool isWatching = !s_isMission && (TheGameLogic->isInReplayGame() || TheVictoryConditions->amIObserver());
	const Result result = isWatching ? OVER : victorious ? VICTORY : DEFEAT;
	take(window, result);
}

void dressBaseLost(GameWindow *window)
{
	if (window == nullptr || !MenuStyle::isActive())
		return;

	s_alliesFight = hasAlly(TRUE);
	take(window, BASE_LOST);
}

void dressMismatch(GameWindow *window)
{
	if (window != nullptr && MenuStyle::isActive())
		take(window, MISMATCH);
}

} // namespace BattleEnd
