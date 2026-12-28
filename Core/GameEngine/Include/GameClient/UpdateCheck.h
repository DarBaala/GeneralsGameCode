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

#pragma once

#include "Common/UnicodeString.h"

// TheSuperHackers @feature DarBaala 27/12/2026 Asks GitHub once per start whether a newer NMTEG version is out. The main menu then
// asks the player; only after Yes the setup is downloaded, checked (size and SHA-256) and started, and the game ends.
// It also words what the players see when their versions differ.
namespace UpdateCheck
{
	enum { VERSION_TEXT_SIZE = 16 };

	void start();		///< first call only: looks for a newer version on a thread of its own
	Bool canCheck();	///< FALSE in copies that are not installed: they never ask GitHub
	/// The button of the main menu: looks again and always answers, also when there is nothing new or no internet.
	void checkByHand();
	/// The newer version that is known, empty when there is none. It stays after the player said No.
	const char *getNewerVersion();
	void ask();			///< from the main menu while it is on top: the question, once
	void update();	///< from the shell: progress, errors, start of the setup

	/// "2.7.0" to {2,7,0}; false for anything else (the text may come from the network)
	Bool parseVersion(const char *text, Int parts[3]);

	/// A version as it goes over the LAN: "NM" and the version. Games before 2.7.0 leave the field unset.
	void writeWireVersion(char (&field)[VERSION_TEXT_SIZE]);
	/// The version in such a field, empty when there is none
	void readWireVersion(const char (&field)[VERSION_TEXT_SIZE], char (&version)[VERSION_TEXT_SIZE]);

	/// Tells a player who was not let in because the versions differ. hostVersion may be empty (before 2.7.0).
	void showMismatch(const char *hostVersion);
	/// The line for the host about a player who was not let in
	UnicodeString describeRefusedPlayer(const UnicodeString &name, const char *version);
}
