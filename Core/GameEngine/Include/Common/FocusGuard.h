/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2025 TheSuperHackers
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

// TheSuperHackers @bugfix DarBaala 29/12/2026 The fullscreen game and the programs that take the front from it.
//
// The fullscreen window is a borderless topmost window, so the game has to minimize it by itself when the player switches to
// another program. It did that at every loss of the front, also when a program only took it for a moment or when Windows
// passed it on during a change of the display mode: the game went to the task bar by itself, and again after each return.
// Now the game goes away at once only when the player switched. Otherwise it keeps its picture for a moment and takes the front
// back, at most a few times; a program that insists gets it, and so does every program that may ask the player something.
// The change of the display mode itself comes after the activation and not inside its message, and the front that is lost
// through it does not lead to another change. The rules are in FocusLogic.h. Each loss leaves a line in the log of the run
// with its kind and the file name of the program in front (no path, no window title).

#pragma once

namespace FocusGuard
{
	/// The window of the game is ready. Before this call a loss changes nothing but the display mode.
	void start(HWND window, Int showCommand);
	/// Looks at each message of the window. TRUE: it was the timer of the guard.
	Bool onMessage(HWND window, UINT message, WPARAM wParam);
	/// WM_ACTIVATEAPP; otherThread is the thread of the other program that comes with it.
	void setActive(HWND window, Bool active, DWORD otherThread);
	/// The game itself starts a program that comes to the front (the setup of an update and the question of Windows before it):
	/// TRUE before the start, the front is not taken back then; FALSE when it did not start.
	/// milliseconds: for a program beside which the game goes on (the browser), after this time the guard works as before. 0: no end.
	void expectProgram(Bool expected, UnsignedInt milliseconds = 0);
}
