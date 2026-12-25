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

// Transport.h ///////////////////////////////////////////////////////////////
// Transport layer - a thin layer around a UDP socket, with queues.
// Author: Matthew D. Campbell, July 2001

#pragma once

#include "GameNetwork/udp.h"
#include "GameNetwork/NetworkDefs.h"

/**
 * The transport layer handles the UDP socket for the game, and will packetize and
 * de-packetize multiple ACK/CommandPacket/etc packets into larger aggregates.
 *
 * TheSuperHackers @feature The transport of a match can own a network thread (startThread). The thread then reads and
 * writes the socket: it puts what arrives, with the time it arrived, into a queue, and sends what doSend handed over. doRecv
 * and doSend of the main thread only move finished packets between these queues and m_inBuffer / m_outBuffer. When the main
 * thread does not come round for a while (a long frame, the disk), the thread tells the peers that this computer is alive
 * and busy, and sends the last packets again. The thread uses no game state and no memory pool of the game. The transports
 * of the LAN lobby and of NAT have no thread and work as before.
 */
// we only ever allocate one of there, and it is quite large, so we really DON'T want
// it to be a MemoryPoolObject (srj)
class Transport //: public MemoryPoolObject
{
	//MEMORY_POOL_GLUE_WITH_USERLOOKUP_CREATE(Transport, "Transport")
public:

	Transport();
	~Transport();

	Bool init( AsciiString ip, UnsignedShort port );
	Bool init( UnsignedInt ip, UnsignedShort port );
	void reset();
	Bool update();									///< Call this once a GameEngine tick, regardless of whether the frame advances.

	Bool doRecv();		///< call this to service the receive packets
	Bool doSend();		///< call this to service the send queue.

	Bool queueSend(UnsignedInt addr, UnsignedShort port, const UnsignedByte *buf, Int len, Bool resendable = FALSE);	///< Queue a packet for sending to the specified address and port.  This will be sent on the next update() call. A resendable packet may be sent again by the network thread while the main thread stops.

	Bool allowBroadcasts(Bool val) { if (!m_udpsock) return false; return (m_udpsock->AllowBroadcasts(val))?true:false; }

	// Latency insertion and packet loss
	void setLatency( Bool val ) { m_useLatency = val; }
	void setPacketLoss( Bool val ) { m_usePacketLoss = val; }

	// Bandwidth metrics
	Real getIncomingBytesPerSecond();
	Real getIncomingPacketsPerSecond();
	Real getOutgoingBytesPerSecond();
	Real getOutgoingPacketsPerSecond();
	Real getUnknownBytesPerSecond();
	Real getUnknownPacketsPerSecond();

	Bool hasSendRoom() const;						///< Can another packet be queued?

	// ----- Network thread (only the transport of a match) -----
	Bool startThread();								///< after init; FALSE if no thread could be started, the transport then works as before
	void stopThread();								///< sends what is queued, ends the thread; reset() calls it
	Bool hasThread() const { return m_thread != nullptr; }
	/// The main thread came round. inMatch: while it is TRUE and the main thread stops, the thread sends busy notes.
	void setMainAlive(Bool inMatch);
	void setQuiet(Bool quiet);	///< TheSuperHackers @feature only control messages go out (a copy that asks to come back, see MatchReturn)
	/// The addresses of the other players, for busy notes and resends. Times already known for an address stay.
	void setPeers(const UnsignedInt *addr, const UnsignedShort *port, Int count);
	/// When the thread received the last game packet from this address, 0 if none (thread only).
	UnsignedInt getLastReceiveTime(UnsignedInt addr, UnsignedShort port);
	/// When the thread received the last busy note from this address, 0 if none (thread only).
	UnsignedInt getBusyNoteTime(UnsignedInt addr, UnsignedShort port);

	// ----- Control messages of the return into a match -----
	enum { CONTROL_MAX_LENGTH = 160 };	///< bytes of a control message behind its tag
	/// Sends a control message to one address: the CRC and the encryption of a game packet, but a magic number of its own.
	Bool sendControl(UnsignedInt addr, UnsignedShort port, const UnsignedByte *data, Int len);
	/// The next received control message, FALSE if there is none (thread only; without the thread there are none).
	Bool takeControl(UnsignedByte *data, Int *len, UnsignedInt *addr, UnsignedShort *port);

	/// The receive time of the packet the main thread takes apart now (set by the connection manager), else the present time.
	static UnsignedInt getPacketTime();
	static void setPacketTime(UnsignedInt time);

	TransportMessage m_outBuffer[MAX_MESSAGES];
	TransportMessage m_inBuffer[MAX_MESSAGES];
	UnsignedInt m_inTime[MAX_MESSAGES];		///< when the packet in m_inBuffer arrived (with the thread: in the thread)

#if defined(RTS_DEBUG)
	DelayedTransportMessage m_delayedInBuffer[MAX_MESSAGES];
#endif

	UnsignedShort m_port;
private:
	Bool m_winsockInit;
	UDP *m_udpsock;
	class NetworkSimulation *m_netSim; ///< -netSim in test builds, else null.

	Int socketWrite(const unsigned char *msg, UnsignedInt len, UnsignedInt ip, UnsignedShort port);
	Int socketRead(unsigned char *msg, UnsignedInt len, sockaddr_in *from);

	Bool doRecvDirect();	///< reads the socket on the calling thread (no network thread)
	Bool doSendDirect();	///< writes the socket on the calling thread (no network thread)
	void rotateStatistics(UnsignedInt now);

	// Latency insertion and packet loss
	Bool m_useLatency;
	Bool m_usePacketLoss;
	Bool m_outResendable[MAX_MESSAGES];

	// Bandwidth metrics
	UnsignedInt m_incomingBytes[MAX_TRANSPORT_STATISTICS_SECONDS];
	UnsignedInt m_unknownBytes[MAX_TRANSPORT_STATISTICS_SECONDS];
	UnsignedInt m_outgoingBytes[MAX_TRANSPORT_STATISTICS_SECONDS];
	UnsignedInt m_incomingPackets[MAX_TRANSPORT_STATISTICS_SECONDS];
	UnsignedInt m_unknownPackets[MAX_TRANSPORT_STATISTICS_SECONDS];
	UnsignedInt m_outgoingPackets[MAX_TRANSPORT_STATISTICS_SECONDS];
	Int m_statisticsSlot;
	UnsignedInt m_lastSecond;

	Bool isGeneralsPacket( TransportMessage *msg );

	// ----- Network thread -----
	enum
	{
		IN_QUEUE_SIZE = 2048,	///< packets that arrived and wait for the main thread; when full the oldest is dropped
		OUT_QUEUE_SIZE = 512,	///< packets handed over by doSend; when full doSend keeps them in m_outBuffer
		RESEND_KEEP = 4			///< per peer, the last resendable packets that the thread may send again
	};
	enum { CONTROL_QUEUE_SIZE = 32 };	///< control messages that wait for the main thread; when full, new ones are dropped
	struct ControlEntry
	{
		UnsignedByte data[CONTROL_MAX_LENGTH];
		Int len;
		UnsignedInt addr;
		UnsignedShort port;
	};
	struct InEntry
	{
		TransportMessage msg;
		UnsignedInt time;
	};
	struct OutEntry
	{
		TransportMessage msg;	///< encrypted, ready for the socket
		Bool resendable;
	};
	struct ResendEntry
	{
		TransportMessage msg;	///< encrypted
		UnsignedInt sentTime;	///< 0 = empty
	};
	struct Peer
	{
		UnsignedInt addr;
		UnsignedShort port;
		UnsignedInt lastReceive;
		UnsignedInt lastBusyNote;
		ResendEntry resend[RESEND_KEEP];
		Int nextResend;
	};

	static unsigned long __stdcall threadEntry(void *param);
	void threadLoop();
	void threadReceive();
	void threadSend();
	void threadStallWork(UnsignedInt now);
	void sendBusyNotes(UnsignedInt now, UnsignedInt stalledMs);
	void resendRecent(UnsignedInt now);
	Peer *findPeer(UnsignedInt addr, UnsignedShort port);	///< lock held
	void lock();
	void unlock();

	void *m_thread;					///< HANDLE
	void *m_stopEvent;				///< HANDLE
	void *m_sendEvent;				///< HANDLE
	void *m_socketEvent;			///< HANDLE
	void *m_lockStorage;			///< CRITICAL_SECTION, allocated in startThread
	InEntry *m_inQueue;				///< IN_QUEUE_SIZE entries, allocated in startThread
	Int m_inHead;
	Int m_inCount;
	UnsignedInt m_inDropped;
	OutEntry *m_outQueue;			///< OUT_QUEUE_SIZE entries, allocated in startThread
	Int m_outHead;
	Int m_outCount;
	Peer m_peers[MAX_SLOTS];
	Int m_numPeers;
	volatile long m_mainAliveTime;	///< timeGetTime() of the last setMainAlive
	volatile long m_inMatch;
	volatile long m_quiet;	///< setQuiet: game packets, busy notes and resends are dropped, so that the others do not take them for the old copy
	UnsignedInt m_stallStart;		///< thread: the main thread is away since then (0 = not away)
	UnsignedInt m_lastBusyNote;		///< thread
	UnsignedInt m_nextResendTime;	///< thread
	Int m_resendStep;				///< thread
	UnsignedInt m_busyNotesSent;	///< lock held: in the present or last stall
	UnsignedInt m_resendsSent;		///< lock held: in the present or last stall
	UnsignedInt m_lastStallMs;		///< lock held: how long the last stall of the main thread was, seen by the thread
	ControlEntry m_controlQueue[CONTROL_QUEUE_SIZE];	///< lock held
	Int m_controlHead;				///< lock held
	Int m_controlCount;				///< lock held
};
