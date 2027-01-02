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

#include "Common/CrashRecord.h"
#include "Common/GameChoice.h"
#include "Common/MatchLog.h"
#include "Common/NmtegVersion.h"
#include "gitinfo.h"

#include <windows.h>
#include <psapi.h>
#include <stdio.h>
#include <string.h>

namespace
{
	// Everything is kept in fixed buffers, so that a fatal error can be written without the heap.
	// TheSuperHackers @bugfix The record was rewritten in place, so a hard reset of the computer could leave half of it. It is now
	// written to a new file that is forced to the disk and then put in place of the old one, by the writer thread of MatchLog.
	bool s_open = false;
	WCHAR s_path[MAX_PATH] = L"";
	char s_stall[300] = "";
	char s_watchdog[300] = "";
	char s_stack[1200] = "";
	char s_previous[400] = "";
	char s_start[32] = "";
	char s_mode[32] = "start";
	char s_map[260] = "";
	char s_replay[520] = "";
	unsigned int s_frame = 0;
	const char *s_state = "running";
	char s_reporter[64] = "";
	char s_reason[600] = "";
	char s_where[400] = "";
	char s_later[600] = "";
	char s_memory[200] = "";
	char s_device[300] = "";
	char s_deviceTrail[2600] = "";
	char s_cards[1200] = "";
	WCHAR s_lostPath[MAX_PATH] = L"";		///< gpu_lost.txt, see isDeviceTrailWanted
	bool s_deviceTrailWanted = false;
	unsigned int s_cleanMatches = 0;
	const unsigned int DEVICE_TRAIL_MATCHES = 20;
	const unsigned int CLEAN_MATCH_FRAMES = 3 * 60 * 30;	///< a shorter one says nothing
	char s_exitCode[32] = "";
	char s_endReason[64] = "";	///< why a start ended before the game began
	char s_smallDump[MAX_PATH] = "";
	char s_fullDump[MAX_PATH] = "";
	char s_buffer[16384];
	ULONGLONG s_nextUpdate = 0;
	volatile LONG s_lock = 0;
	volatile LONG s_fatal = 0;
	CrashRecord::DeviceStatusFunction s_deviceStatus = nullptr;
	CrashRecord::DeviceStatusFunction s_deviceTrailFunction = nullptr;
	CrashRecord::DisplayRestoreFunction s_displayRestore = nullptr;

	// A crash may happen while another thread writes. Wait a little, then write anyway: a record matters more.
	void lockRecord()
	{
		for (int i = 0; i < 500 && InterlockedCompareExchange(&s_lock, 1, 0) != 0; ++i)
			Sleep(2);
	}

	void unlockRecord()
	{
		InterlockedExchange(&s_lock, 0);
	}

	// One line: line breaks become spaces.
	void copyLine(char *dest, size_t size, const char *src)
	{
		size_t i = 0;
		if (src != nullptr)
		{
			for (; src[i] != '\0' && i + 1 < size; ++i)
				dest[i] = (src[i] == '\r' || src[i] == '\n') ? ' ' : src[i];
		}
		dest[i] = '\0';
	}

	void timeText(char *dest, size_t size)
	{
		SYSTEMTIME t;
		GetLocalTime(&t);
		snprintf(dest, size, "%04u-%02u-%02u %02u:%02u:%02u", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
	}

	void addField(size_t &used, const char *key, const char *value)
	{
		if (value == nullptr || value[0] == '\0' || used >= sizeof(s_buffer))
			return;
		const int n = snprintf(s_buffer + used, sizeof(s_buffer) - used, "%s=%s\n", key, value);
		if (n > 0)
			used = (used + (size_t)n < sizeof(s_buffer)) ? used + (size_t)n : sizeof(s_buffer) - 1;
	}

	void fillMemory();

	// Plain Windows calls: also used while the game ends with a fatal error.
	void writeLostNote(unsigned int matches)
	{
		char text[100];
		const int length = snprintf(text, sizeof(text), "version=%s\r\nclean_matches=%u\r\n", GitShortSHA1, matches);
		HANDLE file = CreateFileW(s_lostPath, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (file == INVALID_HANDLE_VALUE)
			return;
		DWORD written = 0;
		WriteFile(file, text, (DWORD)length, &written, nullptr);
		FlushFileBuffers(file);
		CloseHandle(file);
	}

	void readLostNote()
	{
		char text[100] = "";
		HANDLE file = CreateFileW(s_lostPath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
		if (file == INVALID_HANDLE_VALUE)
			return;
		DWORD got = 0;
		ReadFile(file, text, sizeof(text) - 1, &got, nullptr);
		CloseHandle(file);
		char version[41] = "";
		unsigned int matches = 0;
		if (sscanf(text, "version=%40s clean_matches=%u", version, &matches) == 2 && strcmp(version, GitShortSHA1) == 0
			&& matches < DEVICE_TRAIL_MATCHES)
		{
			s_deviceTrailWanted = true;
			s_cleanMatches = matches;
		}
		else
			DeleteFileW(s_lostPath);	// another version may not have the fault any more
	}

	// The match before this record is over when the game is back in the menu or another match began.
	void countCleanMatch(unsigned int frame, const char *mode)
	{
		const bool played = strcmp(s_mode, "shell") != 0 && strcmp(s_mode, "start") != 0 && strcmp(s_mode, "replay") != 0;
		if (!s_deviceTrailWanted || !played || s_frame < CLEAN_MATCH_FRAMES || (frame >= s_frame && strcmp(mode, s_mode) == 0))
			return;
		if (++s_cleanMatches < DEVICE_TRAIL_MATCHES)
			writeLostNote(s_cleanMatches);
		else
			DeleteFileW(s_lostPath);	// this run still records, the next one does not
	}

	// Writes the whole record: through the writer thread, or at once when it matters (start, fatal, end). Call with the lock held.
	void writeRecord(bool flush)
	{
		if (!s_open)
			return;
		char now[32];
		timeText(now, sizeof(now));
		char number[32];
		size_t used = 0;
		addField(used, "state", s_state);
		addField(used, "version", GitShortSHA1);
		addField(used, "release", NMTEG_VERSION);
		addField(used, "game", GameChoice::isContra() ? "Contra" : "Zero Hour");
		snprintf(number, sizeof(number), "%lu", GetCurrentProcessId());
		addField(used, "pid", number);
		addField(used, "start", s_start);
		addField(used, "time", now);
		addField(used, "mode", s_mode);
		addField(used, "map", s_map);
		snprintf(number, sizeof(number), "%u", s_frame);
		addField(used, "frame", number);
		addField(used, "replay", s_replay);
		addField(used, "reporter", s_reporter);
		addField(used, "exit_code", s_exitCode);
		addField(used, "end", s_endReason);
		addField(used, "reason", s_reason);
		addField(used, "where", s_where);
		addField(used, "later", s_later);
		addField(used, "stall", s_stall);
		addField(used, "watchdog", s_watchdog);
		addField(used, "stack", s_stack);
		addField(used, "previous_run", s_previous);
		if (s_fatal == 0)
			fillMemory();
		addField(used, "memory", s_memory);
		addField(used, "device", s_device);
		addField(used, "device_trail", s_deviceTrail);
		addField(used, "cards", s_cards);
		addField(used, "dump_small", s_smallDump);
		addField(used, "dump_full", s_fullDump);

		if (flush)
			MatchLog::writeRecordFileNow(s_path, s_buffer, (unsigned int)used);
		else
			MatchLog::writeRecordFile(s_path, s_buffer, (unsigned int)used);
	}

	void fillMemory()
	{
		MEMORYSTATUSEX status;
		status.dwLength = sizeof(status);
		unsigned long long availPhys = 0, totalPhys = 0, availCommit = 0;
		unsigned load = 0;
		if (GlobalMemoryStatusEx(&status))
		{
			availPhys = status.ullAvailPhys >> 20;
			totalPhys = status.ullTotalPhys >> 20;
			availCommit = status.ullAvailPageFile >> 20;
			load = status.dwMemoryLoad;
		}
		PROCESS_MEMORY_COUNTERS_EX counters;
		counters.cb = sizeof(counters);
		unsigned long long priv = 0, peak = 0;
		if (K32GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&counters, sizeof(counters)))
		{
			priv = counters.PrivateUsage >> 20;
			peak = counters.PeakPagefileUsage >> 20;
		}
		snprintf(s_memory, sizeof(s_memory), "free RAM %llu of %llu MB (load %u%%), free commit %llu MB, game private %llu MB (peak %llu MB)",
			availPhys, totalPhys, load, availCommit, priv, peak);
	}

	DWORD WINAPI displayRestoreThread(LPVOID)
	{
		__try
		{
			s_displayRestore();
		}
		__except (EXCEPTION_EXECUTE_HANDLER)
		{
		}
		return 0;
	}

	// A display mode change talks to every window, also to the game window whose thread may be the one that crashed.
	// So it runs on its own thread, and the crash path goes on after at most 2 seconds.
	void restoreDisplay()
	{
		if (s_displayRestore == nullptr)
			return;
		HANDLE thread = CreateThread(nullptr, 64 * 1024, displayRestoreThread, nullptr, 0, nullptr);
		if (thread != nullptr)
		{
			WaitForSingleObject(thread, 2000);
			CloseHandle(thread);
		}
	}

	// The device may be in any state after a crash.
	const char *callDeviceStatus(CrashRecord::DeviceStatusFunction function)
	{
		__try
		{
			return function != nullptr ? function() : nullptr;
		}
		__except (EXCEPTION_EXECUTE_HANDLER)
		{
			return "the device status could not be read";
		}
	}

	const char *exceptionName(DWORD code)
	{
		switch (code)
		{
			case EXCEPTION_ACCESS_VIOLATION: return "access violation";
			case EXCEPTION_STACK_OVERFLOW: return "stack overflow";
			case EXCEPTION_INT_DIVIDE_BY_ZERO: return "integer divide by zero";
			case EXCEPTION_ILLEGAL_INSTRUCTION: return "illegal instruction";
			case EXCEPTION_PRIV_INSTRUCTION: return "privileged instruction";
			case EXCEPTION_IN_PAGE_ERROR: return "in-page error (file or memory could not be read)";
			case EXCEPTION_BREAKPOINT: return "breakpoint";
			case EXCEPTION_DATATYPE_MISALIGNMENT: return "misaligned data";
			case EXCEPTION_ARRAY_BOUNDS_EXCEEDED: return "array bounds exceeded";
			case EXCEPTION_FLT_DIVIDE_BY_ZERO: return "float divide by zero";
			case EXCEPTION_FLT_INVALID_OPERATION: return "invalid float operation";
			case EXCEPTION_NONCONTINUABLE_EXCEPTION: return "noncontinuable exception";
			case 0xC0000374: return "heap corruption";
			case 0xC0000409: return "stack buffer overrun or fail-fast";
			case 0xE06D7363: return "C++ exception";
			default: return "exception";
		}
	}

	void describeAddress(char *dest, size_t size, const void *address)
	{
		HMODULE module = nullptr;
		char name[MAX_PATH] = "?";
		if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)address, &module)
			&& module != nullptr)
		{
			char path[MAX_PATH];
			if (GetModuleFileNameA(module, path, MAX_PATH) != 0)
			{
				const char *slash = strrchr(path, '\\');
				strlcpy(name, slash != nullptr ? slash + 1 : path, sizeof(name));
			}
			snprintf(dest, size, "%s+0x%llx (0x%p)", name, (unsigned long long)((const char *)address - (const char *)module), address);
		}
		else
		{
			snprintf(dest, size, "0x%p (no module)", address);
		}
	}

	/// A record of an earlier run whose process is gone and that still says state=running did not end cleanly, and nobody
	/// took it (the computer was reset, or the reporter was not there). It is kept under a name that no later run uses.
	void keepUnfinishedRuns(const WCHAR *dir)
	{
		WCHAR pattern[MAX_PATH];
		swprintf_s(pattern, L"%s\\lastrun_*.txt*", dir);
		WIN32_FIND_DATAW data;
		HANDLE find = FindFirstFileW(pattern, &data);
		if (find == INVALID_HANDLE_VALUE)
			return;
		int kept = 0;
		do
		{
			WCHAR file[MAX_PATH];
			swprintf_s(file, L"%s\\%s", dir, data.cFileName);
			const unsigned long pid = wcstoul(data.cFileName + 8, nullptr, 10);
			HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
			if (process != nullptr)
			{
				DWORD code = 0;
				const bool alive = GetExitCodeProcess(process, &code) && code == STILL_ACTIVE;
				CloseHandle(process);
				if (alive)
					continue;	// another game runs, or the pid is used again by something else: leave it alone
			}
			const size_t length = wcslen(data.cFileName);
			if (length > 4 && wcscmp(data.cFileName + length - 4, L".new") == 0)
			{
				DeleteFileW(file);	// a record that was being written; the one before it is complete
				continue;
			}
			char text[2048] = "";
			HANDLE in = CreateFileW(file, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
			if (in != INVALID_HANDLE_VALUE)
			{
				DWORD got = 0;
				ReadFile(in, text, sizeof(text) - 1, &got, nullptr);
				text[got] = '\0';
				CloseHandle(in);
			}
			if (strncmp(text, "state=running", 13) != 0 && text[0] != '\0')
				continue;	// fatal or clean: the reporter handles these as before
			WCHAR kept_name[MAX_PATH];
			SYSTEMTIME t;
			FILETIME local;
			FileTimeToLocalFileTime(&data.ftLastWriteTime, &local);
			FileTimeToSystemTime(&local, &t);
			swprintf_s(kept_name, L"%s\\unfinished_%04u%02u%02u_%02u%02u%02u_pid%lu.txt", dir, t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, pid);
			if (MoveFileExW(file, kept_name, MOVEFILE_WRITE_THROUGH) && kept < 3)
			{
				char note[300];
				snprintf(note, sizeof(note), "pid %lu did not end cleanly, last written %04u-%02u-%02u %02u:%02u:%02u, kept as unfinished_..._pid%lu.txt",
					pid, t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, pid);
				if (s_previous[0] == '\0')
					copyLine(s_previous, sizeof(s_previous), note);
				MatchLog::event("an earlier run %s", note);
				++kept;
			}
		} while (FindNextFileW(find, &data));
		FindClose(find);
	}

	void startReporter(const char *userDataDir)
	{
		WCHAR exePath[MAX_PATH];
		const DWORD exeLength = GetModuleFileNameW(nullptr, exePath, MAX_PATH);
		if (exeLength == 0 || exeLength >= MAX_PATH)
			return;
		WCHAR reporterPath[MAX_PATH];
		wcscpy_s(reporterPath, exePath);
		WCHAR *slash = wcsrchr(reporterPath, L'\\');
		if (slash == nullptr)
			return;
		slash[1] = L'\0';
		if (wcslen(reporterPath) + 16 >= MAX_PATH)
			return;
		wcscat_s(reporterPath, L"NMTEGReport.exe");
		if (GetFileAttributesW(reporterPath) == INVALID_FILE_ATTRIBUTES)
		{
			strlcpy(s_reporter, "not there", sizeof(s_reporter));
			return;
		}

		WCHAR userData[MAX_PATH];
		if (MultiByteToWideChar(CP_ACP, 0, userDataDir, -1, userData, MAX_PATH - 2) == 0)
			return;
		// The interface wants the path without a trailing backslash: before a closing quote it would escape the quote.
		size_t userLength = wcslen(userData);
		while (userLength > 3 && (userData[userLength - 1] == L'\\' || userData[userLength - 1] == L'/'))
			userData[--userLength] = L'\0';

		HANDLE self = nullptr;
		if (!DuplicateHandle(GetCurrentProcess(), GetCurrentProcess(), GetCurrentProcess(), &self,
			SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, TRUE, 0))
		{
			strlcpy(s_reporter, "failed (handle)", sizeof(s_reporter));
			return;
		}
		FILETIME creation, exitTime, kernel, user;
		unsigned long long creationTime = 0;
		if (GetProcessTimes(GetCurrentProcess(), &creation, &exitTime, &kernel, &user))
			creationTime = ((unsigned long long)creation.dwHighDateTime << 32) | creation.dwLowDateTime;

		WCHAR version[64];
		MultiByteToWideChar(CP_ACP, 0, GitShortSHA1, -1, version, 64);

		static WCHAR commandLine[4 * MAX_PATH + 256];
		swprintf_s(commandLine, L"\"%s\" -watch -handle %llu -pid %lu -ctime %llu -userdata \"%s\" -exe \"%s\" -ver \"%s\" -lang %s",
			reporterPath, (unsigned long long)(uintptr_t)self, GetCurrentProcessId(), creationTime, userData, exePath, version, GameChoice::isLastTextRussian() ? L"ru" : L"en");

		SIZE_T attributeSize = 0;
		InitializeProcThreadAttributeList(nullptr, 1, 0, &attributeSize);
		LPPROC_THREAD_ATTRIBUTE_LIST attributes = (LPPROC_THREAD_ATTRIBUTE_LIST)HeapAlloc(GetProcessHeap(), 0, attributeSize);
		bool ok = false;
		DWORD error = 0;
		if (attributes != nullptr && InitializeProcThreadAttributeList(attributes, 1, 0, &attributeSize))
		{
			if (UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, &self, sizeof(self), nullptr, nullptr))
			{
				STARTUPINFOEXW startup;
				ZeroMemory(&startup, sizeof(startup));
				startup.StartupInfo.cb = sizeof(startup);
				startup.lpAttributeList = attributes;
				PROCESS_INFORMATION info;
				ZeroMemory(&info, sizeof(info));
				slash = wcsrchr(reporterPath, L'\\');
				WCHAR reporterDir[MAX_PATH];
				wcscpy_s(reporterDir, reporterPath);
				reporterDir[slash - reporterPath] = L'\0';
				// Breakaway takes the reporter out of a job such as the one of Steam, so it outlives the game.
				// A job that does not allow it refuses with ERROR_ACCESS_DENIED; then the reporter starts inside it.
				const DWORD flags = CREATE_NO_WINDOW | DETACHED_PROCESS | BELOW_NORMAL_PRIORITY_CLASS | EXTENDED_STARTUPINFO_PRESENT;
				ok = CreateProcessW(nullptr, commandLine, nullptr, nullptr, TRUE, flags | CREATE_BREAKAWAY_FROM_JOB,
					nullptr, reporterDir, &startup.StartupInfo, &info) != FALSE;
				if (!ok && GetLastError() == ERROR_ACCESS_DENIED)
				{
					ok = CreateProcessW(nullptr, commandLine, nullptr, nullptr, TRUE, flags,
						nullptr, reporterDir, &startup.StartupInfo, &info) != FALSE;
				}
				if (ok)
				{
					CloseHandle(info.hThread);
					CloseHandle(info.hProcess);
				}
				else
				{
					error = GetLastError();
				}
			}
			DeleteProcThreadAttributeList(attributes);
		}
		if (attributes != nullptr)
			HeapFree(GetProcessHeap(), 0, attributes);
		CloseHandle(self);
		if (ok)
			strlcpy(s_reporter, "started", sizeof(s_reporter));
		else
			snprintf(s_reporter, sizeof(s_reporter), "failed (error %lu)", error);
	}

	// ---- watchdog -------------------------------------------------------------------------------------------------------
	// TheSuperHackers @feature A thread that watches the main thread. When the main thread has not come round to the Windows
	// messages for WATCHDOG_STALL_MS (longer while a map loads), it writes the stack of the main thread into the record and the
	// log, takes the game window out of topmost, frees the cursor and minimizes the window, so the computer can be used. It uses
	// only calls that do not wait for the main thread, never ends the game, and does nothing while a debugger is attached.
	// It also ends the game with a record when the game's own memory goes above the limit, so a leak cannot fill the computer.
	const DWORD WATCHDOG_STALL_MS = 20000;
	const DWORD WATCHDOG_LOADING_MS = 180000;	///< a map or a save loads; slow disks need long
	const DWORD WATCHDOG_CHECK_MS = 1000;
	const unsigned MEMORY_LIMIT_DEFAULT_MB = 6144;

	HANDLE s_watchdogThread = nullptr;
	HANDLE s_watchdogStop = nullptr;
	DWORD s_mainThreadId = 0;
	HANDLE s_mainThread = nullptr;
	volatile LONG64 s_lastBeat = 0;
	volatile LONG s_loading = 0;
	volatile HWND s_window = nullptr;
	unsigned s_memoryLimitMB = MEMORY_LIMIT_DEFAULT_MB;
	volatile LONG s_watchdogFired = 0;

	/// The return addresses of the suspended main thread. Nothing here may take a lock the main thread could hold.
	int walkStack(HANDLE thread, DWORD64 *addresses, int maxCount)
	{
		CONTEXT context;
		ZeroMemory(&context, sizeof(context));
		context.ContextFlags = CONTEXT_FULL;
		if (!GetThreadContext(thread, &context))
			return 0;
		int count = 0;
#if defined(_M_X64)
		while (count < maxCount && context.Rip != 0)
		{
			addresses[count++] = context.Rip;
			DWORD64 imageBase = 0;
			PRUNTIME_FUNCTION function = RtlLookupFunctionEntry(context.Rip, &imageBase, nullptr);
			if (function == nullptr)
			{
				// a leaf function: the return address is on top of the stack
				if (context.Rsp == 0 || IsBadReadPtr((const void *)context.Rsp, sizeof(DWORD64)))
					break;
				context.Rip = *(DWORD64 *)context.Rsp;
				context.Rsp += 8;
				continue;
			}
			PVOID handlerData = nullptr;
			DWORD64 establisher = 0;
			RtlVirtualUnwind(UNW_FLAG_NHANDLER, imageBase, context.Rip, function, &context, &handlerData, &establisher, nullptr);
		}
#else
		addresses[count++] = context.Eip;
#endif
		return count;
	}

	void describeStack(const DWORD64 *addresses, int count)
	{
		size_t used = 0;
		s_stack[0] = '\0';
		for (int i = 0; i < count && used + 80 < sizeof(s_stack); ++i)
		{
			char address[200];
			describeAddress(address, sizeof(address), (const void *)addresses[i]);
			// only module+offset, the absolute address is of no use in another process
			char *paren = strstr(address, " (0x");
			if (paren != nullptr)
				*paren = '\0';
			const int n = snprintf(s_stack + used, sizeof(s_stack) - used, "%s%s", i == 0 ? "" : " < ", address);
			if (n > 0)
				used += (size_t)n;
		}
	}

	void freeTheComputer(HWND window)
	{
		if (window != nullptr && IsWindow(window))
		{
			// the asynchronous forms: they do not wait for the hanging thread that owns the window
			SetWindowPos(window, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
			ShowWindowAsync(window, SW_MINIMIZE);
		}
		ClipCursor(nullptr);
		restoreDisplay();
	}

	void checkMemory()
	{
		PROCESS_MEMORY_COUNTERS_EX counters;
		counters.cb = sizeof(counters);
		if (!K32GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&counters, sizeof(counters)))
			return;
		const unsigned long long privMB = counters.PrivateUsage >> 20;
		if (s_memoryLimitMB == 0 || privMB <= s_memoryLimitMB)
			return;
		char reason[200];
		snprintf(reason, sizeof(reason), "memory limit: the game uses %llu MB of its own memory, the limit is %u MB", privMB, s_memoryLimitMB);
		MatchLog::event("%s, the game ends", reason);
		CrashRecord::fatal(reason, "memory watch");
		freeTheComputer(s_window);
		MatchLog::shutdown();
		TerminateProcess(GetCurrentProcess(), 0xE0000010);
	}

	DWORD WINAPI watchdogThread(LPVOID)
	{
		for (;;)
		{
			if (WaitForSingleObject(s_watchdogStop, WATCHDOG_CHECK_MS) == WAIT_OBJECT_0)
				break;
			checkMemory();
			if (IsDebuggerPresent() || s_lastBeat == 0)
				continue;
			const ULONGLONG now = GetTickCount64();
			const ULONGLONG silent = now - (ULONGLONG)s_lastBeat;
			const DWORD limit = s_loading != 0 ? WATCHDOG_LOADING_MS : WATCHDOG_STALL_MS;
			if (silent < limit)
			{
				if (s_watchdogFired != 0)
				{
					InterlockedExchange(&s_watchdogFired, 0);
					MatchLog::event("watchdog: the main thread works again");
					lockRecord();
					strlcat(s_watchdog, ", the main thread worked again", sizeof(s_watchdog));
					writeRecord(false);
					unlockRecord();
				}
				continue;
			}
			if (s_watchdogFired != 0)
				continue;
			InterlockedExchange(&s_watchdogFired, 1);

			DWORD64 addresses[32];
			int count = 0;
			if (s_mainThread != nullptr && SuspendThread(s_mainThread) != (DWORD)-1)
			{
				count = walkStack(s_mainThread, addresses, 32);
				ResumeThread(s_mainThread);
			}
			lockRecord();
			describeStack(addresses, count);
			snprintf(s_watchdog, sizeof(s_watchdog), "the main thread made no progress for %llu s%s; the window was taken out of topmost and minimized",
				silent / 1000, s_loading != 0 ? " while loading" : "");
			writeRecord(true);
			unlockRecord();
			MatchLog::event("watchdog: %s; main thread: %s", s_watchdog, s_stack);
			freeTheComputer(s_window);
		}
		return 0;
	}

	/// Tells the reporter about the normal end without the disk: Windows can refuse writing the record (ransomware protection,
	/// full disk). The reporter makes the event; an older one has none, then only the record counts.
	void tellReporterNormalEnd()
	{
		WCHAR name[48];
		swprintf_s(name, L"Local\\NMTEGReport_End_%lu", GetCurrentProcessId());
		HANDLE ended = OpenEventW(EVENT_MODIFY_STATE, FALSE, name);
		if (ended == nullptr)
			return;
		SetEvent(ended);
		CloseHandle(ended);
	}

	void stopWatchdog()
	{
		if (s_watchdogThread == nullptr)
			return;
		SetEvent(s_watchdogStop);
		WaitForSingleObject(s_watchdogThread, 3000);
		CloseHandle(s_watchdogThread);
		s_watchdogThread = nullptr;
	}
}

namespace CrashRecord
{

void guardThreadStack()
{
	ULONG size = 64 * 1024;
	SetThreadStackGuarantee(&size);
}

void init(const char *userDataDir)
{
	if (s_open || userDataDir == nullptr)
		return;
	guardThreadStack();

	WCHAR path[MAX_PATH];
	const int length = MultiByteToWideChar(CP_ACP, 0, userDataDir, -1, path, MAX_PATH - 40);
	if (length <= 0)
		return;
	size_t used = wcslen(path);
	if (used > 0 && path[used - 1] != L'\\' && path[used - 1] != L'/')
		path[used++] = L'\\';
	path[used] = L'\0';
	wcscat_s(path, L"CrashDumps");
	CreateDirectoryW(path, nullptr);
	keepUnfinishedRuns(path);
	swprintf_s(s_lostPath, L"%s\\gpu_lost.txt", path);
	readLostNote();
	WCHAR name[40];
	swprintf_s(name, L"\\lastrun_%lu.txt", GetCurrentProcessId());
	wcscat_s(path, name);
	wcscpy_s(s_path, path);
	s_open = true;

	timeText(s_start, sizeof(s_start));
	startReporter(userDataDir);
	lockRecord();
	writeRecord(true);
	unlockRecord();
}

bool isDue()
{
	return s_open && s_fatal == 0 && GetTickCount64() >= s_nextUpdate;
}

void update(unsigned int frame, const char *mode, const char *map, const char *replay)
{
	if (!s_open || s_fatal != 0)
		return;
	s_nextUpdate = GetTickCount64() + 1000;
	lockRecord();
	countCleanMatch(frame, mode);
	s_frame = frame;
	copyLine(s_mode, sizeof(s_mode), mode);
	copyLine(s_map, sizeof(s_map), map);
	copyLine(s_replay, sizeof(s_replay), replay);
	writeRecord(false);
	unlockRecord();
}

void setDeviceStatusFunction(DeviceStatusFunction function)
{
	s_deviceStatus = function;
}

void setDeviceTrailFunction(DeviceStatusFunction function)
{
	s_deviceTrailFunction = function;
}

bool isDeviceTrailWanted(unsigned int *cleanMatches)
{
	*cleanMatches = s_cleanMatches;
	return s_deviceTrailWanted;
}

void setDisplayRestoreFunction(DisplayRestoreFunction function)
{
	s_displayRestore = function;
}

void setCards(const char *text)
{
	if (!s_open)
		return;
	lockRecord();
	copyLine(s_cards, sizeof(s_cards), text);
	unlockRecord();
}

void fatal(const char *reason, const char *where)
{
	if (!s_open)
		return;
	const bool first = InterlockedExchange(&s_fatal, 1) == 0;
	lockRecord();
	if (first)
	{
		s_state = "fatal";
		copyLine(s_reason, sizeof(s_reason), reason);
		copyLine(s_where, sizeof(s_where), where);
		fillMemory();
		copyLine(s_device, sizeof(s_device), callDeviceStatus(s_deviceStatus));
		// The record with the cause is on the disk before the driver is asked for more.
		writeRecord(true);
		copyLine(s_deviceTrail, sizeof(s_deviceTrail), callDeviceStatus(s_deviceTrailFunction));
		if (s_deviceTrail[0] != '\0')
			writeLostNote(0);
	}
	else if (s_later[0] == '\0')
	{
		char text[sizeof(s_later)];
		snprintf(text, sizeof(text), "%s (%s)", reason != nullptr ? reason : "", where != nullptr ? where : "");
		copyLine(s_later, sizeof(s_later), text);
	}
	writeRecord(true);
	unlockRecord();
	if (first)
		restoreDisplay();
}

void fatalException(const _EXCEPTION_POINTERS *e_info, const char *note, unsigned long threadId)
{
	if (e_info == nullptr || e_info->ExceptionRecord == nullptr)
	{
		fatal(note != nullptr ? note : "exception without information", "exception filter");
		return;
	}
	const EXCEPTION_RECORD *record = e_info->ExceptionRecord;
	char reason[400];
	if ((record->ExceptionCode == EXCEPTION_ACCESS_VIOLATION || record->ExceptionCode == EXCEPTION_IN_PAGE_ERROR)
		&& record->NumberParameters >= 2)
	{
		const ULONG_PTR kind = record->ExceptionInformation[0];
		snprintf(reason, sizeof(reason), "exception 0x%08lX, %s %s address 0x%p%s%s", record->ExceptionCode,
			exceptionName(record->ExceptionCode), kind == 0 ? "reading" : (kind == 8 ? "executing" : "writing"),
			(void *)record->ExceptionInformation[1], note != nullptr ? ", " : "", note != nullptr ? note : "");
	}
	else
	{
		snprintf(reason, sizeof(reason), "exception 0x%08lX, %s%s%s", record->ExceptionCode, exceptionName(record->ExceptionCode),
			note != nullptr ? ", " : "", note != nullptr ? note : "");
	}
	char where[300];
	char address[200];
	describeAddress(address, sizeof(address), record->ExceptionAddress);
	snprintf(where, sizeof(where), "%s, thread %lu", address, threadId);
	fatal(reason, where);
}

void setDumps(const char *smallDump, const char *fullDump)
{
	if (!s_open)
		return;
	lockRecord();
	copyLine(s_smallDump, sizeof(s_smallDump), smallDump);
	copyLine(s_fullDump, sizeof(s_fullDump), fullDump);
	writeRecord(true);
	unlockRecord();
}

bool isFatal()
{
	return s_fatal != 0;
}

void setStall(const char *text)
{
	if (!s_open)
		return;
	lockRecord();
	copyLine(s_stall, sizeof(s_stall), text);
	unlockRecord();
}

void startWatchdog()
{
	if (s_watchdogThread != nullptr)
		return;
	s_mainThreadId = GetCurrentThreadId();
	DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &s_mainThread,
		THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, 0);
	s_watchdogStop = CreateEventA(nullptr, TRUE, FALSE, nullptr);
	s_watchdogThread = CreateThread(nullptr, 128 * 1024, watchdogThread, nullptr, 0, nullptr);
}

void heartbeat()
{
	if (GetCurrentThreadId() == s_mainThreadId)
		InterlockedExchange64(&s_lastBeat, (LONG64)GetTickCount64());
}

void setLoading(bool loading)
{
	InterlockedExchange(&s_loading, loading ? 1 : 0);
	heartbeat();
}

void setWindow(void *window)
{
	s_window = (HWND)window;
}

void setMemoryLimitMB(unsigned limit)
{
	s_memoryLimitMB = limit;
}

unsigned getMemoryLimitMB()
{
	return s_memoryLimitMB;
}

void finish(int exitCode, const char *endReason)
{
	if (!s_open)
		return;
	char text[64];
	snprintf(text, sizeof(text), "the game ended with exit code %d", exitCode);
	if (exitCode != 0 && s_fatal == 0)
		fatal(text, "end of WinMain");
	lockRecord();
	snprintf(s_exitCode, sizeof(s_exitCode), "%d", exitCode);
	copyLine(s_endReason, sizeof(s_endReason), endReason);
	if (s_fatal == 0)
		s_state = "clean_exit";
	writeRecord(true);
	s_open = false;
	unlockRecord();
	if (s_fatal == 0)
		tellReporterNormalEnd();
	stopWatchdog();
}

} // namespace CrashRecord
