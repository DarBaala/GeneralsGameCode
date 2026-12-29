/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2025 TheSuperHackers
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

// The decisions of FocusGuard without any Windows call, so that NMTEG/tests/focus_logic.cpp can test them alone.
// All times are milliseconds of GetTickCount64.

#pragma once

namespace FocusLogic
{
	typedef unsigned long long Time;

	const Time EARLY_MS = 15000;		///< so long after the start, a return or a change of the display mode the shell may be sent back
	const Time SETTLE_MS = 300;			///< a loss that ends by itself is left alone
	const Time ASKS_WAIT_MS = 500;		///< a program that may ask the player something gets the screen after this
	const Time RETRY_MS = 500;			///< Windows may refuse at first and allow it after the next move of the mouse
	const Time GIVE_UP_MS = 1500;		///< after the first try to get the front back
	const Time OWN_CHANGE_MS = 3000;	///< a loss so soon after the change of the display mode comes from the change
	const Time OWN_GIVE_UP_MS = 10000;	///< the picture stays longer then: a click on it is enough, a new change would only repeat it
	const Time TRIES_WINDOW_MS = 30000;
	const int MAX_TRIES = 3;			///< within TRIES_WINDOW_MS, then the other program wins

	enum Action
	{
		NOTHING,
		TAKE_BACK,
		MINIMIZE,
		LEAVE,			///< the window is minimized already, only the display mode goes back
	};

	enum Reason
	{
		NO_REASON,
		PLAYER_SWITCHED,
		TOO_OFTEN,
		WINDOWS_ASKS,
		NOT_BACK,
		MINIMIZED_BY_OTHER,
	};

	/// What the computer looks like at the moment.
	struct View
	{
		bool player;		///< the player switched away: Alt, the Windows key, a click outside, the task manager ..
		bool asks;			///< the program in front may ask the player something, for example the firewall: never cover it
		bool shell;			///< explorer.exe is in front; it gets the front when nobody else has it
		bool minimized;		///< the window was minimized after the game came to the front
	};

	class Guard
	{
	public:
		Guard() : m_waiting(false), m_early(false), m_own(false), m_gaveUp(false), m_lostAt(0), m_triedAt(0), m_tries(0),
			m_reason(NO_REASON) {}

		/// The game lost the front. NOTHING: it keeps its window and its display mode, call step until isWaiting is false.
		Action lost(Time now, const View &view, bool early, bool own)
		{
			m_early = early || own;
			m_own = own;
			m_lostAt = now;
			m_triedAt = 0;
			m_asksSince = 0;
			m_waiting = true;
			if (view.player || view.minimized)
				return step(now, view);
			if (m_tries != 0 && now - m_firstTry >= TRIES_WINDOW_MS)
				m_tries = 0;
			return m_tries >= MAX_TRIES ? end(MINIMIZE, TOO_OFTEN) : step(now, view);
		}

		Action step(Time now, const View &view)
		{
			if (!m_waiting)
				return NOTHING;
			if (view.minimized)
				return end(LEAVE, MINIMIZED_BY_OTHER);
			if (view.player)
				return end(MINIMIZE, PLAYER_SWITCHED);
			if (view.asks || (view.shell && !m_early))
			{
				// also when it comes while the game waits for something else
				if (m_asksSince == 0)
					m_asksSince = now;
				return now - m_asksSince >= ASKS_WAIT_MS ? end(MINIMIZE, WINDOWS_ASKS) : NOTHING;
			}
			m_asksSince = 0;
			if (m_triedAt != 0)
			{
				if (now - m_triedAt >= (m_own ? OWN_GIVE_UP_MS : GIVE_UP_MS))
					return end(MINIMIZE, NOT_BACK);
				if (now - m_retriedAt < RETRY_MS)
					return NOTHING;
				m_retriedAt = now;
				return TAKE_BACK;
			}
			if (now - m_lostAt < SETTLE_MS)
				return NOTHING;
			if (m_tries++ == 0)
				m_firstTry = now;
			m_triedAt = m_retriedAt = now;
			return TAKE_BACK;
		}

		/// The game is in front again. After it gave up only the player brings it back, so the tries count from zero.
		void returned()
		{
			if (m_gaveUp)
				m_tries = 0;
			m_gaveUp = false;
			m_waiting = false;
		}

		bool isWaiting() const { return m_waiting; }
		bool hasTried() const { return m_triedAt != 0; }
		bool isFirstTry() const { return m_triedAt == m_retriedAt; }
		bool isOwnChange() const { return m_own; }
		int getTries() const { return m_tries; }
		Time getLostAt() const { return m_lostAt; }
		Reason getReason() const { return m_reason; }

	private:
		Action end(Action action, Reason reason)
		{
			m_waiting = false;
			m_gaveUp = true;
			m_reason = reason;
			return action;
		}

		bool m_waiting;
		bool m_early;
		bool m_own;
		bool m_gaveUp;
		Time m_lostAt;
		Time m_triedAt;		///< 0 before the try of this loss
		Time m_retriedAt = 0;
		Time m_asksSince = 0;
		Time m_firstTry = 0;
		int m_tries;
		Reason m_reason;
	};
}
