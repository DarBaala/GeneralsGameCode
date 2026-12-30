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

/** FrameMetrics.cpp */

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include <algorithm>
#include <numeric>

#include "GameNetwork/FrameMetrics.h"
#include "GameNetwork/Transport.h"
#include "Common/FramePacer.h"
#include "GameClient/Display.h"
#include "GameNetwork/NetworkInterface.h"
#include "GameNetwork/networkutil.h"

FrameMetrics::FrameMetrics()
{
	m_averageFps = 0.0f;
	m_averageLatency = 0.0f;
	m_cushionIndex = 0;
	m_fpsListIndex = 0;
	m_lastFpsTimeThing = 0;
	m_minimumCushion = 0;

	m_pendingLatencies = NEW time_t[MAX_FRAMES_AHEAD];
	for(Int i = 0; i < MAX_FRAMES_AHEAD; i++)
		m_pendingLatencies[i] = 0;
	m_fpsList = NEW Real[TheGlobalData->m_networkFPSHistoryLength];
	m_latencyList = NEW Real[TheGlobalData->m_networkLatencyHistoryLength];
}

FrameMetrics::~FrameMetrics() {
	delete[] m_fpsList;
	m_fpsList = nullptr;

	delete[] m_latencyList;
	m_latencyList = nullptr;

	delete[] m_pendingLatencies;
	m_pendingLatencies = nullptr;
}

void FrameMetrics::init() {
	m_averageFps = 30;
	m_averageLatency = (Real)0.2;
	m_minimumCushion = -1;

	UnsignedInt i = 0;
	for (; i < TheGlobalData->m_networkFPSHistoryLength; ++i) {
		m_fpsList[i] = 30.0;
	}
	m_fpsListIndex = 0;
	for (i = 0; i < TheGlobalData->m_networkLatencyHistoryLength; ++i) {
		m_latencyList[i] = (Real)0.2;
	}
	m_cushionIndex = 0;
#if !RETAIL_COMPATIBLE_NETWORKING
	for (i = 0; i < LATENCY_WINDOW; ++i) {
		m_latencyWindow[i] = (Real)0.2;
	}
	for (i = 0; i < FPS_WINDOW; ++i) {
		m_fpsWindow[i] = 30.0f;
	}
	m_fpsWindowIndex = 0;
	m_runAheadLatency = (Real)0.2;
	m_medianFps = 30.0f;
#endif
}

void FrameMetrics::reset() {
	init();
}

// The pictures per second. A headless copy draws none and always tells the normal rate; in a faster match its main loop counts.
static Real getMeasuredFps() {
	if (TheGlobalData->m_headless && (TheNetwork != nullptr) && (TheNetwork->getGameSpeed() > LOGICFRAMES_PER_SECOND)) {
		return TheFramePacer->getUpdateFps();
	}
	return TheDisplay->getAverageFPS();
}

void FrameMetrics::doPerFrameMetrics(UnsignedInt frame) {
	// Do the measurement of the fps.
	time_t curTime = timeGetTime();
	if ((curTime - m_lastFpsTimeThing) >= 1000) {
//		if ((m_fpsListIndex % 16) == 0) {
//			DEBUG_LOG(("FrameMetrics::doPerFrameMetrics - adding %f to fps history. average before: %f ", m_fpsList[m_fpsListIndex], m_averageFps));
//		}
		m_averageFps -= ((m_fpsList[m_fpsListIndex])) / TheGlobalData->m_networkFPSHistoryLength; // subtract out the old value from the average.
		m_fpsList[m_fpsListIndex] = getMeasuredFps();
//		m_fpsList[m_fpsListIndex] = TheGameClient->getFrame() - m_fpsStartingFrame;
		m_averageFps += ((Real)(m_fpsList[m_fpsListIndex])) / TheGlobalData->m_networkFPSHistoryLength; // add the new value to the average.
//		DEBUG_LOG(("average after: %f", m_averageFps));
		++m_fpsListIndex;
		m_fpsListIndex %= TheGlobalData->m_networkFPSHistoryLength;
		m_lastFpsTimeThing = curTime;
#if !RETAIL_COMPATIBLE_NETWORKING
		// the median of the last seconds: one slow second (a hitch) does not slow the match, a slow computer does within seconds
		m_fpsWindow[m_fpsWindowIndex] = getMeasuredFps();
		m_fpsWindowIndex = (m_fpsWindowIndex + 1) % FPS_WINDOW;
		Real sorted[FPS_WINDOW];
		memcpy(sorted, m_fpsWindow, sizeof(sorted));
		std::sort(sorted, sorted + FPS_WINDOW);
		m_medianFps = sorted[FPS_WINDOW / 2];
#endif
	}

	Int pendingLatenciesIndex = frame % MAX_FRAMES_AHEAD;
	m_pendingLatencies[pendingLatenciesIndex] = curTime;

}

void FrameMetrics::restartPendingLatencies() {
	const time_t curTime = timeGetTime();
	for (Int i = 0; i < MAX_FRAMES_AHEAD; ++i) {
		m_pendingLatencies[i] = curTime;
	}
	m_lastFpsTimeThing = curTime;
}

void FrameMetrics::processLatencyResponse(UnsignedInt frame) {
	// TheSuperHackers @tweak The arrival time of the acknowledgement, measured by the network thread.
	time_t curTime = Transport::getPacketTime();
	Int pendingIndex = frame % MAX_FRAMES_AHEAD;
	time_t timeDiff = curTime - m_pendingLatencies[pendingIndex];

	Int latencyListIndex = frame % TheGlobalData->m_networkLatencyHistoryLength;
	m_latencyList[latencyListIndex] = (Real)timeDiff / (Real)1000; // convert to seconds from milliseconds.
	const Real latencySum = std::accumulate(m_latencyList, m_latencyList + TheGlobalData->m_networkLatencyHistoryLength, 0.0f);
	m_averageLatency = latencySum / (Real)TheGlobalData->m_networkLatencyHistoryLength;
#if !RETAIL_COMPATIBLE_NETWORKING
	// TheSuperHackers @bugfix A reply that took longer than the largest run-ahead can cover comes from a stopped computer, not
	// from the line. Such a sample would hold the run-ahead at its top for the whole window; the stall flow handles the stop.
	if (timeDiff > LATENCY_SAMPLE_MAX_MS) {
		return;
	}
	m_latencyWindow[frame % LATENCY_WINDOW] = (Real)timeDiff / (Real)1000;
	Real sum = 0.0f;
	Real highest = 0.0f;
	for (Int i = 0; i < LATENCY_WINDOW; ++i) {
		sum += m_latencyWindow[i];
		highest = std::max(highest, m_latencyWindow[i]);
	}
	const Real mean = sum / (Real)LATENCY_WINDOW;
	Real var = 0.0f;
	for (Int i = 0; i < LATENCY_WINDOW; ++i) {
		var += (m_latencyWindow[i] - mean) * (m_latencyWindow[i] - mean);
	}
	m_runAheadLatency = std::min(highest, mean + 2.0f * sqrtf(var / (Real)LATENCY_WINDOW));
#endif

	if (frame % 16 == 0) {
//		DEBUG_LOG(("ConnectionManager::processFrameInfoAck - average latency = %f", m_averageLatency));
	}
}

void FrameMetrics::addCushion(Int cushion) {
	++m_cushionIndex;
	m_cushionIndex %= TheGlobalData->m_networkCushionHistoryLength;
	if (m_cushionIndex == 0) {
		m_minimumCushion = -1;
	}
	if ((cushion < m_minimumCushion) || (m_minimumCushion == -1)) {
		m_minimumCushion = cushion;
	}
}

Int FrameMetrics::getAverageFPS() {
#if !RETAIL_COMPATIBLE_NETWORKING
	return (Int)m_medianFps;
#else
	return (Int)m_averageFps;
#endif
}

Real FrameMetrics::getAverageLatency() {
#if !RETAIL_COMPATIBLE_NETWORKING
	return m_runAheadLatency;
#else
	return m_averageLatency;
#endif
}

Int FrameMetrics::getMinimumCushion() {
	return m_minimumCushion;
}
