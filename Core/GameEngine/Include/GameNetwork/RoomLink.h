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

// TheSuperHackers @feature DarBaala 26/12/2026 Rooms over the internet (NMTEG rooms). The game never links the network library of
// the rooms: a small separate program (NMTEGRooms.exe) does that. The game starts it hidden with redirected standard input and
// output and talks to it with text lines; the program ends when its standard input closes, so it never outlives the game.
//
// Control lines, game -> helper: hello 1 <gamePort> <version>, create, join <CODE>, lock, unlock, leave, quit, myport <gamePort>.
// Helper -> game: ready <helperPort>, room <CODE> <myNumber> <ownerNumber>, peer <n> joined|connected direct|connected relay|
// interrupted|left, owner <n>, closed <reason>, error <word> <text>. Unknown lines are ignored.
//
// Open rooms (everybody sees them in a list), game -> helper: create open, list <1|2>, kick <n>,
// info\t<players>\t<places>\t<1|2>\t<map CRC>\t<map>\t<player name>\t<title>. Helper -> game: kind open (before "room"),
// list\troom\t<code>\t<state>\t<release>\t<players>\t<places>\t<1|2>\t<map CRC>\t<map>\t<owner>\t<title>, list\tend\t<count>,
// list\terror\tnetwork. 1 is Zero Hour, 2 is Contra.
//
// Data: loopback UDP between 127.0.0.1:gamePort and 127.0.0.1:helperPort. Every datagram is one byte player number and the
// unchanged packet of the game. To the helper the byte is the receiver (255 = everybody else in the room), from the helper it is
// the sender. Inside the game player n has the address 10.77.0.n, so the LAN code sees a small LAN. A socket that the game binds
// to an address 10.77.0.x while the helper is ready becomes a room socket (see UDP): it binds 127.0.0.1:0 and the numbers are
// mapped to addresses there. Outside of a room nothing changes.
//
// The game may have two room sockets open at once (the lobby port and the port of the match). The helper knows only one game
// port: the newest open room socket receives, and every room socket sends through it, so the helper always sees one sender.

#pragma once

#include "Lib/BaseType.h"
#include "Common/AsciiString.h"
#include "Common/UnicodeString.h"

namespace RoomLink
{
	enum State
	{
		STATE_OFF,				///< no helper
		STATE_STARTING,		///< the helper runs, it has not said ready yet
		STATE_READY,			///< the helper is ready, no room
		STATE_WAITING,		///< create or join was asked
		STATE_IN_ROOM,		///< in a room
		STATE_FAILED,			///< the helper is missing, did not start, does not answer or died: see getStatusText
	};

	enum PeerState
	{
		PEER_NONE,
		PEER_JOINED,			///< in the room, no data connection yet
		PEER_DIRECT,
		PEER_RELAY,
		PEER_INTERRUPTED,	///< the data connection broke, the helper tries to get it back
		PEER_LEFT,
	};

	enum { MAX_NUMBER = 8, BROADCAST_NUMBER = 255 };

	/// -roomHelper <command line>: another helper program (tests: the fake helper). -roomConfig <path>: passed as --config.
	void setHelperCommand(const char *commandLine);
	void setHelperConfig(const char *path);

	/// Starts the helper unless it runs. FALSE when it could not be started; then getStatusText says why (Russian).
	Bool start();
	/// Leaves the room, ends the helper and closes everything. Never waits for long.
	void stop();
	/// Main thread, every frame: reads the lines of the helper, notices its end and the timeouts.
	void update();

	/// open: everybody sees the room in the list, else only a friend with the code gets in.
	void create(Bool open = FALSE);
	void join(const AsciiString &code);
	void leave();
	/// The match runs (nobody new may enter the room) or is over.
	void setLocked(Bool locked);

	// TheSuperHackers @feature DarBaala 29/12/2026 Open rooms.
	enum RoomKind
	{
		ROOM_CAN_JOIN,
		ROOM_OTHER_GAME,			///< Contra seen from Zero Hour or the other way round, same release
		ROOM_OTHER_VERSION,
	};
	struct OpenRoom
	{
		AsciiString code;
		RoomKind kind;
		Int players;
		Int places;
		Bool isContra;
		UnsignedInt mapCRC;
		UnicodeString map;			///< as the owner sees it. Texts of strangers: the helper took out what is no plain text
		UnicodeString owner;
		UnicodeString title;		///< often empty
	};
	enum { MAX_OPEN_ROOMS = 100 };
	enum ListState { LIST_NONE, LIST_WAITING, LIST_DONE, LIST_FAILED };
	/// Asks for the open rooms. The old list stays until the new one is there.
	void requestList();
	ListState getListState();
	Int getListCount();
	const OpenRoom &getListRoom(Int index);
	/// Grows with every answer.
	UnsignedInt getListChange();
	/// The room of this player is an open one.
	Bool isOpen();
	/// What the list shows about the open room of this player. Cheap when nothing changed, does nothing for guests and code rooms.
	void setInfo(Int players, Int places, UnsignedInt mapCRC, const UnicodeString &map, const UnicodeString &owner, const UnicodeString &title);
	/// The owner of an open room removes a player, who cannot come back into this room.
	void kick(Int number);

	State getState();
	Bool isInRoom();
	/// The state of the link in one Russian line for the screen.
	UnicodeString getStatusText();
	/// The last error in Russian, empty when there was none since the last create, join or start.
	UnicodeString getErrorText();
	AsciiString getCode();
	Int getMyNumber();				///< 0 outside of a room
	Int getOwnerNumber();
	PeerState getPeerState(Int number);
	/// Grows when a player comes in with this number: it may be another one than before.
	UnsignedInt getJoinCount(Int number);
	/// Bit n set: player n is in a pair that is not linked both ways yet, counting only pairs of players whose bits are set
	/// in members (ALL_MEMBERS: everybody in the room). From the helper's lines "mesh ok" / "mesh wait A-B C-D ..."; a helper
	/// without mesh lines: the players not connected to this one.
	enum { ALL_MEMBERS = 0xFFFFFFFF };
	UnsignedInt getMeshMissing(UnsignedInt members = ALL_MEMBERS);
	/// True in a room when getMeshMissing(members) is 0.
	Bool isMeshReady(UnsignedInt members = ALL_MEMBERS);
	/// How long the mesh of the whole room has not been ready, in ms (0 while it is ready or outside a room).
	UnsignedInt getMeshWaitTime();
	/// Grows with every change of the state, the room or a peer, so that a screen knows when to redraw.
	UnsignedInt getChangeCount();
	/// Grows with every match that started while in a room.
	UnsignedInt getMatchCount();

	/// The address of player n inside the game: 10.77.0.n.
	UnsignedInt addressOf(Int number);
	/// 10.77.0.1 .. 10.77.0.8
	Bool isRoomAddress(UnsignedInt ip);
	/// The number of a room address, 0 for another address.
	Int numberOf(UnsignedInt ip);

	// --- for the UDP class; any thread for send and receive, main thread for open and close
	/// TRUE when a socket bound to ip becomes a room socket.
	Bool wantsRoomSocket(UnsignedInt ip);
	void socketOpened(Int fd, UnsignedShort loopbackPort);
	void socketClosed(Int fd);
	/// Sends a packet of the game to ip (10.77.0.n, 10.77.0.255 or 255.255.255.255). Returns len, or -1.
	Int send(const unsigned char *msg, UnsignedInt len, UnsignedInt ip, UnsignedShort port);
	/// Reads one datagram of fd that came from the helper. Returns the length of the packet (0 when there is none, -1 on an
	/// error) and the number of the sender.
	Int receive(Int fd, unsigned char *msg, UnsignedInt len, UnsignedShort port, Int *senderNumber);
}
