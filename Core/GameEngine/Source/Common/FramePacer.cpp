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
#include "PreRTS.h"

#include "Common/FramePacer.h"

#include "GameClient/View.h"
#include "GameClient/Mouse.h"
#include "Common/FrameShots.h"
#include "Common/GameEngine.h"
#include "Common/GlobalData.h"
#include "Common/MatchLog.h"

#include "GameLogic/GameLogic.h"
#include "GameLogic/ScriptEngine.h"

#include "GameNetwork/NetworkDefs.h"
#include "GameNetwork/NetworkInterface.h"


FramePacer* TheFramePacer = nullptr;

FramePacer::FramePacer()
{
	// Set the time slice size to 1 ms.
	timeBeginPeriod(1);

	m_maxFPS = BaseFps;
	m_logicTimeScaleFPS = LOGICFRAMES_PER_SECOND;
	m_updateTime = 1.0f / (Real)BaseFps; // initialized to something to avoid division by zero on first use
	m_logicFramePhase = 1.0f;
	m_enableFpsLimit = FALSE;
	m_matchRenderLimitDisabled = FALSE;
	m_waitingForPlayers = FALSE;
	m_wasTopmost = FALSE;
	// TheSuperHackers @tweak The logic time scale is enabled by default so that the simulation runs at
	// LOGICFRAMES_PER_SECOND outside of network games, independent of the render frame rate.
	m_enableLogicTimeScale = TRUE;
	m_isTimeFrozen = FALSE;
	m_isGameHalted = FALSE;
	m_syncFps = 0;
	m_waitForScreen = FALSE;
	m_syncWaits = 0;
	m_syncUpdates = 0;
	m_syncSecondStart = 0;
	m_syncPauseEnd = 0;
	m_syncPaused = FALSE;
	m_syncPauses = 0;
	m_screen = nullptr;
	m_screenFps = 0;
	m_screenTime = 0;
}

FramePacer::~FramePacer()
{
	// Restore the previous time slice for Windows.
	timeEndPeriod(1);
}

extern Int TheTestLoopFps;

// TheSuperHackers @feature DarBaala 31/12/2026 Vertical sync. The logic waits for the picture: an update does one logic frame at most, and
// a network match goes as fast as its slowest player. So the wait for the screen must never be what holds the match:
// - Only when the screen is clearly faster than the game speed. Else (a screen of 30 Hz, a fast match on 60 Hz) all is as without it.
// - Only while the game is in front. A covered or minimized window gets no steady beat from Windows; the rate is limited all the same.
// - When a second with waits has too few updates, whatever the reason, no picture waits for the next 10 seconds, then 20, 40 ...
// The rate is limited a little above that of the screen, so that the screen gives the beat and the limit only holds when it does not.
void FramePacer::updateVerticalSync()
{
	extern HWND ApplicationHWnd;
	const Int before = m_syncFps;
	const UnsignedInt now = timeGetTime();
	m_waitForScreen = FALSE;
	m_syncFps = 0;

	if (TheGlobalData != nullptr && TheGlobalData->m_verticalSync && !TheGlobalData->m_headless && ApplicationHWnd != nullptr)
	{
		void *screen = MonitorFromWindow(ApplicationHWnd, MONITOR_DEFAULTTONEAREST);
		if (screen != m_screen || now - m_screenTime >= SyncScreenTime)
		{
			m_screen = screen;
			m_screenTime = now;
			m_screenFps = 0;
			MONITORINFOEXA info;
			memset(&info, 0, sizeof(info));
			info.cbSize = sizeof(info);
			DEVMODEA mode;
			memset(&mode, 0, sizeof(mode));
			mode.dmSize = sizeof(mode);
			if (GetMonitorInfoA((HMONITOR)screen, &info) && EnumDisplaySettingsA(info.szDevice, ENUM_CURRENT_SETTINGS, &mode))
				m_screenFps = (Int)mode.dmDisplayFrequency;	// 0 and 1 mean the default of the hardware
		}
		if (isRenderLimitAllowed() && m_screenFps * 4 >= getNeededUpdateFps() * 5)
			m_syncFps = m_screenFps;
	}

	if (m_syncFps != before)
	{
		if (m_syncFps > 0)
			MatchLog::event("vertical sync: on, the screen has %d Hz", m_syncFps);
		else
			MatchLog::event("vertical sync: off (screen %d Hz, the game needs %d updates per second)", m_screenFps, getNeededUpdateFps());
	}

	const Int slowestFps = getNeededUpdateFps() * 23 / 20;
	++m_syncUpdates;
	const UnsignedInt passed = now - m_syncSecondStart;
	if (passed >= 1000)
	{
		const Int fps = (Int)(m_syncUpdates * 1000 / passed);
		// a much longer time is a map that was loaded
		if (m_syncFps > 0 && m_syncWaits > 0 && fps < slowestFps && passed < 2000)
		{
			if (!m_syncPaused)
				MatchLog::event("vertical sync: no waiting for the screen for now, only %d updates per second", fps);
			m_syncPaused = TRUE;
			m_syncPauseEnd = now + (SyncPauseTime << m_syncPauses);
			m_syncPauses = std::min(m_syncPauses + 1, 6);
		}
		else if (m_syncWaits > 0 && m_syncWaits >= m_syncUpdates - 1)	// a whole second with waits
		{
			if (m_syncPaused)
				MatchLog::event("vertical sync: the pictures wait for the screen again, %d updates per second", fps);
			m_syncPaused = FALSE;
			m_syncPauses = 0;
		}
		m_syncSecondStart = now;
		m_syncUpdates = 0;
		m_syncWaits = 0;
	}

	m_waitForScreen = m_syncFps > 0 && TheGameEngine != nullptr && TheGameEngine->isActive() && !IsIconic(ApplicationHWnd)
		&& !m_waitingForPlayers && getActualFramesPerSecondLimit() >= slowestFps && (!m_syncPaused || (Int)(now - m_syncPauseEnd) >= 0);
}

Bool FramePacer::takeWaitForScreen()
{
	const Bool wait = m_waitForScreen;
	m_waitForScreen = FALSE;
	m_syncWaits += wait ? 1 : 0;
	return wait;
}

Int FramePacer::getNeededUpdateFps() const
{
	if (TheNetwork != nullptr)
		return std::max<Int>(LOGICFRAMES_PER_SECOND, TheNetwork->getGameSpeed());
	return isLogicTimeScaleEnabled() ? std::min<Int>(getLogicTimeScaleFps(), RenderFpsPreset::UncappedFpsValue) : LOGICFRAMES_PER_SECOND;
}

void FramePacer::update()
{
	// Uses a high resolution counter to cap the frame rate more accurately to the desired limit than retail did.
	updateVerticalSync();
	UnsignedInt maxFps = getActualFramesPerSecondLimit();
	// TheSuperHackers @feature While the match waits for players the game needs little of the computer.
	if (m_waitingForPlayers && maxFps > WaitingFps)
		maxFps = WaitingFps;
	// TheSuperHackers @performance A network match switches the render limit off. A headless copy draws nothing, so its loop would
	// spin tens of thousands of times per second; the network paces the logic anyway. Not for the as fast as possible tests.
	if (TheGlobalData != nullptr && TheGlobalData->m_headless && TheNetwork != nullptr && !FrameShots::isUnlimitedSpeedTest() && maxFps > HeadlessNetworkFps)
		maxFps = (TheTestLoopFps > 0) ? min((UnsignedInt)TheTestLoopFps, (UnsignedInt)HeadlessNetworkFps) : (UnsignedInt)HeadlessNetworkFps;
	m_updateTime = m_frameRateLimit.wait(maxFps);

	if (TheGameLogic != nullptr)
	{
		// Set or advance the logic frame phase by the render step that the next update will draw.
		// It is capped at a whole logic frame, because the render steps in between can add up to more than one.
		// Consumers are expected to interpolate towards the next logic frame and not extrapolate past it.
		const Real timeScale = getActualLogicTimeScaleOverFpsRatio();

		if (TheGameLogic->hasUpdated())
		{
			m_logicFramePhase = timeScale;
		}
		else
		{
			m_logicFramePhase = min(1.0f, m_logicFramePhase + timeScale);
		}
	}
}

void FramePacer::setWaitingForPlayers( Bool waiting )
{
	if (m_waitingForPlayers == waiting)
		return;
	m_waitingForPlayers = waiting;
	if (TheMouse != nullptr)
		TheMouse->onWaitingForPlayers(waiting);
	extern HWND ApplicationHWnd;
	if (ApplicationHWnd == nullptr || TheGlobalData == nullptr || TheGlobalData->m_headless)
		return;
	// Other windows, Alt+Tab and the Windows key work normally while the match waits. Only asynchronous window calls.
	if (waiting)
	{
		m_wasTopmost = (GetWindowLongPtr(ApplicationHWnd, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
		if (m_wasTopmost)
			SetWindowPos(ApplicationHWnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
	}
	else if (m_wasTopmost)
	{
		m_wasTopmost = FALSE;
		if (GetForegroundWindow() == ApplicationHWnd)
			SetWindowPos(ApplicationHWnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
	}
}

void FramePacer::reset()
{
	m_frameRateLimit.reset();
	m_updateTime = 1.0f / (Real)getActualFramesPerSecondLimit();
	m_logicFramePhase = 1.0f;
}

void FramePacer::setFramesPerSecondLimit( Int fps )
{
	DEBUG_LOG(("FramePacer::setFramesPerSecondLimit() - setting max fps to %d (TheGlobalData->m_useFpsLimit == %d)", fps, TheGlobalData->m_useFpsLimit));
	m_maxFPS = fps;
}

Int FramePacer::getFramesPerSecondLimit()  const
{
	return m_maxFPS;
}

void FramePacer::enableFramesPerSecondLimit( Bool enable )
{
	m_enableFpsLimit = enable;
}

Bool FramePacer::isFramesPerSecondLimitEnabled() const
{
	return m_enableFpsLimit;
}

void FramePacer::setMatchRenderLimitDisabled( Bool disabled )
{
	m_matchRenderLimitDisabled = disabled;
}

Bool FramePacer::isMatchRenderLimitDisabled() const
{
	return m_matchRenderLimitDisabled;
}

Bool FramePacer::isActualFramesPerSecondLimitEnabled() const
{
	return isRenderLimitAllowed() && TheGlobalData->m_useFpsLimit && isFramesPerSecondLimitEnabled();
}

Bool FramePacer::isRenderLimitAllowed() const
{
	Bool allowFpsLimit = true;

	allowFpsLimit &= !m_matchRenderLimitDisabled;

	allowFpsLimit &= !isScriptFastForward();

	if (TheGameLogic != nullptr)
	{
#if defined(_ALLOW_DEBUG_CHEATS_IN_RELEASE)
		allowFpsLimit &= !(!TheGameLogic->isGamePaused() && TheGlobalData->m_TiVOFastMode);
#else	//always allow this cheat key if we're in a replay game.
		allowFpsLimit &= !(!TheGameLogic->isGamePaused() && TheGlobalData->m_TiVOFastMode && TheGameLogic->isInReplayGame());
#endif
	}

	return allowFpsLimit;
}

Bool FramePacer::isScriptFastForward() const
{
	if (TheTacticalView != nullptr)
	{
		return TheTacticalView->getTimeMultiplier() > 1 || TheScriptEngine->isTimeFast();
	}
	return false;
}

Int FramePacer::getActualFramesPerSecondLimit() const
{
	const Int syncLimit = m_syncFps > 0 ? m_syncFps + std::max(3, m_syncFps / 20) : (Int)RenderFpsPreset::UncappedFpsValue;
	if (!isActualFramesPerSecondLimitEnabled())
	{
		return syncLimit;
	}

	Int fpsLimit = getFramesPerSecondLimit();

	// TheSuperHackers @tweak Outside of network games the update loop is raised to the logic time scale fps
	// when that is above the render fps limit, so that one logic update per engine update reaches the chosen
	// game speed. The raw value is used so that frozen time and halted game do not change the loop rate.
	if (TheNetwork == nullptr && isLogicTimeScaleEnabled())
	{
		fpsLimit = std::max(fpsLimit, getLogicTimeScaleFps());
	}
	// A render limit that was switched on in a match must not slow a faster match for everybody.
	else if (TheNetwork != nullptr && TheNetwork->getGameSpeed() > LOGICFRAMES_PER_SECOND)
	{
		fpsLimit = std::max(fpsLimit, TheNetwork->getGameSpeed());
	}

	// The limit at the rate of the screen (59 for 59.94 Hz) gives way to the screen itself, a lower one stays.
	if (m_syncFps > 0 && fpsLimit >= m_syncFps - 1)
	{
		fpsLimit = syncLimit;
	}

	return fpsLimit;
}

Real FramePacer::getUpdateTime()  const
{
	return m_updateTime;
}

Real FramePacer::getUpdateFps()  const
{
	return 1.0f / m_updateTime;
}

Real FramePacer::getBaseOverUpdateFpsRatio(Real minUpdateFps)
{
	// Update fps is floored to default 5 fps, 200 ms.
	// Useful to prevent insane ratios on frame spikes/stalls.
	return (Real)BaseFps / std::max(getUpdateFps(), minUpdateFps);
}

void FramePacer::setTimeFrozen(Bool frozen)
{
	m_isTimeFrozen = frozen;
}

void FramePacer::setGameHalted(Bool halted)
{
	m_isGameHalted = halted;
}

Bool FramePacer::isTimeFrozen() const
{
	return m_isTimeFrozen;
}

Bool FramePacer::isGameHalted() const
{
	return m_isGameHalted;
}

void FramePacer::setLogicTimeScaleFps( Int fps )
{
	m_logicTimeScaleFPS = fps;
}

Int FramePacer::getLogicTimeScaleFps() const
{
	return m_logicTimeScaleFPS;
}

void FramePacer::enableLogicTimeScale( Bool enable )
{
	m_enableLogicTimeScale = enable;
}

Bool FramePacer::isLogicTimeScaleEnabled() const
{
	return m_enableLogicTimeScale;
}

Int FramePacer::getActualLogicTimeScaleFps(LogicTimeQueryFlags flags) const
{
	if (m_isTimeFrozen && (flags & IgnoreFrozenTime) == 0)
	{
		return 0;
	}

	if (m_isGameHalted && (flags & IgnoreHaltedGame) == 0)
	{
		return 0;
	}

	if (TheNetwork != nullptr)
	{
		return TheNetwork->getFrameRate();
	}

	if (isLogicTimeScaleEnabled())
	{
		return getLogicTimeScaleFps();
	}

	// Returns uncapped value to align with the render update as per the original game behavior.
	// This is only used while the time scale is temporarily disabled, for example for the single frame step.
	return RenderFpsPreset::UncappedFpsValue;
}

Real FramePacer::getActualLogicTimeScaleRatio(LogicTimeQueryFlags flags) const
{
	return (Real)getActualLogicTimeScaleFps(flags) / LOGICFRAMES_PER_SECONDS_REAL;
}

Real FramePacer::getActualLogicTimeScaleOverFpsRatio(LogicTimeQueryFlags flags) const
{
	// Clamps ratio to max 1, because at most one logic update happens per render update.
	return min(1.0f, (Real)getActualLogicTimeScaleFps(flags) / getUpdateFps());
}

Real FramePacer::getLogicTimeStepSeconds(LogicTimeQueryFlags flags) const
{
	return SECONDS_PER_LOGICFRAME_REAL * getActualLogicTimeScaleOverFpsRatio(flags);
}

Real FramePacer::getLogicTimeStepMilliseconds(LogicTimeQueryFlags flags) const
{
	return MSEC_PER_LOGICFRAME_REAL * getActualLogicTimeScaleOverFpsRatio(flags);
}

Real FramePacer::getLogicFramesPerRenderUpdate() const
{
	return getActualLogicTimeScaleOverFpsRatio(IgnoreFrozenTime | IgnoreHaltedGame);
}

Real FramePacer::getLogicFramePhase() const
{
	return m_logicFramePhase;
}
