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

#pragma once

#include "Common/FrameRateLimit.h"


// TheSuperHackers @todo Use unsigned integers for fps values
// TheSuperHackers @todo Consolidate the GlobalData::m_useFpsLimit and FramePacer::m_enableFpsLimit
// TheSuperHackers @todo Implement new fast forward in here
class FramePacer
{
public:

	typedef UnsignedInt LogicTimeQueryFlags;
	enum LogicTimeQueryFlags_ CPP_11(: LogicTimeQueryFlags)
	{
		IgnoreFrozenTime = 1<<0, ///< Ignore frozen time for the query
		IgnoreHaltedGame = 1<<1, ///< Ignore halted game for the query
	};

	enum { WaitingFps = 30 }; ///< frame rate limit while the match waits for players
	enum { SyncScreenTime = 10 * 1000, SyncPauseTime = 10 * 1000 }; ///< milliseconds: how often the rate of the screen is read; how long no picture waits after it took too long
	enum { HeadlessNetworkFps = 120 }; ///< loop limit of a headless copy in a network match at real speed

	FramePacer();
	~FramePacer();

	void update(); ///< Signal that the app/render update is done and wait for the fps limit if applicable.
	void reset(); ///< Move the frame timing anchor to now and predict the next update time from the target frame rate. Call after a long blocking operation so its duration does not leak into the next frame delta.

	void setFramesPerSecondLimit( Int fps ); ///< Set the update fps limit.
	Int  getFramesPerSecondLimit() const; ///< Get the update fps limit.
	void enableFramesPerSecondLimit( Bool enable ); ///< Enable or disable the update fps limit.
	Bool isFramesPerSecondLimitEnabled() const; ///< Returns whether the fps limit is enabled here.
	Bool isActualFramesPerSecondLimitEnabled() const; ///< Returns whether the fps limit is actually enabled when considering all game settings and setups.
	void setMatchRenderLimitDisabled( Bool disabled ); ///< Switch the render fps limit off for the running match only. Does not change the user's limit settings.
	/// The match waits for players (disconnect screen, repair): the window is not topmost, the cursor is free and the frame rate is limited.
	void setWaitingForPlayers( Bool waiting );
	Bool isWaitingForPlayers() const { return m_waitingForPlayers; }
	Bool isMatchRenderLimitDisabled() const;
	Bool isScriptFastForward() const; ///< Returns whether a script or the tactical view fast forwards the game time.
	Int  getActualFramesPerSecondLimit() const; ///< Get the actual update fps limit. Outside of network games it is raised to the logic time scale fps.

	/// TheSuperHackers @feature DarBaala 31/12/2026 Vertical sync (Options.ini VerticalSync): the picture that is drawn now waits for the
	/// screen. TRUE once per update, so loading screens and movies with their own loop never wait. See updateVerticalSync.
	Bool takeWaitForScreen();

	Real getUpdateTime() const; ///< Get the last update delta time in seconds.
	Real getUpdateFps() const; ///< Get the last update fps.
	Real getBaseOverUpdateFpsRatio(Real minUpdateFps = 5.0f); ///< Get the last engine base over update fps ratio. Used to scale user inputs to a frame rate independent speed.

	void setTimeFrozen(Bool frozen); ///< Set time frozen. Allows scripted camera movement.
	void setGameHalted(Bool halted); ///< Set game halted. Does not allow scripted camera movement.
	Bool isTimeFrozen() const;
	Bool isGameHalted() const;

	void setLogicTimeScaleFps( Int fps ); ///< Set the logic time scale fps and therefore the simulation speed. Does not apply to network matches. Use RenderFpsPreset::UncappedFpsValue for as fast as possible.
	Int  getLogicTimeScaleFps() const; ///< Get the raw logic time scale fps value.
	void enableLogicTimeScale( Bool enable ); ///< Enable or disable the logic time scale setup. Enabled by default. If disabled, the simulation time scale is bound to the render frame time or network update time.
	Bool isLogicTimeScaleEnabled() const; ///< Check whether the logic time scale setup is enabled.
	Int  getActualLogicTimeScaleFps(LogicTimeQueryFlags flags = 0) const; ///< Get the real logic time scale fps, depending on the max render fps, network state and enabled state.
	Real getActualLogicTimeScaleRatio(LogicTimeQueryFlags flags = 0) const; ///< Get the real logic time scale ratio, depending on the max render fps, network state and enabled state.
	Real getActualLogicTimeScaleOverFpsRatio(LogicTimeQueryFlags flags = 0) const; ///< Get the real logic time scale over render fps ratio, used to scale down steps in render updates to match logic updates.
	Real getLogicTimeStepSeconds(LogicTimeQueryFlags flags = 0) const; ///< Get the logic time step in seconds
	Real getLogicTimeStepMilliseconds(LogicTimeQueryFlags flags = 0) const; ///< Get the logic time step in milliseconds

	Real getLogicFramesPerRenderUpdate() const; ///< How many logic frames one render update covers, in (0,1]. For client animations that count render updates: add this per update instead of 1, so they take the same game time at any render fps. Keeps running while time is frozen or the game is halted, as a per update counter does.

	Real getLogicFramePhase() const; ///< Get how far the current render step reaches into the current logic frame, in [0,1]. Used to interpolate render updates between logic updates.

protected:

	void updateVerticalSync();
	Bool isRenderLimitAllowed() const; ///< Not while the game runs as fast as it can.
	Int getNeededUpdateFps() const; ///< So many updates per second the game speed needs, because an update does one logic frame at most.

	FrameRateLimit m_frameRateLimit;

	Int m_maxFPS; ///< Maximum frames per second for rendering
	Int m_logicTimeScaleFPS; ///< Maximum frames per second for logic time scale

	Real m_updateTime; ///< Last update delta time in seconds
	Real m_logicFramePhase; ///< How far the current render step reaches into the current logic frame, ranging 0 to 1.

	Bool m_enableFpsLimit;
	Bool m_matchRenderLimitDisabled;
	Bool m_waitingForPlayers;
	Bool m_wasTopmost;
	Bool m_enableLogicTimeScale;
	Bool m_isTimeFrozen;
	Bool m_isGameHalted;

	Int m_syncFps; ///< Vertical sync: the rate of the screen, 0 while it is off or cannot be used
	Bool m_waitForScreen; ///< the next picture waits
	Int m_syncWaits; ///< pictures of this second that waited
	Int m_syncUpdates; ///< updates in this second
	UnsignedInt m_syncSecondStart;
	UnsignedInt m_syncPauseEnd; ///< until then no picture waits, because the last ones waited too long
	Bool m_syncPaused;
	Int m_syncPauses; ///< pauses without a good second between them, each is twice as long as the last
	void *m_screen; ///< the monitor of the window
	Int m_screenFps;
	UnsignedInt m_screenTime; ///< when the rate was read
};

extern FramePacer* TheFramePacer;
