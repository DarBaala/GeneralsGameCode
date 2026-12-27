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

#pragma once

// TheSuperHackers @feature DarBaala 27/12/2026 Does Windows say that this computer has an internet connection? A thread asks once a
// second while a network match runs, so that the waiting strip can say whose network is gone and the log tells it afterwards.
namespace InternetState
{
	void start();
	void stop();
	void update();				///< main thread: writes changes into the match log
	Bool isLost();				///< it was there during this match and is gone now; FALSE if it never was there (a plain LAN)
	void setLostForTest(Bool lost);
}
