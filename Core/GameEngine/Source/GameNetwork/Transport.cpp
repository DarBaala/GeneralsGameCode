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

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "Common/crc.h"
#include "Common/CrashRecord.h"
#include "Common/FrameShots.h"
#include "Common/MatchLog.h"
#include "GameNetwork/NetworkSimulation.h"
#include "GameNetwork/Transport.h"
#include "GameNetwork/NetworkInterface.h"


//--------------------------------------------------------------------------
// Packet-level encryption is an XOR operation, for speed reasons.  To get
// the max throughput, we only XOR whole 4-byte words, so the last bytes
// can be non-XOR'd.

// This assumes the buf is a multiple of 4 bytes.  Extra is not encrypted.
static inline void encryptBuf( unsigned char *buf, Int len )
{
	UnsignedInt mask = 0x0000Fade;

	UnsignedInt *uintPtr = (UnsignedInt *) (buf);

	for (int i=0 ; i<len/4 ; i++) {
		*uintPtr = (*uintPtr) ^ mask;
		*uintPtr = htonl(*uintPtr);
		uintPtr++;
		mask += 0x00000321; // just for fun
	}
}

// This assumes the buf is a multiple of 4 bytes.  Extra is not encrypted.
static inline void decryptBuf( unsigned char *buf, Int len )
{
	UnsignedInt mask = 0x0000Fade;

	UnsignedInt *uintPtr = (UnsignedInt *) (buf);

	for (int i=0 ; i<len/4 ; i++) {
		*uintPtr = htonl(*uintPtr);
		*uintPtr = (*uintPtr) ^ mask;
		uintPtr++;
		mask += 0x00000321; // just for fun
	}
}

//--------------------------------------------------------------------------
// Network thread

namespace
{
	// TheSuperHackers @feature A busy note: "this computer is alive, its game is busy". It has the CRC and the encryption of a
	// game packet but its own magic number, so older versions count it as an unknown packet and drop it.
	const UnsignedShort BUSY_NOTE_MAGIC = 0xB051;
	const unsigned char BUSY_NOTE_TAG[4] = { 'N', 'M', 'B', 'Z' };
	const Int BUSY_NOTE_LENGTH = 8;	// tag and how long the main thread has been away, in ms

	const UnsignedInt MAIN_AWAY_TIME = 1000;		// the main thread counts as stopped after this
	const UnsignedInt BUSY_NOTE_INTERVAL = 500;
	const UnsignedInt BUSY_GIVE_UP_TIME = 120000;	// nobody waits this long (the stall hard limit is 90 s): no more notes
	const UnsignedInt RESEND_WINDOW = 3000;		// packets sent this long before the main thread stopped, or later, are sent again
	const UnsignedInt RESEND_GAP_MAX = 4000;
	const DWORD THREAD_WAIT_NETSIM = 5;			// -netSim delays packets: deliver them on time
	const DWORD THREAD_WAIT = 100;
	const DWORD THREAD_STOP_WAIT = 5000;

	UnsignedInt s_packetTime = 0;	// main thread only

	typedef int (WINAPI *EventSelectFunction)(SOCKET, HANDLE, long);

	// WSAEventSelect is in winsock 2, the game uses the header of winsock 1. ws2_32.dll is loaded anyway.
	EventSelectFunction getEventSelect()
	{
		HMODULE module = GetModuleHandleA("ws2_32.dll");
		if (module == nullptr)
			module = LoadLibraryA("ws2_32.dll");
		return (module != nullptr) ? (EventSelectFunction)GetProcAddress(module, "WSAEventSelect") : nullptr;
	}

	SOCKET socketOf(UDP *udp)
	{
		return (SOCKET)(UINT_PTR)(UnsignedInt)udp->getFD();
	}

	Bool crcMatches(const TransportMessage *msg)
	{
		CRC crc;
		crc.computeCRC( (unsigned char *)(&(msg->header.magic)), msg->length + sizeof(TransportMessageHeader) - sizeof(UnsignedInt) );
		return crc.get() == msg->header.crc;
	}

	Bool isBusyNote(const TransportMessage *msg)
	{
		return msg->header.magic == BUSY_NOTE_MAGIC && msg->length == BUSY_NOTE_LENGTH && crcMatches(msg)
			&& memcmp(msg->data, BUSY_NOTE_TAG, sizeof(BUSY_NOTE_TAG)) == 0;
	}

	// TheSuperHackers @feature DarBaala 26/12/2026 A control message of the return into a match (token, request, reply). Like the
	// busy note it has its own magic number, so that older versions drop it and it never reaches the packet parser.
	const UnsignedShort CONTROL_MAGIC = 0xB052;
	const unsigned char CONTROL_TAG[4] = { 'N', 'M', 'R', 'J' };

	Bool isControlMessage(const TransportMessage *msg)
	{
		return msg->header.magic == CONTROL_MAGIC && msg->length > (Int)sizeof(CONTROL_TAG)
			&& msg->length <= (Int)sizeof(CONTROL_TAG) + (Int)Transport::CONTROL_MAX_LENGTH && crcMatches(msg)
			&& memcmp(msg->data, CONTROL_TAG, sizeof(CONTROL_TAG)) == 0;
	}

	// A string read from a received message ends inside the message at the latest.
	void clearTail(TransportMessage &msg)
	{
		if (msg.length >= 0 && msg.length < (Int)sizeof(msg.data))
			memset(msg.data + msg.length, 0, sizeof(msg.data) - msg.length);
		memset(msg.guard, 0, sizeof(msg.guard));
	}
}

UnsignedInt Transport::getPacketTime()
{
	return (s_packetTime != 0) ? s_packetTime : timeGetTime();
}

void Transport::setPacketTime(UnsignedInt time)
{
	s_packetTime = time;
}

//--------------------------------------------------------------------------

Transport::Transport()
{
	m_winsockInit = false;
	m_udpsock = nullptr;
	m_netSim = nullptr;
	m_useLatency = false;
	m_usePacketLoss = false;
	m_port = 0;
	m_statisticsSlot = 0;
	m_lastSecond = 0;

	m_thread = nullptr;
	m_stopEvent = nullptr;
	m_sendEvent = nullptr;
	m_socketEvent = nullptr;
	m_lockStorage = nullptr;
	m_inQueue = nullptr;
	m_inHead = 0;
	m_inCount = 0;
	m_inDropped = 0;
	m_outQueue = nullptr;
	m_outHead = 0;
	m_outCount = 0;
	m_numPeers = 0;
	m_mainAliveTime = 0;
	m_inMatch = 0;
	m_quiet = 0;
	m_stallStart = 0;
	m_lastBusyNote = 0;
	m_nextResendTime = 0;
	m_resendStep = 0;
	m_busyNotesSent = 0;
	m_resendsSent = 0;
	m_lastStallMs = 0;
	m_controlHead = 0;
	m_controlCount = 0;
	memset(m_peers, 0, sizeof(m_peers));

	for (Int i = 0; i < MAX_MESSAGES; ++i)
	{
		m_outBuffer[i].length = 0;
		m_inBuffer[i].length = 0;
		memset(m_inBuffer[i].guard, 0, sizeof(m_inBuffer[i].guard));
		m_inTime[i] = 0;
		m_outResendable[i] = FALSE;
	}
}

// TheSuperHackers @feature All packets go through these two, so that -netSim (test builds only) can delay and lose them.
Int Transport::socketWrite(const unsigned char *msg, UnsignedInt len, UnsignedInt ip, UnsignedShort port)
{
	if (m_netSim != nullptr)
		return m_netSim->write(m_udpsock, msg, len, ip, port);
	return m_udpsock->Write(msg, len, ip, port);
}

Int Transport::socketRead(unsigned char *msg, UnsignedInt len, sockaddr_in *from)
{
	if (m_netSim != nullptr)
		return m_netSim->read(m_udpsock, msg, len, from);
	return m_udpsock->Read(msg, len, from);
}

Transport::~Transport()
{
	reset();
}

Bool Transport::init( AsciiString ip, UnsignedShort port )
{
	return init(ResolveIP(ip), port);
}

Bool Transport::init( UnsignedInt ip, UnsignedShort port )
{
	stopThread();

	// ----- Initialize Winsock -----
	if (!m_winsockInit)
	{
		WORD verReq = MAKEWORD(2, 2);
		WSADATA wsadata;

		int err = WSAStartup(verReq, &wsadata);
		if (err != 0) {
			return false;
		}

		if ((LOBYTE(wsadata.wVersion) != 2) || (HIBYTE(wsadata.wVersion) !=2)) {
			WSACleanup();
			return false;
		}
		m_winsockInit = true;
	}

	// ------- Bind our port --------
	delete m_udpsock;
	m_udpsock = NEW UDP();

	if (!m_udpsock)
		return false;

	int retval = -1;
	time_t now = timeGetTime();
	while ((retval != 0) && ((timeGetTime() - now) < 1000)) {
		retval = m_udpsock->Bind(ip, port);
	}

	if (retval != 0) {
		DEBUG_CRASH(("Could not bind to 0x%8.8X:%d", ip, port));
		DEBUG_LOG(("Transport::init - Failure to bind socket with error code %x", retval));
		delete m_udpsock;
		m_udpsock = nullptr;
		return false;
	}

	// TheSuperHackers @tweak The default of 64 KB overflows when several packets arrive while the game is busy with a slow frame.
	m_udpsock->SetInputBuffer(512 * 1024);
	m_udpsock->SetOutputBuffer(512 * 1024);

	// ------- Clear buffers --------
	int i=0;
	for (; i<MAX_MESSAGES; ++i)
	{
		m_outBuffer[i].length = 0;
		m_inBuffer[i].length = 0;
		memset(m_inBuffer[i].guard, 0, sizeof(m_inBuffer[i].guard));
		m_inTime[i] = 0;
		m_outResendable[i] = FALSE;
#if defined(RTS_DEBUG)
		m_delayedInBuffer[i].message.length = 0;
#endif
	}
	for (i=0; i<MAX_TRANSPORT_STATISTICS_SECONDS; ++i)
	{
		m_incomingBytes[i] = 0;
		m_outgoingBytes[i] = 0;
		m_unknownBytes[i] = 0;
		m_incomingPackets[i] = 0;
		m_outgoingPackets[i] = 0;
		m_unknownPackets[i] = 0;
	}
	m_statisticsSlot = 0;
	m_lastSecond = timeGetTime();

	m_port = port;

	delete m_netSim;
	m_netSim = NetworkSimulation::isEnabled() ? NEW NetworkSimulation(port) : nullptr;

#if defined(RTS_DEBUG)
	if (TheGlobalData->m_latencyAverage > 0 || TheGlobalData->m_latencyNoise)
		m_useLatency = true;

	if (TheGlobalData->m_packetLoss)
		m_usePacketLoss = true;
#endif

	return true;
}

void Transport::reset()
{
	stopThread();

	delete m_netSim;
	m_netSim = nullptr;
	delete m_udpsock;
	m_udpsock = nullptr;

	if (m_winsockInit)
	{
		WSACleanup();
		m_winsockInit = false;
	}
}

Bool Transport::update()
{
	Bool retval = TRUE;
	if (doRecv() == FALSE && m_udpsock && m_udpsock->GetStatus() == UDP::ADDRNOTAVAIL)
	{
		retval = FALSE;
	}
	DEBUG_ASSERTLOG(retval, ("WSA error is %s", GetWSAErrorString(WSAGetLastError()).str()));
	if (doSend() == FALSE && m_udpsock && m_udpsock->GetStatus() == UDP::ADDRNOTAVAIL)
	{
		retval = FALSE;
	}
	DEBUG_ASSERTLOG(retval, ("WSA error is %s", GetWSAErrorString(WSAGetLastError()).str()));
	return retval;
}

void Transport::rotateStatistics(UnsignedInt now)
{
	if (m_lastSecond + 1000 < now)
	{
		m_lastSecond = now;
		const Int slot = (m_statisticsSlot + 1) % MAX_TRANSPORT_STATISTICS_SECONDS;
		m_outgoingPackets[slot] = 0;
		m_outgoingBytes[slot] = 0;
		m_incomingPackets[slot] = 0;
		m_incomingBytes[slot] = 0;
		m_unknownPackets[slot] = 0;
		m_unknownBytes[slot] = 0;
		m_statisticsSlot = slot;
	}
}

Bool Transport::doSend() {
	if (m_thread == nullptr)
		return doSendDirect();

	// hand the queued packets to the network thread; what does not fit stays in m_outBuffer (hasSendRoom)
	lock();
	for (size_t i = 0; i < ARRAY_SIZE(m_outBuffer) && m_outCount < OUT_QUEUE_SIZE; ++i)
	{
		if (m_outBuffer[i].length > 0)
		{
			OutEntry &entry = m_outQueue[(m_outHead + m_outCount) % OUT_QUEUE_SIZE];
			memcpy(&entry.msg, &m_outBuffer[i], sizeof(TransportMessage));
			entry.resendable = m_outResendable[i];
			++m_outCount;
			m_outBuffer[i].length = 0;
		}
	}
	unlock();
	SetEvent((HANDLE)m_sendEvent);
	return TRUE;
}

Bool Transport::doSendDirect() {
	if (!m_udpsock)
	{
		DEBUG_LOG(("Transport::doSend() - m_udpSock is null!"));
		return FALSE;
	}

	Bool retval = TRUE;

	// Statistics gathering
	UnsignedInt now = timeGetTime();
	rotateStatistics(now);

	if (m_netSim != nullptr)
		m_netSim->update(m_udpsock);

	// Send all messages
	for (size_t i = 0; i < ARRAY_SIZE(m_outBuffer); ++i)
	{
		if (m_outBuffer[i].length > 0)
		{
			int bytesSent = 0;
			// TheSuperHackers @info The handling of data sizing of the payload within a UDP packet is confusing due to the current networking implementation
			// The max game packet size needs to be smaller than max udp payload by sizeof(TransportMessageHeader)
			// But the max network message size needs to include the bytes of the transport message header and equal the max udp payload
			// Therefore, transmitted data needs to add the extra bytes of the network header to the payloads length
			int bytesToSend = m_outBuffer[i].length + sizeof(TransportMessageHeader);
			// Send this message
			if ((bytesSent = socketWrite((unsigned char *)(&m_outBuffer[i]), bytesToSend, m_outBuffer[i].addr, m_outBuffer[i].port)) > 0)
			{
				//DEBUG_LOG(("Sending %d bytes to %d.%d.%d.%d:%d", bytesToSend, PRINTF_IP_AS_4_INTS(m_outBuffer[i].addr), m_outBuffer[i].port));
				m_outgoingPackets[m_statisticsSlot]++;
				m_outgoingBytes[m_statisticsSlot] += m_outBuffer[i].length + sizeof(TransportMessageHeader);
				m_outBuffer[i].length = 0;  // Remove from queue
				if (bytesSent != bytesToSend)
				{
					DEBUG_LOG(("Transport::doSend - wanted to send %d bytes, only sent %d bytes to %d.%d.%d.%d:%d",
						bytesToSend, bytesSent,
						PRINTF_IP_AS_4_INTS(m_outBuffer[i].addr), m_outBuffer[i].port));
				}
			}
			else
			{
				//DEBUG_LOG(("Could not write to socket!!!  Not discarding message!"));
				retval = FALSE;
				//DEBUG_LOG(("Transport::doSend returning FALSE"));
			}
		}
	}

#if defined(RTS_DEBUG)
	// Latency simulation - deliver anything we're holding on to that is ready
	if (m_useLatency)
	{
		size_t bufferIndex = 0;

		for (size_t i = 0; i < ARRAY_SIZE(m_delayedInBuffer); ++i)
		{
			if (m_delayedInBuffer[i].message.length > 0 && m_delayedInBuffer[i].deliveryTime <= now)
			{
				for (; bufferIndex < ARRAY_SIZE(m_inBuffer); ++bufferIndex)
				{
					if (m_inBuffer[bufferIndex].length <= 0)
					{
						// Empty slot; use it
						memcpy(&m_inBuffer[bufferIndex], &m_delayedInBuffer[i].message, sizeof(TransportMessage));
						m_inTime[bufferIndex] = now;
						m_delayedInBuffer[i].message.length = 0;
						++bufferIndex;
						break;
					}
				}
			}
		}
	}
#endif
	return retval;
}

Bool Transport::doRecv()
{
	if (m_thread == nullptr)
		return doRecvDirect();

	// take what the network thread received, in the order it arrived
	lock();
	size_t bufferIndex = 0;
	while (m_inCount > 0)
	{
		while (bufferIndex < ARRAY_SIZE(m_inBuffer) && m_inBuffer[bufferIndex].length > 0)
			++bufferIndex;
		if (bufferIndex >= ARRAY_SIZE(m_inBuffer))
			break;
		const InEntry &entry = m_inQueue[m_inHead];
		memcpy(&m_inBuffer[bufferIndex], &entry.msg, sizeof(TransportMessage));
		m_inTime[bufferIndex] = entry.time;
		m_inHead = (m_inHead + 1) % IN_QUEUE_SIZE;
		--m_inCount;
		++bufferIndex;
	}
	unlock();
	return TRUE;
}

Bool Transport::doRecvDirect()
{
	if (!m_udpsock)
	{
		DEBUG_LOG(("Transport::doRecv() - m_udpSock is null!"));
		return FALSE;
	}

	Bool retval = TRUE;

	// Read in anything on our socket
	sockaddr_in from;
	UnsignedInt now = timeGetTime();
	// TheSuperHackers @info The handling of data sizing of the payload within a UDP packet is confusing due to the current networking implementation
	// The max game packet size needs to be smaller than max udp payload by sizeof(TransportMessageHeader)
	// But the max network message size needs to include the bytes of the transport message header and equal the max udp payload
	// Therefore, when receiving data we use the max udp payload size to receive the game packet payload and network header
	TransportMessage incomingMessage;
	unsigned char *buf = (unsigned char *)&incomingMessage;
	int len = MAX_NETWORK_MESSAGE_LEN;
	size_t bufferIndex = 0;
//	DEBUG_LOG(("Transport::doRecv - checking"));
	while ( (len=socketRead(buf, MAX_NETWORK_MESSAGE_LEN, &from)) > 0 )
	{
#if defined(RTS_DEBUG)
		// Packet loss simulation
		if (m_usePacketLoss)
		{
			if ( TheGlobalData->m_packetLoss >= GameClientRandomValue(0, 100) )
			{
				continue;
			}
		}
#endif

		if (FrameShots::isTestPacketLost())
			continue;

//		DEBUG_LOG(("Transport::doRecv - Got something! len = %d", len));
		// Decrypt the packet
		decryptBuf(buf, len);

		incomingMessage.length = len - sizeof(TransportMessageHeader);

		if (len <= sizeof(TransportMessageHeader) || !isGeneralsPacket( &incomingMessage ))
		{
			DEBUG_LOG(("Transport::doRecv - unknownPacket! len = %d", len));
			m_unknownPackets[m_statisticsSlot]++;
			m_unknownBytes[m_statisticsSlot] += len;
			continue;
		}

		// Something there; stick it somewhere
//		DEBUG_LOG(("Saw %d bytes from %d:%d", len, ntohl(from.sin_addr.S_un.S_addr), ntohs(from.sin_port)));
		m_incomingPackets[m_statisticsSlot]++;
		m_incomingBytes[m_statisticsSlot] += len;

		DEBUG_ASSERTCRASH(bufferIndex < MAX_MESSAGES, ("Message lost!"));

#if defined(RTS_DEBUG)
		// Latency simulation
		if (m_useLatency)
		{
			for (; bufferIndex < ARRAY_SIZE(m_delayedInBuffer); ++bufferIndex)
			{
				if (m_delayedInBuffer[bufferIndex].message.length <= 0)
				{
					// Empty slot; use it
					m_delayedInBuffer[bufferIndex].deliveryTime =
						now + TheGlobalData->m_latencyAverage +
						(Int)(TheGlobalData->m_latencyAmplitude * sin(now * TheGlobalData->m_latencyPeriod)) +
						GameClientRandomValue(-TheGlobalData->m_latencyNoise, TheGlobalData->m_latencyNoise);
					m_delayedInBuffer[bufferIndex].message.length = incomingMessage.length;
					m_delayedInBuffer[bufferIndex].message.addr = ntohl(from.sin_addr.S_un.S_addr);
					m_delayedInBuffer[bufferIndex].message.port = ntohs(from.sin_port);
					memcpy(&m_delayedInBuffer[bufferIndex].message, buf, len);
					clearTail(m_delayedInBuffer[bufferIndex].message);
					++bufferIndex;
					break;
				}
			}

			continue;
		}
#endif

		for (; bufferIndex < ARRAY_SIZE(m_inBuffer); ++bufferIndex)
		{
			if (m_inBuffer[bufferIndex].length <= 0)
			{
				// Empty slot; use it
				m_inBuffer[bufferIndex].length = incomingMessage.length;
				m_inBuffer[bufferIndex].addr = ntohl(from.sin_addr.S_un.S_addr);
				m_inBuffer[bufferIndex].port = ntohs(from.sin_port);
				memcpy(&m_inBuffer[bufferIndex], buf, len);
				clearTail(m_inBuffer[bufferIndex]);
				m_inTime[bufferIndex] = now;
				++bufferIndex;
				break;
			}
		}
	}

	if (len == -1) {
		// there was a socket error trying to perform a read.
		//DEBUG_LOG(("Transport::doRecv returning FALSE"));
		retval = FALSE;
	}

	return retval;
}

Bool Transport::hasSendRoom() const
{
	for (size_t i = 0; i < ARRAY_SIZE(m_outBuffer); ++i)
	{
		if (m_outBuffer[i].length <= 0)
			return TRUE;
	}
	return FALSE;
}

Bool Transport::queueSend(UnsignedInt addr, UnsignedShort port, const UnsignedByte *buf, Int len, Bool resendable)
{
	if (len < 1 || len > MAX_PACKET_SIZE)
	{
		DEBUG_LOG(("Transport::queueSend - Invalid Packet size"));
		return false;
	}
	if (m_quiet != 0)
		return true;	// dropped on purpose, see setQuiet

	for (size_t i = 0; i < ARRAY_SIZE(m_outBuffer); ++i)
	{
		if (m_outBuffer[i].length <= 0)
		{
			// Insert data here
			m_outBuffer[i].length = len;
			memcpy(m_outBuffer[i].data, buf, len);
			m_outBuffer[i].addr = addr;
			m_outBuffer[i].port = port;
			m_outBuffer[i].header.magic = GENERALS_MAGIC_NUMBER;
			m_outResendable[i] = resendable;

			CRC crc;
			crc.computeCRC( (unsigned char *)(&(m_outBuffer[i].header.magic)), m_outBuffer[i].length + sizeof(TransportMessageHeader) - sizeof(UnsignedInt) );
			m_outBuffer[i].header.crc = crc.get();

			// Encrypt packet
			encryptBuf((unsigned char *)&m_outBuffer[i], len + sizeof(TransportMessageHeader));

			return true;
		}
	}
	DEBUG_LOG(("Send Queue is getting full, dropping packets"));
	return false;
}

Bool Transport::isGeneralsPacket( TransportMessage *msg )
{
	if (!msg)
		return false;

	if (msg->length < 0 || msg->length > MAX_NETWORK_MESSAGE_LEN)
		return false;

	if (!crcMatches(msg))
		return false;

	if (msg->header.magic != GENERALS_MAGIC_NUMBER)
		return false;

	return true;
}

//--------------------------------------------------------------------------
// Network thread

void Transport::lock()
{
	EnterCriticalSection((CRITICAL_SECTION *)m_lockStorage);
}

void Transport::unlock()
{
	LeaveCriticalSection((CRITICAL_SECTION *)m_lockStorage);
}

Bool Transport::startThread()
{
	if (m_thread != nullptr || m_udpsock == nullptr)
		return FALSE;

	EventSelectFunction eventSelect = getEventSelect();
	if (eventSelect == nullptr)
	{
		DEBUG_LOG(("Transport::startThread - no WSAEventSelect"));
		return FALSE;
	}

	m_stopEvent = CreateEventA(nullptr, TRUE, FALSE, nullptr);
	m_sendEvent = CreateEventA(nullptr, FALSE, FALSE, nullptr);
	m_socketEvent = CreateEventA(nullptr, TRUE, FALSE, nullptr);
	if (m_stopEvent == nullptr || m_sendEvent == nullptr || m_socketEvent == nullptr
		|| eventSelect(socketOf(m_udpsock), (HANDLE)m_socketEvent, FD_READ) != 0)
	{
		DEBUG_LOG(("Transport::startThread - no events, error %d", (Int)GetLastError()));
		if (m_stopEvent != nullptr) CloseHandle((HANDLE)m_stopEvent);
		if (m_sendEvent != nullptr) CloseHandle((HANDLE)m_sendEvent);
		if (m_socketEvent != nullptr) CloseHandle((HANDLE)m_socketEvent);
		m_stopEvent = m_sendEvent = m_socketEvent = nullptr;
		return FALSE;
	}

	CRITICAL_SECTION *criticalSection = new CRITICAL_SECTION;
	InitializeCriticalSection(criticalSection);
	m_lockStorage = criticalSection;
	m_inQueue = new InEntry[IN_QUEUE_SIZE];
	m_outQueue = new OutEntry[OUT_QUEUE_SIZE];
	m_inHead = m_inCount = 0;
	m_inDropped = 0;
	m_outHead = m_outCount = 0;
	m_controlHead = m_controlCount = 0;
	m_mainAliveTime = (long)timeGetTime();
	m_inMatch = 0;
	m_stallStart = 0;
	m_lastBusyNote = 0;
	m_nextResendTime = 0;
	m_resendStep = 0;
	m_busyNotesSent = 0;
	m_resendsSent = 0;
	m_lastStallMs = 0;

	m_thread = CreateThread(nullptr, 64 * 1024, (LPTHREAD_START_ROUTINE)threadEntry, this, 0, nullptr);
	if (m_thread == nullptr)
	{
		DEBUG_LOG(("Transport::startThread - CreateThread failed, error %d", (Int)GetLastError()));
		eventSelect(socketOf(m_udpsock), nullptr, 0);
		CloseHandle((HANDLE)m_stopEvent);
		CloseHandle((HANDLE)m_sendEvent);
		CloseHandle((HANDLE)m_socketEvent);
		m_stopEvent = m_sendEvent = m_socketEvent = nullptr;
		DeleteCriticalSection(criticalSection);
		delete criticalSection;
		m_lockStorage = nullptr;
		delete[] m_inQueue;
		m_inQueue = nullptr;
		delete[] m_outQueue;
		m_outQueue = nullptr;
		return FALSE;
	}
	// the thread only waits on the socket; above normal so that a busy main thread does not delay it
	SetThreadPriority((HANDLE)m_thread, THREAD_PRIORITY_ABOVE_NORMAL);
	DEBUG_LOG(("Transport::startThread - network thread runs on port %d", (Int)m_port));
	return TRUE;
}

void Transport::stopThread()
{
	if (m_thread == nullptr)
		return;

	// the thread sends what doSend handed over (the leave of this player), then ends
	SetEvent((HANDLE)m_stopEvent);
	if (WaitForSingleObject((HANDLE)m_thread, THREAD_STOP_WAIT) != WAIT_OBJECT_0)
	{
		DEBUG_CRASH(("Transport::stopThread - the network thread did not end"));
		// Without -netSim the thread allocates nothing and takes no lock but ours, which goes away right after, so ending it
		// is safe. With -netSim (test builds) it allocates in the delay queue: killing it could leave the allocator lock
		// held, so there it is waited for. The Transport is deleted after this, so the thread can't simply be left running.
		if (m_netSim == nullptr)
			TerminateThread((HANDLE)m_thread, 1);
		else
			WaitForSingleObject((HANDLE)m_thread, INFINITE);
	}
	CloseHandle((HANDLE)m_thread);
	m_thread = nullptr;

	EventSelectFunction eventSelect = getEventSelect();
	if (eventSelect != nullptr && m_udpsock != nullptr)
		eventSelect(socketOf(m_udpsock), nullptr, 0);
	CloseHandle((HANDLE)m_stopEvent);
	CloseHandle((HANDLE)m_sendEvent);
	CloseHandle((HANDLE)m_socketEvent);
	m_stopEvent = m_sendEvent = m_socketEvent = nullptr;

	DeleteCriticalSection((CRITICAL_SECTION *)m_lockStorage);
	delete (CRITICAL_SECTION *)m_lockStorage;
	m_lockStorage = nullptr;
	delete[] m_inQueue;
	m_inQueue = nullptr;
	delete[] m_outQueue;
	m_outQueue = nullptr;
	m_inCount = m_outCount = 0;
}

unsigned long __stdcall Transport::threadEntry(void *param)
{
	((Transport *)param)->threadLoop();
	return 0;
}

void Transport::threadLoop()
{
	HANDLE handles[3] = { (HANDLE)m_stopEvent, (HANDLE)m_socketEvent, (HANDLE)m_sendEvent };
	for (;;)
	{
		const DWORD result = WaitForMultipleObjects(3, handles, FALSE, (m_netSim != nullptr) ? THREAD_WAIT_NETSIM : THREAD_WAIT);
		if (result == WAIT_OBJECT_0)
			break;
		if (result == WAIT_FAILED)
			Sleep(THREAD_WAIT);	// does not happen with valid handles; never spin
		const UnsignedInt now = timeGetTime();
		rotateStatistics(now);
		threadReceive();
		threadSend();
		threadStallWork(now);
	}
	threadSend();
}

void Transport::threadReceive()
{
	ResetEvent((HANDLE)m_socketEvent);	// before reading: what arrives later sets it again

	TransportMessage incoming;
	unsigned char *buf = (unsigned char *)&incoming;
	sockaddr_in from;
	Int len;
	while ((len = socketRead(buf, MAX_NETWORK_MESSAGE_LEN, &from)) > 0)
	{
		const UnsignedInt now = timeGetTime();
		if (FrameShots::isTestPacketLost())
			continue;

		decryptBuf(buf, len);
		incoming.length = len - sizeof(TransportMessageHeader);
		const UnsignedInt addr = ntohl(from.sin_addr.S_un.S_addr);
		const UnsignedShort port = ntohs(from.sin_port);

		if (len > (Int)sizeof(TransportMessageHeader) && isBusyNote(&incoming))
		{
			lock();
			Peer *peer = findPeer(addr, port);
			if (peer != nullptr)
				peer->lastBusyNote = now;
			unlock();
			continue;
		}

		if (len > (Int)sizeof(TransportMessageHeader) && isControlMessage(&incoming))
		{
			lock();
			if (m_controlCount < CONTROL_QUEUE_SIZE)
			{
				ControlEntry &entry = m_controlQueue[(m_controlHead + m_controlCount) % CONTROL_QUEUE_SIZE];
				entry.len = incoming.length - (Int)sizeof(CONTROL_TAG);
				memcpy(entry.data, incoming.data + sizeof(CONTROL_TAG), entry.len);
				entry.addr = addr;
				entry.port = port;
				++m_controlCount;
			}
			unlock();
			continue;
		}

		if (len <= (Int)sizeof(TransportMessageHeader) || !isGeneralsPacket(&incoming))
		{
			m_unknownPackets[m_statisticsSlot]++;
			m_unknownBytes[m_statisticsSlot] += len;
			continue;
		}
		m_incomingPackets[m_statisticsSlot]++;
		m_incomingBytes[m_statisticsSlot] += len;

		// -netSim corrupt/cut (test builds): damage behind the CRC, as a packet built to do harm would be
		if (m_netSim != nullptr)
			m_netSim->damage(incoming.data, incoming.length);

		lock();
		if (m_inCount == IN_QUEUE_SIZE)
		{
			// the main thread has been away for long: the oldest packet goes, its commands come again
			m_inHead = (m_inHead + 1) % IN_QUEUE_SIZE;
			--m_inCount;
			++m_inDropped;
		}
		InEntry &entry = m_inQueue[(m_inHead + m_inCount) % IN_QUEUE_SIZE];
		memcpy(&entry.msg, buf, len);
		entry.msg.length = incoming.length;
		entry.msg.addr = addr;
		entry.msg.port = port;
		clearTail(entry.msg);
		entry.time = now;
		++m_inCount;
		Peer *peer = findPeer(addr, port);
		if (peer != nullptr)
			peer->lastReceive = now;
		unlock();
	}
}

void Transport::threadSend()
{
	const UnsignedInt now = timeGetTime();
	lock();
	while (m_outCount > 0)
	{
		OutEntry &entry = m_outQueue[m_outHead];
		const Int bytes = entry.msg.length + sizeof(TransportMessageHeader);
		if (socketWrite((unsigned char *)&entry.msg, bytes, entry.msg.addr, entry.msg.port) <= 0)
		{
			if (m_netSim == nullptr && m_udpsock->GetStatus() == UDP::WOULDBLOCK)
				break;	// the socket is full: again on the next round
			// TheSuperHackers @bugfix DarBaala 26/12/2026 Any other error (no route to one player) stays: the packet counts as lost. It
			// blocked the packets to all others before.
			m_outHead = (m_outHead + 1) % OUT_QUEUE_SIZE;
			--m_outCount;
			continue;
		}
		m_outgoingPackets[m_statisticsSlot]++;
		m_outgoingBytes[m_statisticsSlot] += bytes;
		if (entry.resendable)
		{
			Peer *peer = findPeer(entry.msg.addr, entry.msg.port);
			if (peer != nullptr)
			{
				ResendEntry &resend = peer->resend[peer->nextResend];
				memcpy(&resend.msg, &entry.msg, sizeof(TransportMessage));
				resend.sentTime = (now != 0) ? now : 1;
				peer->nextResend = (peer->nextResend + 1) % RESEND_KEEP;
			}
		}
		m_outHead = (m_outHead + 1) % OUT_QUEUE_SIZE;
		--m_outCount;
	}
	unlock();

	if (m_netSim != nullptr)
		m_netSim->update(m_udpsock);
}

void Transport::threadStallWork(UnsignedInt now)
{
	const UnsignedInt alive = (UnsignedInt)m_mainAliveTime;
	const UnsignedInt away = ((Int)(now - alive) > 0) ? now - alive : 0;
	if (m_inMatch == 0 || alive == 0 || away < MAIN_AWAY_TIME || CrashRecord::isFatal())
	{
		// after a crash the main thread waits in the crash report: the others must see the silence and go on without us
		if (m_stallStart != 0)
		{
			lock();
			m_lastStallMs = away;
			unlock();
			m_stallStart = 0;
		}
		return;
	}

	if (m_stallStart == 0)
	{
		m_stallStart = now;
		m_lastBusyNote = 0;
		m_resendStep = 0;
		m_nextResendTime = now;
		lock();
		m_busyNotesSent = 0;
		m_resendsSent = 0;
		unlock();
	}
	if (away > BUSY_GIVE_UP_TIME)
		return;

	if (m_lastBusyNote == 0 || now - m_lastBusyNote >= BUSY_NOTE_INTERVAL)
	{
		sendBusyNotes(now, away);
		m_lastBusyNote = now;
	}
	if ((Int)(now - m_nextResendTime) >= 0)
	{
		resendRecent(now);
		const UnsignedInt gap = std::min<UnsignedInt>(500u << std::min(m_resendStep, 3), RESEND_GAP_MAX);
		++m_resendStep;
		m_nextResendTime = now + gap;
	}
}

void Transport::sendBusyNotes(UnsignedInt now, UnsignedInt stalledMs)
{
	if (m_quiet != 0)
		return;
	TransportMessage note;
	note.length = BUSY_NOTE_LENGTH;
	note.header.magic = BUSY_NOTE_MAGIC;
	memcpy(note.data, BUSY_NOTE_TAG, sizeof(BUSY_NOTE_TAG));
	memcpy(note.data + sizeof(BUSY_NOTE_TAG), &stalledMs, sizeof(stalledMs));
	CRC crc;
	crc.computeCRC( (unsigned char *)(&(note.header.magic)), note.length + sizeof(TransportMessageHeader) - sizeof(UnsignedInt) );
	note.header.crc = crc.get();
	const Int bytes = note.length + sizeof(TransportMessageHeader);
	encryptBuf((unsigned char *)&note, bytes);

	lock();
	for (Int i = 0; i < m_numPeers; ++i)
	{
		if (socketWrite((unsigned char *)&note, bytes, m_peers[i].addr, m_peers[i].port) > 0)
		{
			++m_busyNotesSent;
			m_outgoingPackets[m_statisticsSlot]++;
			m_outgoingBytes[m_statisticsSlot] += bytes;
		}
	}
	unlock();
}

void Transport::resendRecent(UnsignedInt now)
{
	if (m_quiet != 0)
		return;
	// the main thread stopped at m_mainAliveTime: the packets sent shortly before, or by this thread after it, may be lost
	const UnsignedInt since = (UnsignedInt)m_mainAliveTime - RESEND_WINDOW;
	lock();
	for (Int i = 0; i < m_numPeers; ++i)
	{
		Peer &peer = m_peers[i];
		for (Int k = 0; k < RESEND_KEEP; ++k)
		{
			// oldest first, as they were sent
			ResendEntry &resend = peer.resend[(peer.nextResend + k) % RESEND_KEEP];
			if (resend.sentTime == 0 || (Int)(resend.sentTime - since) < 0)
				continue;
			const Int bytes = resend.msg.length + sizeof(TransportMessageHeader);
			if (socketWrite((unsigned char *)&resend.msg, bytes, peer.addr, peer.port) > 0)
			{
				++m_resendsSent;
				m_outgoingPackets[m_statisticsSlot]++;
				m_outgoingBytes[m_statisticsSlot] += bytes;
			}
		}
	}
	unlock();
}

Bool Transport::sendControl(UnsignedInt addr, UnsignedShort port, const UnsignedByte *data, Int len)
{
	if (len <= 0 || len > (Int)CONTROL_MAX_LENGTH || m_udpsock == nullptr)
		return FALSE;

	TransportMessage msg;
	msg.length = (Int)sizeof(CONTROL_TAG) + len;
	msg.header.magic = CONTROL_MAGIC;
	memcpy(msg.data, CONTROL_TAG, sizeof(CONTROL_TAG));
	memcpy(msg.data + sizeof(CONTROL_TAG), data, len);
	CRC crc;
	crc.computeCRC( (unsigned char *)(&(msg.header.magic)), msg.length + sizeof(TransportMessageHeader) - sizeof(UnsignedInt) );
	msg.header.crc = crc.get();
	msg.addr = addr;
	msg.port = port;
	const Int bytes = msg.length + sizeof(TransportMessageHeader);
	encryptBuf((unsigned char *)&msg, bytes);

	if (m_thread == nullptr)
		return socketWrite((unsigned char *)&msg, bytes, addr, port) > 0;

	Bool queued = FALSE;
	lock();
	if (m_outCount < OUT_QUEUE_SIZE)
	{
		OutEntry &entry = m_outQueue[(m_outHead + m_outCount) % OUT_QUEUE_SIZE];
		memcpy(&entry.msg, &msg, sizeof(TransportMessage));
		entry.resendable = FALSE;
		++m_outCount;
		queued = TRUE;
	}
	unlock();
	SetEvent((HANDLE)m_sendEvent);
	return queued;
}

Bool Transport::takeControl(UnsignedByte *data, Int *len, UnsignedInt *addr, UnsignedShort *port)
{
	if (m_thread == nullptr)
		return FALSE;
	Bool taken = FALSE;
	lock();
	if (m_controlCount > 0)
	{
		const ControlEntry &entry = m_controlQueue[m_controlHead];
		memcpy(data, entry.data, entry.len);
		*len = entry.len;
		*addr = entry.addr;
		*port = entry.port;
		m_controlHead = (m_controlHead + 1) % CONTROL_QUEUE_SIZE;
		--m_controlCount;
		taken = TRUE;
	}
	unlock();
	return taken;
}

Transport::Peer *Transport::findPeer(UnsignedInt addr, UnsignedShort port)
{
	for (Int i = 0; i < m_numPeers; ++i)
	{
		if (m_peers[i].addr == addr && m_peers[i].port == port)
			return &m_peers[i];
	}
	return nullptr;
}

// A copy started from the return file sends nothing but control messages until it is taken back: its game packets would make
// the others think the old copy is still alive, and they would never remove it.
void Transport::setQuiet(Bool quiet)
{
	InterlockedExchange(&m_quiet, quiet ? 1 : 0);
}

void Transport::setMainAlive(Bool inMatch)
{
	const UnsignedInt now = timeGetTime();
	const UnsignedInt before = (UnsignedInt)InterlockedExchange(&m_mainAliveTime, (long)now);
	InterlockedExchange(&m_inMatch, inMatch ? 1 : 0);
	if (m_thread == nullptr || before == 0 || (Int)(now - before) <= (Int)MAIN_AWAY_TIME)
		return;

	// back after a stop of the main thread: what the network thread did meanwhile
	lock();
	const UnsignedInt notes = m_busyNotesSent;
	const UnsignedInt resends = m_resendsSent;
	const UnsignedInt dropped = m_inDropped;
	unlock();
	MatchLog::event("network thread: the game was busy for %u ms, %u busy notes and %u resends sent, %u received packets dropped so far",
		now - before, notes, resends, dropped);
	if (FrameShots::getLanTestSlot() >= 0)
	{
		printf("NT %u: main thread away %u ms, busy notes %u, resends %u, dropped %u\n", now, now - before, notes, resends, dropped);
		fflush(stdout);
	}
}

void Transport::setPeers(const UnsignedInt *addr, const UnsignedShort *port, Int count)
{
	if (m_thread == nullptr)
		return;
	count = std::min<Int>(count, MAX_SLOTS);

	lock();
	Bool same = (count == m_numPeers);
	for (Int i = 0; i < count && same; ++i)
		same = (m_peers[i].addr == addr[i] && m_peers[i].port == port[i]);
	if (!same)
	{
		// keep what is known of the addresses that stay
		Peer *peers = new Peer[MAX_SLOTS];
		memset(peers, 0, sizeof(Peer) * MAX_SLOTS);
		for (Int i = 0; i < count; ++i)
		{
			const Peer *old = findPeer(addr[i], port[i]);
			if (old != nullptr)
				peers[i] = *old;
			peers[i].addr = addr[i];
			peers[i].port = port[i];
		}
		memcpy(m_peers, peers, sizeof(Peer) * MAX_SLOTS);
		m_numPeers = count;
		delete[] peers;
	}
	unlock();
}

UnsignedInt Transport::getLastReceiveTime(UnsignedInt addr, UnsignedShort port)
{
	if (m_thread == nullptr)
		return 0;
	lock();
	const Peer *peer = findPeer(addr, port);
	const UnsignedInt time = (peer != nullptr) ? peer->lastReceive : 0;
	unlock();
	return time;
}

UnsignedInt Transport::getBusyNoteTime(UnsignedInt addr, UnsignedShort port)
{
	if (m_thread == nullptr)
		return 0;
	lock();
	const Peer *peer = findPeer(addr, port);
	const UnsignedInt time = (peer != nullptr) ? peer->lastBusyNote : 0;
	unlock();
	return time;
}

// Statistics ---------------------------------------------------
Real Transport::getIncomingBytesPerSecond()
{
	Real val = 0.0;
	for (int i=0; i<MAX_TRANSPORT_STATISTICS_SECONDS; ++i)
	{
		if (i != m_statisticsSlot)
			val += m_incomingBytes[i];
	}
	return val / (MAX_TRANSPORT_STATISTICS_SECONDS-1);
}

Real Transport::getIncomingPacketsPerSecond()
{
	Real val = 0.0;
	for (int i=0; i<MAX_TRANSPORT_STATISTICS_SECONDS; ++i)
	{
		if (i != m_statisticsSlot)
			val += m_incomingPackets[i];
	}
	return val / (MAX_TRANSPORT_STATISTICS_SECONDS-1);
}

Real Transport::getOutgoingBytesPerSecond()
{
	Real val = 0.0;
	for (int i=0; i<MAX_TRANSPORT_STATISTICS_SECONDS; ++i)
	{
		if (i != m_statisticsSlot)
			val += m_outgoingBytes[i];
	}
	return val / (MAX_TRANSPORT_STATISTICS_SECONDS-1);
}

Real Transport::getOutgoingPacketsPerSecond()
{
	Real val = 0.0;
	for (int i=0; i<MAX_TRANSPORT_STATISTICS_SECONDS; ++i)
	{
		if (i != m_statisticsSlot)
			val += m_outgoingPackets[i];
	}
	return val / (MAX_TRANSPORT_STATISTICS_SECONDS-1);
}

Real Transport::getUnknownBytesPerSecond()
{
	Real val = 0.0;
	for (int i=0; i<MAX_TRANSPORT_STATISTICS_SECONDS; ++i)
	{
		if (i != m_statisticsSlot)
			val += m_unknownBytes[i];
	}
	return val / (MAX_TRANSPORT_STATISTICS_SECONDS-1);
}

Real Transport::getUnknownPacketsPerSecond()
{
	Real val = 0.0;
	for (int i=0; i<MAX_TRANSPORT_STATISTICS_SECONDS; ++i)
	{
		if (i != m_statisticsSlot)
			val += m_unknownPackets[i];
	}
	return val / (MAX_TRANSPORT_STATISTICS_SECONDS-1);
}



