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
#include "gitinfo.h"

#include <windows.h>
#include <psapi.h>
#include <stdio.h>
#include <string.h>

namespace
{
	// Everything is kept in fixed buffers, so that a fatal error can be written without the heap.
	HANDLE s_file = INVALID_HANDLE_VALUE;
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
	char s_exitCode[32] = "";
	char s_smallDump[MAX_PATH] = "";
	char s_fullDump[MAX_PATH] = "";
	char s_buffer[16384];
	ULONGLONG s_nextUpdate = 0;
	volatile LONG s_lock = 0;
	volatile LONG s_fatal = 0;
	CrashRecord::DeviceStatusFunction s_deviceStatus = nullptr;
	CrashRecord::DisplayRestoreFunction s_displayRestore = nullptr;
	// TheSuperHackers @performance The update once per second is written by its own thread: a drive that does not answer
	// (measured: 5.5 s for this small file) must not stop the game. Fatal errors and the end still write at once.
	HANDLE s_writerEvent = nullptr;
	HANDLE s_writerThread = nullptr;
	volatile LONG s_writerQuit = 0;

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

	bool tryLockRecord()
	{
		return InterlockedCompareExchange(&s_lock, 1, 0) == 0;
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

	// Rewrites the whole file in place. Call with the lock held.
	void writeRecord(bool flush)
	{
		if (s_file == INVALID_HANDLE_VALUE)
			return;
		char now[32];
		timeText(now, sizeof(now));
		char number[32];
		size_t used = 0;
		addField(used, "state", s_state);
		addField(used, "version", GitShortSHA1);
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
		addField(used, "reason", s_reason);
		addField(used, "where", s_where);
		addField(used, "later", s_later);
		addField(used, "memory", s_memory);
		addField(used, "device", s_device);
		addField(used, "dump_small", s_smallDump);
		addField(used, "dump_full", s_fullDump);

		DWORD written = 0;
		SetFilePointer(s_file, 0, nullptr, FILE_BEGIN);
		WriteFile(s_file, s_buffer, (DWORD)used, &written, nullptr);
		SetEndOfFile(s_file);
		if (flush)
			FlushFileBuffers(s_file);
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
	const char *callDeviceStatus()
	{
		__try
		{
			return s_deviceStatus != nullptr ? s_deviceStatus() : nullptr;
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

	DWORD WINAPI writerThreadMain(LPVOID)
	{
		while (WaitForSingleObject(s_writerEvent, INFINITE) == WAIT_OBJECT_0 && s_writerQuit == 0)
		{
			// After a fatal error the record belongs to the fatal path.
			while (s_fatal == 0 && s_writerQuit == 0)
			{
				if (tryLockRecord())
				{
					if (s_fatal == 0)
						writeRecord(false);
					unlockRecord();
					break;
				}
				Sleep(1);
			}
		}
		return 0;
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
		swprintf_s(commandLine, L"\"%s\" -watch -handle %llu -pid %lu -ctime %llu -userdata \"%s\" -exe \"%s\" -ver \"%s\"",
			reporterPath, (unsigned long long)(uintptr_t)self, GetCurrentProcessId(), creationTime, userData, exePath, version);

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
	if (s_file != INVALID_HANDLE_VALUE || userDataDir == nullptr)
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
	WCHAR name[40];
	swprintf_s(name, L"\\lastrun_%lu.txt", GetCurrentProcessId());
	wcscat_s(path, name);
	s_file = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, CREATE_ALWAYS,
		FILE_ATTRIBUTE_NORMAL, nullptr);
	if (s_file == INVALID_HANDLE_VALUE)
		return;

	timeText(s_start, sizeof(s_start));
	startReporter(userDataDir);
	lockRecord();
	writeRecord(true);
	unlockRecord();

	s_writerEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
	if (s_writerEvent != nullptr)
	{
		s_writerThread = CreateThread(nullptr, 64 * 1024, writerThreadMain, nullptr, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
		if (s_writerThread == nullptr)
		{
			CloseHandle(s_writerEvent);
			s_writerEvent = nullptr;
		}
	}
}

bool isDue()
{
	return s_file != INVALID_HANDLE_VALUE && s_fatal == 0 && GetTickCount64() >= s_nextUpdate;
}

void update(unsigned int frame, const char *mode, const char *map, const char *replay)
{
	if (s_file == INVALID_HANDLE_VALUE || s_fatal != 0)
		return;
	s_nextUpdate = GetTickCount64() + 1000;
	if (s_writerThread == nullptr)
	{
		lockRecord();
		s_frame = frame;
		copyLine(s_mode, sizeof(s_mode), mode);
		copyLine(s_map, sizeof(s_map), map);
		copyLine(s_replay, sizeof(s_replay), replay);
		writeRecord(false);
		unlockRecord();
		return;
	}
	// The writer may still hang in the last write: then this update is skipped, the next one comes a second later.
	if (!tryLockRecord())
		return;
	s_frame = frame;
	copyLine(s_mode, sizeof(s_mode), mode);
	copyLine(s_map, sizeof(s_map), map);
	copyLine(s_replay, sizeof(s_replay), replay);
	unlockRecord();
	SetEvent(s_writerEvent);
}

void setDeviceStatusFunction(DeviceStatusFunction function)
{
	s_deviceStatus = function;
}

void setDisplayRestoreFunction(DisplayRestoreFunction function)
{
	s_displayRestore = function;
}

void fatal(const char *reason, const char *where)
{
	if (s_file == INVALID_HANDLE_VALUE)
		return;
	const bool first = InterlockedExchange(&s_fatal, 1) == 0;
	lockRecord();
	if (first)
	{
		s_state = "fatal";
		copyLine(s_reason, sizeof(s_reason), reason);
		copyLine(s_where, sizeof(s_where), where);
		fillMemory();
		copyLine(s_device, sizeof(s_device), callDeviceStatus());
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
	if (s_file == INVALID_HANDLE_VALUE)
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

void finish(int exitCode)
{
	if (s_file == INVALID_HANDLE_VALUE)
		return;
	char text[64];
	snprintf(text, sizeof(text), "the game ended with exit code %d", exitCode);
	if (exitCode != 0 && s_fatal == 0)
		fatal(text, "end of WinMain");
	if (s_writerThread != nullptr)
	{
		InterlockedExchange(&s_writerQuit, 1);
		SetEvent(s_writerEvent);
		WaitForSingleObject(s_writerThread, 2000);
		CloseHandle(s_writerThread);
		s_writerThread = nullptr;
	}
	lockRecord();
	snprintf(s_exitCode, sizeof(s_exitCode), "%d", exitCode);
	if (s_fatal == 0)
		s_state = "clean_exit";
	writeRecord(true);
	CloseHandle(s_file);
	s_file = INVALID_HANDLE_VALUE;
	unlockRecord();
}

} // namespace CrashRecord
