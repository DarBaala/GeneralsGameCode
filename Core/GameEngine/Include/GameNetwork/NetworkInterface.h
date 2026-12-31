/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2025 Electronic Arts Inc.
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

////////////////////////////////////////////////////////////////////////////////
//																																						//
//  (c) 2001-2003 Electronic Arts Inc.																				//
//																																						//
////////////////////////////////////////////////////////////////////////////////

// NetworkInterface.h ///////////////////////////////////////////////////////////////
// Network singleton class - defines interface to Network methods
// Author: Matthew D. Campbell, July 2001

#pragma once

#include "Common/MessageStream.h"
#include "GameNetwork/ConnectionManager.h"
#include "GameNetwork/User.h"
#include "GameNetwork/NetworkDefs.h"

// forward declarations

struct CommandPacket;
class GameMessage;
class GameInfo;

void ClearCommandPacket(UnsignedInt frame);										///< ClearCommandPacket clears the command packet at the start of the frame.
CommandPacket *GetCommandPacket();											///< TheNetwork calls GetCommandPacket to get commands to send.



/**
 * Interface definition for the Network.
 */
class NetworkInterface : public SubsystemInterface
{
protected:

public:
	virtual ~NetworkInterface() override { };

	static NetworkInterface * createNetwork();

	virtual void liteupdate() = 0;															///< does a lightweight update for passing messages around.

	virtual void setLocalAddress(UnsignedInt ip, UnsignedInt port) = 0;	///< Tell the network what local ip and port to bind to.
	virtual Bool isFrameDataReady() = 0;												///< Are the commands for the next frame available?
	virtual Bool isStalling() = 0;
	virtual void parseUserList( const GameInfo *game ) = 0;						///< Parse a userlist, creating connections
	virtual void startGame() = 0;																	///< Sets the network game frame counter to -1
	virtual UnsignedInt getRunAhead() = 0;												///< Get the current RunAhead value
	virtual UnsignedInt getFrameRate() = 0;												///< Get the current allowed frame rate.
	virtual Int getGameSpeed() const = 0;													///< The frame rate the host chose. The match runs slower when a computer or a line cannot keep up.
	virtual UnsignedInt getPacketArrivalCushion() = 0;						///< Get the smallest packet arrival cushion since this was last called.

	// Chat functions
	virtual void sendChat(UnicodeString text, Int playerMask) = 0;		///< Send a chat line using the normal system.
	virtual void sendDisconnectChat(UnicodeString text) = 0;					///< Send a chat line using the disconnect manager.

	virtual void sendFile(AsciiString path, UnsignedByte playerMask, UnsignedShort commandID) = 0;
	virtual UnsignedShort sendFileAnnounce(AsciiString path, UnsignedByte playerMask) = 0;
	virtual Int getFileTransferProgress(Int playerID, AsciiString path) = 0;
	virtual Bool sendFileProgress(AsciiString path, Int progress) = 0;	///< tells everybody a value of this player for the file; FALSE while the file is not announced
	virtual void setFileTransferMode(Bool on) = 0;											///< the paced fast sending of file data
	virtual void dropFileChunks() = 0;																	///< what is still to be sent of files is forgotten
	virtual Bool areAllQueuesEmpty() = 0;

	virtual void quitGame() = 0;																			///< Quit the game right now.

	virtual void selfDestructPlayer(Int index) = 0;

	virtual void voteForPlayerDisconnect(Int slot) = 0;								///< register a vote towards this player's disconnect.
	virtual Bool isPacketRouter() = 0;

	// Bandwidth metrics
	virtual Real getIncomingBytesPerSecond() = 0;
	virtual Real getIncomingPacketsPerSecond() = 0;
	virtual Real getOutgoingBytesPerSecond() = 0;
	virtual Real getOutgoingPacketsPerSecond() = 0;
	virtual Real getUnknownBytesPerSecond() = 0;
	virtual Real getUnknownPacketsPerSecond() = 0;

	virtual void updateLoadProgress( Int percent ) = 0;
	virtual void loadProgressComplete() = 0;
	virtual void sendTimeOutGameStart() = 0;
	virtual UnsignedInt getLocalPlayerID()= 0;
	virtual UnicodeString getPlayerName(Int playerNum)= 0;
	virtual Int getNumPlayers() = 0;

	virtual Int getAverageFPS() = 0;
	virtual Int getSlotAverageFPS(Int slot) = 0;

	virtual void attachTransport(Transport *transport) = 0;
	virtual void initTransport() = 0;
	virtual Bool sawCRCMismatch() = 0;
	virtual void setSawCRCMismatch() = 0;

	// TheSuperHackers @feature After a mismatch the match continues from a save of the packet router instead of ending.
	virtual Bool isResyncRequested() const = 0;									///< A mismatch was found in this logic update.
	virtual Bool isResyncing() const = 0;
	virtual Bool isChecksumOfReturnerMissing() const = 0;				///< The checksums of this frame can be older than the last return: the returned player has sent none.
	virtual void describeLinks(char *text, Int size) const { if (size > 0) text[0] = '\0'; }	///< For the match log.												///< The match is being replaced by the save of the packet router.
	virtual Bool performResync() = 0;
	virtual Bool isReturnLoadRequested() const = 0;							///< This lost computer was taken back: load the match now, also while the frame stands (performResync).														///< Call between two logic updates. Returns FALSE when the match is gone.
	virtual Bool isStartingAsReturner() const = 0;	///< TheSuperHackers @feature Started from the return file: no common start, lost from the start

	virtual Bool isPlayerConnected(Int playerID) = 0;

	virtual void notifyOthersOfCurrentFrame() = 0;					///< Tells all the other players what frame we are on.
	virtual void notifyOthersOfNewFrame(UnsignedInt frame) = 0;							///< Tells all the other players that we are on a new frame.

	virtual Int  getExecutionFrame() = 0;																			///< Returns the next valid frame for simultaneous command execution.

#if defined(RTS_DEBUG)
	virtual void toggleNetworkOn() = 0;													///< toggle whether or not to send network traffic.
#endif

	// For disconnect blame assignment
	virtual UnsignedInt getPingFrame() = 0;
	virtual Int getPingsSent() = 0;
	virtual Int getPingsReceived() = 0;
};


/**
 * ResolveIP turns a string ("games2.westwood.com", or "192.168.0.1") into
 * a 32-bit unsigned integer.
 */
UnsignedInt ResolveIP(AsciiString host);
