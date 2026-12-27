/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2026 TheSuperHackers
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

// TheSuperHackers @feature DarBaala 27/12/2026 See InternetState.h.

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameNetwork/InternetState.h"
#include "Common/MatchLog.h"

#include <objbase.h>
#include <netlistmgr.h>

namespace InternetState
{
namespace
{
	enum { STATE_UNKNOWN, STATE_GONE, STATE_THERE };
	const DWORD ASK_GAP = 1000;

	HANDLE s_thread = nullptr;
	HANDLE s_stopEvent = nullptr;
	volatile LONG s_state = STATE_UNKNOWN;
	LONG s_shown = STATE_UNKNOWN;
	Bool s_wasThere = FALSE;
	Bool s_lostForTest = FALSE;

	DWORD WINAPI threadMain(LPVOID param)
	{
		const HANDLE stopEvent = (HANDLE)param;
		const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
		INetworkListManager *manager = nullptr;
		if (SUCCEEDED(CoCreateInstance(__uuidof(NetworkListManager), nullptr, CLSCTX_ALL, __uuidof(INetworkListManager), (void **)&manager)))
		{
			do
			{
				VARIANT_BOOL connected = VARIANT_FALSE;
				if (SUCCEEDED(manager->get_IsConnectedToInternet(&connected)))
					InterlockedExchange(&s_state, connected != VARIANT_FALSE ? STATE_THERE : STATE_GONE);
			}
			while (WaitForSingleObject(stopEvent, ASK_GAP) == WAIT_TIMEOUT);
			manager->Release();
		}
		if (SUCCEEDED(init))
			CoUninitialize();
		CloseHandle(stopEvent);
		return 0;
	}
}

void start()
{
	stop();
	InterlockedExchange(&s_state, STATE_UNKNOWN);
	s_shown = STATE_UNKNOWN;
	s_wasThere = FALSE;
	s_stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	if (s_stopEvent == nullptr)
		return;
	s_thread = CreateThread(nullptr, 0, threadMain, s_stopEvent, 0, nullptr);
	if (s_thread == nullptr)
	{
		CloseHandle(s_stopEvent);
		s_stopEvent = nullptr;
	}
}

void stop()
{
	if (s_thread == nullptr)
		return;
	// the thread owns the event and closes it; an answer of Windows that takes long does not hold up the end of the match
	SetEvent(s_stopEvent);
	CloseHandle(s_thread);
	s_thread = nullptr;
	s_stopEvent = nullptr;
}

void update()
{
	const LONG state = s_state;
	if (s_thread == nullptr || state == s_shown)
		return;
	if (state == STATE_THERE)
	{
		if (s_shown != STATE_UNKNOWN)
			MatchLog::event("own network: Windows has the internet again");
		s_wasThere = TRUE;
	}
	else
		MatchLog::event(s_wasThere ? "own network: Windows lost the internet on this computer" : "own network: Windows sees no internet on this computer");
	s_shown = state;
}

Bool isLost()
{
	return s_lostForTest || (s_wasThere && s_state == STATE_GONE);
}

void setLostForTest(Bool lost)
{
	s_lostForTest = lost;
}
}
