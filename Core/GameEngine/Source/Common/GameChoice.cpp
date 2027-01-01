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

#include "PreRTS.h"

#include "Common/GameChoice.h"

#include "Common/CommandLine.h"
#include "Common/CommonMaps.h"
#include "Common/GameLanguage.h"
#include "Common/GlobalData.h"
#include "Common/MatchLog.h"
#include "Common/NmtegVersion.h"
#include "GameClient/MenuText.h"
#include "GameClient/ClientInstance.h"
#include "GameNetwork/MatchReturn.h"

#include <shellapi.h>
#include <shlobj.h>
#include <string>

#pragma comment(lib, "shell32")

namespace GameChoice
{

namespace
{
	enum Game { GAME_NONE = -1, GAME_ORIGINAL, GAME_CONTRA, GAME_COUNT };

	const wchar_t *const WINDOW_CLASS = L"NMTEGGameChoice";
	const COLORREF COLOR_BACK = RGB(18, 21, 26);
	const COLORREF COLOR_CARD = RGB(32, 37, 45);
	const COLORREF COLOR_CARD_HOT = RGB(46, 54, 66);
	const COLORREF COLOR_FRAME = RGB(70, 80, 96);
	const COLORREF COLOR_FRAME_HOT = RGB(240, 176, 48);
	const COLORREF COLOR_TEXT = RGB(240, 240, 240);
	const COLORREF COLOR_NOTE = RGB(168, 176, 188);

	// In units of 1/96 inch.
	enum { CLIENT_WIDTH = 760, CLIENT_HEIGHT = 440, MARGIN = 24, CARD_TOP = 72, CARD_WIDTH = 344, CARD_HEIGHT = 344, PICTURE_WIDTH = 328, PICTURE_HEIGHT = 246 };

	Game s_game = GAME_NONE;
	char s_commonDir[_MAX_PATH] = "";
	char s_contraDir[_MAX_PATH] = "";	///< "" when it is not installed
	char s_contraSplash[_MAX_PATH] = "";

	// the window
	Game s_picked = GAME_NONE;
	Int s_hot = GAME_ORIGINAL;	///< under the mouse or chosen with the arrow keys
	Int s_dpi = 96;
	HFONT s_fonts[3];						///< heading, name, note
	HBITMAP s_pictures[GAME_COUNT];
	Bool s_unfinished[GAME_COUNT];

	enum ContraState { CONTRA_READY, CONTRA_NOT_INSTALLED, CONTRA_DAMAGED };
	ContraState s_contraState = CONTRA_NOT_INSTALLED;

	Int s_lastTextRussian = -1;	///< not known yet
	Bool s_remember = FALSE;	///< a start by a player: only such a start reads and writes what was played last

	// the change of the game in the main menu
	const DWORD SWITCH_START_MS = 10000;	///< the new process must be there by then; the watchdog fires after 20 s
	const DWORD SWITCH_END_MS = 60000;		///< the old process must be gone by then
	DWORD s_switchFrom = 0;

	// a second start while the first game does not answer
	const DWORD RUNNING_ANSWER_MS = 500;
	const DWORD RUNNING_WAIT_MS = 10000;	///< a game that closes needs a few seconds, one that loads up to its first picture too

	Int scale(Int value) { return MulDiv(value, s_dpi, 96); }

	Bool areArchivesComplete(const char *dir)
	{
		static const char *const names[] = { "Contra1_Data.ctr", "Contra2_Sounds.ctr", "Contra3_Music.ctr", "Contra4_Icons.ctr" };
		for (size_t i = 0; i < ARRAY_SIZE(names); ++i)
		{
			char file[_MAX_PATH];
			if (snprintf(file, sizeof(file), "%s%s", dir, names[i]) >= (int)sizeof(file) || !isArchiveComplete(file))
				return FALSE;
		}
		return TRUE;
	}

	Bool toCodePage(const wchar_t *from, char *to, Int size)
	{
		BOOL isLost = FALSE;
		return WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, from, -1, to, size, nullptr, &isLost) != 0 && !isLost;
	}

	/// TheSuperHackers @bugfix DarBaala 30/12/2026 The folder of the program with a closing backslash. The code page of Windows
	/// cannot name every folder, such as a Georgian one on a Russian Windows, and Contra was not found there. The way from the
	/// folder of the game has no such letters.
	Bool getProgramDir(char *dir, Int size)
	{
		wchar_t program[_MAX_PATH], current[_MAX_PATH];
		const DWORD length = GetModuleFileNameW(nullptr, program, ARRAY_SIZE(program));
		wchar_t *leaf = (length > 0 && length < ARRAY_SIZE(program)) ? wcsrchr(program, L'\\') : nullptr;
		if (leaf == nullptr)
			return FALSE;
		leaf[1] = L'\0';
		if (toCodePage(program, dir, size))
			return TRUE;
		const DWORD currentLength = GetCurrentDirectoryW(ARRAY_SIZE(current), current);
		if (currentLength > 0 && currentLength < ARRAY_SIZE(current) && _wcsnicmp(program, current, currentLength) == 0 && program[currentLength] == L'\\')
			return toCodePage(program[currentLength + 1] != L'\0' ? program + currentLength + 1 : L".\\", dir, size);
		const DWORD shortLength = GetShortPathNameW(program, current, ARRAY_SIZE(current));
		return shortLength > 0 && shortLength < ARRAY_SIZE(current) && toCodePage(current, dir, size);
	}

	void findContra()
	{
		s_contraDir[0] = '\0';
		s_contraState = CONTRA_NOT_INSTALLED;
		char dir[_MAX_PATH];
		if (!getProgramDir(dir, ARRAY_SIZE(dir)))
			return;
		// The setup writes contra.ver last: without it the copy of the mod was interrupted and is not complete.
		char mark[_MAX_PATH];
		if (snprintf(mark, sizeof(mark), "%sContra\\contra.ver", dir) >= (int)sizeof(mark))
			return;
		if (GetFileAttributesA(mark) == INVALID_FILE_ATTRIBUTES)
			return;
		snprintf(s_contraDir, sizeof(s_contraDir), "%sContra\\", dir);
		if (!areArchivesComplete(s_contraDir))
		{
			s_contraDir[0] = '\0';
			s_contraState = CONTRA_DAMAGED;
			return;
		}
		s_contraState = CONTRA_READY;
		snprintf(s_contraSplash, sizeof(s_contraSplash), "%sInstall_Final_Contra.bmp", s_contraDir);
	}

	Bool isAvailable(Int game) { return game == GAME_ORIGINAL || (game == GAME_CONTRA && s_contraDir[0] != '\0'); }

	RECT cardRect(Int game)
	{
		RECT r;
		r.left = scale(MARGIN + game * (CARD_WIDTH + MARGIN));
		r.top = scale(CARD_TOP);
		r.right = r.left + scale(CARD_WIDTH);
		r.bottom = r.top + scale(CARD_HEIGHT);
		return r;
	}

	Int cardAt(LPARAM position)
	{
		const POINT p = { (short)LOWORD(position), (short)HIWORD(position) };
		for (Int game = 0; game < GAME_COUNT; ++game)
		{
			const RECT r = cardRect(game);
			if (isAvailable(game) && PtInRect(&r, p))
				return game;
		}
		return GAME_NONE;
	}

	void drawLine(HDC dc, const wchar_t *text, Int font, COLORREF color, Int left, Int top, Int right, Int height)
	{
		RECT r = { left, top, right, top + height };
		SelectObject(dc, s_fonts[font]);
		SetTextColor(dc, color);
		DrawTextW(dc, text, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
	}

	void drawCard(HDC dc, Int game)
	{
		const Bool available = isAvailable(game);
		const Bool hot = available && game == s_hot;
		const RECT r = cardRect(game);
		HBRUSH brush = CreateSolidBrush(hot ? COLOR_CARD_HOT : COLOR_CARD);
		FillRect(dc, &r, brush);
		DeleteObject(brush);
		brush = CreateSolidBrush(hot ? COLOR_FRAME_HOT : COLOR_FRAME);
		RECT frame = r;
		for (Int i = 0; i < scale(hot ? 2 : 1); ++i)
		{
			FrameRect(dc, &frame, brush);
			InflateRect(&frame, -1, -1);
		}
		DeleteObject(brush);

		const Int inset = scale((CARD_WIDTH - PICTURE_WIDTH) / 2);
		if (s_pictures[game] != nullptr)
		{
			BITMAP info;
			GetObject(s_pictures[game], sizeof(info), &info);
			HDC source = CreateCompatibleDC(dc);
			HGDIOBJ old = SelectObject(source, s_pictures[game]);
			SetStretchBltMode(dc, HALFTONE);
			SetBrushOrgEx(dc, 0, 0, nullptr);
			StretchBlt(dc, r.left + inset, r.top + inset, scale(PICTURE_WIDTH), scale(PICTURE_HEIGHT), source, 0, 0, info.bmWidth, info.bmHeight, SRCCOPY);
			SelectObject(source, old);
			DeleteDC(source);
		}
		const Int top = r.top + inset + scale(PICTURE_HEIGHT);
		drawLine(dc, game == GAME_ORIGINAL ? L"Zero Hour" : L"Contra", 1, available ? COLOR_TEXT : COLOR_NOTE, r.left, top + scale(6), r.right, scale(38));
		const wchar_t *note = !available ? MenuText::get(MenuText::CHOICE_NOT_INSTALLED, isLastTextRussian())
			: s_unfinished[game] ? MenuText::get(MenuText::CHOICE_UNFINISHED, isLastTextRussian())
			: game == GAME_ORIGINAL ? MenuText::get(MenuText::CHOICE_ORIGINAL, isLastTextRussian()) : MenuText::get(MenuText::CHOICE_CONTRA, isLastTextRussian());
		drawLine(dc, note, 2, s_unfinished[game] ? COLOR_FRAME_HOT : COLOR_NOTE, r.left + inset, top + scale(46), r.right - inset, scale(26));
	}

	void paint(HWND window)
	{
		PAINTSTRUCT ps;
		HDC screen = BeginPaint(window, &ps);
		RECT client;
		GetClientRect(window, &client);
		HDC dc = CreateCompatibleDC(screen);
		HBITMAP surface = CreateCompatibleBitmap(screen, client.right, client.bottom);
		HGDIOBJ oldSurface = SelectObject(dc, surface);
		HGDIOBJ oldFont = SelectObject(dc, s_fonts[0]);
		HBRUSH back = CreateSolidBrush(COLOR_BACK);
		FillRect(dc, &client, back);
		DeleteObject(back);
		SetBkMode(dc, TRANSPARENT);
		drawLine(dc, MenuText::get(MenuText::CHOICE_ASK, isLastTextRussian()), 0, COLOR_TEXT, 0, scale(14), client.right, scale(46));
		for (Int game = 0; game < GAME_COUNT; ++game)
			drawCard(dc, game);
		BitBlt(screen, 0, 0, client.right, client.bottom, dc, 0, 0, SRCCOPY);
		SelectObject(dc, oldFont);
		SelectObject(dc, oldSurface);
		DeleteObject(surface);
		DeleteDC(dc);
		EndPaint(window, &ps);
	}

	void setHot(HWND window, Int game)
	{
		if (game == s_hot || !isAvailable(game))
			return;
		s_hot = game;
		InvalidateRect(window, nullptr, FALSE);
	}

	void pick(HWND window, Int game)
	{
		if (!isAvailable(game))
			return;
		s_picked = (Game)game;
		DestroyWindow(window);
	}

	LRESULT CALLBACK windowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
	{
		switch (message)
		{
			case WM_PAINT:
				paint(window);
				return 0;
			case WM_ERASEBKGND:
				return 1;
			case WM_MOUSEMOVE:
				setHot(window, cardAt(lParam));
				return 0;
			case WM_LBUTTONUP:
				pick(window, cardAt(lParam));
				return 0;
			case WM_SETCURSOR:
				if (LOWORD(lParam) == HTCLIENT)
				{
					POINT p;
					GetCursorPos(&p);
					ScreenToClient(window, &p);
					SetCursor(LoadCursor(nullptr, cardAt(MAKELPARAM(p.x, p.y)) != GAME_NONE ? IDC_HAND : IDC_ARROW));
					return TRUE;
				}
				break;
			case WM_KEYDOWN:
				if (wParam == VK_LEFT)
					setHot(window, GAME_ORIGINAL);
				else if (wParam == VK_RIGHT)
					setHot(window, GAME_CONTRA);
				else if (wParam == VK_TAB)
					setHot(window, s_hot == GAME_ORIGINAL ? GAME_CONTRA : GAME_ORIGINAL);
				else if ((wParam == VK_RETURN || wParam == VK_SPACE) && (lParam & (1 << 30)) == 0)
					pick(window, s_hot);
				return 0;
			case WM_DESTROY:
				PostQuitMessage(0);
				return 0;
		}
		return DefWindowProcW(window, message, wParam, lParam);
	}

	HBITMAP loadPicture(const char *file)
	{
		return (HBITMAP)LoadImageA(nullptr, file, IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE | LR_CREATEDIBSECTION);
	}

	Game askPlayer(HINSTANCE instance)
	{
		HDC screen = GetDC(nullptr);
		s_dpi = GetDeviceCaps(screen, LOGPIXELSY);
		ReleaseDC(nullptr, screen);
		static const Int fontSizes[] = { 26, 24, 15 };
		for (size_t i = 0; i < ARRAY_SIZE(s_fonts); ++i)
			s_fonts[i] = CreateFontW(-scale(fontSizes[i]), 0, 0, 0, i < 2 ? FW_SEMIBOLD : FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
				OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
		s_pictures[GAME_ORIGINAL] = loadPicture(GetFileAttributesA("Install_Final_ZeroHour.bmp") != INVALID_FILE_ATTRIBUTES ? "Install_Final_ZeroHour.bmp" : "Install_Final.bmp");
		s_pictures[GAME_CONTRA] = isAvailable(GAME_CONTRA) ? loadPicture(s_contraSplash) : nullptr;
		s_unfinished[GAME_ORIGINAL] = MatchReturn::isUnfinished(FALSE);
		s_unfinished[GAME_CONTRA] = isAvailable(GAME_CONTRA) && MatchReturn::isUnfinished(TRUE);
		s_hot = (s_unfinished[GAME_CONTRA] && !s_unfinished[GAME_ORIGINAL]) ? GAME_CONTRA : GAME_ORIGINAL;
		s_picked = GAME_NONE;

		WNDCLASSW windowClass = {};
		windowClass.lpfnWndProc = windowProc;
		windowClass.hInstance = instance;
		windowClass.hIcon = LoadIcon(instance, MAKEINTRESOURCE(102));	// IDI_ApplicationIcon of WinMain
		windowClass.lpszClassName = WINDOW_CLASS;
		RegisterClassW(&windowClass);

		const DWORD style = WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
		RECT size = { 0, 0, scale(CLIENT_WIDTH), scale(CLIENT_HEIGHT) };
		AdjustWindowRect(&size, style, FALSE);
		const Int width = size.right - size.left, height = size.bottom - size.top;
		HWND window = CreateWindowExW(0, WINDOW_CLASS, L"NMTEG GAMES", style, (GetSystemMetrics(SM_CXSCREEN) - width) / 2,
			(GetSystemMetrics(SM_CYSCREEN) - height) / 2, width, height, nullptr, nullptr, instance, nullptr);
		if (window == nullptr)
			s_picked = GAME_ORIGINAL;	// better the usual game than none
		else
		{
			ShowWindow(window, SW_SHOWNORMAL);
			SetForegroundWindow(window);
			MSG message;
			while (GetMessageW(&message, nullptr, 0, 0) > 0)
			{
				TranslateMessage(&message);
				DispatchMessageW(&message);
			}
		}
		UnregisterClassW(WINDOW_CLASS, instance);
		for (size_t i = 0; i < ARRAY_SIZE(s_fonts); ++i)
			DeleteObject(s_fonts[i]);
		for (Int game = 0; game < GAME_COUNT; ++game)
		{
			if (s_pictures[game] != nullptr)
				DeleteObject(s_pictures[game]);
			s_pictures[game] = nullptr;
		}
		return s_picked;
	}

	// What was played last: one small file for both games, beside the one of an unfinished match. "contra started": the game and
	// whether its start got to the main menu ("starting" until then).
	Bool getLastGamePath(wchar_t (&path)[MAX_PATH])
	{
		const char *overrideDir = CommandLine::getUserDataDirOverride();
		if (overrideDir != nullptr)
		{
			wchar_t dir[MAX_PATH];
			return MultiByteToWideChar(CP_ACP, 0, overrideDir, -1, dir, MAX_PATH) != 0 && _snwprintf_s(path, _TRUNCATE, L"%s\\LastGame.txt", dir) > 0;
		}
		wchar_t *local = nullptr;
		if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local)) || local == nullptr)
			return FALSE;
		Bool ok = _snwprintf_s(path, _TRUNCATE, L"%s\\NMTEG", local) > 0;
		CoTaskMemFree(local);
		if (ok)
		{
			CreateDirectoryW(path, nullptr);
			ok = wcscat_s(path, L"\\LastGame.txt") == 0;
		}
		return ok;
	}

	void readLastLanguage();

	void writeLastGame(Bool started)
	{
		readLastLanguage();
		wchar_t path[MAX_PATH];
		if (!s_remember || !getLastGamePath(path))
			return;
		HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (file == INVALID_HANDLE_VALUE)
			return;
		char text[32];
		DWORD written = 0;
		if (started)
			s_lastTextRussian = MenuText::isRussian();
		snprintf(text, sizeof(text), "%s %s %s", isContra() ? "contra" : "original", started ? "started" : "starting", isLastTextRussian() ? "ru" : "en");
		WriteFile(file, text, (DWORD)strlen(text), &written, nullptr);
		CloseHandle(file);
	}

	/// The language of the texts at the last start that reached the menu.
	void readLastLanguage()
	{
		wchar_t path[MAX_PATH];
		char text[32] = {};
		if (s_lastTextRussian >= 0 || !s_remember || !getLastGamePath(path))
			return;
		HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (file == INVALID_HANDLE_VALUE)
			return;
		DWORD length = 0;
		ReadFile(file, text, sizeof(text) - 1, &length, nullptr);
		CloseHandle(file);
		if (strstr(text, " ru") != nullptr)
			s_lastTextRussian = 1;
		else if (strstr(text, " en") != nullptr)
			s_lastTextRussian = 0;
	}

	/// GAME_NONE when nothing is remembered, or nothing that can be read.
	Game readLastGame(Bool *started)
	{
		wchar_t path[MAX_PATH];
		char text[32] = {};
		*started = TRUE;
		if (!getLastGamePath(path))
			return GAME_NONE;
		HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (file == INVALID_HANDLE_VALUE)
			return GAME_NONE;
		DWORD length = 0;
		ReadFile(file, text, sizeof(text) - 1, &length, nullptr);
		CloseHandle(file);
		*started = strstr(text, " starting") == nullptr;
		if (strncmp(text, "contra ", 7) == 0)
			return GAME_CONTRA;
		return strncmp(text, "original ", 9) == 0 ? GAME_ORIGINAL : GAME_NONE;
	}

	/// The player wants Contra, but it cannot start: the original game starts, and this says why.
	void tellNoContra()
	{
		const wchar_t *const text = s_contraState == CONTRA_DAMAGED
			? MenuText::get(MenuText::CONTRA_DAMAGED, isLastTextRussian())
			: MenuText::get(MenuText::CONTRA_GONE, isLastTextRussian());
		if (!TheGlobalData->m_headless)
			MessageBoxW(nullptr, text, L"NMTEG GAMES", MB_OK | MB_ICONINFORMATION | MB_SETFOREGROUND);
	}

	/// The first game answers: its window comes to the front. One that still loads, closes or hangs gets some time, then the player
	/// hears about it. It is never ended from here, a match may run in it. FALSE: there is no other game (any more).
	Bool isRunningAlready()
	{
		const DWORD start = GetTickCount();
		for (;;)
		{
			HWND window = FindWindowW(WINDOW_CLASS, nullptr);
			if (window == nullptr)
			{
				HANDLE running = OpenMutexA(SYNCHRONIZE, FALSE, rts::ClientInstance::getFirstInstanceName());
				if (running == nullptr)
					return FALSE;
				CloseHandle(running);
				window = FindWindowA("Game Window", nullptr);
			}
			// a window that does not answer would not come to the front, and the player would see nothing at all
			DWORD_PTR answer = 0;
			if (window != nullptr && SendMessageTimeoutW(window, WM_NULL, 0, 0, SMTO_ABORTIFHUNG, RUNNING_ANSWER_MS, &answer) != 0)
			{
				ShowWindowAsync(window, SW_RESTORE);
				SetForegroundWindow(window);
				return TRUE;
			}
			if (GetTickCount() - start >= RUNNING_WAIT_MS)
				break;
			Sleep(100);
		}

		wchar_t program[MAX_PATH] = L"", text[1024];
		GetModuleFileNameW(nullptr, program, ARRAY_SIZE(program) - 1);
		const wchar_t *const leaf = wcsrchr(program, L'\\');
		_snwprintf_s(text, _TRUNCATE, MenuText::get(MenuText::GAME_NO_ANSWER, isLastTextRussian()), leaf != nullptr ? leaf + 1 : program);
		MessageBoxW(nullptr, text, L"NMTEG GAMES", MB_OK | MB_ICONINFORMATION | MB_SETFOREGROUND);
		return TRUE;
	}

	/// The new process sets this event when it is ready to take over from the old one.
	void getSwitchEventName(wchar_t (&name)[64], DWORD oldProcess)
	{
		swprintf_s(name, L"Local\\NMTEG-SwitchGame-%lu", oldProcess);
	}

	/// The new process: only one game may run, and both write the same options and logs.
	Bool waitForOldGame(void (*cover)(Bool show))
	{
		wchar_t name[64];
		getSwitchEventName(name, s_switchFrom);
		HANDLE ready = OpenEventW(EVENT_MODIFY_STATE, FALSE, name);
		if (ready == nullptr)
			return TRUE;	// nobody waits for this one: a usual start
		HANDLE old = OpenProcess(SYNCHRONIZE, FALSE, s_switchFrom);
		if (old != nullptr)
		{
			cover(TRUE);
			SetEvent(ready);
		}
		CloseHandle(ready);
		if (old == nullptr)
			return FALSE;	// the old game sees that this process ends, and goes on
		const DWORD start = GetTickCount();
		DWORD result, waited = 0;
		// the window of the cover has to answer, or Windows draws its own gray one over it
		while ((result = MsgWaitForMultipleObjects(1, &old, FALSE, SWITCH_END_MS - waited, QS_ALLINPUT)) == WAIT_OBJECT_0 + 1)
		{
			MSG message;
			while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
				DispatchMessageW(&message);
			waited = min(GetTickCount() - start, (DWORD)SWITCH_END_MS);
		}
		CloseHandle(old);
		if (result == WAIT_OBJECT_0)
			return TRUE;
		cover(FALSE);
		if (!TheGlobalData->m_headless)
			MessageBoxW(nullptr, MenuText::get(MenuText::GAME_STILL_CLOSES, isLastTextRussian()),
				L"NMTEG GAMES", MB_OK | MB_ICONINFORMATION | MB_SETFOREGROUND);
		return FALSE;
	}

	/// One argument as CommandLineToArgvW and the C runtime read it.
	void appendArgument(std::wstring &line, const wchar_t *argument)
	{
		if (!line.empty())
			line += L' ';
		if (*argument != L'\0' && wcspbrk(argument, L" \t\"") == nullptr)
		{
			line += argument;
			return;
		}
		line += L'"';
		size_t backslashes = 0;
		for (const wchar_t *p = argument; *p != L'\0'; ++p)
		{
			if (*p == L'\\')
			{
				++backslashes;
				continue;
			}
			// backslashes are doubled only in front of a quote
			line.append(*p == L'"' ? backslashes * 2 + 1 : backslashes, L'\\');
			backslashes = 0;
			line += *p;
		}
		line.append(backslashes * 2, L'\\');
		line += L'"';
	}

	/// The command line of this process for the next one. Everything the player gave stays, only the game can be another one.
	std::wstring makeSwitchCommandLine(const wchar_t *program, Bool contra)
	{
		std::wstring line;
		appendArgument(line, program);
		int count = 0;
		wchar_t **arguments = CommandLineToArgvW(GetCommandLineW(), &count);
		for (int i = 1; arguments != nullptr && i < count; ++i)
		{
			if (_wcsicmp(arguments[i], L"-game") == 0 || _wcsicmp(arguments[i], L"-switchFrom") == 0)
				++i;
			else
				appendArgument(line, arguments[i]);
		}
		LocalFree(arguments);
		wchar_t own[80];
		swprintf_s(own, L" -game %s -switchFrom %lu", contra ? L"contra" : L"original", GetCurrentProcessId());
		return line + own;
	}
}

Bool isContra()
{
	return s_game == GAME_CONTRA;
}

Bool setFromCommandLine(const char *name)
{
	if (_stricmp(name, "contra") == 0)
		s_game = GAME_CONTRA;
	else if (_stricmp(name, "original") == 0)
		s_game = GAME_ORIGINAL;
	else
		return FALSE;
	return TRUE;
}

void setSwitchFrom(const char *processId)
{
	s_switchFrom = strtoul(processId, nullptr, 10);
}

Bool canSwitch()
{
	// Another mod given on the command line would go along into the other game.
	if (TheGlobalData->m_modBIG.isNotEmpty() || TheGlobalData->m_modDir.compareNoCase(isContra() ? s_contraDir : "") != 0)
		return FALSE;
	return isAvailable(GAME_CONTRA);
}

static Bool startNext(Bool contra)
{
	const char *const target = contra ? "Contra" : "Zero Hour";
	wchar_t program[1024], name[64];
	const DWORD length = GetModuleFileNameW(nullptr, program, ARRAY_SIZE(program));
	if (length == 0 || length >= ARRAY_SIZE(program))
		return FALSE;
	getSwitchEventName(name, GetCurrentProcessId());
	HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, name);
	if (ready == nullptr)
		return FALSE;
	ResetEvent(ready);

	std::wstring line = makeSwitchCommandLine(program, contra);
	STARTUPINFOW startup = { sizeof(startup) };
	PROCESS_INFORMATION process = {};
	if (!CreateProcessW(program, &line[0], nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &process))
	{
		MatchLog::event("switch: %s did not start, error %u", target, GetLastError());
		CloseHandle(ready);
		return FALSE;
	}
	AllowSetForegroundWindow(process.dwProcessId);
	const HANDLE handles[] = { ready, process.hProcess };
	const DWORD result = WaitForMultipleObjects(ARRAY_SIZE(handles), handles, FALSE, SWITCH_START_MS);
	const Bool isReady = result == WAIT_OBJECT_0;
	if (isReady)
		MatchLog::event("switch: %s waits as process %u, this game ends", target, process.dwProcessId);
	else
	{
		DWORD exitCode = 0;
		GetExitCodeProcess(process.hProcess, &exitCode);
		TerminateProcess(process.hProcess, 1);	// never a second game later on
		MatchLog::event("switch: %s %s, exit code %u", target, result == WAIT_TIMEOUT ? "did not answer" : "ended at once", exitCode);
	}
	CloseHandle(process.hThread);
	CloseHandle(process.hProcess);
	CloseHandle(ready);
	return isReady;
}

Bool switchGame()
{
	return startNext(!isContra());
}

Bool restartGame()
{
	return startNext(isContra());
}

Bool choose(HINSTANCE__ *instance, void (*cover)(Bool show))
{
	findContra();
	// Not a start by a player: tests, replay runs and mods given on the command line.
	s_remember = !TheGlobalData->m_headless && TheGlobalData->m_modDir.isEmpty() && TheGlobalData->m_modBIG.isEmpty()
		&& !rts::ClientInstance::isMultiInstance();
	if (s_switchFrom != 0 && s_game != GAME_NONE)
	{
		if (!isAvailable(s_game) || !waitForOldGame(cover))
			return FALSE;
		writeLastGame(FALSE);
		return TRUE;
	}
	if (!s_remember)
	{
		if (s_game == GAME_NONE)
			s_game = GAME_ORIGINAL;
		return isAvailable(s_game);
	}

	// The game or the question is open already: no second one, show that window.
	if (isRunningAlready())
		return FALSE;

	if (s_game == GAME_NONE)
	{
		Bool started = TRUE;
		s_game = readLastGame(&started);
		if (!started && isAvailable(GAME_CONTRA))
		{
			s_game = askPlayer(instance);
			if (s_game == GAME_NONE)
				return FALSE;
		}
		else if (s_game == GAME_NONE)
			s_game = GAME_ORIGINAL;
	}
	if (!isAvailable(s_game))
	{
		tellNoContra();
		s_game = GAME_ORIGINAL;
	}
	writeLastGame(FALSE);
	return TRUE;
}

void setStarted()
{
	static Bool s_done = FALSE;
	if (!s_done)
		writeLastGame(TRUE);
	s_done = TRUE;
}

void apply()
{
	strlcpy(s_commonDir, TheGlobalData->getPath_UserData().str(), ARRAY_SIZE(s_commonDir));
	CommonMaps::init(s_commonDir, "");
	if (!isContra())
		return;

	TheWritableGlobalData->m_modDir = s_contraDir;

	AsciiString dir = s_commonDir;
	dir.concat("Contra\\");
	CreateDirectoryA(dir.str(), nullptr);

	// The name of the player and the addresses of the friends come along the first time.
	AsciiString from = s_commonDir, to = dir;
	from.concat("Network.ini");
	to.concat("Network.ini");
	CopyFileA(from.str(), to.str(), TRUE);

	TheWritableGlobalData->setPath_UserData(dir);
	CommonMaps::init(dir.str(), s_commonDir);
}

const char *getCommonUserDataDir()
{
	return s_commonDir[0] != '\0' ? s_commonDir : TheGlobalData->getPath_UserData().str();
}

Bool isLastTextRussian()
{
	if (GameLanguage::getTextChoice() >= 0)
		return GameLanguage::getTextChoice() == 1;
	readLastLanguage();
	return s_lastTextRussian >= 0 ? s_lastTextRussian != 0 : PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_RUSSIAN;
}

const char *getContraDir()
{
	return s_contraDir;
}

/// The size in the head of an archive is the one of the whole file: a copy that was cut off is found without reading it all.
Bool isArchiveComplete(const char *file)
{
	HANDLE handle = CreateFileA(file, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (handle == INVALID_HANDLE_VALUE)
		return FALSE;
	DWORD head[2] = {}, length = 0;
	const Bool ok = ReadFile(handle, head, sizeof(head), &length, nullptr) && length == sizeof(head)
		&& memcmp(head, "BIGF", 4) == 0 && head[1] == GetFileSize(handle, nullptr);
	CloseHandle(handle);
	return ok;
}

AsciiString getVoiceDir()
{
	char dir[_MAX_PATH];
	if (!getProgramDir(dir, ARRAY_SIZE(dir)))
		return AsciiString::TheEmptyString;
	AsciiString path = dir;
	path.concat("Voices\\");
	return path;
}

AsciiString getMapsArchive()
{
	char dir[_MAX_PATH];
	if (!getProgramDir(dir, ARRAY_SIZE(dir)))
		return AsciiString::TheEmptyString;
	AsciiString path = dir;
	path.concat("NMTEG_Maps.ctr");
	return isArchiveComplete(path.str()) ? path : AsciiString::TheEmptyString;
}

const char *getSplashFile()
{
	return isContra() ? s_contraSplash : nullptr;
}

AsciiString getFontFile(const char *name)
{
	AsciiString path = name;
	if (isContra())
	{
		AsciiString own = s_contraDir;
		own.concat(name);
		if (GetFileAttributesA(own.str()) != INVALID_FILE_ATTRIBUTES)
			path = own;
	}
	return path;
}

const char *getWireVersion()
{
	static char s_version[16] = "";
	if (!isContra())
		return NMTEG_VERSION;
	if (s_version[0] == '\0')
	{
		const char *last = strrchr(NMTEG_VERSION, '.') + 1;
		snprintf(s_version, sizeof(s_version), "%.*s0%s", (int)(last - NMTEG_VERSION), NMTEG_VERSION, last);
	}
	return s_version;
}

Bool isContraVersion(const char *version)
{
	const char *last = strrchr(version, '.');
	return last != nullptr && last[1] == '0' && last[2] != '\0';
}

}
