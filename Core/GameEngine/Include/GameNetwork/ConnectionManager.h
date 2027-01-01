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

/**
 * The connection manager maintains a collection of Connections to each player.  Messages are queued up
 * from here, as well as removed through here.
 */

#pragma once

#include "GameNetwork/Connection.h"
#include "GameNetwork/NetCommandList.h"
#include "GameNetwork/Transport.h"
#include "GameNetwork/FrameDataManager.h"
#include "GameNetwork/FrameMetrics.h"
#include "GameNetwork/NetworkDefs.h"
#include "GameNetwork/DisconnectManager.h"

class GameInfo;
class NetCommandWrapperList;

typedef std::map<UnsignedShort, AsciiString> FileCommandMap;
typedef std::map<UnsignedShort, UnsignedByte> FileMaskMap;
typedef std::map<UnsignedShort, Int> FileProgressMap;

class ConnectionManager
{
public:
	ConnectionManager();
	~ConnectionManager();

	virtual void init();				///< Initialize this instance.
	virtual void reset();				///< Take this instance back to the initial state.
	virtual void update(Bool isInGame);			///< Service the Connections being managed by this instance.

	// End SubsystemInterface functions

	void updateRunAhead(Int oldRunAhead, Int frameRate, Bool didSelfSlug, Int nextExecutionFrame);	///< Update the run ahead value.  If we are the current packet router, issue the command.

	void attachTransport(Transport *transport);

	void parseUserList(const GameInfo *game);
	void sendChat(UnicodeString text, Int playerMask, UnsignedInt executionFrame);
	void sendDisconnectChat(UnicodeString text);
	void sendLocalCommand(NetCommandMsg *msg, UnsignedByte relay = 0xff);		///< Send command to the players specified in the relay, goes through packet router.
	void sendLocalCommandDirect(NetCommandMsg *msg, UnsignedByte relay);		///< Send command directly to the players specified, doesn't go through packet router.
	void sendLocalGameMessage(GameMessage *msg, UnsignedInt frame);
	void sendCommand(NetCommandMsg *msg);
	Bool allCommandsReady(UnsignedInt frame, Bool justTesting = FALSE);
	void handleAllCommandsReady();
	NetCommandList *getFrameCommandList(UnsignedInt frame);
//	void AddConnection(User *user, UnsignedInt slot);
	void determineRouterFallbackPlan();
	void zeroFrames(UnsignedInt startingFrame, UnsignedInt numFrames);
	void destroyGameMessages();
//	void createConnections(UnsignedInt numberOfPlayers, UnsignedInt localSlot);
	void setLocalAddress(UnsignedInt ip, UnsignedInt port);
	void initTransport();
	void processFrameTick(UnsignedInt frame);
	void handleLocalPlayerLeaving(UnsignedInt frame);

	void sendFile(AsciiString path, UnsignedByte playerMask, UnsignedShort commandID);
	UnsignedShort sendFileAnnounce(AsciiString path, UnsignedByte playerMask);
	Int getFileTransferProgress(Int playerID, AsciiString path);
	Bool sendFileProgress(const AsciiString &path, Int progress);
	void setFileTransferMode(Bool on);
	void dropFileChunks();
	UnsignedInt getLastFileAckTime(Int slot) const;	///< the last file chunk this player acknowledged, 0 = none
	Bool isFileStillMoving(const AsciiString &path, Int progress, UnsignedInt stuckTime);	///< some receiver without the file acknowledged a chunk within stuckTime
	Bool areAllQueuesEmpty();

	// The match is paused and replaced by the save of the packet router, see Network::performResync.
	void beginResync(UnsignedInt frame);
	void printStall();																								///< Test output: what this computer is waiting for.
	void endResync();
	void setFileProgress(const AsciiString &path, Int progress);			///< Tells everyone about our own progress with this file.
	Bool isEveryoneAtFileProgress(const AsciiString &path, Int progress, UnsignedInt silenceTime);	///< Players that are gone or silent for this long don't count.
	UnsignedByte getConnectedPlayerMask();														///< The other players.
	Bool hasDirectLink(Int slot) const;																///< Packets of this player come straight from it, not through the packet router.
	Bool isPlayerFrameReady(Int slot, UnsignedInt frame) const;					///< All commands of this player for the frame are there (or it quits).
	UnsignedInt getLastPacketTime(Int slot) const;
	Bool isPlayerBusy(Int slot) const;	///< A busy note of this player came lately: it is alive, its game does not come round.
	void describeLinks(char *text, Int size) const;										///< For the match log: the router and per player the time since its last packet.										///< 0 when nothing came in yet.

	UnsignedInt getLocalPlayerID();
	UnicodeString getPlayerName(Int playerNum);
	Int getNumPlayers();

	UnsignedInt getPacketRouterFallbackSlot(Int packetRouterNumber);	///< Returns the slot of the given packet router number in the fallback plan.
	UnsignedInt getPacketRouterSlot();																///< Returns the current packet router's slot.
	PlayerLeaveCode disconnectPlayer(Int slot);												///< Disconnect this player immediately.  This should only be called by the disconnect manager.
	void disconnectLocalPlayer();																			///< Does whatever is necessary to get TheNetwork to realize that it should be leaving the game now.
	void quitGame();																									///< Disconnect from the game RIGHT NOW!!  Tell everyone else we are disconnecting.

	void voteForPlayerDisconnect(Int slot);														///< Register a vote for a player to be disconnected.

	void resendPendingCommands();																			///< Resend the pending commands to the packet router.

	void setFrameGrouping(time_t frameGrouping);				///< Set the number of frames that are grouped together into packets.

	PlayerLeaveCode processPlayerLeave(NetPlayerLeaveCommandMsg *msg);
	Bool canILeave();																///< Returns true if the local player is allowed to leave.

	// Bandwidth metrics
	Real getIncomingBytesPerSecond();
	Real getIncomingPacketsPerSecond();
	Real getOutgoingBytesPerSecond();
	Real getOutgoingPacketsPerSecond();
	Real getUnknownBytesPerSecond();
	Real getUnknownPacketsPerSecond();
	UnsignedInt getPacketArrivalCushion();

	UnsignedInt getMinimumCushion();

	void flushConnections();

	void processChat(NetChatCommandMsg *msg); // this actually needs to be public because it is frame-synchronized

	void updateLoadProgress( Int progress );
	void loadProgressComplete();
	void sendTimeOutGameStart();

	Bool isPacketRouter();

	Bool isPlayerConnected( Int playerID );

	void notifyOthersOfCurrentFrame(Int frame);
	void sendFrameDataToPlayer(UnsignedInt playerID, UnsignedInt startingFrame);
	void sendSingleFrameToPlayer(UnsignedInt playerID, UnsignedInt frame);
	void notifyOthersOfNewFrame(UnsignedInt frame);

	UnsignedInt getNextPacketRouterSlot(UnsignedInt playerID); ///< returns the packet router player that comes after the given player.
	Int getCurrentSenderSlot() const { return m_currentSenderSlot; }

	Int getAverageFPS();
	Int getSlotAverageFPS(Int slot);
	Real getSlotLatency(Int slot) const { return slot >= 0 && slot < MAX_SLOTS ? m_latencyAverages[slot] : 0.0f; }	///< seconds, 0 = not known here (only the packet router hears it)

#if defined(RTS_DEBUG)
	void debugPrintConnectionCommands();
#endif

	// For disconnect blame assignment
	UnsignedInt getPingFrame();
	Int getPingsSent();
	Int getPingsReceived();

private:
	void doRelay();
	void doKeepAlive();
	void sendRemoteCommand(NetCommandRef *msg);
	void ackCommand(NetCommandRef *ref, UnsignedInt localSlot);

	Bool processNetCommand(NetCommandRef *ref);
	void processAckStage1(NetCommandMsg *msg);
	void processAckStage2(NetCommandMsg *msg);
	void processAck(NetCommandMsg *msg);
	void processFrameInfo(NetFrameCommandMsg *msg);
	void processRunAheadMetrics(NetRunAheadMetricsCommandMsg *msg);
	Int limitFastFrameRate(Int fps, Int frameRate, Real delay) const;	///< only for a match that is faster than normal
	void processDisconnectChat(NetDisconnectChatCommandMsg *msg);
	void processProgress( NetProgressCommandMsg *msg );
	void processLoadComplete( NetCommandMsg *msg );
	void processTimeOutGameStart( NetCommandMsg *msg );
	void processWrapper(NetCommandRef *ref);
	void processFrameResendRequest(NetFrameResendRequestCommandMsg *msg);

	void processFile(NetFileCommandMsg *ref);
	void processFileAnnounce(NetFileAnnounceCommandMsg *ref);
	void sendFileProgress(UnsignedShort fileID, Int progress);
	void processFileProgress(NetFileProgressCommandMsg *ref);

	//	void doPerFrameMetrics(UnsignedInt frame);
	void getMinimumFps(Int &minFps, Int &minFpsPlayer);			///< Returns the smallest FPS in the m_fpsAverages list.
	Real getMaximumLatency(); ///< Returns the average of the two highest average latencies between players.

	void requestFrameDataResend(Int playerID, UnsignedInt frame); ///< request of this player that he send the specified frame's data.
	Int getSlotOfAddress(UnsignedInt addr, UnsignedShort port);

	// The connections are set up like the slot list. The connection corresponding to the local
	// player's position in the slot list will be null.  Connections corresponding to slots that
	// do not have a player will also be null.
	Connection *m_connections[MAX_SLOTS];

	Transport *m_transport;
	UnsignedInt m_localSlot;
	UnsignedInt m_packetRouterSlot;
	UnsignedInt m_packetRouterFallback[MAX_SLOTS];
	UnsignedInt m_localAddr;
	UnsignedInt m_localPort;
	User* m_localUser;

	DisconnectManager *m_disconnectManager;						///< Controls the disconnect dialog.

	FrameDataManager *m_frameData[MAX_SLOTS];

	NetCommandList *m_pendingCommands;
	NetCommandList *m_relayedCommands;
	Int m_currentSenderSlot;

	FrameMetrics m_frameMetrics;

	NetCommandWrapperList *m_netCommandWrapperList;

	// These variables are used to keep track of the other players' average fps and latency.
	// yup.
	Real m_latencyAverages[MAX_SLOTS];
	Int  m_fpsAverages[MAX_SLOTS];
	Int  m_minFpsPlayer;
	Int  m_minFps;
	UnsignedInt m_smallestPacketArrivalCushion;
	Bool m_didSelfSlug;

	// -----------------------------------------------------------------------------
	FileCommandMap s_fileCommandMap;
	FileMaskMap s_fileRecipientMaskMap;
	FileProgressMap s_fileProgressMap[MAX_SLOTS];

	UnsignedInt getMatchFrame() const;					///< The logic frame of the match, also while a save is being loaded.
	UnsignedInt m_resyncFrame;									///< The frame of the match during a resync, else 0.
	UnsignedInt m_farAheadDrops[MAX_SLOTS];	///< Synchronized commands of this player dropped for being too far ahead.

public:
	// ----- TheSuperHackers @feature DarBaala 26/12/2026 Return of a removed player into the match -----
	enum { MATCH_TOKEN_SIZE = 8 };
	enum ReturnControlType { RETURN_CONTROL_TOKEN = 1, RETURN_CONTROL_TOKEN_ACK, RETURN_CONTROL_REQUEST, RETURN_CONTROL_REPLY, RETURN_CONTROL_READY };
	Bool isMatchTokenOf(Int slot, const UnsignedByte *token) const;	///< the token this player sent at the start of the match
	const UnsignedByte *getLocalMatchToken() const;	///< null if this match has none (no random source)
	Bool sendReturnControl(Int slot, UnsignedByte type, const void *payload, Int payloadLength);	///< to the address of that slot
	enum ReturnResult
	{
		RETURN_RESULT_ACCEPTED = 1,		///< the match holds at returnFrame, the save comes
		RETURN_RESULT_UNDER_WAY = 2,	///< the return command is out, wait
		RETURN_RESULT_TOKEN = 10,		///< refused: wrong token
		RETURN_RESULT_NAME = 11,			///< refused: wrong name
		RETURN_RESULT_STILL_IN = 12,	///< refused: the player was not removed (yet)
		RETURN_RESULT_BUSY = 13,			///< refused: another return or a resync is under way
		RETURN_RESULT_GONE = 14,			///< refused: the units of the player are gone
		RETURN_RESULT_TOO_MANY = 15		///< refused: this player came back too often
	};
#pragma pack(push, 1)
	struct ReturnRequestPayload
	{
		UnsignedByte token[MATCH_TOKEN_SIZE];
		UnsignedInt frame;				///< where the lost computer stands
		WideChar name[16];				///< its player name, cut, zero-terminated
		UnsignedByte restarted;			///< 1: the game was closed and started again from its return file
		UnsignedByte reserved[3];
	};
	struct ReturnReplyPayload
	{
		UnsignedByte result;
		UnsignedByte routerSlot;
		UnsignedByte connectedMask;		///< the players in the match, with the router and the returning one
		UnsignedByte reserved;
		UnsignedInt returnFrame;
		UnsignedInt resyncCount;
		Int runAhead;
		Int frameRate;
		UnsignedByte fallback[MAX_SLOTS];	///< packet router fallback plan, 0xff = none
		UnsignedInt absentSince[MAX_SLOTS];
		UnsignedByte returnCount[MAX_SLOTS];
	};
#pragma pack(pop)
	Bool takeReturnRequest(Int *slot, ReturnRequestPayload *request);	///< the latest request that came in (packet router)
	Bool takeReturnReply(Int *from, ReturnReplyPayload *reply);	///< the latest reply that came in (lost computer)
	Bool takeReturnReady(Int slot, UnsignedInt returnFrame);	///< the returning computer is ready for the save of this return
	Bool isLocalLost() const;						///< this computer is lost and waits for Reconnect
	void readdPlayer(Int slot);						///< a removed player comes back: its connection and frame data again
	void prepareReturn(UnsignedByte connectedMask, const UnsignedByte *fallback, Int routerSlot);	///< on the returning computer
	void finishReturn();								///< on the returning computer, after the save was loaded
	void startReturnCatchUp(Int slot, UnsignedInt fromFrame, UnsignedInt localLastTick);	///< packet router: frames from fromFrame to the returning player
	Bool isFileAnnounced(const AsciiString &path) const;
	void getPacketRouterFallback(UnsignedByte *fallback) const;
	void removeFailedReturn(Int slot);				///< packet router: the returning player did not load, it is removed again
	Bool expireGoneCopy(Int slot);					///< the old copy of the slot was closed, see DisconnectManager
	void enterLostStateNow();						///< a copy started from the return file is lost from the start
	void setQuiet(Bool quiet);						///< only control messages go out, see Transport::setQuiet
	void leaveMatch(const char *why, const UnicodeString &text);	///< this computer leaves the match, with the text for the player
protected:
	void createPlayerLink(Int slot);				///< connection and frame data of a remote player from its game slot
	void updateReturnControl();					///< token exchange, received control messages
	void processReturnControl(const UnsignedByte *data, Int len, UnsignedInt addr, UnsignedShort port);
	UnsignedByte m_matchToken[MAX_SLOTS][MATCH_TOKEN_SIZE];	///< never in a log or a replay
	Bool m_matchTokenKnown[MAX_SLOTS];
	UnsignedByte m_matchTokenAcked;				///< the players that confirmed our token
	UnsignedInt m_matchTokenStart;				///< when the exchange began (first frame of the match), 0 = not yet
	UnsignedInt m_matchTokenLastSend;
	Bool m_returnRequestValid;
	Int m_returnRequestSlot;
	ReturnRequestPayload m_returnRequest;
	Bool m_returnReplyValid;
	Int m_returnReplyFrom;
	ReturnReplyPayload m_returnReply;
	UnsignedInt m_returnReadyFrame[MAX_SLOTS];		///< the frame of the return each computer said it is ready for
	Int m_catchUpSlot;								///< the frames of the others go to this returning player too, -1 = none
	UnsignedInt m_catchUpFrom;
	UnsignedShort m_lastIdOf[MAX_SLOTS];		///< The command id last received from this player (for the ids of resent frame infos).
	UnsignedShort m_resendIdStep;
	UnsignedInt m_lastPacketTime[MAX_SLOTS];		///< When a packet of this player came in.
	UnsignedInt m_busyNoteTime[MAX_SLOTS];		///< When the last busy note of this player came in, 0 = none.
	void updateNetworkThread(Bool isInGame);		///< tells the network thread that this thread runs, takes its arrival times

	// TheSuperHackers @feature Repeated commands are relayed once: per sender and original player the last command IDs seen.
	struct RelaySeen
	{
		UnsignedShort id;
		UnsignedByte relay;
		UnsignedByte valid;
	};
	enum { RELAY_SEEN_SIZE = 256 };
	RelaySeen m_relaySeen[MAX_SLOTS][MAX_SLOTS][RELAY_SEEN_SIZE];
	UnsignedInt m_relaysSkipped;
	Bool isRepeatedRelay(NetCommandRef *cmd);
	void addToLocalFrameData(NetCommandRef *msg);	///< the local part of sendRemoteCommand, for a repeated copy
	void printNetStats(Bool atEnd);
	time_t m_lastNetStatsTime;
	time_t m_runAheadLowSince;		///< since when the computed run-ahead is lower than the present one
	Int m_sentRunAhead;				///< the run-ahead this computer sent last as packet router, 0 before the first
	Int m_sentFrameRate;			///< the frame rate sent with it, only kept in a match that is faster than normal
	// -----------------------------------------------------------------------------
};
