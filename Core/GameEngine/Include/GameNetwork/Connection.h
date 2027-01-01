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

/**
 * The Connection class handles queues for individual players, one connection per player.
 * Connections are identified by their names (m_name).  This should accommodate changing IPs
 * in the face of modem disconnects, NAT irregularities, etc.
 * Messages can be guaranteed or non-guaranteed, sequenced or not.
 *
 *
 * So how this works is this:
 * The connection contains the incoming and outgoing commands to and from the player this
 * connection object represents.  The incoming packets are separated into the different frames
 * of execution.  This is done for efficiency reasons since we will be keeping track of commands
 * that are to be executed on many different frames, and they will need to be retrieved by the
 * connection manager on a per-frame basis.  We don't really care what frame the outgoing
 * commands are executed on as they all need to be sent out right away to ensure that the commands
 * get to their destination in time.
 */

#pragma once

#include "GameNetwork/NetCommandList.h"
#include "GameNetwork/User.h"
#include "GameNetwork/Transport.h"
#include "GameNetwork/NetPacket.h"

#define CONNECTION_LATENCY_HISTORY_LENGTH 200

class Connection : public MemoryPoolObject
{
	MEMORY_POOL_GLUE_WITH_USERLOOKUP_CREATE(Connection, "Connection")
public:
	Connection();
	//~Connection();

	void update();
	void init();
	void reset();

	UnsignedInt doSend();
	void doRecv();

	Bool allCommandsReady(UnsignedInt frame);
	Bool isQueueEmpty();
	void attachTransport(Transport *transport);
	void setUser(User *user);
	User *getUser();
	void setFrameGrouping(time_t frameGrouping);
	void printQueue();
	/// A packet of this peer arrived. After a silence (a break of the line) all waiting commands are due at once.
	void noteHeard(time_t arrival);
	void dropFileChunks();
	void setBulkTransfer(Bool bulkTransfer);	///< Sends at once, with a limited number of unacknowledged chunks. For large files while the match is paused.

	void sendNetCommandMsg(NetCommandMsg *msg, UnsignedByte relay);

	// These two processAck calls do the same thing, just take different types of ACK commands.
	NetCommandRef * processAck(NetAckBothCommandMsg *msg);
	NetCommandRef * processAck(NetAckStage1CommandMsg *msg);
	NetCommandRef * processAck(NetCommandMsg *msg);
	NetCommandRef * processAck(UnsignedShort commandID, UnsignedByte originalPlayerID);

	void clearCommandsExceptFrom( Int playerIndex );

	void setQuitting();
	Bool isQuitting() { return m_isQuitting; }

#if defined(RTS_DEBUG)
	void debugPrintCommands();
#endif

protected:
	void doRetryMetrics();
	time_t getRetryTime() const;
	time_t getRetryTime(time_t retryTime, const NetCommandRef *ref) const;	///< with the wait growing per retry of this command

	Bool m_isQuitting;
	UnsignedInt m_quitTime;

	Transport *m_transport;
	User *m_user;

	NetCommandList *m_netCommandList;
	time_t m_retryTime;						///< The time between sending retry packets for this connection.  Time is in milliseconds.
	Real m_averageLatency;			///< The average time between sending a command and receiving an ACK.
	Real m_latencies[CONNECTION_LATENCY_HISTORY_LENGTH];	///< List of the last 100 latencies.

	time_t m_frameGrouping;				///< The minimum time between packet sends.
	Bool m_bulkTransfer;
	time_t m_lastTimeSent;				///< The time of the last packet send.
	Int m_numRetries;							///< The number of retries for the last second.
	time_t m_retryMetricsTime;		///< The start time of the current retry metrics thing.

public:
	// TheSuperHackers @feature Round trip time of this connection, from the acknowledgements, apart from the run-ahead.
	Real getRoundTripTime() const { return m_srtt; }
	Real getRoundTripVariance() const { return m_rttVar; }
	Int getRepeatLevel() const { return m_repeatLevel; }
	Int getSpacingLevel() const { return m_spacingLevel; }
	struct Stats
	{
		UnsignedInt firstSends;		///< commands sent for the first time
		UnsignedInt repeats;		///< copies sent in later packets before an acknowledgement could be there
		UnsignedInt retries;		///< copies sent again after the retry time
		UnsignedInt packets;
		UnsignedInt bytes;
	};
	const Stats &getStats() const { return m_stats; }

	// TheSuperHackers @feature DarBaala 26/12/2026 File data is paced for the upload of this computer as a whole: the chunks
	// in flight to all receivers together are limited by a window that follows the measured round trip of the chunks.
	static void beginBulkSendPass(Connection *const *connections, Int count);	///< before doSend of all connections
	time_t getLastChunkAckTime() const { return m_lastChunkAckTime; }			///< the last acknowledged file chunk, 0 = none
	static Int getBulkWindow();

protected:
	void updateRoundTrip(Real sample);
	void updateRepeatLevel(time_t now);
	Int countBulkChunks(Bool *hasUnsent) const;

	time_t m_lastChunkAckTime;
	time_t m_lastHeard;				///< the arrival of the last packet of the peer, 0 = none yet
	Int m_bulkShare;				///< new file chunks this connection may send in the present send pass
	time_t m_bulkBusySince;			///< since when this connection has file chunks in flight, 0 = none

	Real m_srtt;					///< smoothed round trip time in ms, -1 while there is no sample yet
	Real m_rttVar;					///< mean deviation of the round trip time in ms
	Real m_minRtt;					///< the lowest round trip time of the last seconds: the time without queues
	time_t m_minRttTime;
	Int m_repeatLevel;				///< how many packets after the first one repeat an unacknowledged command (0-2)
	Int m_spacingLevel;				///< a full line: packets go out every 2^level packet spacings (0-2)
	time_t m_levelTime;
	UnsignedInt m_levelFirstSends;
	UnsignedInt m_levelRetries;
	Bool m_levelSkip;			///< the present window holds the retries of a break and does not count
	Stats m_stats;
};
