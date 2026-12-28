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

// TheSuperHackers @feature DarBaala 28/12/2026 The information over the battle: match time and superweapons at the upper right,
// events at the upper left. It only draws: the lists come from InGameUI, clicks go through. Colors, fonts and measures are
// those of the menus, see MenuStyle.

#pragma once

#include "Lib/BaseType.h"
#include "Common/UnicodeString.h"
#include "GameClient/Color.h"

class Image;
class SpecialPowerTemplate;
class GameFont;

namespace BattleHud
{
	enum Sign { SIGN_NONE, SIGN_WARNING, SIGN_DONE, SIGN_SPOTTED, SIGN_FLAG, SIGN_CHAT, SIGN_COUNT };
	enum Side { OWN, ALLY, OTHER };

	struct Superweapon
	{
		const SpecialPowerTemplate *power;
		const Image *emblem;	///< of the owner, can be null
		Color color;					///< of the owner
		UnicodeString name;
		Int seconds;
		Bool ready;
		Side side;
		Int player;
		Int count;						///< filled in here: several of one player in one line, when the list gets too long
	};

	/// A new list for this picture.
	void beginSuperweapons();
	void addSuperweapon(const Superweapon &weapon);
	/// The height in pixels of what is drawn with this list, down from the upper edge of the screen.
	Int getHeight(Bool withTime, Int top = 0);
	/// seconds: the match time, negative: not shown. bottom: the list ends above this pixel. right: free space at the right edge in pixels.
	/// top: first free pixel line.
	void drawTimeAndSuperweapons(Int seconds, Int bottom, Int right, Int top = 0);

	/// Finds the sign of a message of the game and gives it a better text where that of the string file is clumsy.
	Sign prepareEvent(UnicodeString &text);

	struct Event
	{
		UnicodeString text;
		Sign sign;
		Color signColor;
		Real opacity;
	};
	/// The oldest first. top: first free pixel line. left: pixels at the left edge that are covered.
	void drawEvents(const Event *events, Int count, Int top = 0, Int left = 0);

	/// How far a building is, in the middle over its site. words: the whole sentence, else only the number, because sites stand close.
	void drawConstruction(Int centerX, Int centerY, Real percent, Bool words);

	/// The name of a beacon, or one that a script gives to a unit. Its upper edge is at y.
	void drawCaption(const UnicodeString &text, Int centerX, Int y);

	struct Timer
	{
		UnicodeString name;
		UnicodeString value;
		Color color;			///< of the value
	};
	/// The timers and counters of a mission or a special map, the first one at the bottom. x: their right edge in pixels, or the left one. y: where the first line begins.
	void drawTimers(const Timer *timers, Int count, Int x, Bool isRightEdge, Int y);

	/// For texts that are written straight into the battle. size: in units of the page of these lists.
	GameFont *getFont(Real size);

	struct Watched
	{
		UnicodeString name;
		Color color;
		Int team;					///< 0: none
		UnsignedInt money;
		UnsignedInt moneyPerMinute;
		Int rank;
		Int experience;
		Bool isOut;				///< defeated
	};
	/// The players for those who only watch. left, middle: pixels. The list ends above bottom.
	void drawWatched(const Watched *players, Int count, Bool withMoneyPerMinute, Int left, Int middle, Int bottom);

	/// The color of a player, but lighter when it would vanish on the dark plates. brightness: 0 to 255.
	Color getReadableColor(Color color, Real brightness);

	/// Before the display goes, and after a match, because a map can bring weapons and buttons of its own.
	void freeResources();
}
