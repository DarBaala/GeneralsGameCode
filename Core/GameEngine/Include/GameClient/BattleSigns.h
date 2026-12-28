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

// TheSuperHackers @feature DarBaala 28/12/2026 The small signs over the battle and in its panel. They are lines and shapes on a field
// of 26 x 26 and are drawn once for each size with soft edges, so they are sharp at every resolution and take any color.

#pragma once

#include "Lib/BaseType.h"
#include "GameClient/Color.h"

namespace MenuStyle { class Page; }

namespace BattleSigns
{
	enum Sign
	{
		// lines
		WARNING, DONE, SPOTTED, FLAG, CHAT, MENU, WORKER, FOLD, UNFOLD,
		// filled shapes
		STAR, BOLT, CORNER, UP, HATCH, LOCK,
		SIGN_COUNT
	};

	void draw(const MenuStyle::Page &page, Sign sign, Real x, Real y, Real size, Color color);
	/// A part of a ring from the top on, clockwise. part: 0 to 1.
	void drawRing(const MenuStyle::Page &page, Real centerX, Real centerY, Real size, Real thickness, Real part, Color color);
	void freeResources();
}
