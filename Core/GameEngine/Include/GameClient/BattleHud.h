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
	Int getHeight(Bool withTime);
	/// seconds: the match time, negative: not shown. bottom: the list ends above this pixel. right: free space at the right edge in pixels.
	void drawTimeAndSuperweapons(Int seconds, Int bottom, Int right);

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

	/// Before the display goes, and after a match, because a map can bring weapons and buttons of its own.
	void freeResources();
}
