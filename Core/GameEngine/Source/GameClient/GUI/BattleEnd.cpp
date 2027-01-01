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

#include "Common/GameLanguage.h"
#include "Common/GameUtility.h"
#include "Common/GlobalData.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "GameClient/Display.h"
#include "GameClient/GameText.h"
#include "GameClient/GameWindow.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/Image.h"
#include "GameClient/MenuStyle.h"
#include "GameClient/MenuText.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/ScriptEngine.h"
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
	/// The star is 787 units high, in the middle of a picture of 1536 x 1024.
	const Real EMBLEM_WIDTH = 237.0f * 1536.0f / 787.0f;
	const Real EMBLEM_HEIGHT = 237.0f * 1024.0f / 787.0f;
	const UnsignedInt APPEAR_TIME = 350;

	Result s_result = OVER;
	Bool s_isMission = FALSE;
	Bool s_wonByAllies = FALSE;	///< or lost together with them
	Bool s_alliesFight = FALSE;
	UnsignedInt s_start = 0;
	MenuText::Id s_classicLine = MenuText::END_ALLIES_WON;	///< below the original picture
	Int s_bigId = 0;	///< of the last window that would collide with the list of the players, the scripts close it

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

	/// The player has the original control bar, so the original pictures of the game or of the mod stay as well.
	Bool isClassic()
	{
		return !TheGlobalData->m_newBattlePanel;
	}

	/// The layout files are made for 4:3 and stretch with the screen. The picture in its frame keeps its proportions instead.
	void keepProportions(GameWindow *window)
	{
		const Real factor = min(1.0f, (Real)TheDisplay->getHeight() * 4.0f / ((Real)TheDisplay->getWidth() * 3.0f));
		Int x, y, width, height;
		window->winGetPosition(&x, &y);
		window->winGetSize(&width, &height);
		const Int newWidth = REAL_TO_INT_FLOOR(0.5f + (Real)width * factor);
		window->winSetPosition(x + (width - newWidth) / 2, y);
		window->winSetSize(newWidth, height);
		for (GameWindow *child = window->winGetChild(); child != nullptr; child = child->winGetNext())
		{
			child->winGetPosition(&x, &y);
			child->winGetSize(&width, &height);
			const Int left = REAL_TO_INT_FLOOR(0.5f + (Real)x * factor);
			child->winSetPosition(left, y);
			child->winSetSize(REAL_TO_INT_FLOOR(0.5f + (Real)(x + width) * factor) - left, height);
		}
	}

	/// The original pictures, redrawn in four times the size, by the texture they were made from. The ones of the mod have the same words
	/// in both languages.
	struct Redrawn
	{
		const char *texture;
		const char *russian;
		const char *english;
		const char *any;
	};
	const Redrawn s_redrawn[] =
	{
		{ "victorious.tga", "END_VICTORY_RU", "END_VICTORY_EN", nullptr },
		{ "defeated.tga", "END_DEFEAT_RU", "END_DEFEAT_EN", nullptr },
		{ "gameover.tga", "END_OVER_RU", "END_OVER_EN", nullptr },
		{ "ctrvictorious.tga", nullptr, nullptr, "END_VICTORY_CONTRA" },
		{ "ctrdefeated.tga", nullptr, nullptr, "END_DEFEAT_CONTRA" },
		{ "ctrgameover.tga", nullptr, nullptr, "END_OVER_CONTRA" },
	};

	/// nullptr: there is none, or the game speaks another language and keeps its own picture.
	const char *getRedrawn(const Image *image)
	{
		const AsciiString texture = image->getFilename();
		for (size_t i = 0; i < ARRAY_SIZE(s_redrawn); ++i)
		{
			const Redrawn &redrawn = s_redrawn[i];
			if (texture.compareNoCase(redrawn.texture) != 0)
				continue;
			if (redrawn.any != nullptr)
				return redrawn.any;
			if (GameLanguage::isRussianText())
				return redrawn.russian;
			// a translation made by players lies in the English folder as well
			const Bool isEnglish = GameLanguage::getTextFolder().compareNoCase("English") == 0 && TheGameText->fetch("GUI:Accept").compareNoCase(L"Accept") == 0;
			return isEnglish ? redrawn.english : nullptr;
		}
		return nullptr;
	}

	/// The picture lives as long as its window, whatever closes that.
	WindowMsgHandledType pictureSystem(GameWindow *window, UnsignedInt msg, WindowMsgData, WindowMsgData)
	{
		if (msg != GWM_DESTROY)
			return MSG_IGNORED;
		Image *image = (Image *)window->winGetUserData();
		window->winSetUserData(nullptr);
		if (TheDisplay != nullptr)
			TheDisplay->freeMaskImage(image);
		return MSG_HANDLED;
	}

	/// Without a redrawn picture the original one stays.
	void takeRedrawn(GameWindow *window)
	{
		const Image *original = window->winGetEnabledImage(0);
		const char *name = original != nullptr && window->winGetUserData() == nullptr ? getRedrawn(original) : nullptr;
		if (name == nullptr)
			return;
		Int width, height;
		window->winGetSize(&width, &height);
		Image *image = MenuStyle::createPicture(name, width, height);
		if (image == nullptr)
			return;
		window->winSetUserData(image);
		window->winSetSystemFunc(pictureSystem);
		window->winSetEnabledImage(0, image);
	}

	/// The original window, and below it what its picture does not say.
	void drawClassic(GameWindow *window, WinInstanceData *data)
	{
		TheWindowManager->getDefaultDraw()(window, data);

		const Page page(0.0f, MIN_WIDTH);
		Real x, y, width, height;
		page.getPlace(window, x, y, width, height);
		page.fill(x, y + height, width, 52.0f, (Color)0xF0090E15);
		page.text(MenuText::get(s_classicLine), x + 16.0f, y + height, width - 32.0f, 50.0f, 27.0f, MenuStyle::SEMIBOLD, MenuStyle::WHITE, MenuStyle::CENTER);
	}

	void keepClassic(GameWindow *window, Bool hasLine, MenuText::Id line)
	{
		s_bigId = window->winGetWindowId();
		keepProportions(window);
		// the battle gets every click, also the one on the picture
		window->winSetStatus(WIN_STATUS_NO_INPUT);
		for (GameWindow *child = window->winGetChild(); child != nullptr; child = child->winGetNext())
		{
			child->winSetStatus(WIN_STATUS_NO_INPUT);
			takeRedrawn(child);
		}
		if (hasLine)
		{
			s_classicLine = line;
			window->winSetDrawFunc(drawClassic);
		}
	}

	void take(GameWindow *window, Result result)
	{
		s_result = result;
		s_start = timeGetTime();
		s_bigId = result == VICTORY || result == DEFEAT ? window->winGetWindowId() : 0;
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
	if (isClassic())
	{
		// A player who lost earlier gets "Game over" from the scripts, whoever wins then.
		const Bool hasLine = !s_isMission && !isWatching && (TheScriptEngine->hasShownMPLocalDefeatWindow() || (victorious && s_wonByAllies));
		keepClassic(window, hasLine, victorious ? MenuText::END_ALLIES_WON : s_wonByAllies ? MenuText::END_TEAM_LOST : MenuText::END_BASE_LOST);
		return;
	}
	const Result result = isWatching ? OVER : victorious ? VICTORY : DEFEAT;
	take(window, result);
}

void dressBaseLost(GameWindow *window)
{
	if (window == nullptr || !MenuStyle::isActive())
		return;

	s_alliesFight = hasAlly(TRUE);
	if (isClassic())
	{
		keepClassic(window, s_alliesFight, MenuText::END_ALLIES_FIGHT);
		return;
	}
	take(window, BASE_LOST);
}

void dressMismatch(GameWindow *window)
{
	// the same with the original control bar: the original window does not say what comes next
	if (window != nullptr && MenuStyle::isActive())
		take(window, MISMATCH);
}

Bool isBigShown()
{
	if (s_bigId != 0 && TheWindowManager->winGetWindowFromId(nullptr, s_bigId) == nullptr)
		s_bigId = 0;
	return s_bigId != 0;
}

} // namespace BattleEnd
