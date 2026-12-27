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

#include "Common/CrashRecord.h"
#include "Common/FramePacer.h"
#include "Common/MatchLog.h"
#include "Common/Recorder.h"
#include "GameClient/DisconnectMenu.h"
#include "GameClient/InGameUI.h"
#include "GameLogic/GameLogic.h"
#include "GameNetwork/DisconnectManager.h"
#include "GameNetwork/InternetState.h"
#include "GameNetwork/NetworkInterface.h"
#include "GameNetwork/networkutil.h"
#include "GameNetwork/GameSpy/PingThread.h"
#include "GameNetwork/GameSpy/GSConfig.h"

#if !RETAIL_COMPATIBLE_NETWORKING
static const UnsignedInt LEAVE_NOTICE_FRAME = 0xFFFFFFFF;
#include "Common/FrameShots.h"
#define DM_TRACE(x) do { if (FrameShots::getLanTestSlot() >= 0) { printf("DM %u f%u: ", (UnsignedInt)timeGetTime(), TheGameLogic->getFrame()); printf x; printf("\n"); fflush(stdout); } } while (0)

static const time_t LEFT_PLAYER_SCREEN_WAIT_TIME = 200;

// a leave notice of another player only counts once the player itself sent no keepalive for this long
static const time_t LEAVE_NOTICE_QUIET_TIME = 3000;

// TheSuperHackers @feature The flow for a lost player. A player that sends nothing is removed after
// m_networkPlayerTimeoutTime (60 s) as before. A player whose keepalives still come but whose commands for the frame do not
// (one-way loss, a link that only passes small packets) is removed this much later, so that the removal of a lost packet
// router comes first and the commands it relayed can flow again.
static const time_t FRAME_DATA_TIMEOUT_EXTRA = 15000;
// Whatever the reason, no stall of one frame lasts longer: this computer then leaves the match the normal way.
static const time_t STALL_HARD_LIMIT_TIME = 90000;
static const time_t STALL_LIMIT_WARNING_TIME = 80000;
// A player that sent nothing for this long counts as silent for the question whether this computer hears anybody at all.
static const time_t SILENT_PLAYER_TIME = 5000;
static const time_t STALL_LOG_TIME = 10000;
static const time_t STALL_RECORD_TIME = 1000;
// TheSuperHackers @feature A player whose network thread says that its game is busy is not removed by the timeouts, up to this
// stall. Then the usual timeouts count again, from its last real packet, so that a player that does not come back is removed
// before the hard limit ends the match for everyone.
static const time_t BUSY_PROTECT_TIME = STALL_LIMIT_WARNING_TIME - 5000;
static const time_t BUSY_END_GRACE_TIME = 10000;
// When the protection ends, updateBusyPlayers shortens both timeouts of that player to at most BUSY_END_GRACE_TIME, wherever
// they started (with the resends of its network thread the silence timeout starts when the disconnect screen comes on, not at
// its last real packet). So a busy player that does not come back is removed at the latest at a stall of
// BUSY_PROTECT_TIME + BUSY_END_GRACE_TIME, before the hard limit ends the match for everybody.
static_assert(BUSY_PROTECT_TIME + BUSY_END_GRACE_TIME + 5000 <= STALL_HARD_LIMIT_TIME, "a busy player must be removed before the hard limit");
#endif

static Bool s_leaveRequested = FALSE;
static UnicodeString s_matchEndReason;

Bool DisconnectManager::isLost() const
{
#if RETAIL_COMPATIBLE_NETWORKING
	return FALSE;
#else
	return m_lostSince != 0;
#endif
}

Bool DisconnectManager::takeLeaveRequest()
{
	const Bool requested = s_leaveRequested;
	s_leaveRequested = FALSE;
	return requested;
}

void DisconnectManager::setMatchEndReason(const UnicodeString &reason)
{
	s_matchEndReason = reason;
}

UnicodeString DisconnectManager::takeMatchEndReason()
{
	UnicodeString reason = s_matchEndReason;
	s_matchEndReason.clear();
	return reason;
}


DisconnectManager::DisconnectManager()
{
	Int i;
	m_currentPacketRouterIndex = 0;
	m_lastFrame = 0;
	m_lastFrameTime = 0;
	m_lastKeepAliveSendTime = 0;
	for (i = 0; i < MAX_SLOTS; ++i) {
		m_destroySent[i] = FALSE;
	}
	m_haveNotifiedOtherPlayersOfCurrentFrame = FALSE;
	m_timeOfDisconnectScreenOn = 0;

	for( i = 0; i < MAX_SLOTS; ++i) {
		m_packetRouterFallback[i] = 0;
#if RETAIL_COMPATIBLE_NETWORKING
		m_relayFrame[i] = 0;
		m_relayTo[i] = 0;
#else
		m_heldRemovalFrom[i] = -1;
		m_heldRemovalFrame[i] = 0;
#endif
	}

	m_packetRouterTimeout = 0;
	for( i = 0; i < MAX_SLOTS -1; ++i) {
		m_playerTimeouts[i] = 0;
#if !RETAIL_COMPATIBLE_NETWORKING
		m_playerLeft[i] = FALSE;
		m_ownLeaveReceived[i] = FALSE;
#endif
	}
#if !RETAIL_COMPATIBLE_NETWORKING
	m_leftPlayerHold = FALSE;
	for (i = 0; i < MAX_SLOTS - 1; ++i) {
		m_frameWaitStart[i] = 0;
	}
	m_hearsNoOne = FALSE;
	for (i = 0; i < MAX_SLOTS; ++i) {
		m_goneCopy[i] = FALSE;
	}
	m_noConnectionLogged = FALSE;
	m_removalIn = -1;
	m_leaving = FALSE;
	m_stallLogged = FALSE;
	m_lastStallLog = 0;
	m_lastStallRecord = 0;
	m_lastFlowUpdate = 0;
	m_lostSince = 0;
	for (i = 0; i < MAX_SLOTS - 1; ++i) {
		m_busy[i] = FALSE;
	}
#endif

	for( i = 0; i < MAX_SLOTS; ++i) {
		for (Int j = 0; j < MAX_SLOTS; ++j) {
			m_playerVotes[i][j].vote = FALSE;
			m_playerVotes[i][j].frame = 0;
		}
	}
}

DisconnectManager::~DisconnectManager() {
}

void DisconnectManager::printStall(ConnectionManager *conMgr) {
	const time_t now = timeGetTime();
#if !RETAIL_COMPATIBLE_NETWORKING
	const Int actingRouter = getActingPacketRouterSlot(conMgr, -1);
#else
	const Int actingRouter = -1;
#endif
	printf("  disconnect state %d, last frame %u, stalled %d ms, screen on %d ms ago, notified %d, router %d, acting router %d, times %d/%d/%d",
		(Int)m_disconnectState, m_lastFrame, (Int)(now - m_lastFrameTime), m_timeOfDisconnectScreenOn ? (Int)(now - m_timeOfDisconnectScreenOn) : -1,
		(Int)m_haveNotifiedOtherPlayersOfCurrentFrame, (Int)conMgr->getPacketRouterSlot(), actingRouter,
		TheGlobalData->m_networkDisconnectTime, TheGlobalData->m_networkPlayerTimeoutTime, TheGlobalData->m_networkDisconnectScreenNotifyTime);
	for (Int i = 0; i < MAX_SLOTS; ++i) {
		const Int slot = translatedSlotPosition(i, conMgr->getLocalPlayerID());
		if (!m_disconnectFramesReceived[i] && m_disconnectFrames[i] == 0 && (slot == -1 || !conMgr->isPlayerConnected(i)))
			continue;
		printf("\n    player %d: frame %u%s, connected %d", i, m_disconnectFrames[i], m_disconnectFramesReceived[i] ? " (stalled)" : "", (Int)conMgr->isPlayerConnected(i));
		if (slot != -1) {
			printf(", timeout in %d ms, in game %d, votes %d, voted out %d", (Int)(TheGlobalData->m_networkPlayerTimeoutTime - (now - m_playerTimeouts[slot])),
				(Int)isPlayerInGame(slot, conMgr), countVotesForPlayer(i), (Int)isPlayerVotedOut(slot, conMgr));
#if !RETAIL_COMPATIBLE_NETWORKING
			printf(", left %d/%d, held removal from %d", (Int)m_playerLeft[slot], (Int)m_ownLeaveReceived[slot], m_heldRemovalFrom[i]);
#endif
		}
	}
	printf("\n   ");
#if !RETAIL_COMPATIBLE_NETWORKING
	printf(", left player hold %d", (Int)m_leftPlayerHold);
#endif
	printf("\n");
}

void DisconnectManager::init() {
	TheDisconnectMenu->hideScreen(); // make sure the screen starts out hidden.
	m_lastFrame = 0;
	m_lastFrameTime = -1;
	m_lastKeepAliveSendTime = -1;
	m_disconnectState = DISCONNECTSTATETYPE_SCREENOFF;
	m_currentPacketRouterIndex = 0;
	m_timeOfDisconnectScreenOn = 0;

	Int i = 0;
	for (; i < MAX_SLOTS; ++i) {
		for (Int j = 0; j < MAX_SLOTS; ++j) {
			m_playerVotes[i][j].vote = FALSE;
			m_playerVotes[i][j].frame = 0;
		}
	}

	for (i = 0; i < MAX_SLOTS; ++i) {
		m_disconnectFrames[i] = 0;
		m_disconnectFramesReceived[i] = FALSE;
#if RETAIL_COMPATIBLE_NETWORKING
		m_relayFrame[i] = 0;
		m_relayTo[i] = 0;
#else
		m_heldRemovalFrom[i] = -1;
		m_heldRemovalFrame[i] = 0;
#endif
		m_destroySent[i] = FALSE;
	}
#if !RETAIL_COMPATIBLE_NETWORKING
	for (i = 0; i < MAX_SLOTS - 1; ++i) {
		m_playerLeft[i] = FALSE;
		m_ownLeaveReceived[i] = FALSE;
		m_frameWaitStart[i] = 0;
		m_busy[i] = FALSE;
	}
	m_leftPlayerHold = FALSE;
	m_hearsNoOne = FALSE;
	for (i = 0; i < MAX_SLOTS; ++i) {
		m_goneCopy[i] = FALSE;
	}
	m_noConnectionLogged = FALSE;
	m_removalIn = -1;
	m_leaving = FALSE;
	m_stallLogged = FALSE;
	m_lastStallLog = 0;
	m_lastStallRecord = 0;
	m_lastFlowUpdate = 0;
	m_lostSince = 0;
	s_leaveRequested = FALSE;
#endif

	m_pingFrame = 0;
	m_pingsSent = 0;
	m_pingsReceived = 0;
}

void DisconnectManager::update(ConnectionManager *conMgr) {
	if (m_lastFrameTime == -1) {
		m_lastFrameTime = timeGetTime();
	}
#if !RETAIL_COMPATIBLE_NETWORKING
	// a repair or resync has its own limit; its time does not count for the stall of the frame
	if (TheNetwork != nullptr && TheNetwork->isResyncing()) {
		m_lastFrameTime = timeGetTime();
		for (Int i = 0; i < MAX_SLOTS - 1; ++i) {
			m_frameWaitStart[i] = 0;
		}
	}
#endif

#if !RETAIL_COMPATIBLE_NETWORKING
	updateBusyPlayers(conMgr);
#endif

	// The game logic stalls on the frame we are currently waiting for commands on,
	// so we have to check for the current logic frame being one higher than
	// the last one we had the commands ready for.
	if (TheGameLogic->getFrame() == m_lastFrame) {
		time_t curTime = timeGetTime();
		time_t waitTime = TheGlobalData->m_networkDisconnectTime;
#if !RETAIL_COMPATIBLE_NETWORKING
		// the removal of a player that has left runs from the disconnect screen, so a hold brings the screen up at once
		if ((m_leftPlayerHold == TRUE) && (waitTime > LEFT_PLAYER_SCREEN_WAIT_TIME)) {
			waitTime = LEFT_PLAYER_SCREEN_WAIT_TIME;
		}
#endif
		if ((curTime - m_lastFrameTime) > waitTime) {
			if (m_disconnectState == DISCONNECTSTATETYPE_SCREENOFF) {
				turnOnScreen(conMgr);
			}
			sendKeepAlive(conMgr);
		}
#if !RETAIL_COMPATIBLE_NETWORKING
		updateStallFlow(conMgr, curTime - m_lastFrameTime);
#endif
	} else {
		nextFrame(TheGameLogic->getFrame(), conMgr);
	}

#if RETAIL_COMPATIBLE_NETWORKING
	sendPendingRelays(conMgr);
#else
	processHeldRemovals(conMgr);
	TheFramePacer->setWaitingForPlayers(m_disconnectState == DISCONNECTSTATETYPE_SCREENON || (TheNetwork != nullptr && TheNetwork->isResyncing()));
#endif

	if (m_disconnectState != DISCONNECTSTATETYPE_SCREENOFF) {
		updateDisconnectStatus(conMgr);
#if !RETAIL_COMPATIBLE_NETWORKING
		updateWaitText(conMgr);
#endif

		// check to see if we need to send pings
		if (m_pingFrame < TheGameLogic->getFrame())
		{
			time_t curTime = timeGetTime();
			if ((curTime - m_lastFrameTime) > 10000) /// @todo: plug in some better measure here
			{
				m_pingFrame = TheGameLogic->getFrame();
				m_pingsSent = 0;
				m_pingsReceived = 0;

				// Send the pings
				// TheSuperHackers @bugfix DarBaala 23/12/2026 The downloaded configuration can be missing or have no ping servers.
				AsciiStringList pingServers;
				if (ThePinger && TheGameSpyConfig)
				{
					pingServers = TheGameSpyConfig->getPingServers();
				}
				if (!pingServers.empty())
				{
					//use next ping server
					static size_t serverIndex = 0;
					serverIndex++;

					if( serverIndex >= pingServers.size() )
						serverIndex = 0;  //wrap back to first ping server

					std::list<AsciiString>::iterator it = pingServers.begin();
					for( size_t i = 0;  i < serverIndex;  i++ )
						it++;

					PingRequest req;
					req.hostname = it->str();
					req.repetitions = 5;
					req.timeout = 2000;
					m_pingsSent = req.repetitions;
					ThePinger->addRequest(req);
					DEBUG_LOG(("DisconnectManager::update() - requesting %d pings of %d from %s",
						req.repetitions, req.timeout, req.hostname.c_str()));
				}
			}
		}

		// update the ping thread, tracking pings if we are on the same frame
		if (ThePinger)
		{
			PingResponse resp;
			while (ThePinger->getResponse(resp))
			{
				if (m_pingFrame != TheGameLogic->getFrame())
				{
					// wrong frame - we're not pinging yet
					DEBUG_LOG(("DisconnectManager::update() - discarding ping of %d from %s (%d reps)",
						resp.avgPing, resp.hostname.c_str(), resp.repetitions));
				}
				else
				{
					// right frame
					DEBUG_LOG(("DisconnectManager::update() - keeping ping of %d from %s (%d reps)",
						resp.avgPing, resp.hostname.c_str(), resp.repetitions));
					if (resp.avgPing < 2000)
					{
						m_pingsReceived += resp.repetitions;
					}
				}
			}
		}
	}
}

UnsignedInt DisconnectManager::getPingFrame()
{
	return m_pingFrame;
}

Int DisconnectManager::getPingsSent()
{
	return m_pingsSent;
}

Int DisconnectManager::getPingsReceived()
{
	return m_pingsReceived;
}


void DisconnectManager::updateDisconnectStatus(ConnectionManager *conMgr) {
	m_removalIn = -1;
	for (Int i = 0; i < MAX_SLOTS; ++i) {
		if (conMgr->isPlayerConnected(i)) {
			Int slot = translatedSlotPosition(i, conMgr->getLocalPlayerID());
			if (slot != -1) {
				time_t curTime = timeGetTime();
				time_t newTime = TheGlobalData->m_networkPlayerTimeoutTime - (curTime - m_playerTimeouts[slot]);
#if !RETAIL_COMPATIBLE_NETWORKING
				if (hasPlayerLeft(slot) == TRUE) {
					newTime = -1;
				}
				if (m_playerLeft[slot] == TRUE) {
					// a player that has left is removed on a frame agreed with everyone, so the frames are synced up right away
					if (m_haveNotifiedOtherPlayersOfCurrentFrame == FALSE) {
						TheNetwork->notifyOthersOfCurrentFrame();
						m_haveNotifiedOtherPlayersOfCurrentFrame = TRUE;
					}
				}
#endif

// if someone is more than 2/3 timed out, lets get our frame numbers sync'd up.  Also if someone is voted out
// lets do the same thing.

				if (m_haveNotifiedOtherPlayersOfCurrentFrame == FALSE) {
					if ((newTime < TheGlobalData->m_networkPlayerTimeoutTime / 3) || (isPlayerVotedOut(slot, conMgr) == TRUE)) {
						TheNetwork->notifyOthersOfCurrentFrame();
						m_haveNotifiedOtherPlayersOfCurrentFrame = TRUE;
					}

					DEBUG_LOG(("DisconnectManager::updateDisconnectStatus - curTime = %d, m_timeOfDisconnectScreenOn = %d, curTime - m_timeOfDisconnectScreenOn = %d", curTime, m_timeOfDisconnectScreenOn, curTime - m_timeOfDisconnectScreenOn));

					if (m_timeOfDisconnectScreenOn != 0) {
						if ((curTime - m_timeOfDisconnectScreenOn) > TheGlobalData->m_networkDisconnectScreenNotifyTime) {
							TheNetwork->notifyOthersOfCurrentFrame();
							m_haveNotifiedOtherPlayersOfCurrentFrame = TRUE;
						}
					}
				}

#if !RETAIL_COMPATIBLE_NETWORKING
				if (m_frameWaitStart[slot] != 0) {
					const time_t frameTime = TheGlobalData->m_networkPlayerTimeoutTime + FRAME_DATA_TIMEOUT_EXTRA - (curTime - m_frameWaitStart[slot]);
					if (frameTime < newTime) {
						newTime = frameTime;
					}
				}
				if ((m_busy[slot] == TRUE) && (hasPlayerLeft(slot) == FALSE) && (isPlayerVotedOut(slot, conMgr) == FALSE)) {
					// alive, its game is busy: no timeout, the hard limit still counts
					continue;
				}
				if ((m_lostSince != 0) || (m_hearsNoOne == TRUE)) {
					// this computer is the lost one: it does not remove the others and continue alone
					continue;
				}
#endif
				if ((newTime < 0) || (isPlayerVotedOut(slot, conMgr) == TRUE)) {
					newTime = 0;
					DEBUG_LOG(("DisconnectManager::updateDisconnectStatus - player %d(translated slot %d) has been voted out or timed out", i, slot));
					if (allOnSameFrame(conMgr) == TRUE) {
						DEBUG_LOG(("DisconnectManager::updateDisconnectStatus - all on same frame"));
						if (isLocalPlayerNextPacketRouter(conMgr) == TRUE) {
							DEBUG_LOG(("DisconnectManager::updateDisconnectStatus - local player is next packet router"));
							DEBUG_LOG(("DisconnectManager::updateDisconnectStatus - about to do the disconnect procedure for player %d", i));
							sendDisconnectCommand(i, conMgr);
							disconnectPlayer(i, conMgr);
							sendPlayerDestruct(i, conMgr);
						} else {
							DEBUG_LOG(("DisconnectManager::updateDisconnectStatus - local player is not the next packet router"));
						}
					} else {
						DEBUG_LOG(("DisconnectManager::updateDisconnectStatus - not all on same frame"));
					}
				}
				if ((m_removalIn < 0) || (newTime < m_removalIn)) {
					m_removalIn = newTime;
				}
			}
		}
	}
}

void DisconnectManager::updateWaitForPacketRouter(ConnectionManager *conMgr) {
/*
	time_t curTime = timeGetTime();
	time_t newTime = TheGlobalData->m_networkPlayerTimeoutTime - (curTime - m_packetRouterTimeout);
	if (newTime < 0) {
		newTime = 0;

		// The guy that we were hoping would be the new packet router isn't.  We're screwed, get out of the game.

		DEBUG_LOG(("DisconnectManager::updateWaitForPacketRouter - timed out waiting for new packet router, quitting game"));
		TheNetwork->quitGame();
	}
	TheDisconnectMenu->setPacketRouterTimeoutTime(newTime);
*/
}

void DisconnectManager::processDisconnectCommand(NetCommandRef *ref, ConnectionManager *conMgr) {
	NetCommandMsg *msg = ref->getCommand();
	
	switch (msg->getNetCommandType()) {
		case NETCOMMANDTYPE_DISCONNECTKEEPALIVE:
			processDisconnectKeepAlive(msg, conMgr);
			break;
			
		case NETCOMMANDTYPE_DISCONNECTPLAYER:
			processDisconnectPlayer(msg, conMgr);
			break;
			
		case NETCOMMANDTYPE_PACKETROUTERQUERY:
			processPacketRouterQuery(msg, conMgr);
			break;
			
		case NETCOMMANDTYPE_PACKETROUTERACK:
			processPacketRouterAck(msg, conMgr);
			break;
			
		case NETCOMMANDTYPE_DISCONNECTVOTE:
			processDisconnectVote(msg, conMgr);
			break;
			
		case NETCOMMANDTYPE_DISCONNECTFRAME:
			processDisconnectFrame(msg, conMgr);
			break;
			
		case NETCOMMANDTYPE_DISCONNECTSCREENOFF:
			processDisconnectScreenOff(msg, conMgr);
			break;
			
		default:
			break;
	}
}

void DisconnectManager::processDisconnectKeepAlive(NetCommandMsg *msg, ConnectionManager *conMgr) {
	NetDisconnectKeepAliveCommandMsg *cmdMsg = (NetDisconnectKeepAliveCommandMsg *)msg;
	Int slot = translatedSlotPosition(cmdMsg->getPlayerID(), conMgr->getLocalPlayerID());
	if (slot != -1) {
		resetPlayerTimeout(slot);
#if !RETAIL_COMPATIBLE_NETWORKING
		// a player that is still around undoes a leave notice of another player, its own leave is final
		if (m_ownLeaveReceived[slot] == FALSE) {
			m_playerLeft[slot] = FALSE;
		}
#endif
	}
}

void DisconnectManager::processDisconnectPlayer(NetCommandMsg *msg, ConnectionManager *conMgr) {
	NetDisconnectPlayerCommandMsg *cmdMsg = (NetDisconnectPlayerCommandMsg *)msg;
	DEBUG_LOG(("DisconnectManager::processDisconnectPlayer - Got disconnect player command from player %d.  Disconnecting player %d on frame %d", msg->getPlayerID(), cmdMsg->getDisconnectSlot(), cmdMsg->getDisconnectFrame()));
	DM_TRACE(("disconnect player command from %d for %d on frame %u", (Int)msg->getPlayerID(), (Int)cmdMsg->getDisconnectSlot(), cmdMsg->getDisconnectFrame()));
	const Int slot = cmdMsg->getDisconnectSlot();
	if ((slot < MAX_SLOTS) && (slot != (Int)conMgr->getLocalPlayerID()) && (conMgr->isPlayerConnected(slot) == FALSE)) {
		DEBUG_LOG(("DisconnectManager::processDisconnectPlayer - player %d is already disconnected", slot));
		return;
	}
	// a disconnect player command is always sent directly, so it has to come from the address of the player it claims to be from
	if (conMgr->getCurrentSenderSlot() != (Int)msg->getPlayerID()) {
		DEBUG_LOG(("DisconnectManager::processDisconnectPlayer - command of player %d did not come from its address, ignored", msg->getPlayerID()));
		return;
	}

#if !RETAIL_COMPATIBLE_NETWORKING
	// TheSuperHackers @bugfix arcticdolphin 27/10/2026 A player that leaves is removed by the acting packet router on one frame for everyone instead of on the frame each player got the leave on.
	if ((slot < MAX_SLOTS) && ((msg->getPlayerID() == (UnsignedInt)slot) || (cmdMsg->getDisconnectFrame() == LEAVE_NOTICE_FRAME))) {
		Int transSlot = translatedSlotPosition(slot, conMgr->getLocalPlayerID());
		if (transSlot != -1) {
			m_playerLeft[transSlot] = TRUE;
			if (msg->getPlayerID() == (UnsignedInt)slot) {
				m_ownLeaveReceived[transSlot] = TRUE;
			}
		}

		// everyone that got the leave from the leaver tells the others, so all of them pick the same acting packet router
		if (msg->getPlayerID() == (UnsignedInt)slot) {
			NetDisconnectPlayerCommandMsg *noticeMsg = newInstance(NetDisconnectPlayerCommandMsg);
			noticeMsg->setDisconnectSlot(slot);
			noticeMsg->setDisconnectFrame(LEAVE_NOTICE_FRAME);
			noticeMsg->setPlayerID(conMgr->getLocalPlayerID());
			if (DoesCommandRequireACommandID(noticeMsg->getNetCommandType())) {
				noticeMsg->setID(GenerateNextCommandID());
			}
			conMgr->sendLocalCommandDirect(noticeMsg, (UnsignedByte)(0xff & ~(1 << conMgr->getLocalPlayerID()) & ~(1 << slot)));
			noticeMsg->detach();
		}
		return;
	}

	// a router being removed may have timed out on the sender first, so the next router in line can remove it
	if ((Int)msg->getPlayerID() != getActingPacketRouterSlot(conMgr, slot)) {
		DEBUG_LOG(("DisconnectManager::processDisconnectPlayer - player %d is not the acting packet router, removal of player %d held", msg->getPlayerID(), slot));
		// the removal of a router ahead of the sender can still be on its way, so this one waits for it
		if (slot < MAX_SLOTS) {
			m_heldRemovalFrom[slot] = (Int)msg->getPlayerID();
			m_heldRemovalFrame[slot] = cmdMsg->getDisconnectFrame();
		}
		return;
	}
#endif

	DEBUG_ASSERTCRASH(TheGameLogic->getFrame() == cmdMsg->getDisconnectFrame(), ("disconnecting player on the wrong frame!!!"));
	disconnectPlayer(slot, conMgr);

#if RETAIL_COMPATIBLE_NETWORKING
	// TheSuperHackers @bugfix arcticdolphin 12/10/2026 A player that quits from the disconnect screen sends no destroy command, so every player that stays sends it.
	if (msg->getPlayerID() == (UnsignedInt)slot) {
		sendPlayerDestruct(slot, conMgr);
	}

	// a leave that some players did not get would wait for a disconnect command that only the packet router sends, so the next router passes it on
	if (msg->getPlayerID() == (UnsignedInt)slot && isLocalPlayerNextPacketRouter(conMgr) == TRUE && TheGameLogic->getFrame() == cmdMsg->getDisconnectFrame()) {
		m_relayFrame[slot] = cmdMsg->getDisconnectFrame();
		m_relayTo[slot] = 0;
		for (Int i = 0; i < MAX_SLOTS; ++i) {
			if ((i != slot) && (i != (Int)conMgr->getLocalPlayerID()) && (conMgr->isPlayerConnected(i) == TRUE)) {
				m_relayTo[slot] |= (UnsignedByte)(1 << i);
			}
		}
	}
#endif
}

#if RETAIL_COMPATIBLE_NETWORKING
void DisconnectManager::sendPendingRelays(ConnectionManager *conMgr) {
	for (Int slot = 0; slot < MAX_SLOTS; ++slot) {
		if (m_relayTo[slot] == 0) {
			continue;
		}
		if (isLocalPlayerNextPacketRouter(conMgr) == FALSE) {
			m_relayTo[slot] = 0;
			continue;
		}
		UnsignedByte sendTo = 0;
		for (Int i = 0; i < MAX_SLOTS; ++i) {
			const UnsignedByte bit = (UnsignedByte)(1 << i);
			if ((m_relayTo[slot] & bit) == 0) {
				continue;
			}
			if (conMgr->isPlayerConnected(i) == FALSE) {
				m_relayTo[slot] &= (UnsignedByte)~bit;
			}
			// A leave is applied on the frame its receiver is on, so it only goes to a player that reported being stalled on the frame of the leave.
			else if ((m_disconnectFramesReceived[i] == TRUE) && (m_disconnectFrames[i] == m_relayFrame[slot])) {
				sendTo |= bit;
				m_relayTo[slot] &= (UnsignedByte)~bit;
			}
		}
		if (sendTo == 0) {
			continue;
		}
		DEBUG_LOG(("DisconnectManager::sendPendingRelays - passing on the leave of player %d on frame %d to mask %X", slot, m_relayFrame[slot], sendTo));
		NetDisconnectPlayerCommandMsg *relayMsg = newInstance(NetDisconnectPlayerCommandMsg);
		relayMsg->setDisconnectSlot(slot);
		relayMsg->setDisconnectFrame(m_relayFrame[slot]);
		relayMsg->setPlayerID(conMgr->getLocalPlayerID());
		if (DoesCommandRequireACommandID(relayMsg->getNetCommandType())) {
			relayMsg->setID(GenerateNextCommandID());
		}
		conMgr->sendLocalCommand(relayMsg, sendTo);
		relayMsg->detach();
	}
}
#endif

void DisconnectManager::processPacketRouterQuery(NetCommandMsg *msg, ConnectionManager *conMgr) {
	NetPacketRouterQueryCommandMsg *cmdMsg = (NetPacketRouterQueryCommandMsg *)msg;
	DEBUG_LOG(("DisconnectManager::processPacketRouterQuery - got a packet router query command from player %d", msg->getPlayerID()));

	if (conMgr->getPacketRouterSlot() == conMgr->getLocalPlayerID()) {
		NetPacketRouterAckCommandMsg *ackmsg = newInstance(NetPacketRouterAckCommandMsg);
		ackmsg->setPlayerID(conMgr->getLocalPlayerID());
		if (DoesCommandRequireACommandID(ackmsg->getNetCommandType()) == TRUE) {
			ackmsg->setID(GenerateNextCommandID());
		}
		DEBUG_LOG(("DisconnectManager::processPacketRouterQuery - We are the new packet router, responding with an packet router ack. Local player is %d", ackmsg->getPlayerID()));
		conMgr->sendLocalCommandDirect(ackmsg, 1 << cmdMsg->getPlayerID());
		ackmsg->detach();
	} else {
		DEBUG_LOG(("DisconnectManager::processPacketRouterQuery - We are NOT the new packet router, these are not the droids you're looking for."));
	}
}

void DisconnectManager::processPacketRouterAck(NetCommandMsg *msg, ConnectionManager *conMgr) {
	NetPacketRouterAckCommandMsg *cmdMsg = (NetPacketRouterAckCommandMsg *)msg;
	DEBUG_LOG(("DisconnectManager::processPacketRouterAck - got packet router ack command from player %d", msg->getPlayerID()));

	if (conMgr->getPacketRouterSlot() == cmdMsg->getPlayerID()) {
		DEBUG_LOG(("DisconnectManager::processPacketRouterAck - packet router command is from who it should be."));
		resetPacketRouterTimeout();
		Int currentPacketRouterSlot = conMgr->getPacketRouterSlot();
		Int currentPacketRouterIndex = 0;
		while ((currentPacketRouterSlot != conMgr->getPacketRouterFallbackSlot(currentPacketRouterIndex)) && (currentPacketRouterIndex < MAX_SLOTS)) {
			++currentPacketRouterIndex;
		}
		DEBUG_ASSERTCRASH((currentPacketRouterIndex < MAX_SLOTS), ("Invalid packet router index"));

		DEBUG_LOG(("DisconnectManager::processPacketRouterAck - New packet router confirmed, resending pending commands"));
		conMgr->resendPendingCommands();
		m_currentPacketRouterIndex = currentPacketRouterIndex;
		DEBUG_LOG(("DisconnectManager::processPacketRouterAck - Setting disconnect state to screen on."));
		m_disconnectState = DISCONNECTSTATETYPE_SCREENON; ///< set it to screen on so that the next call to AllCommandsReady can set up everything for the next frame properly.
	}
}

void DisconnectManager::processDisconnectVote(NetCommandMsg *msg, ConnectionManager *conMgr) {
	NetDisconnectVoteCommandMsg *cmdMsg = (NetDisconnectVoteCommandMsg *)msg;
	DEBUG_LOG(("DisconnectManager::processDisconnectVote - Got a disconnect vote for player %d command from player %d", cmdMsg->getSlot(), cmdMsg->getPlayerID()));

	if (cmdMsg->getSlot() >= MAX_SLOTS) {
		return;
	}

	Int transSlot = translatedSlotPosition(msg->getPlayerID(), conMgr->getLocalPlayerID());

	if (isPlayerInGame(transSlot, conMgr) == FALSE) {
		// if they've been timed out, voted out, disconnected, don't count their vote.
		return;
	}

	applyDisconnectVote(cmdMsg->getSlot(), cmdMsg->getVoteFrame(), cmdMsg->getPlayerID(), conMgr);
}

void DisconnectManager::processDisconnectFrame(NetCommandMsg *msg, ConnectionManager *conMgr) {
	NetDisconnectFrameCommandMsg *cmdMsg = (NetDisconnectFrameCommandMsg *)msg;
	const UnsignedInt playerID = cmdMsg->getPlayerID();
	if (playerID >= MAX_SLOTS) {
		return;
	}

	DM_TRACE(("disconnect frame %u from player %d, known %u", cmdMsg->getDisconnectFrame(), (Int)playerID, m_disconnectFrames[playerID]));
	if (m_disconnectFrames[playerID] >= cmdMsg->getDisconnectFrame()) {
		// this message isn't valid, we have a disconnect frame that is later than this already.
		return;
	}

	if (m_disconnectFramesReceived[playerID] == TRUE) {
		DEBUG_LOG(("DisconnectManager::processDisconnectFrame - Got two disconnect frames without an intervening disconnect screen off command from player %d. Frames are %d and %d", playerID, m_disconnectFrames[playerID], cmdMsg->getDisconnectFrame()));
	}

	DEBUG_LOG(("DisconnectManager::processDisconnectFrame - about to call resetPlayersVotes for player %d", playerID));
	resetPlayersVotes(playerID, cmdMsg->getDisconnectFrame()-1, conMgr);

	m_disconnectFrames[playerID] = cmdMsg->getDisconnectFrame();
	m_disconnectFramesReceived[playerID] = TRUE;
	DEBUG_LOG(("DisconnectManager::processDisconnectFrame - Got a disconnect frame for player %d, frame = %d, local player is %d, local disconnect frame = %d, command id = %d", cmdMsg->getPlayerID(), cmdMsg->getDisconnectFrame(), conMgr->getLocalPlayerID(), m_disconnectFrames[conMgr->getLocalPlayerID()], cmdMsg->getID()));

	if (playerID == conMgr->getLocalPlayerID()) {
		DEBUG_LOG(("DisconnectManager::processDisconnectFrame - player %d is the local player", playerID));
		// we just got the message from the local player, check to see if we need to send
		// commands to anyone we already have heard from.
		for (Int i = 0; i < MAX_SLOTS; ++i) {
			if (i != playerID) {
				Int transSlot = translatedSlotPosition(i, conMgr->getLocalPlayerID());
				if (isPlayerInGame(transSlot, conMgr) == TRUE) {
					if ((m_disconnectFrames[i] < m_disconnectFrames[playerID]) && (m_disconnectFramesReceived[i] == TRUE)) {
						DEBUG_LOG(("DisconnectManager::processDisconnectFrame - I have more frames than player %d, my frame = %d, their frame = %d", i, m_disconnectFrames[conMgr->getLocalPlayerID()], m_disconnectFrames[i]));
						conMgr->sendFrameDataToPlayer(i, m_disconnectFrames[i]);
					}
				}
			}
		}
	} else if ((m_disconnectFrames[playerID] < m_disconnectFrames[conMgr->getLocalPlayerID()]) && (m_disconnectFramesReceived[playerID] == TRUE)) {
		DEBUG_LOG(("DisconnectManager::processDisconnectFrame - I have more frames than player %d, my frame = %d, their frame = %d", playerID, m_disconnectFrames[conMgr->getLocalPlayerID()], m_disconnectFrames[playerID]));
		conMgr->sendFrameDataToPlayer(playerID, m_disconnectFrames[playerID]);
	}
}

void DisconnectManager::processDisconnectScreenOff(NetCommandMsg *msg, ConnectionManager *conMgr) {
	NetDisconnectScreenOffCommandMsg *cmdMsg = (NetDisconnectScreenOffCommandMsg *)msg;
	UnsignedInt playerID = cmdMsg->getPlayerID();

	DEBUG_LOG(("DisconnectManager::processDisconnectScreenOff - got a screen off command from player %d for frame %d", cmdMsg->getPlayerID(), cmdMsg->getNewFrame()));

	if (playerID >= MAX_SLOTS) {
		return;
	}

	UnsignedInt newFrame = cmdMsg->getNewFrame();
	if (newFrame >= m_disconnectFrames[playerID]) {
		DEBUG_LOG(("DisconnectManager::processDisconnectScreenOff - resetting the disconnect screen status for player %d", playerID));
		DM_TRACE(("screen off from player %d, frame %u", (Int)playerID, newFrame));
		m_disconnectFramesReceived[playerID] = FALSE;
		m_disconnectFrames[playerID] = newFrame; // just in case we get packets out of order and the disconnect screen off message gets here before the disconnect frame message.

		DEBUG_LOG(("DisconnectManager::processDisconnectScreenOff - about to call resetPlayersVotes for player %d", playerID));
		resetPlayersVotes(playerID, cmdMsg->getNewFrame(), conMgr);
	}
}

void DisconnectManager::applyDisconnectVote(Int slot, UnsignedInt frame, Int fromSlot, ConnectionManager *conMgr) {
	m_playerVotes[slot][fromSlot].vote = TRUE;
	m_playerVotes[slot][fromSlot].frame = frame;
	Int numVotes = countVotesForPlayer(slot);
	MatchLog::event("vote of slot %d to remove slot %d, %d votes", fromSlot, slot, numVotes);
	DEBUG_LOG(("DisconnectManager::applyDisconnectVote - added a vote to disconnect slot %d, from slot %d, for frame %d, current votes are %d", slot, fromSlot, frame, numVotes));
}

void DisconnectManager::nextFrame(UnsignedInt frame, ConnectionManager *conMgr) {
#if !RETAIL_COMPATIBLE_NETWORKING
	if (m_stallLogged == TRUE) {
		MatchLog::event("stall ends: the match goes on after %d ms", (Int)(timeGetTime() - m_lastFrameTime));
		CrashRecord::setStall(nullptr);
		m_stallLogged = FALSE;
	}
	for (Int i = 0; i < MAX_SLOTS - 1; ++i) {
		m_frameWaitStart[i] = 0;
	}
	if (m_lostSince != 0) {
		leaveLostState("the match goes on");
	}
	m_noConnectionLogged = FALSE;
	m_hearsNoOne = FALSE;
	m_lastFlowUpdate = 0;
#endif
	m_lastFrame = frame;
	m_lastFrameTime = timeGetTime();
	resetPlayerTimeouts(conMgr);
}

void DisconnectManager::allCommandsReady(UnsignedInt frame, ConnectionManager *conMgr, Bool waitForPacketRouter) {
#if !RETAIL_COMPATIBLE_NETWORKING
		// a player that has left is removed on the highest frame anyone reached, so nobody runs past it while that player is still connected
		m_leftPlayerHold = (isLeftPlayerConnected(conMgr) == TRUE) && (frame >= getMaxDisconnectFrame(conMgr));
		if (m_leftPlayerHold == TRUE) {
			return;
		}
#endif
		if (m_disconnectState != DISCONNECTSTATETYPE_SCREENOFF) {
			DEBUG_LOG(("DisconnectManager::allCommandsReady - setting screen state to off."));
			DM_TRACE(("screen off, frame %u", frame));

			TheDisconnectMenu->hideScreen();
			m_disconnectState = DISCONNECTSTATETYPE_SCREENOFF;
			TheNetwork->notifyOthersOfNewFrame(frame);

			// reset the votes since we're moving to a new frame.
			for (Int i = 0; i < MAX_SLOTS; ++i) {
				m_playerVotes[i][conMgr->getLocalPlayerID()].vote = FALSE;
			}

			DEBUG_LOG(("DisconnectManager::allCommandsReady - resetting m_timeOfDisconnectScreenOn"));
			m_timeOfDisconnectScreenOn = 0;
		}
}

Bool DisconnectManager::allowedToContinue() {
#if !RETAIL_COMPATIBLE_NETWORKING
	if (m_leftPlayerHold == TRUE) {
		return FALSE;
	}
#endif
	if (m_disconnectState != DISCONNECTSTATETYPE_SCREENOFF) {
		return FALSE;
	}
	return TRUE;
}

void DisconnectManager::sendKeepAlive(ConnectionManager *conMgr) {
	time_t curTime = timeGetTime();

	if (((curTime - m_lastKeepAliveSendTime) > 500) || (m_lastKeepAliveSendTime == -1)) {
		NetDisconnectKeepAliveCommandMsg *msg = newInstance(NetDisconnectKeepAliveCommandMsg);
		msg->setPlayerID(conMgr->getLocalPlayerID());
		if (DoesCommandRequireACommandID(msg->getNetCommandType()) == TRUE) {
			msg->setID(GenerateNextCommandID());
		}
		conMgr->sendLocalCommandDirect(msg, 0xff ^ (1 << msg->getPlayerID()));
		msg->detach();

		m_lastKeepAliveSendTime = curTime;
	}
}

Int DisconnectManager::translatedSlotPosition(Int slot, Int localSlot) {
	if (slot < localSlot) {
		return slot;
	}

	if (slot == localSlot) {
		return -1;
	}

	return (slot - 1);
}

Int DisconnectManager::untranslatedSlotPosition(Int slot, Int localSlot) {
	if (slot == -1) {
		return localSlot;
	}

	if (slot < localSlot) {
		return slot;
	}

	return (slot + 1);
}

void DisconnectManager::resetPlayerTimeouts(ConnectionManager *conMgr) {
	// TheSuperHackers @bugfix The timeout of a player started again on every frame and when the disconnect screen came up. The players
	// left behind by a lost player often stand on different frames, and their catching up started the timeout of the lost player
	// again, so it was removed much later or not at all. A player with a direct link is now timed from its last packet.
	const UnsignedInt now = timeGetTime();
	for (Int i = 0; i < MAX_SLOTS; ++i) {
		Int slot = translatedSlotPosition(i, conMgr->getLocalPlayerID());
		if (slot != -1) {
			const UnsignedInt lastPacketTime = conMgr->getLastPacketTime(i);
			if (conMgr->hasDirectLink(i) && lastPacketTime != 0 && lastPacketTime <= now) {
				m_playerTimeouts[slot] = lastPacketTime;
			} else {
				resetPlayerTimeout(slot);
			}
		}
	}
}

void DisconnectManager::resetPlayerTimeout(Int slot) {
	m_playerTimeouts[slot] = timeGetTime();
}

void DisconnectManager::resetPacketRouterTimeout() {
	m_packetRouterTimeout = timeGetTime();
}

void DisconnectManager::turnOnScreen(ConnectionManager *conMgr) {
	TheDisconnectMenu->showScreen();
	DEBUG_LOG(("DisconnectManager::turnOnScreen - turning on screen on frame %d", TheGameLogic->getFrame()));
	DM_TRACE(("screen on"));
	m_disconnectState = DISCONNECTSTATETYPE_SCREENON;
	m_lastKeepAliveSendTime = -1;
	resetPlayerTimeouts(conMgr);

	m_haveNotifiedOtherPlayersOfCurrentFrame = FALSE;

	m_timeOfDisconnectScreenOn = timeGetTime();
	DEBUG_LOG(("DisconnectManager::turnOnScreen - turned on screen at time %d", m_timeOfDisconnectScreenOn));
}

void DisconnectManager::disconnectPlayer(Int slot, ConnectionManager *conMgr) {
	DEBUG_LOG(("DisconnectManager::disconnectPlayer - Disconnecting slot number %d on frame %d", slot, TheGameLogic->getFrame()));
	if ((slot >= 0) && (slot < MAX_SLOTS) && (conMgr->isPlayerConnected(slot) == TRUE)) {
		MatchLog::event("slot %d is removed from the match", slot);
	}
	DM_TRACE(("disconnect player %d", slot));
	DEBUG_ASSERTCRASH((slot >= 0) && (slot < MAX_SLOTS), ("Attempting to disconnect an invalid slot number"));
	if ((slot < 0) || (slot >= (MAX_SLOTS))) {
		return;
	}

	if (TheGameInfo)
	{
		GameSlot *gSlot = TheGameInfo->getSlot( slot );
		if (gSlot)
		{
			gSlot->markAsDisconnected();
		}
	}

	Int transSlot = translatedSlotPosition(slot, conMgr->getLocalPlayerID());

	if (transSlot != -1) {
		// Ignore any disconnect commands that tell us to disconnect ourselves.

		UnicodeString uname = conMgr->getPlayerName(slot);
		TheRecorder->logPlayerDisconnect(uname, slot);

		PlayerLeaveCode retcode = conMgr->disconnectPlayer(slot);
		DEBUG_ASSERTCRASH((retcode != PLAYERLEAVECODE_UNKNOWN), ("Invalid player leave code"));

		if (retcode == PLAYERLEAVECODE_PACKETROUTER) {
			DEBUG_LOG(("DisconnectManager::disconnectPlayer - disconnecting player was packet router."));

			conMgr->resendPendingCommands();
		}
	}
}

void DisconnectManager::sendDisconnectCommand(Int slot, ConnectionManager *conMgr) {
	DEBUG_LOG(("DisconnectManager::sendDisconnectCommand - Sending disconnect command for slot number %d", slot));
	DEBUG_ASSERTCRASH((slot >= 0) && (slot < MAX_SLOTS), ("Attempting to send a disconnect command for an invalid slot number"));
	if ((slot < 0) || (slot >= (MAX_SLOTS))) {
		return;
	}

	UnsignedInt disconnectFrame = getMaxDisconnectFrame(conMgr);

	// Need to do the NetDisconnectPlayerCommandMsg creation and sending here.
	NetDisconnectPlayerCommandMsg *msg = newInstance(NetDisconnectPlayerCommandMsg);
	msg->setDisconnectSlot(slot);
	msg->setDisconnectFrame(disconnectFrame);
	msg->setPlayerID(conMgr->getLocalPlayerID());
	if (DoesCommandRequireACommandID(msg->getNetCommandType())) {
		msg->setID(GenerateNextCommandID());
	}

	conMgr->sendLocalCommand(msg); // a disconnect player command always goes straight to everybody (CommandRequiresDirectSend)
	MatchLog::event("removal of slot %d sent to the others on frame %u", slot, disconnectFrame);

	DEBUG_LOG(("DisconnectManager::sendDisconnectCommand - Sending disconnect command for slot number %d for frame %d", slot, disconnectFrame));
	DM_TRACE(("sent disconnect command for %d on frame %u", slot, disconnectFrame));

	msg->detach();
}

void DisconnectManager::sendVoteCommand(Int slot, ConnectionManager *conMgr) {
	NetDisconnectVoteCommandMsg *msg = newInstance(NetDisconnectVoteCommandMsg);

	msg->setPlayerID(conMgr->getLocalPlayerID());
	msg->setSlot(slot);
	msg->setVoteFrame(TheGameLogic->getFrame());
	if (DoesCommandRequireACommandID(msg->getNetCommandType()) == TRUE) {
		msg->setID(GenerateNextCommandID());
	}

	conMgr->sendLocalCommandDirect(msg, 0xff & ~(1 << conMgr->getLocalPlayerID()));

	msg->detach();
}

void DisconnectManager::voteForPlayerDisconnect(Int slot, ConnectionManager *conMgr) {
	Int transSlot = untranslatedSlotPosition(slot, conMgr->getLocalPlayerID());

	if (m_playerVotes[transSlot][conMgr->getLocalPlayerID()].vote == FALSE) {
		m_playerVotes[transSlot][conMgr->getLocalPlayerID()].vote = TRUE;

		sendVoteCommand(transSlot, conMgr);

		// we use the game logic frame cause we might not have sent out our own disconnect frame yet.
		applyDisconnectVote(transSlot, TheGameLogic->getFrame(), conMgr->getLocalPlayerID(), conMgr);
	}
}

void DisconnectManager::recalculatePacketRouterIndex(ConnectionManager *conMgr) {
	Int currentPacketRouterSlot = conMgr->getPacketRouterSlot();
	m_currentPacketRouterIndex = 0;
	while ((currentPacketRouterSlot != conMgr->getPacketRouterFallbackSlot(m_currentPacketRouterIndex)) && (m_currentPacketRouterIndex < MAX_SLOTS)) {
		++m_currentPacketRouterIndex;
	}
	DEBUG_ASSERTCRASH((m_currentPacketRouterIndex < MAX_SLOTS), ("Invalid packet router index"));
}

Bool DisconnectManager::allOnSameFrame(ConnectionManager *conMgr) {
	Bool retval = TRUE;
	for (Int i = 0; (i < MAX_SLOTS) && (retval == TRUE); ++i) {
		Int transSlot = translatedSlotPosition(i, conMgr->getLocalPlayerID());
		if (transSlot == -1) {
			continue;
		}
		if ((conMgr->isPlayerConnected(i) == TRUE) && (isPlayerInGame(transSlot, conMgr) == TRUE)) {
			// ok, i is someone who is in the game and hasn't timed out yet or been voted out.
			if (m_disconnectFramesReceived[i] == FALSE) {
				// we don't know what frame they are on yet.
				retval = FALSE;
			}
			if ((m_disconnectFramesReceived[i] == TRUE) && (m_disconnectFrames[conMgr->getLocalPlayerID()] != m_disconnectFrames[i])) {
				// We know their frame, but they aren't on the same frame as us.
				retval = FALSE;
			}
		}
	}
	return retval;
}

#if !RETAIL_COMPATIBLE_NETWORKING
Int DisconnectManager::getActingPacketRouterSlot(ConnectionManager *conMgr, Int removedSlot) {
	UnsignedInt localSlot = conMgr->getLocalPlayerID();
	UnsignedInt packetRouterSlot = conMgr->getPacketRouterSlot();
	Int transSlot = translatedSlotPosition(packetRouterSlot, localSlot);
	while ((transSlot != -1) && ((isPlayerInGame(transSlot, conMgr) == FALSE) || ((Int)packetRouterSlot == removedSlot))) {
		packetRouterSlot = conMgr->getNextPacketRouterSlot(packetRouterSlot);
		if (packetRouterSlot >= MAX_SLOTS) {
			return -1;
		}
		transSlot = translatedSlotPosition(packetRouterSlot, localSlot);
	}
	return (Int)packetRouterSlot;
}

Bool DisconnectManager::hasPlayerLeft(Int slot) {
	if (m_ownLeaveReceived[slot] == TRUE) {
		return TRUE;
	}
	// a false notice can't remove a player that is still around, it keeps sending keepalives
	return (m_playerLeft[slot] == TRUE) && ((timeGetTime() - m_playerTimeouts[slot]) > LEAVE_NOTICE_QUIET_TIME);
}

Bool DisconnectManager::isLeftPlayerConnected(ConnectionManager *conMgr) {
	for (Int i = 0; i < MAX_SLOTS; ++i) {
		Int transSlot = translatedSlotPosition(i, conMgr->getLocalPlayerID());
		if ((transSlot != -1) && (m_playerLeft[transSlot] == TRUE) && (conMgr->isPlayerConnected(i) == TRUE)) {
			return TRUE;
		}
	}
	return FALSE;
}

void DisconnectManager::processHeldRemovals(ConnectionManager *conMgr) {
	for (Int slot = 0; slot < MAX_SLOTS; ++slot) {
		const Int from = m_heldRemovalFrom[slot];
		if (from == -1) {
			continue;
		}
		if ((conMgr->isPlayerConnected(slot) == FALSE) || (conMgr->isPlayerConnected(from) == FALSE)) {
			m_heldRemovalFrom[slot] = -1;
			continue;
		}
		if ((from == getActingPacketRouterSlot(conMgr, slot)) && (TheGameLogic->getFrame() == m_heldRemovalFrame[slot])) {
			DEBUG_LOG(("DisconnectManager::processHeldRemovals - player %d is the acting packet router now, removing player %d", from, slot));
			m_heldRemovalFrom[slot] = -1;
			disconnectPlayer(slot, conMgr);
		}
	}
}

Bool DisconnectManager::hearsNoOne(ConnectionManager *conMgr) {
	const time_t now = timeGetTime();
	Int others = 0;
	for (Int i = 0; i < MAX_SLOTS; ++i) {
		if ((i == (Int)conMgr->getLocalPlayerID()) || (conMgr->isPlayerConnected(i) == FALSE)) {
			continue;
		}
		const UnsignedInt last = conMgr->getLastPacketTime(i);
		if ((last != 0) && ((time_t)(now - last) < SILENT_PLAYER_TIME)) {
			return FALSE;
		}
		if (m_goneCopy[i] == TRUE) {
			continue;
		}
		++others;
		if (conMgr->isPlayerBusy(i) == TRUE) {
			return FALSE;
		}
	}
	return others > 0;
}

void DisconnectManager::updateBusyPlayers(ConnectionManager *conMgr) {
	const time_t now = timeGetTime();
	const time_t stalledTime = ((m_lastFrameTime > 0) && (TheGameLogic->getFrame() == m_lastFrame)) ? (now - m_lastFrameTime) : 0;
	for (Int i = 0; i < MAX_SLOTS; ++i) {
		const Int slot = translatedSlotPosition(i, conMgr->getLocalPlayerID());
		if (slot == -1) {
			continue;
		}
		const Bool busy = (conMgr->isPlayerConnected(i) == TRUE) && (conMgr->isPlayerBusy(i) == TRUE) && (stalledTime < BUSY_PROTECT_TIME);
		if (busy != m_busy[slot]) {
			DM_TRACE(("player %d %s, stalled %d ms", i, busy ? "busy" : "no longer busy", (Int)stalledTime));
			MatchLog::event("player %d %s (stall %d ms)", i, busy ? "is busy: alive, its game does not come round" : "is no longer busy", (Int)stalledTime);
			m_busy[slot] = busy;
			if (busy == FALSE) {
				// its first packets after the stop may take a moment: at least this long before a timeout removes it, still before the hard limit
				const time_t timeout = TheGlobalData->m_networkPlayerTimeoutTime;
				if ((now - m_playerTimeouts[slot]) > (timeout - BUSY_END_GRACE_TIME)) {
					m_playerTimeouts[slot] = now - (timeout - BUSY_END_GRACE_TIME);
				}
				if ((m_frameWaitStart[slot] != 0) && ((now - m_frameWaitStart[slot]) > (timeout + FRAME_DATA_TIMEOUT_EXTRA - BUSY_END_GRACE_TIME))) {
					m_frameWaitStart[slot] = now - (timeout + FRAME_DATA_TIMEOUT_EXTRA - BUSY_END_GRACE_TIME);
				}
			}
		}
	}
}

void DisconnectManager::describeStall(ConnectionManager *conMgr, time_t stalledTime, char *text, size_t size) {
	const time_t now = timeGetTime();
	Int used = snprintf(text, size, "frame %u stands for %d s", TheGameLogic->getFrame(), (Int)(stalledTime / 1000));
	for (Int i = 0; (i < MAX_SLOTS) && (used > 0) && ((size_t)used < size); ++i) {
		const Int slot = translatedSlotPosition(i, conMgr->getLocalPlayerID());
		if ((slot == -1) || (conMgr->isPlayerConnected(i) == FALSE)) {
			continue;
		}
		const UnsignedInt last = conMgr->getLastPacketTime(i);
		char lastText[32];
		if (last == 0) {
			strlcpy(lastText, "nothing yet", sizeof(lastText));
		} else {
			snprintf(lastText, sizeof(lastText), "%.1f s ago", (now - last) / 1000.0f);
		}
		const Int n = snprintf(text + used, size - used, "; slot %d: last packet %s, commands %s%s%s", i, lastText,
			(m_frameWaitStart[slot] != 0) ? "missing" : "there", hasPlayerTimedOut(slot) ? ", timed out" : "", m_busy[slot] ? ", busy" : "");
		if (n > 0) {
			used += n;
		}
		if ((m_frameWaitStart[slot] != 0) && ((size_t)used < size)) {
			const Int m = snprintf(text + used, size - used, " for %d s", (Int)((now - m_frameWaitStart[slot]) / 1000));
			if (m > 0) {
				used += m;
			}
		}
	}
	if (m_hearsNoOne && ((size_t)used < size)) {
		snprintf(text + used, size - used, "; this computer hears no other player");
	}
}

void DisconnectManager::requestLeave(const char *why, const UnicodeString &text) {
	if (m_leaving == TRUE) {
		return;
	}
	m_leaving = TRUE;
	MatchLog::event("this computer leaves the match: %s", why);
	CrashRecord::setStall(why);
	DM_TRACE(("leave: %s", why));
	s_matchEndReason = text;
	s_leaveRequested = TRUE;
}

void DisconnectManager::enterLostState() {
	m_lostSince = timeGetTime();
	MatchLog::event("this computer is lost: it stays in the match and waits for the link");
	CrashRecord::setStall("lost: waits for the link");
	DM_TRACE(("lost: waits for the link"));
	if (FrameShots::getLanTestSlot() >= 0) {
		printf("lost flow: this computer is lost at frame %u, it waits for the link\n", TheGameLogic->getFrame());
		fflush(stdout);
	}
}

Int DisconnectManager::countOthers(ConnectionManager *conMgr) {
	Int others = 0;
	for (Int i = 0; i < MAX_SLOTS; ++i) {
		if ((i != (Int)conMgr->getLocalPlayerID()) && (conMgr->isPlayerConnected(i) == TRUE)) {
			++others;
		}
	}
	return others;
}

// TheSuperHackers @tweak DarBaala 27/12/2026 With one other player nobody plays on meanwhile: neither side can tell whose network is gone,
// both wait, and the match simply goes on when the link is back. This wait lasts RETURN_ABSENT_TIME in all. With more players the
// others go on without this computer; it asks them by itself to take it back (Network::updateLostReturn).
void DisconnectManager::updateLostState(ConnectionManager *conMgr, time_t now, time_t stalledTime) {
	const Bool tooLong = (countOthers(conMgr) <= 1) ? (stalledTime > (time_t)RETURN_ABSENT_TIME) : ((now - m_lostSince) > (time_t)RETURN_LOST_WAIT_LIMIT);
	if (tooLong == TRUE) {
		requestLeave("lost: no link to the others in time", UnicodeString(L"\x0421\x0432\x044F\x0437\x044C \x0441 \x0434\x0440\x0443\x0433\x0438\x043C\x0438 \x0438\x0433\x0440\x043E\x043A\x0430\x043C\x0438 \x043D\x0435 \x0432\x0435\x0440\x043D\x0443\x043B\x0430\x0441\x044C \x0437\x0430 5 \x043C\x0438\x043D\x0443\x0442, \x0431\x043E\x0439 \x0437\x0430\x043A\x043E\x043D\x0447\x0435\x043D."));
	}
}

// TheSuperHackers @feature DarBaala 27/12/2026 The text of the waiting strip: who is waited for, how long, and what comes then.
void DisconnectManager::updateWaitText(ConnectionManager *conMgr) {
	const time_t now = timeGetTime();
	const time_t stalledTime = now - m_lastFrameTime;
	UnicodeString missing;
	UnicodeString busy;
	Int missingCount = 0;
	for (Int i = 0; i < MAX_SLOTS; ++i) {
		const Int slot = translatedSlotPosition(i, conMgr->getLocalPlayerID());
		if ((slot == -1) || (conMgr->isPlayerConnected(i) == FALSE)) {
			continue;
		}
		if (m_busy[slot] == TRUE) {
			if (busy.isEmpty()) {
				busy = conMgr->getPlayerName(i);
			}
			continue;
		}
		const UnsignedInt last = conMgr->getLastPacketTime(i);
		if ((m_frameWaitStart[slot] == 0) && (last != 0) && ((time_t)(now - last) < SILENT_PLAYER_TIME)) {
			continue;
		}
		if (missingCount > 0) {
			missing.concat(L", ");
		}
		missing.concat(conMgr->getPlayerName(i));
		++missingCount;
	}

	const Bool pair = countOthers(conMgr) <= 1;
	const time_t total = (time_t)RETURN_ABSENT_TIME + (pair ? 0 : TheGlobalData->m_networkPlayerTimeoutTime);
	const Int left = (Int)max((time_t)0, (total - stalledTime + 999) / 1000);
	const Bool alone = (m_hearsNoOne == TRUE) || (m_lostSince != 0);
	UnicodeString text;
	if (InternetState::isLost()) {
		text.format(L"\x041D\x0430 \x044D\x0442\x043E\x043C \x043A\x043E\x043C\x043F\x044C\x044E\x0442\x0435\x0440\x0435 \x043F\x0440\x043E\x043F\x0430\x043B\x0430 \x0441\x0435\x0442\x044C. \x0416\x0434\x0451\x043C, \x043F\x043E\x043A\x0430 \x043E\x043D\x0430 \x0432\x0435\x0440\x043D\x0451\x0442\x0441\x044F: %d:%02d", left / 60, left % 60);
	} else if (alone && pair && (missingCount > 0)) {
		text.format(L"\x041D\x0435\x0442 \x0441\x0432\x044F\x0437\x0438 \x0441 \x0438\x0433\x0440\x043E\x043A\x043E\x043C \x00AB%ls\x00BB. \x0416\x0434\x0451\x043C, \x0431\x043E\x0439 \x043F\x0440\x043E\x0434\x043E\x043B\x0436\x0438\x0442\x0441\x044F \x0441\x0430\x043C: %d:%02d", missing.str(), left / 60, left % 60);
	} else if (alone) {
		text.format(L"\x041D\x0435\x0442 \x0441\x0432\x044F\x0437\x0438 \x0441 \x0434\x0440\x0443\x0433\x0438\x043C\x0438 \x0438\x0433\x0440\x043E\x043A\x0430\x043C\x0438. \x0418\x0433\x0440\x0430 \x0432\x0435\x0440\x043D\x0451\x0442\x0441\x044F \x0432 \x0431\x043E\x0439 \x0441\x0430\x043C\x0430, \x043E\x0441\x0442\x0430\x043B\x043E\x0441\x044C %d:%02d", left / 60, left % 60);
	} else if (missingCount > 0) {
		const Int seconds = (Int)max((time_t)0, (m_removalIn + 999) / 1000);
		if (missingCount == 1) {
			text.format(L"\x041D\x0435\x0442 \x0441\x0432\x044F\x0437\x0438 \x0441 \x0438\x0433\x0440\x043E\x043A\x043E\x043C \x00AB%ls\x00BB. \x0427\x0435\x0440\x0435\x0437 %d \x0441 \x043F\x0440\x043E\x0434\x043E\x043B\x0436\x0438\x043C \x0431\x0435\x0437 \x043D\x0435\x0433\x043E, \x0432\x0435\x0440\x043D\x0443\x0442\x044C\x0441\x044F \x043C\x043E\x0436\x043D\x043E \x0431\x0443\x0434\x0435\x0442 \x0435\x0449\x0451 5 \x043C\x0438\x043D\x0443\x0442", missing.str(), seconds);
		} else {
			text.format(L"\x041D\x0435\x0442 \x0441\x0432\x044F\x0437\x0438 \x0441 \x0438\x0433\x0440\x043E\x043A\x0430\x043C\x0438: %ls. \x0427\x0435\x0440\x0435\x0437 %d \x0441 \x043F\x0440\x043E\x0434\x043E\x043B\x0436\x0438\x043C \x0431\x0435\x0437 \x043D\x0438\x0445, \x0432\x0435\x0440\x043D\x0443\x0442\x044C\x0441\x044F \x043C\x043E\x0436\x043D\x043E \x0431\x0443\x0434\x0435\x0442 \x0435\x0449\x0451 5 \x043C\x0438\x043D\x0443\x0442", missing.str(), seconds);
		}
	} else if (!busy.isEmpty()) {
		text.format(L"\x0423 \x0438\x0433\x0440\x043E\x043A\x0430 \x00AB%ls\x00BB \x0438\x0433\x0440\x0430 \x0437\x0430\x043D\x044F\x0442\x0430, \x0436\x0434\x0451\x043C", busy.str());
	} else {
		text = L"\x0421\x0432\x044F\x0437\x044C \x0435\x0441\x0442\x044C, \x0441\x0435\x0439\x0447\x0430\x0441 \x043F\x0440\x043E\x0434\x043E\x043B\x0436\x0438\x043C...";
	}
	TheDisconnectMenu->setWaitText(text);
}

void DisconnectManager::playerReturned(Int slot, ConnectionManager *conMgr) {
	if ((slot < 0) || (slot >= MAX_SLOTS)) {
		return;
	}
	m_destroySent[slot] = FALSE;
	m_goneCopy[slot] = FALSE;
	m_heldRemovalFrom[slot] = -1;
	m_heldRemovalFrame[slot] = 0;
	m_disconnectFrames[slot] = 0;
	m_disconnectFramesReceived[slot] = FALSE;
	for (Int i = 0; i < MAX_SLOTS; ++i) {
		m_playerVotes[slot][i].vote = FALSE;
		m_playerVotes[i][slot].vote = FALSE;
	}
	const Int transSlot = translatedSlotPosition(slot, conMgr->getLocalPlayerID());
	if (transSlot != -1) {
		m_playerLeft[transSlot] = FALSE;
		m_ownLeaveReceived[transSlot] = FALSE;
		m_frameWaitStart[transSlot] = 0;
		m_busy[transSlot] = FALSE;
		m_playerTimeouts[transSlot] = timeGetTime();
	}
	MatchLog::event("slot %d is in the match again", slot);
}

void DisconnectManager::returned(ConnectionManager *conMgr) {
	m_lostSince = 0;
	init();
	m_lastFrame = TheGameLogic->getFrame();
	m_lastFrameTime = timeGetTime();
	resetPlayerTimeouts(conMgr);
	MatchLog::event("this computer is back in the match");
}

void DisconnectManager::removeFailedReturn(Int slot, ConnectionManager *conMgr) {
	if ((slot < 0) || (slot >= MAX_SLOTS) || (conMgr->isPlayerConnected(slot) == FALSE)) {
		return;
	}
	MatchLog::event("slot %d did not load the match: it is removed again", slot);
	sendDisconnectCommand(slot, conMgr);
	disconnectPlayer(slot, conMgr);
	sendPlayerDestruct(slot, conMgr);
}

// TheSuperHackers @feature DarBaala 26/12/2026 A request with the right token from a copy started again from its return file proves that
// the old copy is gone, if no game packet of the slot came for RETURN_GONE_SILENCE (a second start next to a running copy changes
// nothing). The slot then times out at once and is removed by the usual synchronized way of a timeout. It also proves that this
// computer has a connection: with nobody else in the match it took itself for the lost one, and both sides waited for each other.
Bool DisconnectManager::expireGoneCopy(Int slot, ConnectionManager *conMgr) {
	enum { RETURN_GONE_SILENCE = 5000 };
	if ((slot < 0) || (slot >= MAX_SLOTS) || (conMgr->isPlayerConnected(slot) == FALSE)) {
		return FALSE;
	}
	const UnsignedInt now = timeGetTime();
	const UnsignedInt lastPacket = conMgr->getLastPacketTime(slot);
	if ((lastPacket != 0) && ((now - lastPacket) < (UnsignedInt)RETURN_GONE_SILENCE)) {
		return FALSE;
	}
	const Int transSlot = translatedSlotPosition(slot, conMgr->getLocalPlayerID());
	if (transSlot == -1) {
		return FALSE;
	}
	m_goneCopy[slot] = TRUE;
	const time_t expired = (time_t)now - (time_t)TheGlobalData->m_networkPlayerTimeoutTime - 1;
	if (m_playerTimeouts[transSlot] > expired) {
		m_playerTimeouts[transSlot] = expired;
		m_busy[transSlot] = FALSE;
		MatchLog::event("slot %d asks from a game started again: its old copy is gone, it times out now", slot);
	}
	return TRUE;
}

void DisconnectManager::leaveLostState(const char *why) {
	m_lostSince = 0;
	MatchLog::event("this computer is no longer lost: %s", why);
	DM_TRACE(("no longer lost: %s", why));
}

void DisconnectManager::updateStallFlow(ConnectionManager *conMgr, time_t stalledTime) {
	if (m_leaving == TRUE) {
		return;
	}
	const time_t now = timeGetTime();
	const UnsignedInt frame = TheGameLogic->getFrame();
	for (Int i = 0; i < MAX_SLOTS; ++i) {
		const Int slot = translatedSlotPosition(i, conMgr->getLocalPlayerID());
		if (slot == -1) {
			continue;
		}
		if ((conMgr->isPlayerConnected(i) == FALSE) || (conMgr->isPlayerFrameReady(i, frame) == TRUE)) {
			m_frameWaitStart[slot] = 0;
		} else if (m_frameWaitStart[slot] == 0) {
			m_frameWaitStart[slot] = now;
		}
	}
	m_hearsNoOne = hearsNoOne(conMgr);
	// right after a long frame of this computer the silence may be its own: decide on the next update
	if ((m_lastFlowUpdate != 0) && ((now - m_lastFlowUpdate) > SILENT_PLAYER_TIME / 2)) {
		m_hearsNoOne = FALSE;
	}
	m_lastFlowUpdate = now;

	if (stalledTime <= TheGlobalData->m_networkDisconnectTime) {
		return;
	}

	// what this computer sees of the others: in the record every second, in the log every 10 seconds
	if ((now - m_lastStallRecord >= STALL_RECORD_TIME) || (m_stallLogged == FALSE)) {
		char text[600];
		describeStall(conMgr, stalledTime, text, sizeof(text));
		CrashRecord::setStall(text);
		m_lastStallRecord = now;
		if ((m_stallLogged == FALSE) || (now - m_lastStallLog >= STALL_LOG_TIME)) {
			MatchLog::event("stall: %s", text);
			m_lastStallLog = now;
			m_stallLogged = TRUE;
		}
	}

	if ((m_hearsNoOne == TRUE) && (m_noConnectionLogged == FALSE)) {
		m_noConnectionLogged = TRUE;
		MatchLog::event("this computer hears no other player");
	}
	// TheSuperHackers @feature DarBaala 26/12/2026 The lost computer no longer leaves: it stays in the match, frozen, and can come
	// back with Reconnect, or leave with Quit. Its own limit replaces the hard limit while it is lost.
	if (m_lostSince != 0) {
		Bool allGone = conMgr->getConnectedPlayerMask() != 0;
		for (Int i = 0; i < MAX_SLOTS; ++i) {
			if ((i != (Int)conMgr->getLocalPlayerID()) && (conMgr->isPlayerConnected(i) == TRUE) && (m_goneCopy[i] == FALSE)) {
				allGone = FALSE;
			}
		}
		if (allGone == TRUE) {
			leaveLostState("the games of all others were started again");
			// the wait so far does not count for the hard limit, the disconnect screen stays for the removal
			m_lastFrameTime = now - TheGlobalData->m_networkDisconnectTime - 1;
			return;
		}
		updateLostState(conMgr, now, stalledTime);
		return;
	}
	if ((m_hearsNoOne == TRUE) && (stalledTime > TheGlobalData->m_networkPlayerTimeoutTime)) {
		enterLostState();
		return;
	}
	if (stalledTime > STALL_HARD_LIMIT_TIME) {
		char why[96];
		snprintf(why, sizeof(why), "hard limit: frame %u stood for %d s", frame, (Int)(stalledTime / 1000));
		requestLeave(why, UnicodeString(L"\x041C\x0430\x0442\x0447 \x0441\x0442\x043E\x044F\x043B 90 \x0441 \x0438 \x0431\x044B\x043B \x0437\x0430\x043A\x043E\x043D\x0447\x0435\x043D. / The match stood for 90 s and was ended."));
	}
}

#endif

Bool DisconnectManager::isLocalPlayerNextPacketRouter(ConnectionManager *conMgr) {
	UnsignedInt localSlot = conMgr->getLocalPlayerID();
	UnsignedInt packetRouterSlot = conMgr->getPacketRouterSlot();
	Int transSlot = translatedSlotPosition(packetRouterSlot, localSlot);

	// stop when we have found a packet router that is connected
	while ((transSlot != -1) && (isPlayerInGame(transSlot, conMgr) == FALSE)) {
		packetRouterSlot = conMgr->getNextPacketRouterSlot(packetRouterSlot);
		if ((packetRouterSlot >= MAX_SLOTS) || (packetRouterSlot < 0)) {
			// don't know who the next packet router is going to be,
			// so this game is not going to go anywhere anymore.
			DEBUG_CRASH(("no more players left to be the packet router, this shouldn't happen."));
			return FALSE;
		}
		transSlot = translatedSlotPosition(packetRouterSlot, localSlot);
	}

	if (packetRouterSlot == localSlot) {
		return TRUE;
	}

	return FALSE;
}

Bool DisconnectManager::hasPlayerTimedOut(Int slot) {
	if (slot == -1) {
		return FALSE;
	}

#if !RETAIL_COMPATIBLE_NETWORKING
	if (hasPlayerLeft(slot) == TRUE) {
		return TRUE;
	}
	// alive and busy, below the stall limit for busy players
	if (m_busy[slot] == TRUE) {
		return FALSE;
	}
#endif

	time_t newTime = TheGlobalData->m_networkPlayerTimeoutTime - (timeGetTime() - m_playerTimeouts[slot]);
	if (newTime <= 0) {
		return TRUE;
	}

#if !RETAIL_COMPATIBLE_NETWORKING
	// keepalives come, commands do not
	if ((m_frameWaitStart[slot] != 0) && ((timeGetTime() - m_frameWaitStart[slot]) > TheGlobalData->m_networkPlayerTimeoutTime + FRAME_DATA_TIMEOUT_EXTRA)) {
		return TRUE;
	}
#endif

	return FALSE;
}

// this function assumes that we are the packet router. (or at least that
// we will be after everyone is getting disconnected)
void DisconnectManager::sendPlayerDestruct(Int slot, ConnectionManager *conMgr) {
	if ((slot < 0) || (slot >= MAX_SLOTS) || m_destroySent[slot]) {
		return;
	}
	m_destroySent[slot] = TRUE;

	UnsignedShort currentID = 0;
	if (DoesCommandRequireACommandID(NETCOMMANDTYPE_DESTROYPLAYER))
	{
		currentID = GenerateNextCommandID();
	}

	DEBUG_LOG(("Queueing DestroyPlayer %d for frame %d on frame %d as command %d",
		slot, TheNetwork->getExecutionFrame()+1, TheGameLogic->getFrame(), currentID));

	NetDestroyPlayerCommandMsg *netmsg = newInstance(NetDestroyPlayerCommandMsg);
	netmsg->setExecutionFrame(TheNetwork->getExecutionFrame()+1);
	netmsg->setPlayerID(conMgr->getLocalPlayerID());
	netmsg->setID(currentID);
	netmsg->setPlayerIndex(slot);
	conMgr->sendLocalCommand(netmsg);
	netmsg->detach();
}

// the 'slot' variable is supposed to be a translated slot position. (translated slot meaning
// that it is the player's position in the disconnect menu)
Bool DisconnectManager::isPlayerVotedOut(Int slot, ConnectionManager *conMgr) {
	if (slot == -1) {
		// we can't vote out ourselves.
		return FALSE;
	}
	Int transSlot = untranslatedSlotPosition(slot, conMgr->getLocalPlayerID());
	Int numVotes = countVotesForPlayer(transSlot);
	Int numVoters = conMgr->getNumPlayers() - 1;
#if !RETAIL_COMPATIBLE_NETWORKING
	// a player that has left is on its way out, it is not needed as a voter and its vote does not count
	for (Int i = 0; i < MAX_SLOTS; ++i) {
		Int leftSlot = translatedSlotPosition(i, conMgr->getLocalPlayerID());
		if ((i != transSlot) && (leftSlot != -1) && (hasPlayerLeft(leftSlot) == TRUE) && (conMgr->isPlayerConnected(i) == TRUE)) {
			--numVoters;
			if ((m_playerVotes[transSlot][i].vote == TRUE) && (m_playerVotes[transSlot][i].frame == TheGameLogic->getFrame())) {
				--numVotes;
			}
		}
	}
	if (numVoters < 1) {
		numVoters = 1;
	}
#endif
	if (numVotes >= numVoters) {
		return TRUE;
	}
	return FALSE;
}

UnsignedInt DisconnectManager::getMaxDisconnectFrame(ConnectionManager *conMgr) {
	UnsignedInt retval = 0;
	for (Int i = 0; i < MAX_SLOTS; ++i) {
#if !RETAIL_COMPATIBLE_NETWORKING
		// a player that has left reports the frame it stopped on, which the others may never reach
		Int transSlot = translatedSlotPosition(i, conMgr->getLocalPlayerID());
		if ((transSlot != -1) && (m_playerLeft[transSlot] == TRUE)) {
			continue;
		}
#endif
		if (m_disconnectFrames[i] > retval) {
			retval = m_disconnectFrames[i];
		}
	}
	return retval;
}

Bool DisconnectManager::isPlayerInGame(Int slot, ConnectionManager *conMgr) {
	Int transSlot = untranslatedSlotPosition(slot, conMgr->getLocalPlayerID());
	DEBUG_ASSERTCRASH((transSlot >= 0) && (transSlot < MAX_SLOTS), ("invalid slot number"));
	if (((transSlot < 0) || (transSlot >= MAX_SLOTS)) || conMgr->isPlayerConnected(transSlot) == FALSE) {
		return FALSE;
	}

	if (isPlayerVotedOut(slot, conMgr) == TRUE) {
		return FALSE;
	}

	if (hasPlayerTimedOut(slot) == TRUE) {
		return FALSE;
	}

	return TRUE;
}

void DisconnectManager::playerHasAdvancedAFrame(Int slot, UnsignedInt frame) {
	// if they have advanced beyond the frame they had been previously disconnecting on.
	if (frame >= m_disconnectFrames[slot]) {
		m_disconnectFrames[slot] = frame; // just in case we get a disconnect frame command after this is called.
		m_disconnectFramesReceived[slot] = FALSE;
	}
}

Int DisconnectManager::countVotesForPlayer(Int slot) {
	if ((slot < 0) || (slot >= MAX_SLOTS)) {
		return 0;
	}

	Int retval = 0;
	for (Int i = 0; i < MAX_SLOTS; ++i) {
		// using TheGameLogic->getFrame() cause we might not have sent our disconnect frame yet.
		if ((m_playerVotes[slot][i].vote == TRUE) && (m_playerVotes[slot][i].frame == TheGameLogic->getFrame())) {
			++retval;
		}
	}

	return retval;
}

void DisconnectManager::resetPlayersVotes(Int playerID, UnsignedInt frame, ConnectionManager *conMgr) {
	DEBUG_LOG(("DisconnectManager::resetPlayersVotes - resetting player %d's votes on frame %d", playerID, frame));

	// we need to reset this player's votes that happened before or on the given frame.
	for(Int i = 0; i < MAX_SLOTS; ++i) {
		if (m_playerVotes[i][playerID].frame <= frame) {
			DEBUG_LOG(("DisconnectManager::resetPlayersVotes - resetting player %d's vote for player %d from frame %d on frame %d", playerID, i, m_playerVotes[i][playerID].frame, frame));
			m_playerVotes[i][playerID].vote = FALSE;
		}
	}
}
