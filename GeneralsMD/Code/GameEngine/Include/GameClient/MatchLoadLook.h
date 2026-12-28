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

// TheSuperHackers @feature DarBaala 28/12/2026 The screen while a match loads, in the look of MenuStyle: the players with their
// progress, the map with the start places and the own general. For the skirmish and the network game. The load screen keeps its
// windows and everything it sends and gets; here is only the picture.

#pragma once

#include "Common/UnicodeString.h"

class GameInfo;
class GameWindow;
class Image;

namespace MatchLoadLook
{
	struct Screen
	{
		Screen();

		GameWindow *parent;
		GameWindow *map;
		GameWindow **startSpot;						///< MAX_SLOTS
		const GameInfo *game;
		const Image *portrait;						///< of the own general, may be null
		UnicodeString generalName;
		UnicodeString generalFeatures;
	};

	/// Gives the screen its look. Before the start spots are placed on the map. All that is drawn later is copied here, so
	/// a picture during the load asks nothing of the game.
	void open(const Screen &screen);
	void setProgress(Int slot, Int percent);
	/// Before the windows of the screen go.
	void close();
}
