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

#include "GameNetwork/Connection.h"
#include "GameNetwork/networkutil.h"
#include "GameLogic/GameLogic.h"

enum { MaxQuitFlushTime = 30000 }; // wait this many milliseconds at most to retry things before quitting
enum { SILENCE_RESEND_TIME = 2000 }; // a peer silent for so long had a break of the line

// TheSuperHackers @feature Repeats of unacknowledged commands. A lost packet stopped everybody until the retry time had passed
// (0.5 to 2 s), while the run-ahead covers only 0.2 to 0.3 s. Now each command also rides along in the next packets that are sent
// anyway, up to REPEAT_LEVEL_MAX times, so one lost packet is covered by the next one a frame later. Repeats never make a packet
// of their own and take at most REPEAT_BYTES_MAX of a packet. When the line fills up (the round trip time grows above the
// time without queues, or copies have to be sent again after the retry time), fewer repeats are sent, down to none.
static const Int REPEAT_LEVEL_MAX = 2;
static const Int REPEAT_BYTES_MAX = 600;
static const time_t LEVEL_WINDOW_TIME = 2000;			// the repeat level is checked this often
static const time_t MIN_RTT_WINDOW_TIME = 10000;		// the time without queues is the lowest round trip of about this long
static const time_t RETRY_TIME_MIN = 80;

// TheSuperHackers @feature DarBaala 26/12/2026 Pacing of file data. Each connection used to have 48 chunks of about 1 KB in
// flight and sent them again after a fixed 700 ms. On a slow upload the chunks wait longer than that in the queue (ours, the
// modem's), so all of them went out twice or more and the transfer took three times as long. Now the chunks of all receivers
// together are limited by one window: it grows while the round trip of the chunks stays near the round trip without queues
// and shrinks when a queue builds up. A lost chunk does not shrink it: on lines that lose a packet now and then, that kept the
// window small. The retry time of the chunks follows their measured round trip, so a chunk that only waits in a queue is not
// sent twice.
static const Int BULK_WINDOW_START = 32;
static const Int BULK_WINDOW_MIN = 8;
static const Int BULK_WINDOW_MAX = 384;
static const time_t BULK_RETRY_START = 1500;				// before the first sample
static const time_t BULK_RETRY_MIN = 700;
static const time_t BULK_RETRY_MAX = 8000;
static const time_t BULK_IDLE_RESET_TIME = 10000;	// a transfer after this long without chunks starts with a fresh window
static const time_t BULK_SILENT_TIME = 3000;			// chunks in flight and none acknowledged for this long: the receiver is silent
struct BulkPace
{
	Int window;
	Real srtt;
	Real rttVar;
	Real minRtt;
	time_t minRttTime;
	time_t lastCut;
	time_t lastActive;
	Int ackedInWindow;
	Bool wasCut;
};
static BulkPace s_bulkPace = { BULK_WINDOW_START, -1.0f, 0.0f, -1.0f, 0, 0, 0, 0, FALSE };

static void resetBulkPace()
{
	s_bulkPace.window = BULK_WINDOW_START;
	s_bulkPace.srtt = -1.0f;
	s_bulkPace.rttVar = 0.0f;
	s_bulkPace.minRtt = -1.0f;
	s_bulkPace.minRttTime = 0;
	s_bulkPace.lastCut = 0;
	s_bulkPace.ackedInWindow = 0;
	s_bulkPace.wasCut = FALSE;
}

static void cutBulkWindow(time_t now, Int numerator, Int denominator)
{
	// once per round trip: the chunks sent before the cut still come back late
	const time_t spacing = (s_bulkPace.srtt > 0.0f) ? (time_t)s_bulkPace.srtt : BULK_RETRY_START;
	if (now - s_bulkPace.lastCut < spacing)
		return;
	s_bulkPace.window = std::max(BULK_WINDOW_MIN, s_bulkPace.window * numerator / denominator);
	s_bulkPace.lastCut = now;
	s_bulkPace.ackedInWindow = 0;
	s_bulkPace.wasCut = TRUE;
}

static void sampleBulkRoundTrip(Real sample, time_t now)
{
	if (s_bulkPace.srtt < 0.0f) {
		s_bulkPace.srtt = sample;
		s_bulkPace.rttVar = sample / 2.0f;
	} else {
		const Real err = sample - s_bulkPace.srtt;
		s_bulkPace.srtt += err / 8.0f;
		s_bulkPace.rttVar += (fabsf(err) - s_bulkPace.rttVar) / 4.0f;
	}
	if ((s_bulkPace.minRtt < 0.0f) || (sample <= s_bulkPace.minRtt)) {
		s_bulkPace.minRtt = sample;
		s_bulkPace.minRttTime = now;
	} else if ((now - s_bulkPace.minRttTime) > MIN_RTT_WINDOW_TIME) {
		s_bulkPace.minRtt = std::min(s_bulkPace.srtt, sample);
		s_bulkPace.minRttTime = now;
	}
	const Real queueTime = sample - s_bulkPace.minRtt;
	const Real allowed = std::max(150.0f, s_bulkPace.minRtt);
	if (queueTime > allowed) {
		cutBulkWindow(now, 3, 4);
	} else if (queueTime < allowed / 2.0f) {
		// doubling per round trip until the first cut, then one chunk more per window
		if (!s_bulkPace.wasCut) {
			s_bulkPace.window = std::min(BULK_WINDOW_MAX, s_bulkPace.window + 1);
		} else if (++s_bulkPace.ackedInWindow >= s_bulkPace.window) {
			s_bulkPace.window = std::min(BULK_WINDOW_MAX, s_bulkPace.window + 1);
			s_bulkPace.ackedInWindow = 0;
		}
	}
}

static Bool isFileChunk(const NetCommandRef *ref)
{
	return ref->getCommand()->getNetCommandType() == NETCOMMANDTYPE_WRAPPER;
}

Int Connection::getBulkWindow()
{
	return s_bulkPace.window;
}

Int Connection::countBulkChunks(Bool *hasUnsent) const
{
	Int inFlight = 0;
	*hasUnsent = FALSE;
	if (m_netCommandList == nullptr || !m_bulkTransfer || m_isQuitting)
		return 0;
	for (NetCommandRef *ref = m_netCommandList->getFirstMessage(); ref != nullptr; ref = ref->getNext()) {
		if (!isFileChunk(ref))
			continue;
		if (ref->getTimeLastSent() != -1)
			++inFlight;
		else
			*hasUnsent = TRUE;
	}
	return inFlight;
}

void Connection::beginBulkSendPass(Connection *const *connections, Int count)
{
	// A silent receiver (its line broke, its game hangs) would keep its chunks in flight and fill the window, and the live
	// receivers would get nothing. It is left out of the count and of the share; it may keep one chunk out to come back.
	const time_t now = timeGetTime();
	Int inFlight = 0;
	Int waiting = 0;
	Bool silent[MAX_SLOTS] = {};
	for (Int i = 0; i < count && i < MAX_SLOTS; ++i) {
		Connection *c = connections[i];
		if (c == nullptr)
			continue;
		Bool hasUnsent = FALSE;
		const Int chunks = c->countBulkChunks(&hasUnsent);
		if (chunks == 0)
			c->m_bulkBusySince = 0;
		else if (c->m_bulkBusySince == 0)
			c->m_bulkBusySince = now;
		const time_t lastProgress = std::max(c->m_bulkBusySince, c->m_lastChunkAckTime);
		silent[i] = (chunks > 0) && (now - lastProgress > BULK_SILENT_TIME);
		if (silent[i]) {
			c->m_bulkShare = 0;	// it keeps the chunks it has out; their retries probe the line
			continue;
		}
		inFlight += chunks;
		if (hasUnsent)
			++waiting;
	}
	if (inFlight == 0 && waiting == 0) {
		for (Int i = 0; i < count && i < MAX_SLOTS; ++i) {
			if (connections[i] != nullptr && !silent[i])
				connections[i]->m_bulkShare = std::min(BULK_WINDOW_START, s_bulkPace.window);
		}
		return;
	}
	if (s_bulkPace.lastActive != 0 && now - s_bulkPace.lastActive > BULK_IDLE_RESET_TIME) {
		resetBulkPace();
	}
	s_bulkPace.lastActive = now;
	// the free room of the window, shared by the receivers that still have chunks to send
	const Int room = std::max(0, s_bulkPace.window - inFlight);
	const Int share = (waiting > 0 && room > 0) ? std::max(1, (room + waiting - 1) / waiting) : 0;
	for (Int i = 0; i < count && i < MAX_SLOTS; ++i) {
		if (connections[i] != nullptr && !silent[i])
			connections[i]->m_bulkShare = share;
	}
}

/**
 * The constructor.
 */
Connection::Connection() {
	m_transport = nullptr;
	m_user = nullptr;
	m_netCommandList = nullptr;
	m_retryTime = 2000; // set the longest retry time to 2 seconds.
	m_bulkTransfer = FALSE;
	m_lastTimeSent = 0;
	m_frameGrouping = 1;
	m_isQuitting = false;
	m_quitTime = 0;
	m_averageLatency = 0.0f;
	Int i;
	for(i = 0; i < CONNECTION_LATENCY_HISTORY_LENGTH; i++)
	{
		m_latencies[i] = 0.0f;
	}
	m_numRetries = 0;
	m_retryMetricsTime = 0;
	m_srtt = -1.0f;
	m_lastHeard = 0;
	m_rttVar = 0.0f;
	m_minRtt = -1.0f;
	m_minRttTime = 0;
	m_repeatLevel = REPEAT_LEVEL_MAX;
	m_spacingLevel = 0;
	m_levelTime = 0;
	m_levelSkip = FALSE;
	m_levelFirstSends = 0;
	m_levelRetries = 0;
	memset(&m_stats, 0, sizeof(m_stats));
	m_lastChunkAckTime = 0;
	m_bulkShare = BULK_WINDOW_START;
	m_bulkBusySince = 0;
}

/**
 * The destructor.
 */
Connection::~Connection() {
	deleteInstance(m_user);
	m_user = nullptr;

	deleteInstance(m_netCommandList);
	m_netCommandList = nullptr;
}

/**
 * Initialize the connection and any subsystems.
 */
void Connection::init() {
	m_transport = nullptr;

	deleteInstance(m_user);
	m_user = nullptr;

	if (m_netCommandList == nullptr) {
		m_netCommandList = newInstance(NetCommandList);
		m_netCommandList->init();
	}
	m_netCommandList->reset();

	m_lastTimeSent = 0;
	m_frameGrouping = 1;
	m_numRetries = 0;
	m_retryMetricsTime = 0;

	for (Int i = 0; i < CONNECTION_LATENCY_HISTORY_LENGTH; ++i) {
		m_latencies[i] = 0;
	}
	m_averageLatency = 0;
	m_isQuitting = FALSE;
	m_quitTime = 0;

	m_srtt = -1.0f;
	m_lastHeard = 0;
	m_rttVar = 0.0f;
	m_minRtt = -1.0f;
	m_minRttTime = 0;
	m_repeatLevel = REPEAT_LEVEL_MAX;
	m_spacingLevel = 0;
	m_levelTime = 0;
	m_levelSkip = FALSE;
	m_levelFirstSends = 0;
	m_levelRetries = 0;
	memset(&m_stats, 0, sizeof(m_stats));
	m_lastChunkAckTime = 0;
	m_bulkShare = BULK_WINDOW_START;
	m_bulkBusySince = 0;
}

/**
 * Take the connection back to the initial state.
 */
void Connection::reset() {
	init();
}

/**
 * Doesn't really do anything.
 */
void Connection::update() {
}

/**
 * Attach the transport object that this connection should use.
 */
void Connection::attachTransport(Transport *transport) {
	m_transport = transport;
}

/**
 * Assign this connection a user.  This is the user to whome we send all our packetized goodies.
 */
void Connection::setUser(User *user) {
	deleteInstance(m_user);
	m_user = user;
}

/**
 * Return the user object.
 */
User * Connection::getUser() {
	return m_user;
}

/**
 * Add this network command to the send queue for this connection.
 * The relay is the mask specifying the people the person we are sending to should send to.
 * The relay mostly has to do with the packet router.
 */
void Connection::sendNetCommandMsg(NetCommandMsg *msg, UnsignedByte relay) {
	if (m_isQuitting)
		return;

	if (m_netCommandList != nullptr) {
		NetPacket packet;

		// check to see if this command will fit in a packet.  If not, we need to split it up.
		// we are splitting up the command here so that the retry logic will not try to
		// resend the ENTIRE command (i.e. multiple packets work of data) and only do the retry
		// one wrapper command at a time.

		NetCommandRef *tempref = NEW_NETCOMMANDREF(msg);
		if (packet.addCommand(tempref)) {
			deleteInstance(tempref);
			tempref = nullptr;
		} else {
			tempref->setRelay(relay);

			// the message doesn't fit in a single packet, need to split it up.
			if (NetCommandList* list = NetPacket::ConstructBigCommandList(tempref)) {
				for (NetCommandRef* ref1 = list->getFirstMessage(); ref1 != nullptr; ref1 = ref1->getNext()) {
					if (NetCommandRef* ref2 = m_netCommandList->addMessage(ref1->getCommand())) {
						ref2->setRelay(relay);
					}
				}

				deleteInstance(list);
				list = nullptr;
			}

			deleteInstance(tempref);
			tempref = nullptr;

			return;
		}

		// the message fits in a packet, add to the command list normally.
		NetCommandRef *ref = m_netCommandList->addMessage(msg);

		if (ref != nullptr) {

/*
#if defined(RTS_DEBUG)
			if (msg->getNetCommandType() == NETCOMMANDTYPE_GAMECOMMAND) {
				DEBUG_LOG(("Connection::sendNetCommandMsg - added game command %d to net command list for frame %d.",
					msg->getID(), msg->getExecutionFrame()));
			} else if (msg->getNetCommandType() == NETCOMMANDTYPE_FRAMEINFO) {
				DEBUG_LOG(("Connection::sendNetCommandMsg - added frame info for frame %d", msg->getExecutionFrame()));
			}
#endif // RTS_DEBUG
*/

			ref->setRelay(relay);
		}
	}
}

void Connection::clearCommandsExceptFrom( Int playerIndex )
{
	NetCommandRef *tmp = m_netCommandList->getFirstMessage();
	while (tmp)
	{
		NetCommandRef *next = tmp->getNext();
		NetCommandMsg *msg = tmp->getCommand();

		if (msg->getPlayerID() != playerIndex)
		{
			DEBUG_LOG(("Connection::clearCommandsExceptFrom(%d) - clearing a command from player %d for frame %d",
				playerIndex, tmp->getCommand()->getPlayerID(), tmp->getCommand()->getExecutionFrame()));

			m_netCommandList->removeMessage(tmp);
			deleteInstance(tmp);
		}

		tmp = next;
	}
}

Bool Connection::isQueueEmpty() {
	if (m_netCommandList->getFirstMessage() == nullptr) {
		return TRUE;
	}
	return FALSE;
}

void Connection::setQuitting()
{
	m_isQuitting = TRUE;
	m_quitTime = timeGetTime();
	DEBUG_LOG(("Connection::setQuitting() at time %d", m_quitTime));
}

/**
 * This is the good part. We take all the network commands queued up for this connection,
 * packetize them and put them on the transport's send queue for actual sending.
 */
UnsignedInt Connection::doSend() {
	Int numpackets = 0;
	time_t curtime = timeGetTime();
	Bool couldQueue = TRUE;

	// Do this check first, since it's an important fail-safe
	if (m_isQuitting && curtime > m_quitTime + MaxQuitFlushTime)
	{
		DEBUG_LOG(("Timed out a quitting connection.  Deleting all %d messages", m_netCommandList->length()));
		m_netCommandList->reset();
		return 0;
	}

	if (!m_bulkTransfer && (curtime - m_lastTimeSent) < (m_frameGrouping << m_spacingLevel)) {
		return 0;
	}

	const time_t retryTime = getRetryTime();

	// Repeats only ride along in a packet that goes out anyway: there must be a new command or one whose retry time has passed.
	updateRepeatLevel(curtime);
	Bool hasDue = FALSE;
	for (NetCommandRef *ref = m_netCommandList->getFirstMessage(); (ref != nullptr) && (hasDue == FALSE); ref = ref->getNext()) {
		const time_t t = ref->getTimeLastSent();
		hasDue = (t == -1) || ((curtime - t) > getRetryTime(retryTime, ref));
	}
	if (hasDue == FALSE) {
		return 0;
	}
	const Bool mayRepeat = (m_bulkTransfer == FALSE) && (m_repeatLevel > 0);

	// TheSuperHackers @tweak DarBaala 26/12/2026 During a file transfer the game commands and keepalives go first, the file chunks
	// after them, into the room that is left.
	const Int phases = m_bulkTransfer ? 2 : 1;
	for (Int phase = 0; phase < phases; ++phase) {
	// iterate through all the messages and put them into a packet(s).
	NetCommandRef *msg = m_netCommandList->getFirstMessage();

	// TheSuperHackers @bugfix Commands are only taken when their packet can be queued. They counted as sent before, and were missing
	// at the receiver until the retry.
	while ((msg != nullptr) && couldQueue && m_transport->hasSendRoom()) {
		NetPacket packet;
		packet.setAddress(m_user->GetIPAddr(), m_user->GetPort());

		Bool notDone = TRUE;
		Bool repeatRoom = mayRepeat;
		Int repeatBytes = 0;
		// the network thread may send a packet again while the game stops; not one whose keepalive or chat a copy would repeat
		Bool packetResendable = FALSE;
		Bool packetKeepsOut = FALSE;

		// add the command messages until either we run out of messages or the packet is full.
		while ((msg != nullptr) && notDone) {
			NetCommandRef *next = msg->getNext(); // Need this since msg could be deleted

			time_t timeLastSent = msg->getTimeLastSent();

			const Bool isChunk = m_bulkTransfer && isFileChunk(msg);
			if (phases == 2 && isChunk != (phase == 1)) {
				msg = next;
				continue;
			}
			const Bool isNewChunk = isChunk && timeLastSent == -1;
			if (isNewChunk && m_bulkShare <= 0) {
				msg = next;
				continue;
			}

			const Bool isDue = (timeLastSent == -1) || ((curtime - timeLastSent) > getRetryTime(retryTime, msg));
			// a command sent in an earlier packet that is not acknowledged yet
			const Bool isRepeat = (isDue == FALSE) && repeatRoom && (msg->getSendCount() <= m_repeatLevel) && ((curtime - timeLastSent) >= m_frameGrouping);

			if (isDue || isRepeat) {
				const Int lengthBefore = packet.getLength();
				notDone = packet.addCommand(msg);
				if (notDone) {
					if (isNewChunk) {
						--m_bulkShare;
					}
					if (isRepeat) {
						++m_stats.repeats;
						repeatBytes += packet.getLength() - lengthBefore;
						if (repeatBytes >= REPEAT_BYTES_MAX) {
							repeatRoom = FALSE;
						}
					} else if (timeLastSent == -1) {
						++m_stats.firstSends;
						++m_levelFirstSends;
					} else {
						++m_stats.retries;
						++m_levelRetries;
					}
					const NetCommandType addedType = msg->getCommand()->getNetCommandType();
					packetResendable = packetResendable || CommandRequiresAck(msg->getCommand());
					packetKeepsOut = packetKeepsOut || (addedType == NETCOMMANDTYPE_DISCONNECTKEEPALIVE) || (addedType == NETCOMMANDTYPE_DISCONNECTCHAT);
					// the msg command was added to the packet.
					if (CommandRequiresAck(msg->getCommand())) {
						if ((timeLastSent != -1) && (isRepeat == FALSE)) {
							++m_numRetries;
						}
						doRetryMetrics();
						msg->countSend(curtime);
					} else {
						m_netCommandList->removeMessage(msg);
						deleteInstance(msg);
					}
				} else if (isRepeat) {
					// a repeat that does not fit is left out, and no more repeats go into this packet
					repeatRoom = FALSE;
					notDone = TRUE;
				} else if (packet.getNumCommands() > 0) {
					// TheSuperHackers @bugfix The packet is full. This command starts the next one, it was left out until the next send before.
					break;
				}
			}
			msg = next;
		}

		if (msg != nullptr) {
			DEBUG_LOG(("didn't finish sending all commands in connection"));
		}

		++numpackets;

		/// @todo Make the act of giving the transport object a packet to send more efficient.  Make the transport take a NetPacket object rather than the raw data, thus avoiding an extra memcpy.
		if (packet.getNumCommands() > 0) {
			// If the packet actually has any information to give, give it to the transport object
			// for transmission.
			couldQueue = m_transport->queueSend(packet.getAddr(), packet.getPort(), packet.getData(), packet.getLength(), packetResendable && !packetKeepsOut);
			m_lastTimeSent = curtime;
			if (couldQueue) {
				++m_stats.packets;
				m_stats.bytes += packet.getLength();
			}
		} else {
			break;	// nothing more of this phase fits now
		}
	}
	}

	return numpackets;
}

NetCommandRef * Connection::processAck(NetAckStage1CommandMsg *msg) {
	return processAck(msg->getCommandID(), msg->getOriginalPlayerID());
}

NetCommandRef * Connection::processAck(NetAckBothCommandMsg *msg) {
	return processAck(msg->getCommandID(), msg->getOriginalPlayerID());
}

NetCommandRef * Connection::processAck(NetCommandMsg *msg) {
	if (msg->getNetCommandType() == NETCOMMANDTYPE_ACKSTAGE1) {
		NetAckStage1CommandMsg *ackmsg = (NetAckStage1CommandMsg *)msg;
		return processAck(ackmsg);
	}

	if (msg->getNetCommandType() == NETCOMMANDTYPE_ACKBOTH) {
		NetAckBothCommandMsg *ackmsg = (NetAckBothCommandMsg *)msg;
		return processAck(ackmsg);
	}

	return nullptr;
}

/**
 * The person we are sending to has ack'd one of the messages we sent him.
 * Take that message off the list of commands to send.
 */
NetCommandRef * Connection::processAck(UnsignedShort commandID, UnsignedByte originalPlayerID) {
	NetCommandRef *temp = m_netCommandList->getFirstMessage();
	while ((temp != nullptr) && ((temp->getCommand()->getID() != commandID) || (temp->getCommand()->getPlayerID() != originalPlayerID))) {

		// cycle through the commands till we find the one we need to remove.
		// Need to check for both the command ID and the player ID.
		temp = temp->getNext();
	}
	if (temp == nullptr) {
		return nullptr;
	}

#if defined(RTS_DEBUG)
	Bool doDebug = FALSE;
	if (temp->getCommand()->getNetCommandType() == NETCOMMANDTYPE_DISCONNECTFRAME) {
		doDebug = TRUE;
	}
#endif

	Int index = temp->getCommand()->getID() % CONNECTION_LATENCY_HISTORY_LENGTH;
	m_averageLatency -= ((Real)(m_latencies[index])) / CONNECTION_LATENCY_HISTORY_LENGTH;
	// from the first copy: the first acknowledgement that arrives is nearly always the one of the first copy, later ones find nothing
	const time_t firstSent = (temp->getTimeFirstSent() != -1) ? temp->getTimeFirstSent() : temp->getTimeLastSent();
	// TheSuperHackers @tweak Up to the arrival of the acknowledgement, measured by the network thread, not up to the frame that took it apart.
	Real lat = (Real)std::max<time_t>(0, (time_t)Transport::getPacketTime() - firstSent);
	// TheSuperHackers @bugfix Only a command that was not sent again tells the round trip (Karn's rule). After a break of the line
	// the acknowledgements of the commands sent during the break counted as round trips of 30 s and more; the retry time grew to
	// half a minute and more (and doubled with each retry), so the commands lost in the break came only after the player was removed.
	const Bool wasRetried = ((Int)temp->getSendCount() - 1 - m_repeatLevel) > 0;
	// a retried command keeps the old entry of the average
	const Real kept = wasRetried ? (Real)m_latencies[index] : lat;
	m_averageLatency += kept / CONNECTION_LATENCY_HISTORY_LENGTH;
	m_latencies[index] = kept;
	if ((m_bulkTransfer == FALSE) && (firstSent != -1) && !wasRetried) {
		updateRoundTrip(lat);
	}
	if (m_bulkTransfer && isFileChunk(temp)) {
		m_lastChunkAckTime = timeGetTime();
		// only a chunk sent once tells its round trip for sure
		if (temp->getSendCount() == 1 && firstSent != -1) {
			sampleBulkRoundTrip(lat, (time_t)m_lastChunkAckTime);
		}
	}

#if defined(RTS_DEBUG)
	if (doDebug == TRUE) {
		DEBUG_LOG(("Connection::processAck - disconnect frame command %d found, removing from command list.", commandID));
	}
#endif
	m_netCommandList->removeMessage(temp);
	return temp;
}

// TheSuperHackers @tweak A lost packet stops the match for everyone until it is sent again, and that always took 2 seconds.
// The time now follows the measured latency.
time_t Connection::getRetryTime() const {
	if (m_bulkTransfer) {
		if (s_bulkPace.srtt < 0.0f) {
			return BULK_RETRY_START;
		}
		const time_t retryTime = (time_t)(s_bulkPace.srtt + 4.0f * s_bulkPace.rttVar) + 100;
		return std::max<time_t>(BULK_RETRY_MIN, std::min<time_t>(retryTime, BULK_RETRY_MAX));
	}
	if (m_srtt < 0.0f) {
		const time_t retryTime = (time_t)(m_averageLatency * 4.0f) + m_frameGrouping * 2;
		return std::max<time_t>(500, std::min<time_t>(retryTime, m_retryTime));
	}
	// TheSuperHackers @tweak From the round trip time and its spread, as TCP does, instead of four times a long average that the
	// loading phase spoiled. The other side acknowledges with its next packet, so up to one more packet spacing is added.
	const time_t retryTime = (time_t)(m_srtt + std::max(4.0f * m_rttVar, 2.0f * (Real)m_frameGrouping)) + m_frameGrouping;
	// The upper limit grows with a long round trip: a full line answers late, and sending everything again every 2 s fills it further.
	const time_t upper = std::max<time_t>(m_retryTime, (time_t)(m_srtt * 1.5f));
	return std::max<time_t>(std::max<time_t>(RETRY_TIME_MIN, 2 * m_frameGrouping), std::min<time_t>(retryTime, upper));
}

// TheSuperHackers @bugfix Each further retry of the same command waits twice as long (up to 8 times). Repeats of the present
// level do not count. With a full line the retries made it fuller, until the match nearly stood.
time_t Connection::getRetryTime(time_t retryTime, const NetCommandRef *ref) const {
	const Int retries = (Int)ref->getSendCount() - 1 - (m_bulkTransfer ? 0 : m_repeatLevel);
	const time_t wait = retryTime << clamp<Int>(0, retries, 3);
	return m_bulkTransfer ? std::min<time_t>(wait, 2 * BULK_RETRY_MAX) : wait;
}

// TheSuperHackers @bugfix After a break of the line the commands sent during the break waited for their retry time, doubled per
// retry (up to 8 times 2 s), on each connection; on a connection with little traffic the match stood up to 20 s longer. The first
// packet of the peer after a silence makes them due at once. Not for file chunks: those have their own pacing.
void Connection::noteHeard(time_t arrival) {
	const time_t last = m_lastHeard;
	if ((last == 0) || ((Int)(arrival - last) > 0)) {
		m_lastHeard = arrival;
	}
	if ((last == 0) || ((Int)(arrival - last) < (Int)SILENCE_RESEND_TIME) || m_bulkTransfer || (m_netCommandList == nullptr)) {
		return;
	}
	Int count = 0;
	for (NetCommandRef *ref = m_netCommandList->getFirstMessage(); ref != nullptr; ref = ref->getNext()) {
		if (ref->getSendCount() > 0) {
			ref->setTimeLastSent(-1);
			++count;
		}
	}
	// TheSuperHackers @bugfix DarBaala 26/12/2026 The retries of a break are no sign of a full line. They switched the repeats off and
	// spaced the packets out, just when the match had to catch up. The window that holds them does not count.
	m_repeatLevel = REPEAT_LEVEL_MAX;
	m_spacingLevel = 0;
	m_levelTime = 0;
	m_levelSkip = TRUE;
	if (count > 0) {
		DEBUG_LOG(("Connection::noteHeard - heard again after %d ms, %d commands due at once", (Int)(arrival - last), count));
	}
}

void Connection::updateRoundTrip(Real sample) {
	const time_t now = timeGetTime();
	if (m_srtt < 0.0f) {
		m_srtt = sample;
		m_rttVar = sample / 2.0f;
	} else {
		const Real err = sample - m_srtt;
		m_srtt += err / 8.0f;
		m_rttVar += (fabsf(err) - m_rttVar) / 4.0f;
	}
	if ((m_minRtt < 0.0f) || (sample <= m_minRtt)) {
		m_minRtt = sample;
		m_minRttTime = now;
	} else if ((now - m_minRttTime) > MIN_RTT_WINDOW_TIME) {
		// start a new window from the present level; the next lower samples bring it down again
		m_minRtt = std::min(m_srtt, sample);
		m_minRttTime = now;
	}
}

void Connection::updateRepeatLevel(time_t now) {
	if (m_levelTime == 0) {
		m_levelTime = now;
		return;
	}
	if ((now - m_levelTime) < LEVEL_WINDOW_TIME) {
		return;
	}
	if (m_levelSkip) {
		m_levelSkip = FALSE;
		m_levelTime = now;
		m_levelFirstSends = 0;
		m_levelRetries = 0;
		return;
	}
	const Real retryShare = (m_levelFirstSends > 0) ? (Real)m_levelRetries / (Real)m_levelFirstSends : 0.0f;
	const Real queueTime = ((m_srtt >= 0.0f) && (m_minRtt >= 0.0f)) ? m_srtt - m_minRtt : 0.0f;
	const Real base = std::max(m_minRtt, 50.0f);
	Int target = REPEAT_LEVEL_MAX;
	if ((queueTime > std::max(100.0f, base)) || (retryShare > 0.03f)) {
		target = 1;
	}
	if ((queueTime > std::max(250.0f, 2.0f * base)) || (retryShare > 0.10f)) {
		target = 0;
	}
	// TheSuperHackers @tweak If the line stays full without repeats, packets go out less often, so that more commands share one
	// packet and its header: every 2nd, then every 4th packet spacing. Back one step per window once the queue is short.
	if ((target == 0) && (m_repeatLevel == 0)) {
		m_spacingLevel = std::min(m_spacingLevel + 1, 2);
	} else if ((target == REPEAT_LEVEL_MAX) && (m_spacingLevel > 0)) {
		--m_spacingLevel;
		target = 0;
	}
	// fewer repeats at once, more again only one step per window
	if (target < m_repeatLevel) {
		m_repeatLevel = target;
	} else if (target > m_repeatLevel) {
		++m_repeatLevel;
	}
	m_levelTime = now;
	m_levelFirstSends = 0;
	m_levelRetries = 0;
}

void Connection::setFrameGrouping(time_t frameGrouping) {
	m_frameGrouping = frameGrouping;
//	m_retryTime = frameGrouping * 4;
}

void Connection::printQueue() {
	Int count = 0;
	for (NetCommandRef *ref = m_netCommandList->getFirstMessage(); ref != nullptr; ref = ref->getNext()) {
		if (++count <= 12) {
			const NetCommandMsg *msg = ref->getCommand();
			printf("    unsent or not acknowledged: %s from %d id %d frame %d relay %x, sent %d ms ago\n", GetNetCommandTypeAsString(msg->getNetCommandType()),
				(Int)msg->getPlayerID(), (Int)msg->getID(), (Int)msg->getExecutionFrame(), (Int)ref->getRelay(), ref->getTimeLastSent() == -1 ? -1 : (Int)(timeGetTime() - ref->getTimeLastSent()));
		}
	}
	printf("    %d messages in the queue, retry time %d, latency %.1f, last send %d ms ago, room %d, retries %d\n", count, (Int)getRetryTime(), m_averageLatency,
		(Int)(timeGetTime() - m_lastTimeSent), (Int)m_transport->hasSendRoom(), m_numRetries);
	if (m_bulkTransfer) {
		Bool hasUnsent = FALSE;
		const Int inFlight = countBulkChunks(&hasUnsent);
		printf("    file pacing: %d chunks in flight here, unsent %d, share %d, window %d, chunk rtt %.0f+-%.0f (min %.0f), last chunk ack %d ms ago\n", inFlight, (Int)hasUnsent,
			m_bulkShare, s_bulkPace.window, s_bulkPace.srtt, s_bulkPace.rttVar, s_bulkPace.minRtt, m_lastChunkAckTime ? (Int)(timeGetTime() - m_lastChunkAckTime) : -1);
	}
}

void Connection::setBulkTransfer(Bool bulkTransfer) {
	m_bulkTransfer = bulkTransfer;
}

void Connection::dropFileChunks() {
	NetCommandRef *next = nullptr;
	for (NetCommandRef *ref = m_netCommandList->getFirstMessage(); ref != nullptr; ref = next) {
		next = ref->getNext();
		if (isFileChunk(ref)) {
			m_netCommandList->removeMessage(ref);
			deleteInstance(ref);
		}
	}
}

void Connection::doRetryMetrics() {
	static Int numSeconds = 0;
	time_t curTime = timeGetTime();

	if ((curTime - m_retryMetricsTime) > 10000) {
		m_retryMetricsTime = curTime;
		++numSeconds;
//		DEBUG_LOG(("Retries in the last 10 seconds = %d, average latency = %fms", m_numRetries, m_averageLatency));
		m_numRetries = 0;
//		m_retryTime = m_averageLatency * 1.5;
	}
}

#if defined(RTS_DEBUG)
void Connection::debugPrintCommands() {
	NetCommandRef *ref = m_netCommandList->getFirstMessage();
	while (ref != nullptr) {
		DEBUG_LOG(("Connection::debugPrintCommands - ID: %d\tType: %s\tRelay: 0x%X for frame %d",
			ref->getCommand()->getID(), GetNetCommandTypeAsString(ref->getCommand()->getNetCommandType()),
			ref->getRelay(), ref->getCommand()->getExecutionFrame()));
		ref = ref->getNext();
	}
}
#endif
