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

// TheSuperHackers @feature DarBaala 29/12/2026 When the files of the game cannot be read at the start, this finds out which one is
// at fault and where it comes from, and says it in the language of the player, with what to do. Before, the player saw an
// English box about viruses and overheated hardware. Only looks into the game folder, changes nothing there.

#pragma once

namespace StartProblem
{
	/// The loader of INI files begins a file: what was noted before did no harm.
	void forget();
	/// This INI file is there, but it could not be read.
	void noteBadFile(const char *file);
	/// This INI file or folder of INI files was not found in any archive.
	void noteMissingFile(const char *file);

	/// Ends the game with a message, a crash record and the dumps. The message is the usual one when the cause is not known.
	void crash(const char *reason);
}
