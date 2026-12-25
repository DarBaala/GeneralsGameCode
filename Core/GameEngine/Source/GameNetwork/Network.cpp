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
#include "GameClient/Drawable.h"
#include "GameClient/GameText.h"
#include "GameClient/InGameUI.h"
#include "GameClient/View.h"
#include "GameLogic/Object.h"
#include "GameLogic/SpotRepair.h"
#include "GameNetwork/GameInfo.h"
#include "GameNetwork/DisconnectManager.h"
#include "GameNetwork/Connection.h"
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
	virtual Bool isResyncRequested() const override { return m_resyncRequested; }
	virtual Bool isResyncing() const override { return m_isResyncing; }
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
	Int m_lastExecutionFrame;																	///< The highest frame number that a command could have been executed on.
	Int m_lastFrameCompleted;
	Bool m_didSelfSlug;
	__int64 m_perfCountFreq;														///< The frequency of the performance counter.

	__int64 m_nextFrameTime;														///< When did we execute the last frame?  For slugging the GameLogic...

	Bool m_frameDataReady;																		///< Is the frame data for the next frame ready to be executed by TheGameLogic?
	Bool m_isStalling;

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
	void leaveAfterResync();
	Int m_resyncBytes;
	UnsignedInt m_resyncCount;				///< Number of resyncs in this match.
	UnsignedInt m_resyncFailures;			///< Number of mismatches in a row that came right after a resync.
	UnsignedInt m_lastResyncFrame;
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
	m_resyncBytes = 0;
	m_resyncCount = 0;
	m_resyncFailures = 0;
	m_lastResyncFrame = 0;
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

	m_conMgr = NEW ConnectionManager;
	m_conMgr->init();

	m_lastFrame = 0;
	m_runAhead = min(max(30, MIN_RUNAHEAD), MAX_FRAMES_AHEAD/2); ///< @todo: don't hard-code the run-ahead.
	m_frameRate = 30;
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
	m_spotRepairAllowed = TRUE;
	m_lastRepairWasSpot = FALSE;
	m_lastRepairSkipped = FALSE;
	m_spotRepairCount = 0;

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
		RESYNC_NOTICE_TIME = 5 * 1000,
		RESYNC_DRAW_TIME = 100,
		RESYNC_SILENCE_TIMEOUT = 45 * 1000,			// a computer sends nothing for a while when it loads the map
		SPOT_LOAD_FAILED = 300,									// file progress of a computer whose spot repair did not work
		SPOT_SILENCE_TIMEOUT = 30 * 1000,				// nobody loads a map in the spot repair; a computer that hangs for 20 s must still count
		RESYNC_MAX_SAVE_SIZE = 64 * 1024 * 1024
	};
	static_assert(RESYNC_TRANSFER_LIMIT + 10 * 1000 < RESYNC_HARD_LIMIT, "after the transfer there must be time to load");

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
		path.format("%sSpotRepair.log", TheGlobalData->getPath_UserData().str());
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
	for (UnsignedInt i = 1; i <= max(m_resyncCount, (UnsignedInt)32); ++i)
	{
		DeleteFile(getResyncFilePath(i).str());
		DeleteFile(getSpotFilePath(i, -1).str());
		for (Int slot = 0; slot < MAX_SLOTS; ++slot)
			DeleteFile(getSpotFilePath(i, slot).str());
	}
	DeleteFile(TheGameState->getFilePathInSaveDirectory(RESYNC_SAVE_NAME).str());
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
	extern HWND ApplicationHWnd;
	const Bool escape = !TheGlobalData->m_headless && ApplicationHWnd != nullptr && GetForegroundWindow() == ApplicationHWnd
		&& (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0;
	if (waited > RESYNC_HARD_LIMIT || escape)
	{
		m_resyncAbandoned = TRUE;
		MatchLog::event("repair given up after %u ms: %s", waited, escape ? "the player left with Esc" : "hard limit");
		if (FrameShots::getLanTestSlot() >= 0) { printf("RS %u: repair given up after %u ms (%s)\n", now, waited, escape ? "Esc" : "hard limit"); fflush(stdout); }
		return FALSE;
	}
	if (now - m_resyncLastNotice >= RESYNC_NOTICE_TIME && waited >= RESYNC_NOTICE_TIME)
	{
		m_resyncLastNotice = now;
		UnicodeString silent;
		char logText[200];
		Int used = snprintf(logText, sizeof(logText), "repair waits %u s", waited / 1000);
		for (Int i = 0; i < MAX_SLOTS; ++i)
		{
			if (i == (Int)getLocalPlayerID() || !m_conMgr->isPlayerConnected(i))
				continue;
			const UnsignedInt last = m_conMgr->getLastPacketTime(i);
			if (last != 0 && now - last < 5000)
				continue;
			const GameSlot *slot = TheGameInfo ? TheGameInfo->getConstSlot(i) : nullptr;
			if (!silent.isEmpty())
				silent.concat(L", ");
			silent.concat(slot ? slot->getName() : UnicodeString(L"?"));
			if (used > 0 && used < (Int)sizeof(logText))
				used += snprintf(logText + used, sizeof(logText) - used, "; slot %d silent for %.1f s", i, last ? (now - last) / 1000.0f : -1.0f);
		}
		MatchLog::event("%s", logText);
		UnicodeString line;
		line.format(L"\x0412\x043E\x0441\x0441\x0442\x0430\x043D\x043E\x0432\x043B\x0435\x043D\x0438\x0435: %u \x0441 \x0438\x0437 %u. Esc \x2014 \x0432\x044B\x0439\x0442\x0438 / Repairing: %u s of %u. Esc leaves the match.",
			waited / 1000, (UnsignedInt)RESYNC_HARD_LIMIT / 1000, waited / 1000, (UnsignedInt)RESYNC_HARD_LIMIT / 1000);
		TheInGameUI->message(line);
		if (!silent.isEmpty())
		{
			UnicodeString who;
			who.format(L"\x041C\x043E\x043B\x0447\x0430\x0442 / Silent: %ls", silent.str());
			TheInGameUI->message(who);
		}
	}
	if (m_resyncDrawAllowed && !TheGlobalData->m_headless && now - m_resyncLastDraw >= RESYNC_DRAW_TIME)
	{
		m_resyncLastDraw = now;
		TheDisplay->draw();
	}
#endif
	return TRUE;
}

// TheSuperHackers @feature The repair took too long or the player left it: this computer leaves the match the normal way.
void Network::leaveAfterResync()
{
	MatchLog::event("back to the menu: the repair was given up");
	DisconnectManager::setMatchEndReason(UnicodeString(L"\x0412\x043E\x0441\x0441\x0442\x0430\x043D\x043E\x0432\x043B\x0435\x043D\x0438\x0435 \x0441\x0438\x043D\x0445\x0440\x043E\x043D\x0438\x0437\x0430\x0446\x0438\x0438 \x043D\x0435 \x0443\x0434\x0430\x043B\x043E\x0441\x044C \x0437\x0430 90 \x0441 \x0438\x043B\x0438 \x0431\x044B\x043B\x043E \x043F\x0440\x0435\x0440\x0432\x0430\x043D\x043E. / The repair did not finish within 90 s or was left."));
	quitGame();
}

Bool Network::sendResyncFile(const AsciiString &path)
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
	const Bool result = performResyncSteps();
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

	TheScriptActions->closeWindows( TRUE );
	m_messageWindow = TheWindowManager->winCreateFromScript("Menus/CRCMismatch.wnd");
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
	DEBUG_ASSERTCRASH(slotIndex < MAX_SLOTS, ("Bad slot index"));
	if (slotIndex >= MAX_SLOTS)
		return;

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

	DEBUG_LOG(("Saw DestroyPlayer from %d about %d for frame %d on frame %d", msg->getPlayerID(), msg->getPlayerIndex(),
		msg->getExecutionFrame(), TheGameLogic->getFrame()));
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
#endif

	if (m_localStatus == NETLOCALSTATUS_LEFT) {
		// || (m_localStatus == NETLOCALSTATUS_LEAVING)) {
		endOfGameCheck();
	}

	if (AllCommandsReady(TheGameLogic->getFrame())) {
		// If all the commands are ready for the next frame...
		m_conMgr->handleAllCommandsReady();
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
	return (m_frameDataReady || (m_localStatus == NETLOCALSTATUS_LEFT));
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
