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

// TheSuperHackers @feature DarBaala 01/01/2027 The people who supported the project, for the card above the support button of the
// main menu. The list is one file of our repository, supporters.txt: games with internet read the current one in the background,
// the others show the last one they read or the one that came with their version. Nothing about the player is sent.

#pragma once

#include "Common/UnicodeString.h"
#include <vector>

namespace Supporters
{
	void start();		///< first call only: reads the lists of this computer and asks for the current one on a thread of its own
	Bool update();	///< from the main menu. TRUE: the names are others than before
	/// In the order in which they are shown. Empty: there is nobody to show, or the current list is still on its way.
	const std::vector<UnicodeString> &getNames();
}
