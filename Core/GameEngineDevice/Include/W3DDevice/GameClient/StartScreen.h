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

// TheSuperHackers @feature DarBaala 28/12/2026 The picture of the start: the same from the first window to the load of the menu, so
// that nothing jumps and no black gap is seen. It is painted by the processor, because the first one is needed before there is a
// graphics device. The big picture is a file beside the program (StartScreen_ZeroHour.jpg, Contra\\StartScreen_Contra.jpg);
// without it the picture the game shipped with is used.

#pragma once

#include "Lib/BaseType.h"

struct HBITMAP__;

namespace StartScreen
{
	/// The whole picture for a window of this size. The caller deletes it. Null: no memory, start without a picture.
	HBITMAP__ *createSplash(Int width, Int height);

	/// The same picture in a window of its own over the whole screen, while the other game ends and before this one has a window.
	/// Not in a windowed game.
	void showCover(Bool show);

	/// The first picture of the graphics device. It stays until the first film or the menu.
	void drawFirstFrame();
}
