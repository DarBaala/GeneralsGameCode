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

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "Common/FocusGuard.h"
#include "Common/FocusLogic.h"
#include "Common/GameEngine.h"
#include "Common/GlobalData.h"
#include "Common/MatchLog.h"

// The display mode of the game belongs to dx8wrapper.cpp, which takes it back while the game is in the background and sets it
// again when the game is active, also when the game was not active at its start.
extern void DX8Wrapper_Set_Display_Mode_Active(bool active);
extern unsigned long long DX8Wrapper_Get_Display_Mode_Change_Time();
extern void DX8Wrapper_Describe_Display_Mode(char *text, size_t size);

namespace
{
	enum
	{
		TIMER_STEP = 0xF0C1,
		TIMER_LOOP = 0xF0C2,	///< comes once, with the first messages after the loading of the start
		TIMER_MODE = 0xF0C3,	///< the display mode after a return
		STEP_MS = 100,
		MODE_MS = 50,
	};
	const ULONGLONG SWITCH_KEY_MS = 2000;

	FocusLogic::Guard s_guard;
	HWND s_window = nullptr;
	Bool s_active = FALSE;
	ULONGLONG s_loopSince = 0;		///< 0 while the start loads and no message is read
	Bool s_minimized = FALSE;		///< since the game came to the front
	ULONGLONG s_activeSince = 0;
	ULONGLONG s_switchKeyAt = 0;
	Bool s_expected = FALSE;		///< see expectProgram
	ULONGLONG s_expectedUntil = 0;	///< 0: without an end

	struct Program
	{
		DWORD process;
		Bool system;	///< belongs to Windows
		Bool shell;		///< explorer.exe
		Bool player;	///< only the player opens this one
		char name[128];
	};

	void describe(DWORD process, Program &program)
	{
		program.process = process;
		program.system = process != 0;	// also when Windows does not tell the name
		program.shell = program.player = FALSE;
		strcpy_s(program.name, process != 0 ? "unknown" : "none");
		HANDLE handle = process != 0 ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process) : nullptr;
		if (handle == nullptr)
			return;
		WCHAR path[1024];
		DWORD length = ARRAY_SIZE(path);
		if (QueryFullProcessImageNameW(handle, 0, path, &length))
		{
			WCHAR windows[MAX_PATH];
			const UINT count = GetWindowsDirectoryW(windows, MAX_PATH);
			program.system = count != 0 && count < MAX_PATH && _wcsnicmp(path, windows, count) == 0 && path[count] == L'\\';
			const WCHAR *slash = wcsrchr(path, L'\\');
			const WCHAR *name = slash != nullptr ? slash + 1 : path;
			if (WideCharToMultiByte(CP_UTF8, 0, name, -1, program.name, sizeof(program.name), nullptr, nullptr) == 0)
				strcpy_s(program.name, "unknown");
			program.shell = program.system && _wcsicmp(name, L"explorer.exe") == 0;
			static const WCHAR *const opened[] = { L"Taskmgr.exe", L"StartMenuExperienceHost.exe", L"SearchHost.exe", L"SearchApp.exe",
				L"SearchUI.exe", L"LockApp.exe", L"LogonUI.exe", L"consent.exe", L"SnippingTool.exe", L"ScreenClippingHost.exe" };
			for (size_t i = 0; i < ARRAY_SIZE(opened); ++i)
				program.player = program.player || _wcsicmp(name, opened[i]) == 0;
		}
		CloseHandle(handle);
	}

	void getProgramInFront(Program &program)
	{
		DWORD process = 0;
		const HWND front = GetForegroundWindow();
		if (front != nullptr)
			GetWindowThreadProcessId(front, &process);
		describe(process, program);
	}

	// Pressed now or since the last question; other programs ask too, so the key messages of the window count as well.
	Bool wasPressed(Int key)
	{
		return GetAsyncKeyState(key) != 0;
	}

	void forgetKeys()
	{
		static const Int keys[] = { VK_LWIN, VK_RWIN, VK_MENU, VK_SNAPSHOT, VK_ESCAPE, VK_LBUTTON, VK_RBUTTON, VK_MBUTTON };
		for (size_t i = 0; i < ARRAY_SIZE(keys); ++i)
			wasPressed(keys[i]);
		s_switchKeyAt = 0;
	}

	// The clicks until now were for the game. A change of the display mode begins with a click on a button, and until the window
	// has its new size the cursor can be outside of it: that is no click on another monitor.
	void forgetClicks()
	{
		wasPressed(VK_LBUTTON);
		wasPressed(VK_RBUTTON);
		wasPressed(VK_MBUTTON);
	}

	Bool isSwitchPressed(HWND window)
	{
		if (s_switchKeyAt != 0 && GetTickCount64() - s_switchKeyAt < SWITCH_KEY_MS)
			return TRUE;
		if (wasPressed(VK_LWIN) || wasPressed(VK_RWIN) || wasPressed(VK_MENU) || wasPressed(VK_SNAPSHOT))
			return TRUE;
		if (wasPressed(VK_ESCAPE) && (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0)
			return TRUE;
		// a click on another monitor
		const Bool clicked = wasPressed(VK_LBUTTON) | wasPressed(VK_RBUTTON) | wasPressed(VK_MBUTTON);
		POINT cursor;
		RECT area;
		return clicked && !IsIconic(window) && GetCursorPos(&cursor) && GetWindowRect(window, &area) && !PtInRect(&area, cursor);
	}

	Bool didPlayerSwitch(HWND window)
	{
		if (!isSwitchPressed(window))
			return FALSE;
		s_switchKeyAt = GetTickCount64();	// Windows tells of a key only once
		return TRUE;
	}

	// A window the player can see. Windows keeps some programs open with a window that is cloaked.
	Bool isSeen(HWND front)
	{
		RECT area;
		if (front == nullptr || !IsWindowVisible(front) || IsIconic(front) || !GetWindowRect(front, &area) || IsRectEmpty(&area))
			return FALSE;
		typedef HRESULT (WINAPI *GetAttribute)(HWND, DWORD, void *, DWORD);
		static const HMODULE library = LoadLibraryExW(L"dwmapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
		static const GetAttribute getAttribute = library != nullptr
			? (GetAttribute)GetProcAddress(library, "DwmGetWindowAttribute") : nullptr;
		const DWORD CLOAKED = 14;	// DWMWA_CLOAKED
		DWORD cloaked = 0;
		return getAttribute == nullptr || FAILED(getAttribute(front, CLOAKED, &cloaked, sizeof(cloaked))) || cloaked == 0;
	}

	// A question behind the topmost window of the game would stay there, and the network waits for the answer to the firewall.
	// So every program of Windows but the shell counts, and a standard dialog of any program. Only a loss through the change of
	// the display mode is looked at more closely: Windows can pass the front to a program without a visible window then, and to
	// give way to that would bring back the loop. A window that is seen gets the screen also then: the player can return from
	// the task bar, but cannot answer a question that is hidden.
	Bool mayAsk(const Program &program, bool own)
	{
		const HWND front = GetForegroundWindow();
		WCHAR name[16] = L"";
		if (front != nullptr)
			GetClassNameW(front, name, ARRAY_SIZE(name));
		if (wcscmp(name, L"#32770") == 0 && isSeen(front))
			return TRUE;
		return program.system && !program.shell && (!own || isSeen(front));
	}

	Bool isProgramExpected()
	{
		if (s_expected && s_expectedUntil != 0 && GetTickCount64() >= s_expectedUntil)
			s_expected = FALSE;
		return s_expected;
	}

	FocusLogic::View look(HWND window, const Program &program, bool own)
	{
		FocusLogic::View view;
		// The message of a loss can be older than the return, when the main thread was busy.
		const Bool isBack = GetForegroundWindow() == window;
		const Bool isLeaving = isProgramExpected() || (TheGameEngine != nullptr && TheGameEngine->getQuitting());
		view.player = didPlayerSwitch(window) || isLeaving || program.player || program.process == GetCurrentProcessId();
		view.asks = mayAsk(program, own) != FALSE;
		view.shell = program.shell != FALSE;
		if (isBack && !isLeaving)
			view.player = view.asks = view.shell = false;
		view.minimized = s_minimized && IsIconic(window);
		return view;
	}

	const char *getText(FocusLogic::Reason reason)
	{
		switch (reason)
		{
			case FocusLogic::PLAYER_SWITCHED:		return "the player switched";
			case FocusLogic::TOO_OFTEN:				return "taken too often";
			case FocusLogic::WINDOWS_ASKS:			return "a program of Windows";
			case FocusLogic::NOT_BACK:				return "the front did not come back";
			case FocusLogic::MINIMIZED_BY_OTHER:	return "the window was minimized";
			default:								return "?";
		}
	}

	void logDisplayMode(ULONGLONG duration)
	{
		char mode[100];
		DX8Wrapper_Describe_Display_Mode(mode, sizeof(mode));
		MatchLog::event("focus: display mode of the game: %s, %u ms", mode, (UnsignedInt)duration);
	}

	void act(HWND window, FocusLogic::Action action, const Program &program)
	{
		if (action == FocusLogic::TAKE_BACK)
		{
			// It can still be minimized when the front was lost during the return from the task bar.
			if (IsIconic(window))
				ShowWindow(window, SW_RESTORE);
			const BOOL allowed = SetForegroundWindow(window);
			if (s_guard.isFirstTry())
				MatchLog::event("focus: %s is in front, the game takes the front back, try %d%s", program.name, s_guard.getTries(),
					allowed ? "" : ", refused by Windows");
		}
		else if (action == FocusLogic::MINIMIZE || action == FocusLogic::LEAVE)
		{
			KillTimer(window, TIMER_STEP);
			MatchLog::event("focus: lost to %s, %s, the game is in the task bar", program.name, getText(s_guard.getReason()));
			DX8Wrapper_Set_Display_Mode_Active(false);
			if (action == FocusLogic::MINIMIZE)
				ShowWindow(window, SW_SHOWMINNOACTIVE);
		}
	}
}

void FocusGuard::start(HWND window, Int showCommand)
{
	if (TheGlobalData == nullptr || TheGlobalData->m_windowed || TheGlobalData->m_headless)
		return;
	s_window = window;
	s_activeSince = GetTickCount64();
	forgetKeys();
	SetTimer(window, TIMER_LOOP, STEP_MS, nullptr);
	Program program;
	getProgramInFront(program);
	DEVMODE desktop = {};
	desktop.dmSize = sizeof(desktop);
	EnumDisplaySettings(nullptr, ENUM_CURRENT_SETTINGS, &desktop);
	MatchLog::event("focus: start, desktop %ux%u at %u Hz, %s is in front%s, show command %d%s", desktop.dmPelsWidth,
		desktop.dmPelsHeight, desktop.dmDisplayFrequency, program.name, program.process == GetCurrentProcessId() ? " (the game)" : "",
		showCommand, IsIconic(window) ? ", the window is minimized" : "");
}

Bool FocusGuard::onMessage(HWND window, UINT message, WPARAM wParam)
{
	if (window != s_window || s_window == nullptr)
		return FALSE;
	switch (message)
	{
		case WM_KEYDOWN:
		case WM_SYSKEYDOWN:
			if (wParam == VK_LWIN || wParam == VK_RWIN || (message == WM_SYSKEYDOWN && (wParam == VK_TAB || wParam == VK_ESCAPE)))
				s_switchKeyAt = GetTickCount64();
			break;
		case WM_SYSCOMMAND:
			if ((wParam & 0xFFF0) == SC_MINIMIZE)
				s_switchKeyAt = GetTickCount64();
			break;
		case WM_SIZE:
			s_minimized = wParam == SIZE_MINIMIZED;
			break;
		case WM_TIMER:
			if (wParam == TIMER_LOOP)
			{
				KillTimer(window, TIMER_LOOP);
				s_loopSince = s_activeSince = GetTickCount64();
				if (DX8Wrapper_Get_Display_Mode_Change_Time() != 0)
					logDisplayMode(0);
				return TRUE;
			}
			if (wParam == TIMER_MODE)
			{
				if (s_active && IsIconic(window))
					return TRUE;	// still on its way back from the task bar
				KillTimer(window, TIMER_MODE);
				if (s_active)
				{
					const ULONGLONG begin = GetTickCount64();
					const unsigned long long before = DX8Wrapper_Get_Display_Mode_Change_Time();
					DX8Wrapper_Set_Display_Mode_Active(true);
					if (DX8Wrapper_Get_Display_Mode_Change_Time() != before)
						logDisplayMode(GetTickCount64() - begin);
				}
				return TRUE;
			}
			if (wParam == TIMER_STEP)
			{
				if (!s_guard.isWaiting())
				{
					KillTimer(window, TIMER_STEP);
					return TRUE;
				}
				Program program;
				getProgramInFront(program);
				act(window, s_guard.step(GetTickCount64(), look(window, program, s_guard.isOwnChange())), program);
				return TRUE;
			}
			break;
	}
	return FALSE;
}

void FocusGuard::setActive(HWND window, Bool active, DWORD otherThread)
{
	if (window != s_window || s_window == nullptr || TheGlobalData->m_windowed)
	{
		DX8Wrapper_Set_Display_Mode_Active(active != FALSE);
		return;
	}
	const ULONGLONG now = GetTickCount64();
	s_active = active;
	if (active)
	{
		if (s_guard.isWaiting())
			MatchLog::event("focus: the game is in front again after %u ms%s", (UnsignedInt)(now - s_guard.getLostAt()),
				s_guard.hasTried() ? "" : ", by itself");
		else
			MatchLog::event("focus: the game comes to the front");
		KillTimer(window, TIMER_STEP);
		s_guard.returned();
		s_activeSince = now;
		s_minimized = FALSE;
		forgetKeys();
		// Not here: the change takes a second or two, and the window is neither restored nor fully active before this message ends.
		SetTimer(window, TIMER_MODE, MODE_MS, nullptr);
		return;
	}

	Program program;
	const HANDLE thread = otherThread != 0 ? OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, otherThread) : nullptr;
	if (thread != nullptr)
	{
		describe(GetProcessIdOfThread(thread), program);
		CloseHandle(thread);
	}
	else
		getProgramInFront(program);
	const ULONGLONG modeSince = DX8Wrapper_Get_Display_Mode_Change_Time();
	const bool early = s_loopSince == 0 || now - max(s_activeSince, modeSince) < FocusLogic::EARLY_MS;
	// The change of the start is followed by loading, its messages come with the first ones of the loop.
	const bool own = modeSince != 0 && (s_loopSince == 0 || now - max(s_loopSince, modeSince) < FocusLogic::OWN_CHANGE_MS);
	if (own)
		forgetClicks();
	const FocusLogic::Action action = s_guard.lost(now, look(window, program, own), early, own);
	if (s_guard.isWaiting())
	{
		MatchLog::event("focus: lost to %s without the player, %u ms after the game came to the front, %u ms after the display mode%s%s",
			program.name, (UnsignedInt)(now - s_activeSince), modeSince != 0 ? (UnsignedInt)(now - modeSince) : 0,
			modeSince != 0 ? "" : " (never set)", own ? ", caused by its change" : "");
		SetTimer(window, TIMER_STEP, STEP_MS, nullptr);
	}
	act(window, action, program);
}

void FocusGuard::expectProgram(Bool expected, UnsignedInt milliseconds)
{
	s_expected = expected;
	s_expectedUntil = milliseconds != 0 ? GetTickCount64() + milliseconds : 0;
}
