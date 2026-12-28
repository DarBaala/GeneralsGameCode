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

// TheSuperHackers @feature DarBaala 28/12/2026 The score screen in the look of MenuStyle. The screen fills its windows as before;
// here they are read once and drawn as one table, and the buttons and the chat get their places.

#pragma once

#include "GameClient/MenuText.h"

class GameWindow;

namespace ScoreScreenLook
{
	enum Result
	{
		RESULT_UNKNOWN,						///< left early, watched, a replay: no word about who won
		RESULT_VICTORY,
		RESULT_DEFEAT,
	};

	struct Screen
	{
		Screen();

		GameWindow *parent;
		GameWindow *exit;
		GameWindow *next;						///< to the next mission or replay
		GameWindow *buddies;
		GameWindow *saveReplay;
		GameWindow *gameSaved;
		GameWindow *chatList;
		GameWindow *chatEntry;
		GameWindow *chatSend;
		GameWindow *advice;
		// a challenge shows the general instead of the table
		GameWindow *portrait;
		GameWindow *portraitTitle;
		GameWindow *portraitText;

		Result result;
		MenuText::Id mode;
		MenuText::Id nextTitle;
		UnicodeString map;
		UnsignedInt seconds;				///< the length of the match
		Int ownRow;									///< -1: none
	};

	/// Gives the screen its look. After its windows are filled, shown and hidden.
	void open(const Screen &screen);
}
