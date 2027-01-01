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

// TheSuperHackers @feature DarBaala 28/12/2026 The end of the match over the battle: the emblem with the word for victory or
// defeat, a small plate when only the own base is lost, one quiet word for everybody who watches. It only draws, in the
// windows the scripts of the match open and close, so the time it stands and the input stay as they were.
// With the original control bar (Options.ini NewBattlePanel = no) the original pictures of the game or of the mod stay.

#pragma once

#include "Lib/BaseType.h"

class GameWindow;

namespace BattleEnd
{
	/// The window of the end of the match shows the result. victorious: what the scripts say. A player who lost earlier wins with the allies.
	void dress(GameWindow *window, Bool victorious);
	/// The window for a player who has lost while the allies fight on. The battle gets every click.
	void dressBaseLost(GameWindow *window);
	/// The window that says why a match of several players cannot go on.
	void dressMismatch(GameWindow *window);
	/// Victory, defeat or an original picture stands there. They are so big that the list of the players would cover their words.
	Bool isBigShown();
}
