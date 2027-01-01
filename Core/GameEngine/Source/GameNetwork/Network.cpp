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

// FILE: Network.cpp ////////////////////////////////////////////////////
// Implementation of Network singleton
// Author: Matthew D. Campbell, July 2001
///////////////////////////////////////////////////////////////////////////////

// SYSTEM INCLUDES ////////////////////////////////////////////////////////////

// USER INCLUDES //////////////////////////////////////////////////////////////
#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "Common/GameChoice.h"
#include "Common/GameEngine.h"
#include "Common/MessageStream.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "GameNetwork/NetworkInterface.h"
#include "GameNetwork/udp.h"
#include "GameNetwork/Transport.h"
#include "WWLib/strtok_r.h"
#include "GameClient/Shell.h"
#include "Common/CRCDebug.h"
#include "GameLogic/GameLogic.h"

#include "Common/RandomValue.h"


#include "GameLogic/ScriptActions.h"
#include "GameLogic/ScriptEngine.h"
#include "Common/Recorder.h"
#include "GameClient/MessageBox.h"
#include "Common/crc.h"
#include "Common/FramePacer.h"
#include "Common/FrameShots.h"
#include "Common/GameState.h"
#include "Common/GameUtility.h"
#include "Compression.h"
#include "GameClient/Display.h"
#include "GameClient/BattleEnd.h"
#include "GameClient/Drawable.h"
#include "GameClient/GameText.h"
#include "GameClient/InGameUI.h"
#include "GameClient/MenuText.h"
#include "GameClient/View.h"
#include "GameLogic/Object.h"
#include "GameLogic/SpotRepair.h"
#include "GameNetwork/GameInfo.h"
#include "GameNetwork/DisconnectManager.h"
#include "GameNetwork/InternetState.h"
#include "GameNetwork/networkutil.h"
#include "GameClient/DisconnectMenu.h"
#include "GameNetwork/Connection.h"
#include "GameNetwork/MatchReturn.h"
#include "Common/MatchLog.h"


#if defined(DEBUG_CRC) && !RETAIL_COMPATIBLE_NETWORKING
Int NET_CRC_INTERVAL = 1;
#else
Int NET_CRC_INTERVAL = 100;
#endif

// DEFINES ////////////////////////////////////////////////////////////////////

#define RESEND_INTERVAL 1

// PRIVATE TYPES //////////////////////////////////////////////////////////////

/**
 * Connection message - encapsulating info kept by the connection layer about each
 * packet.  These structs make up the in/out buffers at the connection layer.
 */
#pragma pack(push, 1)
struct ConnectionMessage
{
	Int id;
	NetMessageFlags flags;
	UnsignedByte data[MAX_NETWORK_MESSAGE_LEN];
	time_t lastSendTime;
	Int retries;
	Int length;
};
#pragma pack(pop)

static const int CmdMsgLen = 6; //< Minimum size of a command packet (Int + Unsigned Short)

// PRIVATE DATA ///////////////////////////////////////////////////////////////



// PUBLIC DATA ////////////////////////////////////////////////////////////////

/// The Network singleton instance
NetworkInterface *TheNetwork = nullptr;

// PRIVATE PROTOTYPES /////////////////////////////////////////////////////////

/**
 * The Network class is used to instantiate a singleton which
 * implements the interface to all Network operations such as message stream processing and network communications.
 */
class Network : public NetworkInterface
{
public:
	//---------------------------------------------------------------------------------------
	// Setup / Teardown functions
	Network();
	virtual ~Network() override;
	virtual void init() override;																				///< Initialize or re-initialize the instance
	virtual void reset() override;																				///< Reinitialize the network
	virtual void update() override;																			///< Process command list
	virtual void liteupdate() override;																	///< Do a lightweight update to send packets and pass messages.
	Bool deinit();																			///< Shutdown connections, release memory

	virtual void setLocalAddress(UnsignedInt ip, UnsignedInt port) override;
	virtual UnsignedInt getRunAhead() override { return m_runAhead; }
	virtual UnsignedInt getFrameRate() override { return m_frameRate; }
	virtual Int getGameSpeed() const override { return m_gameSpeed; }
	virtual UnsignedInt getPacketArrivalCushion() override;								///< Returns the smallest packet arrival cushion since this was last called.
	virtual Bool isFrameDataReady() override;
	virtual Bool isStalling() override;
	virtual void parseUserList( const GameInfo *game ) override;
	virtual void startGame() override;																			///< Sets the network game frame counter to -1

	virtual void sendChat(UnicodeString text, Int playerMask) override;
	virtual void sendDisconnectChat(UnicodeString text) override;

	virtual void sendFile(AsciiString path, UnsignedByte playerMask, UnsignedShort commandID) override;
	virtual UnsignedShort sendFileAnnounce(AsciiString path, UnsignedByte playerMask) override;
	virtual Int getFileTransferProgress(Int playerID, AsciiString path) override;
	virtual Bool sendFileProgress(AsciiString path, Int progress) override { return m_conMgr->sendFileProgress(path, progress); }
	virtual void setFileTransferMode(Bool on) override { m_conMgr->setFileTransferMode(on); }
	virtual void dropFileChunks() override { m_conMgr->dropFileChunks(); }
	virtual Bool areAllQueuesEmpty() override;

	virtual void quitGame() override;
	virtual void selfDestructPlayer(Int index) override;


	virtual void voteForPlayerDisconnect(Int slot) override;
	virtual Bool isPacketRouter() override;

	// Bandwidth metrics
	virtual Real getIncomingBytesPerSecond() override;
	virtual Real getIncomingPacketsPerSecond() override;
	virtual Real getOutgoingBytesPerSecond() override;
	virtual Real getOutgoingPacketsPerSecond() override;
	virtual Real getUnknownBytesPerSecond() override;
	virtual Real getUnknownPacketsPerSecond() override;

	// Multiplayer Load Progress Functions
	virtual void updateLoadProgress( Int percent ) override;
	virtual void loadProgressComplete() override;
	virtual void sendTimeOutGameStart() override;

#if defined(RTS_DEBUG)
	// Disconnect screen testing
	virtual void toggleNetworkOn() override;
#endif

	// Exposing some info contained in the Connection Manager
	virtual UnsignedInt getLocalPlayerID() override;
	virtual UnicodeString getPlayerName(Int playerNum) override;
	virtual Int getNumPlayers() override;

	virtual Int getAverageFPS() override { return m_conMgr->getAverageFPS(); }
	virtual Int getSlotAverageFPS(Int slot) override;

	virtual void attachTransport(Transport *transport) override;
	virtual void initTransport() override;

	virtual void setSawCRCMismatch() override;
	virtual Bool sawCRCMismatch() override { return m_sawCRCMismatch; }
	virtual Bool isResyncRequested() const override { return m_resyncRequested || m_returnRequested; }
	virtual Bool isReturnLoadRequested() const override { return m_returnLoadRequested; }
	virtual Bool isStartingAsReturner() const override { return m_startAsReturner; }
	virtual Bool isResyncing() const override { return m_isResyncing; }
	virtual Bool isChecksumOfReturnerMissing() const override;
	virtual void describeLinks(char *text, Int size) const override
	{
		if (m_conMgr != nullptr)
			m_conMgr->describeLinks(text, size);
		else if (size > 0)
			text[0] = '\0';
	}
	virtual Bool performResync() override;
	Bool performResyncSteps();
	virtual Bool isPlayerConnected( Int playerID ) override;

	virtual void notifyOthersOfCurrentFrame() override;														///< Tells all the other players what frame we are on.
	virtual void notifyOthersOfNewFrame(UnsignedInt frame) override;								///< Tells all the other players that we are on a new frame.

	virtual Int  getExecutionFrame() override;																			///< Returns the next valid frame for simultaneous command execution.

	// For disconnect blame assignment
	virtual UnsignedInt getPingFrame() override;
	virtual Int getPingsSent() override;
	virtual Int getPingsReceived() override;

protected:
	void GetCommandsFromCommandList();														///< Remove commands from TheCommandList and put them on the Network command list.
	void SendCommandsToConnectionManager();												///< Send the new commands to the ConnectionManager
	Bool AllCommandsReady(UnsignedInt frame);											///< Do we have all the commands for the given frame?
	void RelayCommandsToCommandList(UnsignedInt frame);						///< Put the commands for the given frame onto TheCommandList.
	static Bool isMessageTypeWithinNetworkRange(GameMessage::Type type);
	Bool processCommand(GameMessage *msg);												///< Whatever needs to be done as a result of this command, do it now.
	void processFrameSynchronizedNetCommand(NetCommandRef *msg);	///< If there is a network command that needs to be executed at the same frame number on all clients, it happens here.
	void processRunAheadCommand(NetRunAheadCommandMsg *msg);			///< Do what needs to be done when we get a new run ahead command.
	void processDestroyPlayerCommand(NetDestroyPlayerCommandMsg *msg);	///< Do what needs to be done when we need to destroy a player.
	void endOfGameCheck();																				///< Checks to see if its ok to leave this game.  If it is, send the apropriate command to the game logic.
	Bool timeForNewFrame();

	Bool requestResync();
	Bool serviceResync();
	Bool sendResyncFile(const AsciiString &path);
	Bool receiveResyncFile(const AsciiString &path, UnsignedInt silenceTimeout);
	Bool unpackResyncFile(const AsciiString &path);
	Bool loadResyncSave();
	void deleteResyncFiles();
	enum SpotResult { SPOT_DONE, SPOT_FULL, SPOT_FAILED };
	SpotResult performSpotRepair(Bool isHost);
	Bool collectSpotTables(std::vector<SpotRepair::Bytes> &tables);
	void endMatchByCRCMismatch();

	ConnectionManager *m_conMgr;																	///< The connection manager object

	UnsignedInt m_lastFrame;																			///< The last game logic frame that was processed.

	NetLocalStatus m_localStatus;															///< My local status as a player in this game.

	Int m_runAhead;																						///< The current run ahead of the game.
	Int m_frameRate;
	Int m_gameSpeed;																					///< The highest frame rate of this match, chosen by the host.
	Int m_lastExecutionFrame;																	///< The highest frame number that a command could have been executed on.
	Int m_lastFrameCompleted;
	Bool m_didSelfSlug;
	__int64 m_perfCountFreq;														///< The frequency of the performance counter.

	__int64 m_nextFrameTime;														///< When did we execute the last frame?  For slugging the GameLogic...

	Bool m_frameDataReady;																		///< Is the frame data for the next frame ready to be executed by TheGameLogic?
	Bool m_isStalling;
	// TheSuperHackers @info DarBaala 26/12/2026 Short waits: the next frame was due, but commands of others were missing. The match
	// log gets their number once a minute; a wait of over 5 s has its own line.
	void countWaits(Bool ready);
	Bool m_isWaiting;
	Int m_waitCount;
	Int m_waitTotal;		///< ms
	Int m_waitLongest;	///< ms
	UnsignedInt m_waitReportTime;
	// TheSuperHackers @info DarBaala 01/01/2027 Whose commands were missing, by the number of the slot. For the log only.
	void noteMissing();
	void logLongWait(Int waited);
	Int m_slotWait[MAX_SLOTS];					///< ms, the wait that runs now
	Int m_slotSilence[MAX_SLOTS];				///< ms without a packet in this wait, direct links only
	Int m_slotWaitCount[MAX_SLOTS];			///< these three: since the last report
	Int m_slotWaitTotal[MAX_SLOTS];			///< ms
	Int m_slotWaitLongest[MAX_SLOTS];		///< ms
	UnsignedInt m_waitMissing;					///< slots without their commands at the last look
	UnsignedInt m_waitBusy;							///< slots that sent a busy note in this wait
	Int m_longWaitLines;								///< since the last report
	UnsignedInt m_updateTime;
	UnsignedInt m_ownPauseTime;					///< when this computer itself did not come round for a while
	Int m_ownPause;											///< ms

	// CRC info
	Bool m_checkCRCsThisFrame;
	Bool m_sawCRCMismatch;
	Bool m_resyncRequested;
	Bool m_isResyncing;
	Bool m_resyncGameLost;						///< The old match was given up and the save did not load.
	Bool m_resyncHostLost;						///< The packet router was lost before its save arrived, the match goes on as it is.
	Bool m_resyncAbandoned;						///< The repair hit its limit or the player left it: this computer leaves the match.
	Bool m_resyncDrawAllowed;					///< The picture may be drawn while waiting (not once the save of the host is loading).
	UnsignedInt m_resyncStartTime;
	UnsignedInt m_resyncLastDraw;
	UnsignedInt m_resyncLastNotice;
	UnsignedInt m_resyncLastText;
	Bool m_resyncStrip;								///< The waiting strip is shown for the repair and hidden again after it.
	Int m_resyncReturnSlot;						///< Who comes back into the match in this hold, -1: a repair, -2: this computer.
	void updateResyncStrip(UnsignedInt now, UnsignedInt waited);
	void leaveAfterResync();
	Bool writeResyncFile(const AsciiString &path);

	// TheSuperHackers @feature DarBaala 26/12/2026 Return of a removed player into the match
	void startReturn();								///< the lost computer asks the others to take it back into the match
	void updateReturn();								///< asking (lost computer), requests (packet router)
	void handleReturnRequest(Int slot, const ConnectionManager::ReturnRequestPayload &request);
	void sendReturnReply(Int slot, UnsignedByte result);
	void sendReturnCommand(Int slot);
	void processReturnCommand(Int slot);
	Bool performReturn();							///< every computer but the returning one, at the frame of the return
	Bool performReturnAsReturner();				///< the returning computer
	Bool waitForOthersAtProgress(const AsciiString &path, Int progress, Int exceptSlot, UnsignedInt limitTime);
	void decideAbsentPlayers(UnsignedInt frame);	///< THE decision about the units of absent players, every computer, same frame
	void destroyPlayerOfSlot(Int slot);
	UnsignedInt m_absentSince[MAX_SLOTS];			///< frame since when the player is absent (removed, its units wait), 0 = not
	UnsignedByte m_returnCount[MAX_SLOTS];		///< returns of this player in this match
	Bool m_returnRequested;							///< a return was executed in this frame: performReturn after the logic update
	Int m_returnSlot;
	UnsignedInt m_returnSlotAbsentSince;				///< m_absentSince of the returning slot before the return, for a return that is void
	Int m_returnPendingSlot;						///< packet router: the return command is out, not yet executed; -1 = none
	UnsignedInt m_returnPendingTime;
	UnsignedByte m_returnLastAnswer;		///< lost computer: the last answer of the present try, 0 if none
	Bool m_returnAsking;								///< lost computer: Reconnect was pressed, requests go out
	UnsignedInt m_returnAskStart;
	UnsignedInt m_returnLastAsk;
	UnsignedInt m_returnAskLimit;
	UnsignedByte m_returnLastRefusal;
	Bool m_returnLoadRequested;					///< lost computer: accepted, the save comes
	Bool m_startAsReturner;							///< started from the return file: lost from the start, asks by itself
	UnsignedInt m_returnStartAsk;					///< when it asked first
	UnsignedInt m_returnAskEnd;						///< when the last try ended without the match
	Bool m_keepReturnFile;							///< the match may still take this computer back later
	void updateStartAsReturner();
	void updateLostReturn();
	void endReturnForGood(const char *why);
	Int m_returnRouter;
	ConnectionManager::ReturnReplyPayload m_returnReply;
	Int m_resyncBytes;
	UnsignedInt m_resyncCount;				///< Number of resyncs in this match.
	UnsignedInt m_resyncFailures;			///< Number of mismatches in a row that came right after a resync.
	UnsignedInt m_lastResyncFrame;
	UnsignedInt m_lastReturnFrame;		///< The last time that a lost player came back.
	Bool m_spotRepairAllowed;				///< The next mismatch is repaired with a spot repair first.
	Bool m_lastRepairWasSpot;
	Bool m_lastRepairSkipped;				///< The last spot repair stopped because the host was lost, the next mismatch tries a spot repair again.
	UnsignedInt m_spotRepairCount;
	std::vector<UnsignedInt> m_CRC[MAX_SLOTS];
	std::list<Int> m_playersToDisconnect;
	GameWindow *m_messageWindow;

#if defined(RTS_DEBUG)
	Bool m_networkOn;
#endif
};

UnsignedInt Network::getPingFrame()
{
	return (m_conMgr)?m_conMgr->getPingFrame():0;
}

Int Network::getPingsSent()
{
	return (m_conMgr)?m_conMgr->getPingsSent():0;
}

Int Network::getPingsReceived()
{
	return (m_conMgr)?m_conMgr->getPingsReceived():0;
}

Bool Network::isPlayerConnected( Int playerID ) {
	if (playerID == getLocalPlayerID()) {
		return m_localStatus == NETLOCALSTATUS_INGAME || m_localStatus == NETLOCALSTATUS_LEAVING;
	}
	return m_conMgr->isPlayerConnected(playerID);
}


// PRIVATE FUNCTIONS //////////////////////////////////////////////////////////

///////////////////////////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS ///////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////

/**
 * This creates a network object and returns it.
 */
NetworkInterface *NetworkInterface::createNetwork()
{
	return NEW Network;
}

////////////////////////////////////////////////////////////////////////////////

/**
 * The constructor.
 */
Network::Network()
{
	m_checkCRCsThisFrame = FALSE;
	m_didSelfSlug = FALSE;
	m_frameDataReady = FALSE;
	m_isStalling = FALSE;
	m_sawCRCMismatch = FALSE;
	m_resyncRequested = FALSE;
	m_isResyncing = FALSE;
	m_resyncGameLost = FALSE;
	m_resyncHostLost = FALSE;
	m_resyncAbandoned = FALSE;
	m_resyncDrawAllowed = FALSE;
	m_resyncStartTime = 0;
	m_resyncLastDraw = 0;
	m_resyncLastNotice = 0;
	m_resyncLastText = 0;
	m_resyncStrip = FALSE;
	m_resyncReturnSlot = -1;
	m_resyncBytes = 0;
	m_resyncCount = 0;
	m_resyncFailures = 0;
	m_lastResyncFrame = 0;
	m_lastReturnFrame = 0;
	m_spotRepairAllowed = TRUE;
	m_lastRepairWasSpot = FALSE;
	m_lastRepairSkipped = FALSE;
	m_spotRepairCount = 0;
	m_conMgr = nullptr;
	m_messageWindow = nullptr;

#if defined(RTS_DEBUG)
	m_networkOn = TRUE;
#endif
}

/**
 * The destructor.
 */
Network::~Network()
{
	deinit();
	InternetState::stop();
	// TheSuperHackers @feature DarBaala 26/12/2026 The match is over for this computer: its return file goes, unless the match may
	// still take it back (a copy started from the file that found nobody yet). A killed game never gets here.
	if (!m_keepReturnFile)
		MatchReturn::forget();
	MatchReturn::stopStarting();
}

/**
 * This basically releases all the memory.
 */
Bool Network::deinit()
{
	if (m_conMgr)
	{
		m_conMgr->destroyGameMessages();
		delete m_conMgr;
		m_conMgr = nullptr;
	}
	if (m_messageWindow) {
		TheWindowManager->winDestroy(m_messageWindow);
		m_messageWindow = nullptr;
	}

	return true;
}

/**
 * Takes the network back to the initial state.
 */
void Network::reset() {
	init();
}

/**
 * Initializes all the network subsystems.
 */
void Network::init()
{
	if (!deinit())
	{
		DEBUG_LOG(("Could not deinit network prior to init!"));
		return;
	}
	InternetState::start();

	m_conMgr = NEW ConnectionManager;
	m_conMgr->init();

	m_isWaiting = FALSE;
	m_waitCount = 0;
	m_waitTotal = 0;
	m_waitLongest = 0;
	m_waitReportTime = 0;
	for (Int i = 0; i < MAX_SLOTS; ++i)
		m_slotWait[i] = m_slotSilence[i] = m_slotWaitCount[i] = m_slotWaitTotal[i] = m_slotWaitLongest[i] = 0;
	m_waitMissing = m_waitBusy = 0;
	m_longWaitLines = 0;
	m_updateTime = m_ownPauseTime = 0;
	m_ownPause = 0;
	m_lastFrame = 0;
	m_runAhead = min(max(30, MIN_RUNAHEAD), MAX_FRAMES_AHEAD/2); ///< @todo: don't hard-code the run-ahead.
	m_frameRate = 30;	// every match starts at the normal speed, a chosen speed comes with the first seconds
	m_gameSpeed = GameInfo::GAME_SPEED_NORMAL;
	m_lastExecutionFrame = m_runAhead - 1; // subtract 1 since we're starting on frame 0
	m_lastFrameCompleted = m_runAhead - 1; // subtract 1 since we're starting on frame 0
	m_frameDataReady = FALSE;
	m_isStalling = FALSE;
	m_didSelfSlug = FALSE;

	m_localStatus = NETLOCALSTATUS_PREGAME;

	QueryPerformanceFrequency((LARGE_INTEGER *)&m_perfCountFreq);
	m_nextFrameTime = 0;
	m_sawCRCMismatch = FALSE;
	m_checkCRCsThisFrame = FALSE;

	deleteResyncFiles();	// of an earlier match that was not closed normally
	m_resyncRequested = FALSE;
	m_isResyncing = FALSE;
	m_resyncCount = 0;
	m_resyncFailures = 0;
	m_lastResyncFrame = 0;
	m_lastReturnFrame = 0;
	m_spotRepairAllowed = TRUE;
	m_lastRepairWasSpot = FALSE;
	m_lastRepairSkipped = FALSE;
	m_spotRepairCount = 0;
	memset(m_absentSince, 0, sizeof(m_absentSince));
	memset(m_returnCount, 0, sizeof(m_returnCount));
	m_returnRequested = FALSE;
	m_returnSlot = -1;
	m_returnSlotAbsentSince = 0;
	m_returnPendingSlot = -1;
	m_returnPendingTime = 0;
	m_returnLastAnswer = 0;
	m_returnAsking = FALSE;
	m_returnAskStart = 0;
	m_returnLastAsk = 0;
	m_returnAskLimit = 0;
	m_returnLastRefusal = 0;
	m_returnLoadRequested = FALSE;
	m_startAsReturner = MatchReturn::isStarting();
	m_returnStartAsk = 0;
	m_returnAskEnd = 0;
	m_keepReturnFile = FALSE;
	m_returnRouter = -1;
	memset(&m_returnReply, 0, sizeof(m_returnReply));

	DEBUG_LOG(("Network timing values:"));
	DEBUG_LOG(("NetworkFPSHistoryLength: %d", TheGlobalData->m_networkFPSHistoryLength));
	DEBUG_LOG(("NetworkLatencyHistoryLength: %d", TheGlobalData->m_networkLatencyHistoryLength));
	DEBUG_LOG(("NetworkRunAheadMetricsTime: %d", TheGlobalData->m_networkRunAheadMetricsTime));
	DEBUG_LOG(("NetworkCushionHistoryLength: %d", TheGlobalData->m_networkCushionHistoryLength));
	DEBUG_LOG(("NetworkRunAheadSlack: %d", TheGlobalData->m_networkRunAheadSlack));
	DEBUG_LOG(("NetworkKeepAliveDelay: %d", TheGlobalData->m_networkKeepAliveDelay));
	DEBUG_LOG(("NetworkDisconnectTime: %d", TheGlobalData->m_networkDisconnectTime));
	DEBUG_LOG(("NetworkPlayerTimeoutTime: %d", TheGlobalData->m_networkPlayerTimeoutTime));
	DEBUG_LOG(("NetworkDisconnectScreenNotifyTime: %d", TheGlobalData->m_networkDisconnectScreenNotifyTime));
	DEBUG_LOG(("Other network stuff:"));
	DEBUG_LOG(("FRAME_DATA_LENGTH = %d", FRAME_DATA_LENGTH));
	DEBUG_LOG(("FRAMES_TO_KEEP = %d", FRAMES_TO_KEEP));


#if defined(RTS_DEBUG)
	m_networkOn = TRUE;
#endif
}


////////////////////////////////////////////////////////////////////////////////
// TheSuperHackers @feature Resync. All players find a mismatch in the same logic update, because it is found with commands that
// every player executes on the same frame. The match then pauses for everyone: the packet router saves it and sends the save,
// everyone loads it, the packet router too, and the match goes on from the same frame when everyone is ready. The commands
// for the following frames are kept by the connection manager, so no order is lost.
////////////////////////////////////////////////////////////////////////////////

namespace
{
	enum
	{
		RESYNC_MAGIC = 0x3153524E,							// "NRS1"
		RESYNC_MAX_FAILURES = 3,								// this many mismatches right after a resync end the match the old way
		RESYNC_FILE_RECEIVED = 100,							// file progress values
		RESYNC_LOADED = 200,
		RESYNC_FILE_TIMEOUT = 60 * 1000,
		RESYNC_TRANSFER_LIMIT = 75 * 1000,			// a transfer that still makes progress may go on up to this, counted from the start of the resync
		RESYNC_STUCK_TIME = 10 * 1000,					// no chunk acknowledged for this long: no progress
		RESYNC_LOAD_TIMEOUT = 180 * 1000,
		RESYNC_HARD_LIMIT = 90 * 1000,					// a whole repair or resync never holds the match longer; this computer leaves then
		RESYNC_LOAD_RESERVE = 12 * 1000,				// kept for unpacking and loading the save after a transfer: 0.25 s measured, a slow PC late in a match perhaps 10 s
		RESYNC_NOTICE_TIME = 5 * 1000,
		RESYNC_DRAW_TIME = 100,
		RESYNC_STRIP_TIME = 2 * 1000,					// most repairs are over before: no strip for them
		RESYNC_SILENCE_TIMEOUT = 45 * 1000,			// a computer sends nothing for a while when it loads the map
		SPOT_LOAD_FAILED = 300,									// file progress of a computer whose spot repair did not work
		SPOT_SILENCE_TIMEOUT = 30 * 1000,				// nobody loads a map in the spot repair; a computer that hangs for 20 s must still count
		RESYNC_MAX_SAVE_SIZE = 64 * 1024 * 1024,
		// the return of a removed player
		RETURN_ASK_GAP = 1000,									// the lost computer asks once a second
		RETURN_ASK_TIME = 20 * 1000,						// without an answer it stops asking after this
		RETURN_UNDER_WAY_TIME = 45 * 1000,			// once the return command is out, it waits this long for the save
		RETURN_PENDING_TIME = 30 * 1000,				// packet router: a return command that was not executed by then is forgotten
		RETURN_READY_TIME = 15 * 1000,					// the returning computer confirms the reply within this time
		RETURN_HOLD_LIMIT = 78 * 1000,					// the others never hold longer for a return, below RESYNC_HARD_LIMIT
		RETURN_TRANSFER_LIMIT = RETURN_HOLD_LIMIT - RESYNC_LOAD_RESERVE,	// a save that still makes progress may take this long, counted from the start of the hold
		RETURN_STUCK_TIME = 15 * 1000,					// the returning computer acknowledged nothing (or the packet router sent nothing) for this long
		RETURN_MAX_PER_PLAYER = 10,
		RETURN_START_RETRY_GAP = 5 * 1000,			// started from the return file: the next try after this
		RETURN_START_LIMIT = 120 * 1000				// ... and the match is given up after this without being taken back
	};
	static_assert(RETURN_HOLD_LIMIT + 10 * 1000 < RESYNC_HARD_LIMIT, "a return must never make the others leave the match");
	static_assert(RESYNC_TRANSFER_LIMIT + RESYNC_LOAD_RESERVE <= RESYNC_HARD_LIMIT, "after the transfer there must be time to load");
	static_assert(RETURN_TRANSFER_LIMIT + RESYNC_LOAD_RESERVE <= RETURN_HOLD_LIMIT, "after the transfer of a return there must be time to load");

	struct ResyncFileHeader
	{
		UnsignedInt magic;
		Int gameSeed;
		UnsignedInt number;
		UnsignedInt frame;
		UnsignedInt compressedSize;
		UnsignedInt saveSize;
		UnsignedInt saveCRC;
	};

	const char *const RESYNC_SAVE_NAME = "resync.tmp";

	AsciiString getResyncFilePath(UnsignedInt number)
	{
		AsciiString name;
		name.format("resync_%u.rsy", number);
		// The transfer uses lower case paths.
		AsciiString path = TheGameState->getFilePathInSaveDirectory(name);
		path.toLower();
		return path;
	}

	// Spot repair: the table of a player, or the packet of the packet router with slot -1.
	AsciiString getSpotFilePath(UnsignedInt number, Int slot)
	{
		AsciiString name;
		if (slot < 0)
			name.format("spot_%u.rsp", number);
		else
			name.format("spot_%u_%d.rsp", number, slot);
		AsciiString path = TheGameState->getFilePathInSaveDirectory(name);
		path.toLower();
		return path;
	}

	Bool readWholeFile(const AsciiString &path, std::vector<UnsignedByte> &data)
	{
		data.clear();
		FILE *fp = fopen(path.str(), "rb");
		if (fp == nullptr)
			return FALSE;
		fseek(fp, 0, SEEK_END);
		const long size = ftell(fp);
		fseek(fp, 0, SEEK_SET);
		Bool ok = size > 0 && size <= RESYNC_MAX_SAVE_SIZE;
		if (ok)
		{
			data.resize(size);
			ok = fread(&data[0], 1, size, fp) == (size_t)size;
		}
		fclose(fp);
		return ok;
	}

	long fileSize(const AsciiString &path)
	{
		FILE *fp = fopen(path.str(), "rb");
		if (fp == nullptr)
			return 0;
		fseek(fp, 0, SEEK_END);
		const long size = ftell(fp);
		fclose(fp);
		return size;
	}

	Bool writeWholeFile(const AsciiString &path, const void *first, size_t firstSize, const void *second, size_t secondSize)
	{
		FILE *fp = fopen(path.str(), "wb");
		if (fp == nullptr)
			return FALSE;
		Bool ok = fwrite(first, 1, firstSize, fp) == firstSize;
		if (ok && secondSize > 0)
			ok = fwrite(second, 1, secondSize, fp) == secondSize;
		if (fclose(fp) != 0)
			ok = FALSE;
		return ok;
	}

	// TheSuperHackers @feature A short text log of the spot repairs in the user data folder, to find the causes of mismatches.
	// No window. It starts anew when it has grown big.
	void appendSpotLog(const AsciiString &text)
	{
		static Bool s_checkedSize = FALSE;
		AsciiString path;
		path.format("%sSpotRepair.log", GameChoice::getCommonUserDataDir());
		const char *mode = "a";
		if (!s_checkedSize)
		{
			s_checkedSize = TRUE;
			if (fileSize(path) > 1024 * 1024)
				mode = "w";
		}
		FILE *fp = fopen(path.str(), mode);
		if (fp == nullptr)
			return;
		SYSTEMTIME now;
		GetLocalTime(&now);
		fprintf(fp, "%04d-%02d-%02d %02d:%02d:%02d %s", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond, text.str());
		fclose(fp);
	}

	// The files of the spot repair are compressed; the shroud of a map is big but alike.
	Bool writeCompressedFile(const AsciiString &path, std::vector<UnsignedByte> &data)
	{
		const Int maxSize = CompressionManager::getMaxCompressedSize((Int)data.size(), COMPRESSION_ZLIB5);
		std::vector<UnsignedByte> compressed(maxSize);
		const Int size = CompressionManager::compressData(COMPRESSION_ZLIB5, &data[0], (Int)data.size(), &compressed[0], maxSize);
		return size > 0 && writeWholeFile(path, &compressed[0], size, nullptr, 0);
	}

	Bool readCompressedFile(const AsciiString &path, std::vector<UnsignedByte> &data)
	{
		std::vector<UnsignedByte> compressed;
		if (!readWholeFile(path, compressed) || !CompressionManager::isDataCompressed(&compressed[0], (Int)compressed.size()))
			return FALSE;
		// TheSuperHackers @security DarBaala 25/12/2026 Only zlib keeps to the size of the output buffer. The old EA decoders take
		// neither the output size nor the input size and write past the buffer. These files are always written with zlib.
		const CompressionType type = CompressionManager::getCompressionType(&compressed[0], (Int)compressed.size());
		if (type < COMPRESSION_ZLIB1 || type > COMPRESSION_ZLIB9) {
			MatchLog::event("resync file refused: compression type %d", (Int)type);
			return FALSE;
		}
		const Int size = CompressionManager::getUncompressedSize(&compressed[0], (Int)compressed.size());
		if (size <= 0 || size > RESYNC_MAX_SAVE_SIZE)
			return FALSE;
		data.resize(size);
		return CompressionManager::decompressData(&compressed[0], (Int)compressed.size(), &data[0], size) == size;
	}

	UnsignedInt computeCRC(const std::vector<UnsignedByte> &data)
	{
		CRC crc;
		crc.computeCRC(&data[0], (Int)data.size());
		return crc.get();
	}
}

void Network::deleteResyncFiles()
{
	// TheSuperHackers @bugfix DarBaala 27/12/2026 A player who has never saved a game has no such folder yet. The files of the
	// repair could not be written there, so every mismatch ended the match of that player.
	CreateDirectory(TheGameState->getSaveDirectory().str(), nullptr);
	for (UnsignedInt i = 1; i <= max(m_resyncCount, (UnsignedInt)32); ++i)
	{
		DeleteFile(getResyncFilePath(i).str());
		DeleteFile(getSpotFilePath(i, -1).str());
		for (Int slot = 0; slot < MAX_SLOTS; ++slot)
			DeleteFile(getSpotFilePath(i, slot).str());
	}
	DeleteFile(TheGameState->getFilePathInSaveDirectory(RESYNC_SAVE_NAME).str());
}

// A checksum is compared one run-ahead after it was made. A player who came back in between has not made it.
Bool Network::isChecksumOfReturnerMissing() const
{
	return m_lastReturnFrame > 0 && TheGameLogic->getFrame() <= m_lastReturnFrame + MAX_FRAMES_AHEAD / 2;
}

Bool Network::requestResync()
{
	if (m_conMgr == nullptr || m_sawCRCMismatch || !TheGameLogic->isInMultiplayerGame())
		return FALSE;
	if (m_localStatus != NETLOCALSTATUS_INGAME && m_localStatus != NETLOCALSTATUS_LEAVING)
		return FALSE;

	// This is the same on every computer: only the frames of the match are used.
	const UnsignedInt frame = TheGameLogic->getFrame();
	if (m_resyncCount > 0)
	{
		if (frame < m_lastResyncFrame + MAX_FRAMES_AHEAD)
			return TRUE;	// these checksums were made before the last resync

		// A mismatch right after a spot repair goes to the full resync, one right after a full resync counts as a failure.
		const Bool isRecent = frame < m_lastResyncFrame + 2 * NET_CRC_INTERVAL + MAX_FRAMES_AHEAD;
		if (m_lastRepairSkipped)
		{
			m_lastRepairSkipped = FALSE;
			m_spotRepairAllowed = TRUE;
		}
		else if (isRecent && m_lastRepairWasSpot)
		{
			m_spotRepairAllowed = FALSE;
		}
		else
		{
			if (isRecent)
				++m_resyncFailures;
			else
				m_resyncFailures = 0;

			if (m_resyncFailures >= RESYNC_MAX_FAILURES)
				return FALSE;
			m_spotRepairAllowed = !isRecent;
		}
	}
	else
	{
		m_spotRepairAllowed = TRUE;
	}

	m_resyncRequested = TRUE;
	return TRUE;
}

/**
 * Keeps the connections alive while the match is paused. Returns FALSE when the game is being closed.
 */
Bool Network::serviceResync()
{
	TheGameEngine->serviceWindowsOS();
	liteupdate();
	Sleep(1);
	if (TheGameEngine->getQuitting())
		return FALSE;

#if !RETAIL_COMPATIBLE_NETWORKING
	// TheSuperHackers @feature One limit over the whole repair, a way out, who is waited for, and a picture that stays alive.
	const UnsignedInt now = timeGetTime();
	const UnsignedInt waited = now - m_resyncStartTime;
	if (m_resyncAbandoned)
		return FALSE;
	// TheSuperHackers @tweak DarBaala 27/12/2026 Esc no longer leaves the match here: it was pressed without knowing that. The strip has a button.
	const Bool leave = m_resyncDrawAllowed && TheDisconnectMenu != nullptr && TheDisconnectMenu->isQuitClicked();
	if (waited > RESYNC_HARD_LIMIT || leave)
	{
		m_resyncAbandoned = TRUE;
		MatchLog::event("repair given up after %u ms: %s", waited, leave ? "the player pressed the leave button" : "hard limit");
		if (FrameShots::getLanTestSlot() >= 0) { printf("RS %u: repair given up after %u ms (%s)\n", now, waited, leave ? "button" : "hard limit"); fflush(stdout); }
		return FALSE;
	}
	if (now - m_resyncLastNotice >= RESYNC_NOTICE_TIME && waited >= RESYNC_NOTICE_TIME)
	{
		m_resyncLastNotice = now;
		char logText[200];
		Int used = snprintf(logText, sizeof(logText), "repair waits %u s", waited / 1000);
		for (Int i = 0; i < MAX_SLOTS; ++i)
		{
			if (i == (Int)getLocalPlayerID() || !m_conMgr->isPlayerConnected(i))
				continue;
			const UnsignedInt last = m_conMgr->getLastPacketTime(i);
			if (last != 0 && now - last < 5000)
				continue;
			if (used > 0 && used < (Int)sizeof(logText))
				used += snprintf(logText + used, sizeof(logText) - used, "; slot %d silent for %.1f s", i, last ? (now - last) / 1000.0f : -1.0f);
		}
		MatchLog::event("%s", logText);
	}
	updateResyncStrip(now, waited);
	if (m_resyncDrawAllowed && !TheGlobalData->m_headless && now - m_resyncLastDraw >= RESYNC_DRAW_TIME)
	{
		m_resyncLastDraw = now;
		TheDisplay->draw();
	}
#endif
	return TRUE;
}

// TheSuperHackers @feature DarBaala 27/12/2026 The same strip as for a lost connection: what is going on, who is missing, and the button to leave.
void Network::updateResyncStrip(UnsignedInt now, UnsignedInt waited)
{
	if (TheDisconnectMenu == nullptr || TheGlobalData->m_headless || !m_resyncDrawAllowed || waited < RESYNC_STRIP_TIME)
		return;
	if (!m_resyncStrip)
	{
		if (TheDisconnectMenu->isScreenVisible())
			return;	// the strip of the lost connection is there already, with its own text
		TheDisconnectMenu->showScreen();
		m_resyncStrip = TRUE;
		m_resyncLastText = now - 1000;
	}
	if (now - m_resyncLastText < 1000)
		return;
	m_resyncLastText = now;

	UnicodeString silent;
	for (Int i = 0; i < MAX_SLOTS; ++i)
	{
		if (i == (Int)getLocalPlayerID() || !m_conMgr->isPlayerConnected(i))
			continue;
		const UnsignedInt last = m_conMgr->getLastPacketTime(i);
		if (last != 0 && now - last < 5000)
			continue;
		if (!silent.isEmpty())
			silent.concat(L", ");
		silent.concat(m_conMgr->getPlayerName(i));
	}
	UnicodeString text;
	if (m_resyncReturnSlot >= 0)
		text.format(MenuText::get(MenuText::NET_RETURNS), m_conMgr->getPlayerName(m_resyncReturnSlot).str(), waited / 1000);
	else if (m_resyncReturnSlot == -2)
		text.format(MenuText::get(MenuText::NET_SELF_RETURNS), waited / 1000);
	else if (!silent.isEmpty())
		text.format(MenuText::get(MenuText::NET_REPAIR_SILENT), silent.str(), waited / 1000);
	else
		text.format(MenuText::get(MenuText::NET_REPAIR), waited / 1000);
	TheDisconnectMenu->setWaitText(text);
}

// TheSuperHackers @feature The repair took too long or the player left it: this computer leaves the match the normal way.
// ------------------------------------------------------------------------------------------------
// TheSuperHackers @feature DarBaala 26/12/2026 Return of a removed player into the match (game still open).
// The lost computer asks the acting packet router with its slot, name, the game seed and its match token. The router sends a
// synchronized return command; every computer executes it at the same frame and holds after it, as for a resync. Every
// computer takes the player back (connection, frame data). The router saves and sends the save only to the returning
// computer; the others load their own save of the same frame, as every computer does in a resync, so that all have the
// state of a loaded save and the same new random seed. The router passes on what the others sent for the frames after the
// return before they took the player back. Then everybody goes on. Every wait has a limit; the others never leave for it.
// ------------------------------------------------------------------------------------------------

void Network::startReturn()
{
	if (!m_conMgr->isLocalLost())
	{
		MatchLog::event("Reconnect: this computer is not lost");
		return;
	}
	if (m_returnAsking || m_returnLoadRequested)
		return;
	if (m_conMgr->getLocalMatchToken() == nullptr)
	{
		MatchLog::event("Reconnect: this match has no token, no return possible");
		return;
	}
	m_returnAsking = TRUE;
	m_returnLastAnswer = 0;
	m_returnAskStart = timeGetTime();
	m_returnLastAsk = 0;
	m_returnAskLimit = RETURN_ASK_TIME;
	m_returnLastRefusal = 0;
	MatchLog::event("Reconnect: this computer asks to be taken back into the match");
	if (FrameShots::getLanTestSlot() >= 0) { printf("RJ %u: Reconnect, asking\n", m_returnAskStart); fflush(stdout); }
}

void Network::updateReturn()
{
	const UnsignedInt now = timeGetTime();

	// the lost computer
	Int from = -1;
	ConnectionManager::ReturnReplyPayload reply;
	while (m_conMgr->takeReturnReply(&from, &reply))
	{
		if (!m_returnAsking)
			continue;
		if (reply.result == ConnectionManager::RETURN_RESULT_ACCEPTED)
		{
			if (reply.returnFrame <= m_returnReply.returnFrame)
				continue;	// late, of an earlier attempt
			m_returnReply = reply;
			m_returnRouter = from;
			m_returnAsking = FALSE;
			m_returnLoadRequested = TRUE;
			m_conMgr->setQuiet(FALSE);	// the save comes in chunks that want acknowledgements
			MatchLog::event("Reconnect: slot %d takes this computer back at frame %u", from, reply.returnFrame);
			if (TheDisconnectMenu != nullptr) TheDisconnectMenu->setWaitText(UnicodeString(MenuText::get(MenuText::NET_LINK_BACK)));
			if (FrameShots::getLanTestSlot() >= 0) { printf("RJ %u: accepted by %d, frame %u\n", now, from, reply.returnFrame); fflush(stdout); }
			break;
		}
		if (reply.result == ConnectionManager::RETURN_RESULT_UNDER_WAY)
		{
			m_returnAskLimit = (now - m_returnAskStart) + RETURN_UNDER_WAY_TIME;
			continue;
		}
		// TheSuperHackers @tweak DarBaala 26/12/2026 "Still in" is the normal first answer to a game started again: its old copy is
		// removed within a second. It goes on asking once a second instead of a pause of RETURN_START_RETRY_GAP.
		if (reply.result == ConnectionManager::RETURN_RESULT_STILL_IN && m_startAsReturner)
		{
			if (m_returnLastAnswer != reply.result)
				MatchLog::event("Reconnect: slot %d still has the old copy in the match, asking on", from);
			m_returnLastAnswer = reply.result;
			continue;
		}
		// refused
		m_returnAsking = FALSE;
		m_returnAskEnd = now;
		MatchLog::event("Reconnect: refused by slot %d, reason %d", from, (Int)reply.result);
		const Bool forGood = reply.result == ConnectionManager::RETURN_RESULT_TOKEN || reply.result == ConnectionManager::RETURN_RESULT_NAME
			|| reply.result == ConnectionManager::RETURN_RESULT_GONE || reply.result == ConnectionManager::RETURN_RESULT_TOO_MANY;
		if (forGood)
		{
			endReturnForGood("return refused for good");
			break;
		}
		if (FrameShots::getLanTestSlot() >= 0) { printf("RJ %u: refused by %d, reason %d\n", now, from, (Int)reply.result); fflush(stdout); }
		break;
	}
	if (m_returnAsking && !m_startAsReturner && !m_conMgr->isLocalLost())
		m_returnAsking = FALSE;	// the match goes on here
	if (m_returnAsking)
	{
		if (now - m_returnAskStart > m_returnAskLimit)
		{
			m_returnAsking = FALSE;
			m_returnAskEnd = now;
			MatchLog::event("Reconnect: no answer after %u ms", now - m_returnAskStart);
			if (FrameShots::getLanTestSlot() >= 0) { printf("RJ %u: no answer\n", now); fflush(stdout); }
		}
		else if (now - m_returnLastAsk >= RETURN_ASK_GAP)
		{
			m_returnLastAsk = now;
			ConnectionManager::ReturnRequestPayload request;
			memset(&request, 0, sizeof(request));
			memcpy(request.token, m_conMgr->getLocalMatchToken(), sizeof(request.token));
			request.frame = TheGameLogic->getFrame();
			request.restarted = m_startAsReturner ? 1 : 0;
			const GameSlot *own = TheGameInfo ? TheGameInfo->getConstSlot(getLocalPlayerID()) : nullptr;
			if (own != nullptr)
				wcsncpy(request.name, own->getName().str(), ARRAY_SIZE(request.name) - 1);
			// the acting packet router answers; this computer may not know which one it is
			for (Int i = 0; i < MAX_SLOTS; ++i)
			{
				if (i != (Int)getLocalPlayerID() && m_conMgr->isPlayerConnected(i))
					m_conMgr->sendReturnControl(i, ConnectionManager::RETURN_CONTROL_REQUEST, &request, sizeof(request));
			}
		}
	}

	// the packet router
	Int slot = -1;
	ConnectionManager::ReturnRequestPayload request;
	while (m_conMgr->takeReturnRequest(&slot, &request))
		handleReturnRequest(slot, request);
	if (m_returnPendingSlot >= 0 && now - m_returnPendingTime > RETURN_PENDING_TIME)
	{
		MatchLog::event("return of slot %d: the command was not executed in time", m_returnPendingSlot);
		m_returnPendingSlot = -1;
	}
}

void Network::handleReturnRequest(Int slot, const ConnectionManager::ReturnRequestPayload &request)
{
	// a copy started from the return file has no match of its own and takes nobody back
	if (slot < 0 || slot >= MAX_SLOTS || m_localStatus != NETLOCALSTATUS_INGAME || m_startAsReturner)
		return;
	const GameSlot *gameSlot = TheGameInfo ? TheGameInfo->getConstSlot(slot) : nullptr;
	WideChar name[ARRAY_SIZE(request.name)];
	memset(name, 0, sizeof(name));
	if (gameSlot != nullptr)
		wcsncpy(name, gameSlot->getName().str(), ARRAY_SIZE(name) - 1);

	if (!isPacketRouter())
	{
		// the packet router answers, unless it is the one that was started again: then it times out here and the next one takes over
		if (request.restarted == 1 && m_conMgr->isPlayerConnected(slot) && m_conMgr->isMatchTokenOf(slot, request.token)
				&& memcmp(name, request.name, sizeof(name)) == 0)
			m_conMgr->expireGoneCopy(slot);
		return;
	}

	UnsignedByte result = 0;
	if (!m_conMgr->isMatchTokenOf(slot, request.token))
		result = ConnectionManager::RETURN_RESULT_TOKEN;
	else if (memcmp(name, request.name, sizeof(name)) != 0)
		result = ConnectionManager::RETURN_RESULT_NAME;
	else if (m_conMgr->isPlayerConnected(slot))
	{
		// still in, not final; the old copy of a game started again times out at once (it is removed, the next request comes in)
		result = ConnectionManager::RETURN_RESULT_STILL_IN;
		if (request.restarted == 1)
			m_conMgr->expireGoneCopy(slot);
	}
	else if (m_returnPendingSlot == slot || (m_returnRequested && m_returnSlot == slot))
		result = ConnectionManager::RETURN_RESULT_UNDER_WAY;
	else if (m_returnPendingSlot >= 0 || m_returnRequested || m_resyncRequested || m_isResyncing)
		result = ConnectionManager::RETURN_RESULT_BUSY;
	else if (m_absentSince[slot] == 0)
		result = ConnectionManager::RETURN_RESULT_GONE;
	else if (m_returnCount[slot] >= RETURN_MAX_PER_PLAYER)
		result = ConnectionManager::RETURN_RESULT_TOO_MANY;
	if (result != 0)
	{
		if (result != ConnectionManager::RETURN_RESULT_UNDER_WAY && result != m_returnLastRefusal)
			MatchLog::event("slot %d asks to come back: refused, reason %d", slot, (Int)result);
		m_returnLastRefusal = result;
		sendReturnReply(slot, result);
		return;
	}
	m_returnLastRefusal = 0;
	sendReturnCommand(slot);
	m_returnPendingSlot = slot;
	m_returnPendingTime = timeGetTime();
	sendReturnReply(slot, ConnectionManager::RETURN_RESULT_UNDER_WAY);
}

void Network::sendReturnReply(Int slot, UnsignedByte result)
{
	ConnectionManager::ReturnReplyPayload reply;
	memset(&reply, 0, sizeof(reply));
	reply.result = result;
	if (result == ConnectionManager::RETURN_RESULT_ACCEPTED)
	{
		reply.routerSlot = (UnsignedByte)getLocalPlayerID();
		reply.connectedMask = (UnsignedByte)(m_conMgr->getConnectedPlayerMask() | (1 << getLocalPlayerID()));
		reply.returnFrame = m_lastResyncFrame;
		reply.resyncCount = m_resyncCount;
		reply.runAhead = m_runAhead;
		reply.frameRate = m_frameRate;
		m_conMgr->getPacketRouterFallback(reply.fallback);
		memcpy(reply.absentSince, m_absentSince, sizeof(reply.absentSince));
		memcpy(reply.returnCount, m_returnCount, sizeof(reply.returnCount));
	}
	m_conMgr->sendReturnControl(slot, ConnectionManager::RETURN_CONTROL_REPLY, &reply, sizeof(reply));
}

void Network::sendReturnCommand(Int slot)
{
	UnsignedShort currentID = 0;
	if (DoesCommandRequireACommandID(NETCOMMANDTYPE_DESTROYPLAYER))
		currentID = GenerateNextCommandID();
	NetDestroyPlayerCommandMsg *netmsg = newInstance(NetDestroyPlayerCommandMsg);
	netmsg->setExecutionFrame(getExecutionFrame() + 1);
	netmsg->setPlayerID(getLocalPlayerID());
	netmsg->setID(currentID);
	netmsg->setPlayerIndex((UnsignedInt)slot | DESTROYPLAYER_RETURN_FLAG);
	MatchLog::event("slot %d asks to come back: accepted, it returns at frame %u", slot, netmsg->getExecutionFrame());
	m_conMgr->sendLocalCommand(netmsg);
	netmsg->detach();
}

void Network::processReturnCommand(Int slot)
{
	if (slot < 0 || slot >= MAX_SLOTS || slot == (Int)getLocalPlayerID())
		return;
	if (m_returnPendingSlot == slot)
		m_returnPendingSlot = -1;
	if (m_absentSince[slot] == 0 || m_returnRequested)
	{
		MatchLog::event("return of slot %d at frame %u is void: not absent or another return", slot, TheGameLogic->getFrame());
		return;
	}
	// a mismatch resync of the same frame or before goes first; the returning computer would not know of it (synchronized state only)
	if (m_resyncRequested || m_isResyncing)
	{
		MatchLog::event("return of slot %d at frame %u is void: a resync goes first", slot, TheGameLogic->getFrame());
		if (isPacketRouter())
			sendReturnReply(slot, ConnectionManager::RETURN_RESULT_BUSY);	// not final: it asks again
		return;
	}
	m_returnSlotAbsentSince = m_absentSince[slot];
	m_absentSince[slot] = 0;
	++m_returnCount[slot];
	m_returnRequested = TRUE;
	m_returnSlot = slot;
	MatchLog::event("slot %d comes back: the match holds after frame %u", slot, TheGameLogic->getFrame());
}

Bool Network::waitForOthersAtProgress(const AsciiString &path, Int progress, Int exceptSlot, UnsignedInt limitTime)
{
	for (;;)
	{
		const UnsignedInt now = timeGetTime();
		Bool done = TRUE;
		for (Int i = 0; i < MAX_SLOTS && done; ++i)
		{
			if (i == exceptSlot || i == (Int)getLocalPlayerID() || !m_conMgr->isPlayerConnected(i))
				continue;
			if (now - m_conMgr->getLastPacketTime(i) < RESYNC_SILENCE_TIMEOUT && m_conMgr->getFileTransferProgress(i, path) < progress)
				done = FALSE;
		}
		if (done)
			return TRUE;
		if (now - m_resyncStartTime > limitTime || !serviceResync())
			return FALSE;
	}
}

Bool Network::performReturn()
{
	const Int slot = m_returnSlot;
	m_returnRequested = FALSE;
	++m_resyncCount;
	m_lastResyncFrame = TheGameLogic->getFrame();
	m_lastReturnFrame = m_lastResyncFrame;
	m_resyncGameLost = FALSE;
	m_resyncHostLost = FALSE;
	m_resyncBytes = 0;
	m_isResyncing = TRUE;
	m_resyncAbandoned = FALSE;
	m_resyncDrawAllowed = TRUE;
	TheFramePacer->setWaitingForPlayers(TRUE);
	m_resyncStartTime = timeGetTime();
	m_resyncLastDraw = m_resyncStartTime;
	m_resyncLastNotice = m_resyncStartTime;
	const Bool isHost = isPacketRouter();
	MatchLog::event("return of slot %d at frame %u as %s", slot, m_lastResyncFrame, isHost ? "packet router" : "player");
	if (FrameShots::getLanTestSlot() >= 0) { printf("RJ %u: return of %d at frame %u as %s\n", m_resyncStartTime, slot, m_lastResyncFrame, isHost ? "router" : "player"); fflush(stdout); }
	m_conMgr->beginResync(m_lastResyncFrame);
	m_conMgr->readdPlayer(slot);
	{
		UnicodeString text;
		text.format(MenuText::get(MenuText::NET_PLAYER_BACK), m_conMgr->getPlayerName(slot).str());
		TheInGameUI->messageNoFormat(text);
	}

	const AsciiString path = getResyncFilePath(m_resyncCount);
	Bool loaded = FALSE;
	Bool sent = FALSE;
	UnsignedInt transferTime = 0;
	if (isHost)
	{
		// the save of this frame, announced to everybody, sent only to the returning computer
		Bool ok = writeResyncFile(path);
		if (!ok)
			MatchLog::event("return of slot %d: the save could not be written", slot);
		const UnsignedShort fileID = ok ? m_conMgr->sendFileAnnounce(path, (UnsignedByte)(1 << slot)) : 0;
		ok = ok && fileID != 0;
		Bool ready = FALSE;
		UnsignedInt lastReply = 0;
		while (ok)
		{
			const UnsignedInt now = timeGetTime();
			ready = ready || m_conMgr->takeReturnReady(slot, m_lastResyncFrame);
			if (!ready && now - lastReply >= 500)
			{
				lastReply = now;
				sendReturnReply(slot, ConnectionManager::RETURN_RESULT_ACCEPTED);
			}
			if (ready)
				break;
			if (now - m_resyncStartTime > RETURN_READY_TIME || !serviceResync())
				ok = FALSE;
		}
		// the others have taken the player back before anything goes to it
		ok = ok && waitForOthersAtProgress(path, RESYNC_LOADED, slot, RETURN_HOLD_LIMIT);
		if (ok)
		{
			m_conMgr->sendFile(path, (UnsignedByte)(1 << slot), fileID);
			const UnsignedInt sendTime = timeGetTime();
			while (m_conMgr->getFileTransferProgress(slot, path) < RESYNC_FILE_RECEIVED)
			{
				// a slow line that still makes progress goes on; a line that broke ends the hold soon
				const UnsignedInt now = timeGetTime();
				const UnsignedInt lastAck = std::max(sendTime, m_conMgr->getLastFileAckTime(slot));
				if (!m_conMgr->isPlayerConnected(slot) || now - lastAck > RETURN_STUCK_TIME
						|| now - m_resyncStartTime > RETURN_TRANSFER_LIMIT || !serviceResync())
				{
					ok = FALSE;
					break;
				}
			}
		}
		transferTime = timeGetTime() - m_resyncStartTime;
		if (!ok && FrameShots::getLanTestSlot() >= 0)
			m_conMgr->printStall();
		if (!ok)
		{
			// at once, so that the others do not wait for it to load
			m_conMgr->removeFailedReturn(slot);
		}
		if (ok)
		{
			m_conMgr->startReturnCatchUp(slot, m_lastResyncFrame, m_lastFrameCompleted);
			sent = TRUE;
		}
		m_resyncDrawAllowed = FALSE;
		loaded = unpackResyncFile(path) && loadResyncSave();
	}
	else
	{
		// the state of a loaded save, as on the returning computer
		m_resyncDrawAllowed = FALSE;
		const SaveResult result = TheGameState->saveGame(RESYNC_SAVE_NAME, L"Resync", SAVE_FILE_TYPE_NORMAL);
		loaded = result.saveCode == SC_OK && loadResyncSave();
		// the announcement of the packet router tells the name of the file
		// the packet router removes the returning player at once when it cannot write or send the save: no further wait then
		while (loaded && !m_conMgr->isFileAnnounced(path) && m_conMgr->isPlayerConnected(slot))
		{
			if (timeGetTime() - m_resyncStartTime > RETURN_READY_TIME || !serviceResync())
				break;
		}
	}
	if (m_resyncGameLost)
		return FALSE;

	m_conMgr->setFileProgress(path, RESYNC_LOADED);
	const UnsignedInt loadTime = timeGetTime();
	while (!m_conMgr->isEveryoneAtFileProgress(path, RESYNC_LOADED, RESYNC_SILENCE_TIMEOUT))
	{
		if (timeGetTime() - m_resyncStartTime > RETURN_HOLD_LIMIT || !serviceResync())
			break;
	}
	const Bool back = m_conMgr->isPlayerConnected(slot) && m_conMgr->getFileTransferProgress(slot, path) >= RESYNC_LOADED;

	DeleteFile(path.str());
	DeleteFile(TheGameState->getFilePathInSaveDirectory(RESYNC_SAVE_NAME).str());
	m_conMgr->endResync();
	m_isResyncing = FALSE;
	m_nextFrameTime = 0;

	const UnsignedInt total = timeGetTime() - m_resyncStartTime;
	MatchLog::event("return of slot %d %s after %u ms (save %s, %d bytes, transfer %u ms, wait %u ms)", slot, back ? "done" : "failed", total,
		sent ? "sent" : (isHost ? "not sent" : "-"), m_resyncBytes, transferTime, timeGetTime() - loadTime);
	if (FrameShots::getLanTestSlot() >= 0) { printf("RJ %u: return of %d %s after %u ms, %d bytes\n", timeGetTime(), slot, back ? "done" : "FAILED", total, m_resyncBytes); fflush(stdout); }

	if (m_resyncAbandoned && !TheGameEngine->getQuitting())
	{
		leaveAfterResync();
		return TRUE;
	}
	if (!back && isHost)
		m_conMgr->removeFailedReturn(slot);
	return TRUE;
}

Bool Network::performReturnAsReturner()
{
	m_returnLoadRequested = FALSE;
	const ConnectionManager::ReturnReplyPayload reply = m_returnReply;
	m_resyncCount = reply.resyncCount;
	m_lastResyncFrame = reply.returnFrame;
	m_lastReturnFrame = m_lastResyncFrame;
	m_resyncGameLost = FALSE;
	m_resyncHostLost = FALSE;
	m_resyncBytes = 0;
	m_isResyncing = TRUE;
	m_resyncAbandoned = FALSE;
	m_resyncDrawAllowed = TRUE;
	TheFramePacer->setWaitingForPlayers(TRUE);
	m_resyncStartTime = timeGetTime();
	m_resyncLastDraw = m_resyncStartTime;
	m_resyncLastNotice = m_resyncStartTime;
	MatchLog::event("return into the match at frame %u, save from slot %d", m_lastResyncFrame, (Int)reply.routerSlot);

	m_conMgr->prepareReturn(reply.connectedMask, reply.fallback, (Int)reply.routerSlot);
	m_conMgr->beginResync(m_lastResyncFrame);
	{
		NetRunAheadCommandMsg *runAhead = newInstance(NetRunAheadCommandMsg);
		runAhead->setRunAhead(reply.runAhead);
		runAhead->setFrameRate(reply.frameRate);
		processRunAheadCommand(runAhead);
		runAhead->detach();
	}
	for (Int i = 0; i < MAX_SLOTS; ++i)
	{
		m_absentSince[i] = (i == (Int)getLocalPlayerID()) ? 0 : reply.absentSince[i];
		m_returnCount[i] = reply.returnCount[i];
	}

	// ready for the save; it comes from the packet router
	const AsciiString path = getResyncFilePath(m_resyncCount);
	const Int host = (Int)reply.routerSlot;
	Bool ok = TRUE;
	UnsignedInt lastReady = 0;
	while (m_conMgr->getFileTransferProgress(getLocalPlayerID(), path) < RESYNC_FILE_RECEIVED)
	{
		const UnsignedInt now = timeGetTime();
		if (now - lastReady >= 500)
		{
			lastReady = now;
			m_conMgr->sendReturnControl(host, ConnectionManager::RETURN_CONTROL_READY, &m_lastResyncFrame, sizeof(m_lastResyncFrame));
		}
		// the transfer ends early enough for the load inside the hold of the others (RESYNC_LOAD_RESERVE)
		if (now - m_resyncStartTime > RETURN_TRANSFER_LIMIT || !m_conMgr->isPlayerConnected(host)
				|| now - m_conMgr->getLastPacketTime(host) > RETURN_STUCK_TIME || !serviceResync())
		{
			ok = FALSE;
			break;
		}
	}
	const UnsignedInt transferTime = timeGetTime();
	m_resyncDrawAllowed = FALSE;
	ok = ok && unpackResyncFile(path) && loadResyncSave();
	const UnsignedInt loadTime = timeGetTime();
	if (ok)
	{
		m_conMgr->setFileProgress(path, RESYNC_LOADED);
		while (!m_conMgr->isEveryoneAtFileProgress(path, RESYNC_LOADED, RESYNC_SILENCE_TIMEOUT))
		{
			// the end of the hold or the router gone: the others did not take this computer back, it is still lost
			if (timeGetTime() - m_resyncStartTime > RETURN_HOLD_LIMIT || !m_conMgr->isPlayerConnected(host))
			{
				ok = FALSE;
				break;
			}
			if (!serviceResync())
				break;
		}
	}

	DeleteFile(path.str());
	DeleteFile(TheGameState->getFilePathInSaveDirectory(RESYNC_SAVE_NAME).str());
	m_conMgr->endResync();
	m_isResyncing = FALSE;
	m_nextFrameTime = 0;

	MatchLog::event("return %s after %u ms (transfer %u ms, load %u ms)", ok ? "done" : "failed", timeGetTime() - m_resyncStartTime,
		transferTime - m_resyncStartTime, loadTime - transferTime);
	if (FrameShots::getLanTestSlot() >= 0) { printf("RJ %u: return %s, transfer %u ms, load %u ms\n", timeGetTime(), ok ? "done" : "FAILED", transferTime - m_resyncStartTime, loadTime - transferTime); fflush(stdout); }
	if (m_resyncGameLost)
		return FALSE;
	if (m_resyncAbandoned && !TheGameEngine->getQuitting())
	{
		leaveAfterResync();
		return TRUE;
	}
	if (!ok)
	{
		// still lost: Reconnect can be pressed again, the limit of the lost state goes on
		m_returnAskEnd = timeGetTime();
		return TRUE;
	}

	// the frames from the return on: everything is counted and sent again from here
	m_lastFrame = m_lastResyncFrame - 1;
	m_lastFrameCompleted = m_lastResyncFrame - 1;
	m_lastExecutionFrame = m_lastResyncFrame - 1;
	m_conMgr->finishReturn();
	TheInGameUI->message(UnicodeString(MenuText::get(MenuText::NET_SELF_BACK)));
	if (m_startAsReturner)
	{
		m_startAsReturner = FALSE;
		MatchReturn::stopStarting();
	}
	return TRUE;
}

// TheSuperHackers @feature DarBaala 27/12/2026 A lost computer asks by itself to be taken back, again after each try, as long as it is
// lost. Without a link nobody hears it; while the others still wait for it they answer "still in" and the match simply goes on.
void Network::updateLostReturn()
{
	if (m_startAsReturner || m_localStatus != NETLOCALSTATUS_INGAME || m_returnAsking || m_returnLoadRequested || !m_conMgr->isLocalLost()
			|| m_conMgr->getLocalMatchToken() == nullptr)
		return;
	if (m_returnAskEnd == 0 || timeGetTime() - m_returnAskEnd >= RETURN_START_RETRY_GAP)
		startReturn();
}

// A copy started from the return file: it is lost from the start and asks by itself, again after each try that found nobody,
// until it is taken back or RETURN_START_LIMIT has passed. Then it goes back to the menu with a text, never an endless wait.
void Network::updateStartAsReturner()
{
	if (!m_startAsReturner || m_localStatus != NETLOCALSTATUS_INGAME || m_returnAsking || m_returnLoadRequested)
		return;
	if (!m_conMgr->isLocalLost())
	{
		// the first frames run without commands of the others: lost only where the match really waits for them
		if (AllCommandsReady(TheGameLogic->getFrame()))
			return;
		m_conMgr->enterLostStateNow();
	}
	const UnsignedInt now = timeGetTime();
	if (m_returnStartAsk == 0)
	{
		// silent until taken back: the others must see the old copy go quiet and remove it
		m_returnStartAsk = now;
		m_conMgr->setQuiet(TRUE);
	}
	if (now - m_returnStartAsk > RETURN_START_LIMIT)
	{
		m_startAsReturner = FALSE;
		m_keepReturnFile = TRUE;	// the file decides by its age whether the lobby offers it again
		if (FrameShots::getLanTestSlot() >= 0) { printf("RJ %u: the match was not found\n", now); fflush(stdout); }
		m_conMgr->leaveMatch("return: the match was not found", UnicodeString(MatchReturn::getText(MatchReturn::TEXT_NOT_FOUND)));
		return;
	}
	if (m_returnAskEnd == 0 || now - m_returnAskEnd >= RETURN_START_RETRY_GAP)
		startReturn();
}

void Network::endReturnForGood(const char *why)
{
	MatchReturn::forget();
	m_startAsReturner = FALSE;
	if (FrameShots::getLanTestSlot() >= 0) { printf("RJ %u: %s\n", timeGetTime(), why); fflush(stdout); }
	m_conMgr->leaveMatch(why, UnicodeString(MatchReturn::getText(MatchReturn::TEXT_REFUSED)));
}

/**
 * THE decision about the units of absent players: every computer calls it at the same frame, after the commands of that frame.
 * For now (a): the units stay and do nothing; after RETURN_ABSENT_TIME they go as before (to an ally, or destroyed), also when
 * only absent players are left against the others: the last enemy can come back too. Only the frames of the absences are used.
 */
void Network::decideAbsentPlayers(UnsignedInt frame)
{
	Bool anyAbsent = FALSE;
	for (Int i = 0; i < MAX_SLOTS; ++i)
		anyAbsent = anyAbsent || (m_absentSince[i] != 0);
	if (!anyAbsent)
		return;
	const UnsignedInt absentFrames = (RETURN_ABSENT_TIME / 1000) * m_gameSpeed;	// real seconds, also in a faster match
	for (Int i = 0; i < MAX_SLOTS; ++i)
	{
		if (m_absentSince[i] == 0)
			continue;
		if (frame < m_absentSince[i] + absentFrames)
			continue;
		MatchLog::event("slot %d: absent too long, its units go as before (frame %u)", i, frame);
		m_absentSince[i] = 0;
		destroyPlayerOfSlot(i);
	}
}

void Network::leaveAfterResync()
{
	MatchLog::event("back to the menu: the repair was given up");
	DisconnectManager::setMatchEndReason(UnicodeString(L"\x0412\x043E\x0441\x0441\x0442\x0430\x043D\x043E\x0432\x043B\x0435\x043D\x0438\x0435 \x0441\x0438\x043D\x0445\x0440\x043E\x043D\x0438\x0437\x0430\x0446\x0438\x0438 \x043D\x0435 \x0443\x0434\x0430\x043B\x043E\x0441\x044C \x0437\x0430 90 \x0441 \x0438\x043B\x0438 \x0431\x044B\x043B\x043E \x043F\x0440\x0435\x0440\x0432\x0430\x043D\x043E. / The repair did not finish within 90 s or was left."));
	quitGame();
}

Bool Network::sendResyncFile(const AsciiString &path)
{
	if (!writeResyncFile(path))
		return FALSE;

	const UnsignedByte mask = m_conMgr->getConnectedPlayerMask();
	const UnsignedShort fileID = m_conMgr->sendFileAnnounce(path, mask);
	if (fileID == 0)
		return FALSE;
	if (mask != 0)
		m_conMgr->sendFile(path, mask, fileID);

	const UnsignedInt startTime = timeGetTime();
	while (!m_conMgr->isEveryoneAtFileProgress(path, RESYNC_FILE_RECEIVED, RESYNC_SILENCE_TIMEOUT))
	{
		// whoever has no save by then is handled like a player with a lost connection; a slow line that still makes progress
		// gets more time, within the hard limit of the resync
		const UnsignedInt now = timeGetTime();
		if (now - startTime > RESYNC_FILE_TIMEOUT
				&& (now - m_resyncStartTime > RESYNC_TRANSFER_LIMIT || !m_conMgr->isFileStillMoving(path, RESYNC_FILE_RECEIVED, RESYNC_STUCK_TIME)))
			break;
		if (!serviceResync())
			return FALSE;
	}
	if (FrameShots::getLanTestSlot() >= 0) { printf("RS %u: save sent in %u ms, file pacing window %d chunks\n", timeGetTime(), timeGetTime() - startTime, Connection::getBulkWindow()); fflush(stdout); }
	return TRUE;
}

Bool Network::writeResyncFile(const AsciiString &path)
{
	const AsciiString savePath = TheGameState->getFilePathInSaveDirectory(RESYNC_SAVE_NAME);
	const SaveResult result = TheGameState->saveGame(RESYNC_SAVE_NAME, L"Resync", SAVE_FILE_TYPE_NORMAL);
	std::vector<UnsignedByte> save;
	if (result.saveCode != SC_OK || !readWholeFile(savePath, save))
		return FALSE;

	const Int maxSize = CompressionManager::getMaxCompressedSize((Int)save.size(), COMPRESSION_ZLIB5);
	std::vector<UnsignedByte> compressed(maxSize);
	const Int size = CompressionManager::compressData(COMPRESSION_ZLIB5, &save[0], (Int)save.size(), &compressed[0], maxSize);
	if (size <= 0)
		return FALSE;

	ResyncFileHeader header;
	header.magic = RESYNC_MAGIC;
	header.gameSeed = TheGameInfo ? TheGameInfo->getSeed() : 0;
	header.number = m_resyncCount;
	header.frame = m_lastResyncFrame;
	header.compressedSize = size;
	header.saveSize = (UnsignedInt)save.size();
	header.saveCRC = computeCRC(save);
	if (!writeWholeFile(path, &header, sizeof(header), &compressed[0], size))
		return FALSE;
	m_resyncBytes = size;
	return TRUE;
}

Bool Network::receiveResyncFile(const AsciiString &path, UnsignedInt silenceTimeout)
{
	// The packet router can still be behind, because it misses the commands of a lost player that this computer got. It comes to
	// the resync when the disconnect handling has given it these frames, so it is waited for as long as it is there.
	const Int host = (Int)m_conMgr->getPacketRouterSlot();
	const UnsignedInt startTime = timeGetTime();
	while (m_conMgr->getFileTransferProgress(getLocalPlayerID(), path) < RESYNC_FILE_RECEIVED)
	{
		if (timeGetTime() - startTime > RESYNC_LOAD_TIMEOUT)
			return FALSE;
		if ((Int)m_conMgr->getPacketRouterSlot() != host || !m_conMgr->isPlayerConnected(host)
				|| timeGetTime() - m_conMgr->getLastPacketTime(host) > silenceTimeout)
		{
			m_resyncHostLost = TRUE;
			return FALSE;
		}
		if (!serviceResync())
			return FALSE;
	}

	// Let the packet router know before this computer is busy with loading.
	const UnsignedInt receivedTime = timeGetTime();
	while (!m_conMgr->areAllQueuesEmpty() && timeGetTime() - receivedTime < 300)
	{
		if (!serviceResync())
			return FALSE;
	}
	return TRUE;
}

/**
 * Checks the file completely before the running match is given up for it.
 */
Bool Network::unpackResyncFile(const AsciiString &path)
{
	std::vector<UnsignedByte> file;
	if (!readWholeFile(path, file) || file.size() <= sizeof(ResyncFileHeader))
		return FALSE;

	ResyncFileHeader header;
	memcpy(&header, &file[0], sizeof(header));
	if (header.magic != RESYNC_MAGIC || header.number != m_resyncCount || header.frame != m_lastResyncFrame
			|| header.gameSeed != (TheGameInfo ? TheGameInfo->getSeed() : 0)
			|| header.compressedSize != file.size() - sizeof(header)
			|| header.saveSize == 0 || header.saveSize > RESYNC_MAX_SAVE_SIZE)
		return FALSE;

	UnsignedByte *compressed = &file[sizeof(header)];
	// TheSuperHackers @security DarBaala 25/12/2026 Only zlib keeps to the size of the output buffer. The old EA decoders take
	// neither the output size nor the input size and write past the buffer. These files are always written with zlib.
	const CompressionType type = CompressionManager::getCompressionType(compressed, header.compressedSize);
	if (type < COMPRESSION_ZLIB1 || type > COMPRESSION_ZLIB9) {
		MatchLog::event("resync file refused: compression type %d", (Int)type);
		return FALSE;
	}
	if (CompressionManager::getUncompressedSize(compressed, header.compressedSize) != (Int)header.saveSize)
		return FALSE;

	std::vector<UnsignedByte> save(header.saveSize);
	if (CompressionManager::decompressData(compressed, header.compressedSize, &save[0], header.saveSize) != (Int)header.saveSize)
		return FALSE;
	if (computeCRC(save) != header.saveCRC)
		return FALSE;

	return writeWholeFile(TheGameState->getFilePathInSaveDirectory(RESYNC_SAVE_NAME), &save[0], save.size(), nullptr, 0);
}

Bool Network::loadResyncSave()
{
	AvailableGameInfo gameInfo;
	gameInfo.filename = RESYNC_SAVE_NAME;
	gameInfo.next = nullptr;
	gameInfo.prev = nullptr;
	try
	{
		TheGameState->getSaveGameInfoFromFile(gameInfo.filename, &gameInfo.saveGameInfo);
	}
	catch (...)
	{
		return FALSE;
	}

	// The save shows the match as the packet router sees it. Keep what belongs to this player.
	ViewLocation viewLocation;
	TheTacticalView->getLocation(&viewLocation);
	std::vector<ObjectID> selection;
	const DrawableList *selected = TheInGameUI->getAllSelectedDrawables();
	for (DrawableListCIt it = selected->begin(); it != selected->end(); ++it)
	{
		if ((*it)->getObject() != nullptr)
			selection.push_back((*it)->getObject()->getID());
	}
	const Int logicTimeScaleFps = TheFramePacer->getLogicTimeScaleFps();
	const Bool logicTimeScaleEnabled = TheFramePacer->isLogicTimeScaleEnabled();

	const SaveCode code = TheGameState->loadGame(gameInfo);

	TheFramePacer->setLogicTimeScaleFps(logicTimeScaleFps);
	TheFramePacer->enableLogicTimeScale(logicTimeScaleEnabled);

	if (code != SC_OK || !TheGameLogic->isInMultiplayerGame() || TheGameLogic->getFrame() != m_lastResyncFrame)
	{
		m_resyncGameLost = TRUE;
		return FALSE;
	}

	// The save has no random seed. Every computer continues with the same new one.
	InitRandom((UnsignedInt)(TheGameInfo ? TheGameInfo->getSeed() : 0) + m_lastResyncFrame * 2654435761u + m_resyncCount);

	rts::changeLocalPlayer(ThePlayerList->getLocalPlayer());
	TheTacticalView->setLocation(&viewLocation);
	for (size_t i = 0; i < selection.size(); ++i)
	{
		Object *object = TheGameLogic->findObjectByID(selection[i]);
		if (object != nullptr && object->getDrawable() != nullptr && object->isLocallyControlled())
			TheInGameUI->selectDrawable(object->getDrawable());
	}
	return TRUE;
}

Bool Network::performResync()
{
	// The return command and a mismatch can come in the same frame, in either order: the resync goes first, the return is void.
	if (m_returnRequested && m_resyncRequested)
	{
		const Int slot = m_returnSlot;
		m_returnRequested = FALSE;
		if (slot >= 0 && slot < MAX_SLOTS)
		{
			m_absentSince[slot] = m_returnSlotAbsentSince;
			if (m_returnCount[slot] > 0)
				--m_returnCount[slot];
			MatchLog::event("return of slot %d at frame %u is void: a resync of the same frame goes first", slot, TheGameLogic->getFrame());
			if (isPacketRouter())
				sendReturnReply(slot, ConnectionManager::RETURN_RESULT_BUSY);	// not final: it asks again
		}
	}
	Bool result;
	m_resyncStrip = FALSE;
	m_resyncReturnSlot = m_returnLoadRequested ? -2 : (m_returnRequested ? m_returnSlot : -1);
	if (m_returnLoadRequested)
		result = performReturnAsReturner();
	else if (m_returnRequested)
		result = performReturn();
	else
		result = performResyncSteps();
	if (m_resyncStrip && TheDisconnectMenu != nullptr)
		TheDisconnectMenu->hideScreen();
	m_resyncStrip = FALSE;
	TheFramePacer->setWaitingForPlayers(FALSE);
	return result;
}

Bool Network::performResyncSteps()
{
	m_resyncRequested = FALSE;
	++m_resyncCount;
	m_lastResyncFrame = TheGameLogic->getFrame();
	m_resyncGameLost = FALSE;
	m_resyncHostLost = FALSE;
	m_resyncBytes = 0;
	m_isResyncing = TRUE;
	m_resyncAbandoned = FALSE;
	m_resyncDrawAllowed = TRUE;
	TheFramePacer->setWaitingForPlayers(TRUE);
	m_resyncStartTime = timeGetTime();
	m_resyncLastDraw = m_resyncStartTime;
	m_resyncLastNotice = m_resyncStartTime;
	MatchLog::event("repair %u begins at frame %u (%s)", m_resyncCount, m_lastResyncFrame, m_spotRepairAllowed ? "spot repair first" : "full resync");
	m_conMgr->beginResync(m_lastResyncFrame);

	if (m_spotRepairAllowed)
	{
		m_lastRepairWasSpot = TRUE;
		const SpotResult spotResult = performSpotRepair(isPacketRouter());
		m_lastRepairSkipped = spotResult == SPOT_FAILED && m_resyncHostLost;
		if (spotResult != SPOT_FULL)
		{
			m_conMgr->endResync();
			m_isResyncing = FALSE;
			m_nextFrameTime = 0;
			MatchLog::event("spot repair %s after %u ms", spotResult == SPOT_FAILED ? "failed" : "done", timeGetTime() - m_resyncStartTime);
			if (m_resyncAbandoned)
				leaveAfterResync();
			return TRUE;
		}
		MatchLog::event("spot repair asks for a full resync");
	}
	m_lastRepairWasSpot = FALSE;

	TheInGameUI->message(TheGameText->FETCH_OR_SUBSTITUTE("GUI:Resync", L"The players are out of sync. Synchronizing with the host..."));
	TheDisplay->draw();

	const Bool isHost = isPacketRouter();
	const AsciiString path = getResyncFilePath(m_resyncCount);
	const UnsignedInt startTime = timeGetTime();
	if (FrameShots::getLanTestSlot() >= 0) { printf("RS %u: resync %u begins at frame %u as %s\n", startTime, m_resyncCount, m_lastResyncFrame, isHost ? "host" : "client"); fflush(stdout); }
	Bool ok = isHost ? sendResyncFile(path) : receiveResyncFile(path, RESYNC_SILENCE_TIMEOUT);
	const UnsignedInt transferTime = timeGetTime();
	if (FrameShots::getLanTestSlot() >= 0) { printf("RS %u: transfer %s\n", transferTime, ok ? "ok" : "failed"); fflush(stdout); }
	m_resyncDrawAllowed = FALSE;
	ok = ok && unpackResyncFile(path) && loadResyncSave();
	const UnsignedInt loadTime = timeGetTime();
	if (FrameShots::getLanTestSlot() >= 0) { printf("RS %u: load %s\n", loadTime, ok ? "ok" : "failed"); fflush(stdout); }

	// A player who could not load the save doesn't hold up the others.
	m_conMgr->setFileProgress(path, RESYNC_LOADED);
	while (ok && !m_conMgr->isEveryoneAtFileProgress(path, RESYNC_LOADED, RESYNC_SILENCE_TIMEOUT))
	{
		if (timeGetTime() - loadTime > RESYNC_LOAD_TIMEOUT || !serviceResync())
			break;
	}

	DeleteFile(path.str());
	DeleteFile(TheGameState->getFilePathInSaveDirectory(RESYNC_SAVE_NAME).str());
	m_conMgr->endResync();
	m_isResyncing = FALSE;
	m_nextFrameTime = 0;

	if (TheGlobalData->m_headless)
	{
		printf("Resync %u at frame %u as %s: %s, transfer %u ms (%d bytes), load %u ms, wait %u ms\n", m_resyncCount, m_lastResyncFrame,
			isHost ? "host" : "client", ok ? "ok" : (m_resyncHostLost ? "HOST LOST, match goes on" : "FAILED"), transferTime - startTime, m_resyncBytes, loadTime - transferTime, timeGetTime() - loadTime);
		fflush(stdout);
	}

	MatchLog::event("resync %s after %u ms (transfer %u ms, %d bytes, load %u ms)", ok ? "done" : (m_resyncHostLost ? "without the host" : "failed"),
		timeGetTime() - m_resyncStartTime, transferTime - startTime, m_resyncBytes, loadTime - transferTime);

	if (m_resyncGameLost)
		return FALSE;

	if (m_resyncAbandoned && !TheGameEngine->getQuitting())
	{
		leaveAfterResync();
		return TRUE;
	}

	// Without the packet router the match goes on unchanged. The lost player is removed by the disconnect handling, and the next
	// checksum mismatch starts a resync from the new packet router.
	if (!ok && !m_resyncHostLost && !TheGameEngine->getQuitting())
		endMatchByCRCMismatch();
	return TRUE;
}

/**
 * The packet router collects the tables of everybody who is still there.
 */
Bool Network::collectSpotTables(std::vector<SpotRepair::Bytes> &tables)
{
	const UnsignedInt startTime = timeGetTime();
	UnsignedByte waiting = m_conMgr->getConnectedPlayerMask();
	tables.clear();
	while (waiting != 0)
	{
		const UnsignedByte connected = m_conMgr->getConnectedPlayerMask();
		const UnsignedInt now = timeGetTime();
		for (Int slot = 0; slot < MAX_SLOTS; ++slot)
		{
			if (!(waiting & (1 << slot)))
				continue;
			const AsciiString path = getSpotFilePath(m_resyncCount, slot);
			if (FrameShots::getLanTestSlot() >= 0 && now - startTime < 2) { printf("RS %u: waiting for '%s'\n", now, path.str()); fflush(stdout); }
			// The tables of two clients can come with the same file id, so the file itself tells that it is there. It is
			// written at once when it arrives, and the files of earlier matches were deleted.
			if (GetFileAttributesA(path.str()) != INVALID_FILE_ATTRIBUTES)
			{
				SpotRepair::Bytes table;
				if (readCompressedFile(path, table))
					tables.push_back(table);
				DeleteFile(path.str());
				waiting &= ~(1 << slot);
			}
			else if (!(connected & (1 << slot)) || now - m_conMgr->getLastPacketTime(slot) > SPOT_SILENCE_TIMEOUT)
			{
				waiting &= ~(1 << slot);	// lost, the disconnect handling removes this player
			}
		}
		if (waiting == 0)
			break;
		if (timeGetTime() - startTime > RESYNC_FILE_TIMEOUT || !serviceResync())
			return FALSE;
	}
	return TRUE;
}

/**
 * TheSuperHackers @feature Spot repair. Everybody stops at the same frame as for the resync. The clients send the hashes of their
 * match to the packet router, it sends the objects that differ anywhere to everybody, and everybody loads them, the packet
 * router too. Whatever the spot repair cannot handle goes on to the full resync at the same frame.
 */
Network::SpotResult Network::performSpotRepair(Bool isHost)
{
	++m_spotRepairCount;
	const UnsignedInt startTime = timeGetTime();
	const AsciiString packetPath = getSpotFilePath(m_resyncCount, -1);
	const Int host = (Int)m_conMgr->getPacketRouterSlot();

	SpotRepair::Bytes table;
	SpotRepair::buildTable(table);
	FrameShots::spotTestStop(1);
	const UnsignedInt tableTime = timeGetTime();

	SpotRepair::Bytes packet;
	AsciiString report;
	Bool ok = TRUE;
	SpotResult result = SPOT_FAILED;
	Bool applied = TRUE;
	Int packetFileSize = 0;
	if (isHost)
	{
		std::vector<SpotRepair::Bytes> tables;
		ok = collectSpotTables(tables);
		if (ok)
		{
			// The packet router repairs itself first, the same way as everybody, and tells its table after the repair.
			if (SpotRepair::buildPacket(table, tables, packet, report))
			{
				applied = SpotRepair::applyPacket(packet, report);
				SpotRepair::finishPacket(packet);
				result = SPOT_DONE;
			}
			const UnsignedByte mask = m_conMgr->getConnectedPlayerMask();
			ok = writeCompressedFile(packetPath, packet);
			packetFileSize = ok ? (Int)fileSize(packetPath) : 0;
			if (ok && mask != 0)
			{
				const UnsignedShort fileID = m_conMgr->sendFileAnnounce(packetPath, mask);
				if (fileID != 0)
					m_conMgr->sendFile(packetPath, mask, fileID);
			}
		}
	}
	else
	{
		const AsciiString tablePath = getSpotFilePath(m_resyncCount, getLocalPlayerID());
		ok = writeCompressedFile(tablePath, table);
		if (ok)
		{
			const UnsignedShort fileID = m_conMgr->sendFileAnnounce(tablePath, (UnsignedByte)(1 << host));
			if (fileID != 0)
				m_conMgr->sendFile(tablePath, (UnsignedByte)(1 << host), fileID);
		}
		ok = ok && receiveResyncFile(packetPath, SPOT_SILENCE_TIMEOUT) && readCompressedFile(packetPath, packet);
		packetFileSize = ok ? (Int)fileSize(packetPath) : 0;
		DeleteFile(tablePath.str());
	}
	FrameShots::spotTestStop(2);
	const UnsignedInt exchangeTime = timeGetTime();

	if (isHost)
	{
		if (ok && result != SPOT_DONE)
			result = SPOT_FULL;
	}
	else if (ok && SpotRepair::isSpotPacket(packet, m_lastResyncFrame))
	{
		result = SPOT_DONE;
		applied = SpotRepair::applyPacket(packet, report);
	}
	else if (ok)
	{
		result = SPOT_FULL;
	}
	const UnsignedInt applyTime = timeGetTime();

	if (result == SPOT_DONE)
	{
		FrameShots::spotTestStop(3);
		// A computer whose load stopped half way, or whose match still differs from the table of the packet router, says so
		// with its progress. When everybody has told, everybody knows the same and all go on with the full resync at once:
		// the match of that computer is not fit to go on until the next checksum.
		m_conMgr->setFileProgress(packetPath, applied ? RESYNC_LOADED : SPOT_LOAD_FAILED);
		Bool everyoneTold = m_conMgr->isEveryoneAtFileProgress(packetPath, RESYNC_LOADED, SPOT_SILENCE_TIMEOUT);
		while (!everyoneTold)
		{
			if (timeGetTime() - applyTime > RESYNC_LOAD_TIMEOUT || !serviceResync())
				break;
			everyoneTold = m_conMgr->isEveryoneAtFileProgress(packetPath, RESYNC_LOADED, SPOT_SILENCE_TIMEOUT);
		}
		Bool anyFailed = !applied;
		const UnsignedByte mask = m_conMgr->getConnectedPlayerMask();
		for (Int i = 0; i < MAX_SLOTS; ++i)
		{
			if ((mask & (1 << i)) && m_conMgr->getFileTransferProgress(i, packetPath) >= SPOT_LOAD_FAILED)
				anyFailed = TRUE;
		}
		if (anyFailed && everyoneTold && !m_resyncHostLost)
		{
			report.concat(applied ? "the repair did not work on another computer, full resync now\n" : "the repair did not work here, full resync now\n");
			result = SPOT_FULL;
		}
		else if (!applied)
		{
			// The next mismatch, if there is one, goes to the full resync.
			report.concat("the match still differs\n");
		}
	}
	DeleteFile(packetPath.str());

	const char *const resultNames[] = { "ok", "FULL RESYNC", m_resyncHostLost ? "HOST LOST, match goes on" : "FAILED, match goes on" };
	AsciiString line;
	line.format("Spot repair %u at frame %u as %s: %s, hold %u ms (table %u ms, exchange %u ms, apply %u ms, wait %u ms), packet %d bytes (%d sent), table %d bytes\n",
		m_spotRepairCount, m_lastResyncFrame, isHost ? "host" : "client", resultNames[result], timeGetTime() - startTime, tableTime - startTime,
		exchangeTime - tableTime, applyTime - exchangeTime, timeGetTime() - applyTime, (Int)packet.size(), packetFileSize, (Int)table.size());
	line.concat(report);
	DEBUG_LOG(("%s", line.str()));
	appendSpotLog(line);
	if (TheGlobalData->m_headless)
	{
		printf("%s", line.str());
		fflush(stdout);
	}
	return result;
}

void Network::setSawCRCMismatch()
{
	if (!requestResync())
		endMatchByCRCMismatch();
}

void Network::endMatchByCRCMismatch()
{
	m_sawCRCMismatch = TRUE;
	MatchLog::event("mismatch: it cannot be repaired, the match ends with the message on the screen");

	TheScriptActions->closeWindows( TRUE );
	m_messageWindow = TheWindowManager->winCreateFromScript("Menus/CRCMismatch.wnd");
	BattleEnd::dressMismatch(m_messageWindow);
	TheScriptEngine->startEndGameTimer();

	TheRecorder->logCRCMismatch();

	// dump GameLogic random seed
	DEBUG_LOG(("Latest frame for mismatch = %d GameLogic frame = %d",
		TheGameLogic->getFrame()-m_runAhead-1, TheGameLogic->getFrame()));
	DEBUG_LOG(("GetGameLogicRandomSeedCRC() = %d", GetGameLogicRandomSeedCRC()));

	// dump CRCs
	{
		DEBUG_LOG(("--- GameState Dump ---"));
#ifdef DEBUG_CRC
		outputCRCDumpLines();
#endif
		DEBUG_LOG(("------ End Dump ------"));
	}
	{
		DEBUG_LOG(("--- DebugInfo Dump ---"));
#ifdef DEBUG_CRC
		outputCRCDebugLines();
#endif
		DEBUG_LOG(("------ End Dump ------"));
	}
}

/**
 * Take a user list and build the connection queues and player lists and stuff like that.
 */
void Network::parseUserList( const GameInfo *game )
{
	if (!game)
	{
		DEBUG_LOG(("FAILED parseUserList with a null game"));
		return;
	}

	m_gameSpeed = game->getGameSpeed();
	if (m_gameSpeed != GameInfo::GAME_SPEED_NORMAL)
		MatchLog::event("game speed of this match: %d frames per second", m_gameSpeed);

	m_conMgr->parseUserList(game);

	// Now that we have the players in this game, we need to reset the FrameData stuff.
	m_conMgr->destroyGameMessages();
	m_conMgr->zeroFrames(1, m_runAhead-1); ///< we zero out m_runAhead frames +1 because the game actually starts at frame 1.
}

/**
 * Guess what, we're starting a game!
 */
void Network::startGame() {
}

/**
 * Tell the network which ip address the user has chosen to use.  Well ok, they probably didn't choose
 * it explicitly, but regardless, this is the one we're going to use.
 */
void Network::setLocalAddress(UnsignedInt ip, UnsignedInt port) {
	DEBUG_ASSERTCRASH(m_conMgr != nullptr, ("Connection manager does not exist."));
	if (m_conMgr != nullptr) {
		m_conMgr->setLocalAddress(ip, port);
	}
}

/**
 * Tell the network to initialize the transport object
 */
void Network::initTransport() {
	DEBUG_ASSERTCRASH(m_conMgr != nullptr, ("Connection manager does not exist."));
	if (m_conMgr != nullptr) {
		m_conMgr->initTransport();
		if (m_startAsReturner)
			m_conMgr->setQuiet(TRUE);	// from the first packet on, see updateStartAsReturner
	}
}

void Network::attachTransport(Transport *transport) {
	DEBUG_ASSERTCRASH(m_conMgr != nullptr, ("Connection manager does not exist."));
	if (m_conMgr != nullptr) {
		m_conMgr->attachTransport(transport);
	}
}

Bool Network::isMessageTypeWithinNetworkRange(GameMessage::Type type) {
	return type > GameMessage::MSG_BEGIN_NETWORK_MESSAGES && type < GameMessage::MSG_END_NETWORK_MESSAGES;
}

/**
 * Take commands from TheCommandList and give them to the connection manager for transport.
 */
void Network::GetCommandsFromCommandList() {
	GameMessage *msg = TheCommandList->getFirstMessage();
	GameMessage *next = nullptr;
	while (msg != nullptr) {
		next = msg->next();
		if (isMessageTypeWithinNetworkRange(msg->getType())) {
			// Is this something we should be sending to the other players?
			if (m_localStatus == NETLOCALSTATUS_INGAME) {
				m_conMgr->sendLocalGameMessage(msg, getExecutionFrame());
			}
			TheCommandList->removeMessage(msg); // This does not destroy msg's prev and next pointers, so they should still be valid.
			deleteInstance(msg);
		} else {
			// TheSuperHackers @performance The client adds a frame tick on every update, but the list is emptied by the logic update
			// only. The ticks have no use after this point, and while the network waits they would make every update slower.
			if (processCommand(msg) || msg->getType() == GameMessage::MSG_FRAME_TICK) {
				TheCommandList->removeMessage(msg);
				deleteInstance(msg);
			}
		}
		msg = next;
	}
}

Int Network::getExecutionFrame() {
	Int logicFrame = TheGameLogic->getFrame() + m_runAhead;
	if (logicFrame > m_lastExecutionFrame) {
		m_lastExecutionFrame = logicFrame;
		return (logicFrame);
	}
	return m_lastExecutionFrame;
}

/**
 * This is where any processing that needs to be done for specific game messages.
 * Also check here to see if the logic frame number has changed to see if we need to
 * send our info for the last frame to the other players.
 * Return true if the message should be "eaten" by the network.
 */
Bool Network::processCommand(GameMessage *msg)
{
	if ((m_lastFrame != TheGameLogic->getFrame()) || (m_localStatus == NETLOCALSTATUS_PREGAME)) {
		// If this is the start of a new game logic frame, then tell the connection manager that the last
		// frame is over and that it should now produce a frame info packet for the other players.

		if (m_localStatus == NETLOCALSTATUS_PREGAME) {
			// a sort-of-hack that prevents extraneous frames from being executed before the game actually starts.
			// Idealy this shouldn't be necessary, but I don't think its hurting anything by being here.
			if (TheGameLogic->getFrame() == 1) {
				m_localStatus = NETLOCALSTATUS_INGAME;
				NetCommandList *netcmdlist = m_conMgr->getFrameCommandList(0); // clear out frame 0 since we skipped it
				deleteInstance(netcmdlist);
			} else {
				return FALSE;
			}
		}

		// Only send frame info packets for frames where we are actually going to be in the game.
		// The reason is so we don't have to wait for frame info packets to be sent that aren't going to
		// matter anyways when we actually try to leave the game ourselves.
		if (m_localStatus == NETLOCALSTATUS_INGAME) {
			Int executionFrame = getExecutionFrame();

			// Send command counts for all the frames we can.
			for (Int i = m_lastFrameCompleted + 1; i < executionFrame; ++i) {
				m_conMgr->processFrameTick(i);
				//DEBUG_LOG(("Network::processCommand - calling processFrameTick for frame %d", i));
				m_lastFrameCompleted = i;
			}
		}

		//DEBUG_LOG(("Next Execution Frame - %d, last frame completed - %d", getExecutionFrame(), m_lastFrameCompleted));
		m_lastFrame = TheGameLogic->getFrame();
	}

	// Are we leaving the game?
	// This has to happen after the check to see if this is the start of a new logic frame.
	// The reason is that we have to send all the frame info packets necessary to get to the
	// frame where everyone else is going to see that we left.
	if ((msg->getType() == GameMessage::MSG_CLEAR_GAME_DATA) && (m_localStatus == NETLOCALSTATUS_INGAME)) {
		Int executionFrame = getExecutionFrame();
		DEBUG_LOG(("Network::processCommand - local player leaving, executionFrame = %d, player leaving on frame %d", executionFrame, executionFrame+1));

		m_conMgr->handleLocalPlayerLeaving(executionFrame+1);
		m_conMgr->processFrameTick(executionFrame); // This is the last command we will execute, so send the command count.
																								// Also, we are guaranteed not to send any more commands for this frame
																								// since the local status will change to "Leaving" so we don't have to
																								// worry about messing up the other players.
		m_conMgr->processFrameTick(executionFrame+1); // since we send it for executionFrame+1, we need to process both ticks
		m_lastFrameCompleted = executionFrame;
		DEBUG_LOG(("Network::processCommand - player leaving on frame %d", executionFrame));
		m_localStatus = NETLOCALSTATUS_LEAVING;
		return TRUE;
	}
	return FALSE;
}

/**
 * returns true if all the commands are ready for the given frame.
 */
Bool Network::AllCommandsReady(UnsignedInt frame) {
	if (m_conMgr == nullptr) {
		return TRUE;
	}

	if (m_localStatus == NETLOCALSTATUS_PREGAME) {
		return TRUE;
	}

	if (m_localStatus == NETLOCALSTATUS_POSTGAME) {
		return TRUE;
	}

	return m_conMgr->allCommandsReady(frame);// && m_conMgr->allCRCsReady(frame);
}

/**
 * Take commands from the connection manager and put them on TheCommandList.
 * The commands need to be put on in the same order across all clients.
 */
void Network::RelayCommandsToCommandList(UnsignedInt frame) {
	if ((m_conMgr == nullptr) || (m_localStatus == NETLOCALSTATUS_PREGAME)) {
		return;
	}
	m_checkCRCsThisFrame = FALSE;
	NetCommandList *netcmdlist = m_conMgr->getFrameCommandList(frame);
	NetCommandRef *msg = netcmdlist->getFirstMessage();
	while (msg != nullptr) {
		NetCommandType cmdType = msg->getCommand()->getNetCommandType();
		if (cmdType == NETCOMMANDTYPE_GAMECOMMAND) {
			NetGameCommandMsg* gmsg = static_cast<NetGameCommandMsg*>(msg->getCommand());
#if RETAIL_COMPATIBLE_CRC
			TheCommandList->appendMessage(gmsg->constructGameMessage());
#else
			// TheSuperHackers @fix stephanmeesters 14/05/2026 Verify accepted type of incoming game messages
			if (isMessageTypeWithinNetworkRange(gmsg->getGameMessageType())) {
				//DEBUG_LOG(("Network::RelayCommandsToCommandList - appending command %d of type %s to command list on frame %d", msg->getCommand()->getID(), gmsg->getCommandAsString(), TheGameLogic->getFrame()));
				TheCommandList->appendMessage(gmsg->constructGameMessage());
			} else {
				DEBUG_LOG(("Network::RelayCommandsToCommandList - rejecting game message from player %d of type %s, which is not a network type.",
					gmsg->getPlayerID(), GameMessage::getCommandTypeAsString(gmsg->getGameMessageType())));
			}
#endif
		} else {
			processFrameSynchronizedNetCommand(msg);
		}
		msg = msg->getNext();
	}

	for (std::list<Int>::iterator selfDestructIt = m_playersToDisconnect.begin(); selfDestructIt != m_playersToDisconnect.end(); ++selfDestructIt)
	{
		//Int playerToDisconnect = *selfDestructIt;
		//GameMessage *msg = newInstance(GameMessage)( GameMessage::MSG_SELF_DESTRUCT );
		//msg->friend_setPlayerIndex(playerToDisconnect);
		//msg->appendBooleanArgument(TRUE);
		//TheCommandList->appendMessage(msg);
	}
	m_playersToDisconnect.clear();

#if !RETAIL_COMPATIBLE_NETWORKING
	decideAbsentPlayers(frame);
#endif

	deleteInstance(netcmdlist);
}

/**
 * This is where network commands that need to be executed on the same frame should be executed.
 */
void Network::processFrameSynchronizedNetCommand(NetCommandRef *msg) {
	NetCommandMsg *cmdMsg = msg->getCommand();
	if (cmdMsg->getNetCommandType() == NETCOMMANDTYPE_PLAYERLEAVE) {
		PlayerLeaveCode retval = m_conMgr->processPlayerLeave((NetPlayerLeaveCommandMsg *)cmdMsg);
		if (retval == PLAYERLEAVECODE_LOCAL) {
			DEBUG_LOG(("Network::processFrameSynchronizedNetCommand - Local player left the game on frame %d.", TheGameLogic->getFrame()));
			m_localStatus = NETLOCALSTATUS_LEFT;
		} else if (retval == PLAYERLEAVECODE_PACKETROUTER) {
			DEBUG_LOG(("Network::processFrameSynchronizedNetCommand - Packet router left the game on frame %d", TheGameLogic->getFrame()));
		} else {
			DEBUG_LOG(("Network::processFrameSynchronizedNetCommand - Client left the game on frame %d", TheGameLogic->getFrame()));
		}
	}
	else if (cmdMsg->getNetCommandType() == NETCOMMANDTYPE_RUNAHEAD) {
		NetRunAheadCommandMsg *netmsg = (NetRunAheadCommandMsg *)cmdMsg;
		processRunAheadCommand(netmsg);
		DEBUG_LOG_LEVEL(DEBUG_LEVEL_NET, ("command to set run ahead to %d and frame rate to %d on frame %d actually executed on frame %d", netmsg->getRunAhead(), netmsg->getFrameRate(), netmsg->getExecutionFrame(), TheGameLogic->getFrame()));
	}
	else if (cmdMsg->getNetCommandType() == NETCOMMANDTYPE_DESTROYPLAYER) {
		NetDestroyPlayerCommandMsg *netmsg = (NetDestroyPlayerCommandMsg *)cmdMsg;
		processDestroyPlayerCommand(netmsg);
	}
}

/// The next frame is due and commands are missing: whose? Only looks, asks nobody for anything.
void Network::noteMissing()
{
	__int64 curTime, frequency;
	QueryPerformanceCounter((LARGE_INTEGER *)&curTime);
	QueryPerformanceFrequency((LARGE_INTEGER *)&frequency);
	const Int waited = (Int)((curTime - m_nextFrameTime) * 1000 / frequency);
	const UnsignedInt now = timeGetTime();
	m_waitMissing = 0;
	for (Int i = 0; i < MAX_SLOTS; ++i)
	{
		if (m_conMgr->isPlayerFrameReady(i, TheGameLogic->getFrame()))
			continue;
		m_waitMissing |= 1u << i;
		m_slotWait[i] = max(m_slotWait[i], waited);
		if (m_conMgr->isPlayerBusy(i))
			m_waitBusy |= 1u << i;
		const UnsignedInt last = m_conMgr->getLastPacketTime(i);
		if (m_conMgr->hasDirectLink(i) && last != 0)
			m_slotSilence[i] = max(m_slotSilence[i], (Int)(now - last));
	}
}

/// One line for a wait that everybody sees. A slow computer: packets or busy notes come, its fps is low. A bad line: no packets.
void Network::logLongWait(Int waited)
{
	const Int MAX_LINES = 30;	// in a minute
	if (++m_longWaitLines > MAX_LINES)
		return;
	char text[400];
	Int used = 0;
	text[0] = 0;
	for (Int i = 0; i < MAX_SLOTS && used < (Int)sizeof(text) - 1; ++i)
	{
		if (m_slotWait[i] < 10)
			continue;
		used += snprintf(text + used, sizeof(text) - used, "; slot %d: %d ms (", i, m_slotWait[i]);
		used = min(used, (Int)sizeof(text) - 1);
		if (m_conMgr->hasDirectLink(i))
			used += snprintf(text + used, sizeof(text) - used, "direct, no packet for %d ms", m_slotSilence[i]);
		else
			used += snprintf(text + used, sizeof(text) - used, "through slot %d", (Int)m_conMgr->getPacketRouterSlot());
		used = min(used, (Int)sizeof(text) - 1);
		const Int fps = m_conMgr->getSlotAverageFPS(i);
		const Int latency = (Int)(m_conMgr->getSlotLatency(i) * 1000.0f);
		if (fps >= 0)
			used += snprintf(text + used, sizeof(text) - used, ", fps %d, latency %d ms", fps, latency);
		used = min(used, (Int)sizeof(text) - 1);
		used += snprintf(text + used, sizeof(text) - used, "%s)", (m_waitBusy & (1u << i)) ? ", its game stood" : "");
		used = min(used, (Int)sizeof(text) - 1);
	}
	char own[64] = "";
	if (m_ownPauseTime != 0 && timeGetTime() - m_ownPauseTime < (UnsignedInt)waited + 3000)
		snprintf(own, sizeof(own), "; this computer itself stood %d ms", m_ownPause);
	MatchLog::event("wait of %d ms%s%s", waited, used > 0 ? text : "; no commands were missing, a lost player is looked after", own);
}

void Network::countWaits(Bool ready)
{
	if (m_localStatus != NETLOCALSTATUS_INGAME || m_nextFrameTime == 0)
	{
		m_isWaiting = FALSE;
		return;
	}
	if (!ready)
	{
		if (!m_isWaiting)
		{
			for (Int i = 0; i < MAX_SLOTS; ++i)
				m_slotWait[i] = m_slotSilence[i] = 0;
			m_waitBusy = 0;
		}
		m_isWaiting = TRUE;
		noteMissing();
		return;
	}
	if (m_isWaiting)
	{
		m_isWaiting = FALSE;
		__int64 curTime, frequency;
		QueryPerformanceCounter((LARGE_INTEGER *)&curTime);
		QueryPerformanceFrequency((LARGE_INTEGER *)&frequency);
		const Int waited = (Int)((curTime - m_nextFrameTime) * 1000 / frequency);
		if (waited >= 10)	// less is not seen, and the main loop comes round only every few ms
		{
			++m_waitCount;
			m_waitTotal += waited;
			m_waitLongest = std::max(m_waitLongest, waited);
			for (Int i = 0; i < MAX_SLOTS; ++i)
			{
				if (m_waitMissing & (1u << i))
					m_slotWait[i] = waited;	// the last ones, the wait ended with them
				if (m_slotWait[i] < 10)
					continue;
				++m_slotWaitCount[i];
				m_slotWaitTotal[i] += m_slotWait[i];
				m_slotWaitLongest[i] = max(m_slotWaitLongest[i], m_slotWait[i]);
			}
			const Int LONG_WAIT = 500;
			if (waited >= LONG_WAIT)
				logLongWait(waited);
		}
	}
	const UnsignedInt now = timeGetTime();
	if (m_waitReportTime == 0)
		m_waitReportTime = now;
	if (now - m_waitReportTime >= 60 * 1000)
	{
		char slots[800];
		Int used = 0;
		slots[0] = 0;
		for (Int i = 0; i < MAX_SLOTS; ++i)
		{
			if (m_slotWaitCount[i] != 0 && used < (Int)sizeof(slots) - 1)
				used = min(used + snprintf(slots + used, sizeof(slots) - used, "; slot %d: %d, %d ms, longest %d", i, m_slotWaitCount[i], m_slotWaitTotal[i], m_slotWaitLongest[i]), (Int)sizeof(slots) - 1);
			m_slotWaitCount[i] = m_slotWaitTotal[i] = m_slotWaitLongest[i] = 0;
		}
		// the packet router hears them of everybody, the other computers of nobody
		for (Int i = 0; i < MAX_SLOTS; ++i)
		{
			const Int fps = m_conMgr->getSlotAverageFPS(i);
			if (fps >= 0 && (i == (Int)getLocalPlayerID() || m_conMgr->isPlayerConnected(i)) && used < (Int)sizeof(slots) - 1)
				used = min(used + snprintf(slots + used, sizeof(slots) - used, "; slot %d fps %d, latency %d ms", i, fps, (Int)(m_conMgr->getSlotLatency(i) * 1000.0f)), (Int)sizeof(slots) - 1);
		}
		m_longWaitLines = 0;
		MatchLog::event("waits for the others in the last minute: %d, together %d ms, longest %d ms; run-ahead %d%s", m_waitCount, m_waitTotal, m_waitLongest, m_runAhead, slots);
		m_waitReportTime = now;
		m_waitCount = m_waitTotal = m_waitLongest = 0;
	}
}

void Network::processRunAheadCommand(NetRunAheadCommandMsg *msg) {
	// TheSuperHackers @security DarBaala 25/12/2026 The same limits as where the packet router makes the values. A run-ahead beyond
	// the frame ring puts commands on the ring slots of other frames, a frame rate of 0 stops the logic.
	m_runAhead = clamp<Int>(MIN_RUNAHEAD, msg->getRunAhead(), MAX_FRAMES_AHEAD / 2);
	m_frameRate = std::max<Int>(msg->getFrameRate(), MIN_LOGIC_FRAMES);
#if RETAIL_COMPATIBLE_NETWORKING
	time_t frameGrouping = (1000 * m_runAhead) / m_frameRate; // number of miliseconds between packet sends
	frameGrouping = frameGrouping / 2; // since we only want the latency for one way to be a factor.
#else
	// TheSuperHackers @tweak One packet per logic frame. The spacing was half of the run-ahead, and that wait is part of the
	// latency that sets the run-ahead, so a higher run-ahead made the packets rarer and the measured latency higher still. A few
	// ms below the frame time, so that a send is not pushed to the next update by the timing of the frames.
	time_t frameGrouping = (1000 / std::max<Int>(m_frameRate, 1)) - 6;
#endif
//	DEBUG_LOG(("Network::processRunAheadCommand - trying to set frame grouping to %d.  run ahead = %d, m_frameRate = %d", frameGrouping, m_runAhead, m_frameRate));
	if (frameGrouping < 1) {
		frameGrouping = 1; // Having a value less than 1 doesn't make sense.
	}
	if (frameGrouping > 500) {
		frameGrouping = 500; // Max of a half a second.
	}
	if (FrameShots::isUnlimitedSpeedTest()) {
		frameGrouping = 1;
	}
	m_conMgr->setFrameGrouping(frameGrouping);
}

void Network::processDestroyPlayerCommand(NetDestroyPlayerCommandMsg *msg)
{
	UnsignedInt slotIndex = msg->getPlayerIndex();
#if !RETAIL_COMPATIBLE_NETWORKING
	if (slotIndex & DESTROYPLAYER_RETURN_FLAG)
	{
		processReturnCommand((Int)(slotIndex & ~DESTROYPLAYER_RETURN_FLAG));
		return;
	}
#endif
	DEBUG_ASSERTCRASH(slotIndex < MAX_SLOTS, ("Bad slot index"));
	if (slotIndex >= MAX_SLOTS)
		return;

#if !RETAIL_COMPATIBLE_NETWORKING
	// TheSuperHackers @feature DarBaala 26/12/2026 The units of a removed player wait for it: it can come back. decideAbsentPlayers
	// gives them away as before, on every computer at the same frame.
	if (ThePlayerList->getPlayerFromSlotIndex(slotIndex) != nullptr)
	{
		if (m_absentSince[slotIndex] == 0)
		{
			m_absentSince[slotIndex] = TheGameLogic->getFrame();
			MatchLog::event("slot %u is absent from frame %u: its units wait up to %u s for its return", slotIndex, m_absentSince[slotIndex], RETURN_ABSENT_TIME / 1000);
			const GameSlot *gone = TheGameInfo ? TheGameInfo->getConstSlot((Int)slotIndex) : nullptr;
			if (gone != nullptr)
			{
				UnicodeString line;
				line.format(MenuText::get(MenuText::NET_ABSENT), gone->getName().str());
				TheInGameUI->messageNoFormat(line);
			}
		}
		return;
	}
#endif
	destroyPlayerOfSlot((Int)slotIndex);
	DEBUG_LOG(("Saw DestroyPlayer from %d about %d for frame %d on frame %d", msg->getPlayerID(), msg->getPlayerIndex(),
		msg->getExecutionFrame(), TheGameLogic->getFrame()));
}

void Network::destroyPlayerOfSlot(Int slotIndex)
{
	Player *pPlayer = ThePlayerList->getPlayerFromSlotIndex(slotIndex);
	if (pPlayer)
	{
		GameMessage *msg = newInstance(GameMessage)(GameMessage::MSG_SELF_DESTRUCT);
#if RETAIL_COMPATIBLE_CRC
		const Bool transferAssets = FALSE;
#else
		const Bool transferAssets = TRUE;
#endif
		msg->appendBooleanArgument(transferAssets);
		msg->friend_setPlayerIndex(pPlayer->getPlayerIndex());
		TheCommandList->appendMessage(msg);
	}
}

/**
 * Service queues, process message stream, etc
 */
void Network::update()
{
//
// 1. Take Commands off TheCommandList, hand them off to the ConnectionManager.
// 2. Call ConnectionManager->update;
// 3. Check to see if all the commands for the next frame are there.
// 4. If all commands are there, put that frame's commands on TheCommandList.
//
	m_frameDataReady = FALSE;
	m_isStalling = FALSE;

	// for the wait log: a pause of this computer makes the others stop, and their commands are missing here right after it
	const UnsignedInt updateTime = timeGetTime();
	const Int OWN_PAUSE = 100;
	if (m_updateTime != 0 && (Int)(updateTime - m_updateTime) >= OWN_PAUSE)
	{
		m_ownPause = (Int)(updateTime - m_updateTime);
		m_ownPauseTime = updateTime;
	}
	m_updateTime = updateTime;

#if defined(RTS_DEBUG)
	if (m_networkOn == FALSE) {
		return;
	}
#endif

	GetCommandsFromCommandList(); // Remove commands from TheCommandList and send them to the connection manager.
	if (m_conMgr != nullptr) {
		if (m_localStatus == NETLOCALSTATUS_INGAME) {
			m_conMgr->updateRunAhead(m_runAhead, m_frameRate, m_didSelfSlug, getExecutionFrame());
			m_didSelfSlug = FALSE;
		}
		//m_conMgr->update(); // Do the priority thing, packetize thing. This also calls the Transport::update function.
									 // depacketizes the incoming packets and puts them on the Network command list.
	}

	liteupdate();

#if !RETAIL_COMPATIBLE_NETWORKING
	// TheSuperHackers @feature The lost player flow decided that this computer leaves: hard limit of a stall, or no connection to anybody.
	if (DisconnectManager::takeLeaveRequest() && (m_localStatus == NETLOCALSTATUS_INGAME)) {
		if (FrameShots::getLanTestSlot() >= 0) {
			printf("lost flow: this computer leaves the match at frame %u\n", TheGameLogic->getFrame());
			fflush(stdout);
		}
		MatchLog::event("back to the menu: the match was left by the lost player flow");
		quitGame();
		return;
	}
	InternetState::update();
	updateLostReturn();
	updateStartAsReturner();
	updateReturn();
#endif

	if (m_localStatus == NETLOCALSTATUS_LEFT) {
		// || (m_localStatus == NETLOCALSTATUS_LEAVING)) {
		endOfGameCheck();
	}

	if (AllCommandsReady(TheGameLogic->getFrame())) {
		// If all the commands are ready for the next frame...
		m_conMgr->handleAllCommandsReady();
		countWaits(TRUE);
//		DEBUG_LOG(("Network::update - frame %d is ready", TheGameLogic->getFrame()));
		if (timeForNewFrame()) {
			// This needs to come after any other pre-frame execution checks as this changes the timing variables.
			RelayCommandsToCommandList(TheGameLogic->getFrame());	// Put the commands for the next frame on TheCommandList.
			m_frameDataReady = TRUE; // Tell the GameEngine to run the commands for the new frame.
		}
	}
	else {
		__int64 curTime;
		QueryPerformanceCounter((LARGE_INTEGER *)&curTime);
		m_isStalling = curTime >= m_nextFrameTime;
		if (m_isStalling)
			countWaits(FALSE);

		if (FrameShots::getLanTestSlot() >= 0 && m_localStatus == NETLOCALSTATUS_INGAME && TheGameLogic->getFrame() > 0) {
			static UnsignedInt stallFrame = 0;
			static UnsignedInt stallTime = 0;
			if (stallFrame != TheGameLogic->getFrame()) {
				stallFrame = TheGameLogic->getFrame();
				stallTime = timeGetTime();
			} else if (timeGetTime() - stallTime > 3000 && m_conMgr != nullptr) {
				stallTime = timeGetTime();
				m_conMgr->printStall();
			}
		}

		// TheSuperHackers @bugfix DarBaala 01/01/2027 After the leave of this player its last frames ran on every round of the main loop,
		// since the picture is no longer tied to the logic: the battle went several times too fast until the menu came.
		if (m_localStatus == NETLOCALSTATUS_LEFT)
			m_frameDataReady = timeForNewFrame();
	}
}

void Network::liteupdate() {

#if defined(RTS_DEBUG)
	if (m_networkOn == FALSE) {
		return;
	}
#endif

	if (m_conMgr != nullptr) {
		if (m_localStatus == NETLOCALSTATUS_PREGAME || m_isResyncing) {
			m_conMgr->update(FALSE);
		} else {
			m_conMgr->update(TRUE);
		}
	}
}

void Network::endOfGameCheck() {
	if (m_conMgr != nullptr) {
		if (m_conMgr->canILeave()) {
			m_conMgr->disconnectLocalPlayer();
			TheGameLogic->exitGame();
			m_localStatus = NETLOCALSTATUS_POSTGAME;

			DEBUG_LOG(("Network::endOfGameCheck - about to show the shell"));
		}
#if defined(RTS_DEBUG)
		else {
			m_conMgr->debugPrintConnectionCommands();
		}
#endif
	}
}

Bool Network::timeForNewFrame() {
	if (FrameShots::isUnlimitedSpeedTest())
		return TRUE;

	__int64 curTime;
	QueryPerformanceCounter((LARGE_INTEGER *)&curTime);
	__int64 frameDelay = m_perfCountFreq / m_frameRate;

	/*
	 * If we're pushing up against the edge of our run ahead, we should slow the framerate down a bit
	 * to avoid being frozen by spikes in network lag.  This will happen if another user's computer is
	 * running too far behind us, so we need to slow down to let them catch up.
	 */
	if (m_conMgr != nullptr) {
		Real cushion = m_conMgr->getMinimumCushion();
		Real runAheadPercentage = m_runAhead * (TheGlobalData->m_networkRunAheadSlack / (Real)100.0); // If we are at least 50% into our slack, we need to slow down.
		if (cushion < runAheadPercentage) {
			__int64 oldFrameDelay = frameDelay;
			frameDelay += oldFrameDelay / 10; // temporarily decrease the frame rate by 20%.
//			DEBUG_LOG(("Average cushion = %f, run ahead percentage = %f.  Adjusting frameDelay from %I64d to %I64d", cushion, runAheadPercentage, oldFrameDelay, frameDelay));
			m_didSelfSlug = TRUE;
//		} else {
//			DEBUG_LOG(("Average cushion = %f, run ahead percentage = %f", cushion, runAheadPercentage));
		}
	}

	// Check to see if we can run another frame.
	if (curTime >= m_nextFrameTime) {
//		DEBUG_LOG(("Allowing a new frame, frameDelay = %I64d, curTime - m_nextFrameTime = %I64d", frameDelay, curTime - m_nextFrameTime));

//		if (m_nextFrameTime + frameDelay < curTime) {
		if ((m_nextFrameTime + (2 * frameDelay)) < curTime) {
			// If we get too far behind on our framerate we need to reset the nextFrameTime thing.
			m_nextFrameTime = curTime;
//			DEBUG_LOG(("Initializing m_nextFrameTime to %I64d", m_nextFrameTime));
		} else {
			// Set the soonest possible starting time for the next frame.
			m_nextFrameTime += frameDelay;
//			DEBUG_LOG(("m_nextFrameTime = %I64d", m_nextFrameTime));
		}

		return TRUE;
	}
//	DEBUG_LOG(("Slowing down frame rate. frame rate = %d, frame delay = %I64d, curTime - m_nextFrameTime = %I64d", m_frameRate, frameDelay, curTime - m_nextFrameTime));
	return FALSE;
}

/**
 * Returns true if the game commands for the next frame have been put on the command list.
 */
Bool Network::isFrameDataReady() {
	return m_frameDataReady;	// after the leave of this player too, see update
}

Bool Network::isStalling()
{
	return m_isStalling;
}

/**
 * returns the number of incoming bytes per second averaged over the last 30 sec.
 */
Real Network::getIncomingBytesPerSecond()
{
	if (m_conMgr)
		return m_conMgr->getIncomingBytesPerSecond();
	else
	  return 0.0;
}

/**
 * returns the number of incoming packets per second averaged over the last 30 sec.
 */
Real Network::getIncomingPacketsPerSecond()
{
	if (m_conMgr)
		return m_conMgr->getIncomingPacketsPerSecond();
	else
	  return 0.0;
}

/**
 * returns the number of outgoing bytes per second averaged over the last 30 sec.
 */
Real Network::getOutgoingBytesPerSecond()
{
	if (m_conMgr)
		return m_conMgr->getOutgoingBytesPerSecond();
	else
	  return 0.0;
}

/**
 * returns the number of outgoing packets per second averaged over the last 30 sec.
 */
Real Network::getOutgoingPacketsPerSecond()
{
	if (m_conMgr)
		return m_conMgr->getOutgoingPacketsPerSecond();
	else
	  return 0.0;
}

/**
 * returns the number of bytes received per second that are not from a generals client averaged over 30 sec.
 */
Real Network::getUnknownBytesPerSecond()
{
	if (m_conMgr)
		return m_conMgr->getUnknownBytesPerSecond();
	else
	  return 0.0;
}

/**
 * returns the number of packets received per second that are not from a generals client averaged over 30 sec.
 */
Real Network::getUnknownPacketsPerSecond()
{
	if (m_conMgr)
		return m_conMgr->getUnknownPacketsPerSecond();
	else
	  return 0.0;
}

/**
 * returns the smallest packet arrival cushion since this was last called.
 */
UnsignedInt Network::getPacketArrivalCushion()
{
	if (m_conMgr)
		return m_conMgr->getPacketArrivalCushion();
	else
		return 0;
}

/**
 * Sends a line of chat to the other players
 */
void Network::sendChat(UnicodeString text, Int playerMask) {
	Int executionFrame = getExecutionFrame();
	m_conMgr->sendChat(text, playerMask, executionFrame);
}

/**
 * Sends a line of chat to the other players using the disconnect manager.
 */
void Network::sendDisconnectChat(UnicodeString text) {
	m_conMgr->sendDisconnectChat(text);
}

// send a file.  woohoo.
void Network::sendFile(AsciiString path, UnsignedByte playerMask, UnsignedShort commandID)
{
	m_conMgr->sendFile(path, playerMask, commandID);
}

// send a file.  woohoo.
UnsignedShort Network::sendFileAnnounce(AsciiString path, UnsignedByte playerMask)
{
	return m_conMgr->sendFileAnnounce(path, playerMask);
}

Int Network::getFileTransferProgress(Int playerID, AsciiString path)
{
	return m_conMgr->getFileTransferProgress(playerID, path);
}

Bool Network::areAllQueuesEmpty()
{
	return m_conMgr->canILeave();
}

/**
 * Quit the game now.  This should only be called from the disconnect screen.
 */
void Network::quitGame() {
	if (m_conMgr != nullptr) {
		m_conMgr->quitGame();
	}

#if !RTS_GENERALS || !RETAIL_COMPATIBLE_CRC
	// Blow up / Transfer your units when you quit.  Like a normal quit menu quit.
	GameMessage *msg = TheMessageStream->appendMessage(GameMessage::MSG_SELF_DESTRUCT);
	msg->appendBooleanArgument(TRUE);
#endif

	TheGameLogic->exitGame();
	m_localStatus = NETLOCALSTATUS_POSTGAME;
	DEBUG_LOG(("Network::quitGame - quitting game..."));
}

void Network::selfDestructPlayer(Int index)
{
	m_playersToDisconnect.push_back(index);
}


Bool Network::isPacketRouter()
{
	return m_conMgr && m_conMgr->isPacketRouter();
}

/**
 * Register a vote towards a player being disconnected.
 */
void Network::voteForPlayerDisconnect(Int slot) {
	if (m_conMgr != nullptr) {
		m_conMgr->voteForPlayerDisconnect(slot);
	}
}

void Network::updateLoadProgress( Int percent )
{
	if (m_conMgr != nullptr) {
		m_conMgr->updateLoadProgress( percent );
	}
}

void Network::loadProgressComplete()
{
	if (m_conMgr != nullptr) {
		m_conMgr->loadProgressComplete();
	}
}

void Network::sendTimeOutGameStart()
{
	if (m_conMgr != nullptr) {
		m_conMgr->sendTimeOutGameStart();
	}
}


UnsignedInt Network::getLocalPlayerID()
{
if (m_conMgr != nullptr) {
		return m_conMgr->getLocalPlayerID();
	}
	return 49;
}
UnicodeString Network::getPlayerName(Int playerNum)
{
	if (playerNum == m_conMgr->getLocalPlayerID()) {
		if (m_localStatus != NETLOCALSTATUS_INGAME) {
			return UnicodeString::TheEmptyString;
		}
	}
	if (m_conMgr != nullptr) {
		return m_conMgr->getPlayerName( playerNum );
	}
	return UnicodeString::TheEmptyString;
}
Int Network::getNumPlayers()
{
	if (m_conMgr != nullptr) {
		return m_conMgr->getNumPlayers();
	}
	return -1;
}

Int Network::getSlotAverageFPS(Int slot) {
	if (m_conMgr != nullptr) {
		return m_conMgr->getSlotAverageFPS(slot);
	}
	return -1;
}

#if defined(RTS_DEBUG)
void Network::toggleNetworkOn() {
	if (m_networkOn == TRUE) {
		m_networkOn = FALSE;
	} else {
		m_networkOn = TRUE;
	}
}
#endif

void Network::notifyOthersOfCurrentFrame() {
	if (m_conMgr != nullptr) {
		m_conMgr->notifyOthersOfCurrentFrame(TheGameLogic->getFrame());
	}
}

void Network::notifyOthersOfNewFrame(UnsignedInt frame) {
	if (m_conMgr != nullptr) {
		m_conMgr->notifyOthersOfNewFrame(frame);
	}
}
