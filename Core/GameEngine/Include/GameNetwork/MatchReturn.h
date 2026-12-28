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

// TheSuperHackers @feature DarBaala 26/12/2026 Return into a running LAN match after the game was closed (crash, kill).
// Every copy keeps a small private file with what it needs to come back: the setup of the match, its slot and its match token.
// The file lives in the local application data folder (or the -userDataDir folder), never in a log, a replay, a crash report or
// on the network, and is written and deleted only by the writer thread.

#pragma once

#include "Lib/BaseType.h"
#include "Common/UnicodeString.h"

class GameInfo;

namespace MatchReturn
{
	enum { TOKEN_SIZE = 8 };

	enum TextId
	{
		TEXT_BUTTON,				///< the button in the LAN lobby
		TEXT_NO_FILE,
		TEXT_TOO_OLD,
		TEXT_OTHER_BUILD,
		TEXT_NO_MAP,
		TEXT_OTHER_ADDRESS,
		TEXT_DAMAGED,
		TEXT_NOT_FOUND,			///< nobody answered in time
		TEXT_REFUSED,				///< refused for good
		TEXT_QUESTION,			///< the question of the main menu
		TEXT_NO_ADDRESS,		///< the address of the match is not on this computer yet (VPN not connected): try again later
		TEXT_NO_ROOM,				///< a match of a room: the room must be entered again first
		TEXT_COUNT
	};
	/// The texts of the return, Russian and English, from our own table.
	const WideChar *getText(TextId id);

	/// The playing copy: the file is written at the start of the match and then every 30 s (by the writer thread).
	void update(const GameInfo *game, Int localSlot, const UnsignedByte *token);
	/// The match is over for this copy (end, leave, refused for good, too old): the file goes.
	void forget();

	/// For the choice between the games, before anything is loaded: is there a match to return to in that game?
	Bool isUnfinished(Bool contra);

	/// The LAN lobby: TRUE when the file allows a return now. Otherwise *why tells the reason (may be null).
	Bool isOffered(UnicodeString *why);
	/// How long the others still wait for this player, 0: over or no such match.
	Int getSecondsLeft();
	/// Starts the match from the file, without a lobby; the copy then asks the others to take it back. FALSE with a text.
	/// *canRetry (may be null) is TRUE when the reason may go away by itself (the VPN is not connected yet).
	Bool start(UnicodeString *why, Bool *canRetry = nullptr);

	/// A match of a room (NMTEG rooms): TRUE and the code of the room when the file allows a return. The room must be entered again
	/// before start.
	Bool getRoomCode(AsciiString *code);

	/// The copy that was started from the file, until it is back in the match or has given up.
	Bool isStarting();
	void stopStarting();
	/// The match token from the file of the copy that is starting from it, or null.
	const UnsignedByte *getStartToken();
}
