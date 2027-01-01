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

// TheSuperHackers @feature DarBaala 28/12/2026 The window where the player spends the points of the general, in the look of the new battle
// panel: the ranks from top to bottom, the levels of a power below each other, and beside them what the power under the mouse does. It is the window GeneralsExpPoints.wnd with
// its buttons and handlers, only with other places and another drawing, and only together with BattlePanel.

#pragma once

#include "Lib/BaseType.h"

class GameWindow;

namespace BattlePoints
{
	/// The control bar has just filled the window.
	void arrange(GameWindow *window);
	/// The open window hides this place of the screen.
	Bool isCovering(Int x, Int y);
	/// Something between these edges of the screen that wants to reach down to bottom has to end here, above the open window.
	Int getFreeBottom(Int left, Int right, Int bottom);
	/// The windows have their old places and drawing again.
	void forget();
}
