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

// TheSuperHackers @feature The log of a run and the disk writer of the game, see MatchLog.h.

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "Common/GameChoice.h"
#include "Common/MatchLog.h"
#include "Common/NmtegVersion.h"
#include "gitinfo.h"

#include <windows.h>
#include <psapi.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <vector>
#include <string>
#include <algorithm>

namespace
{
	const int QUEUE_LINES = 512;					///< lines that can wait for the writer
	const int LINE_SIZE = 1200;						///< longest line, longer ones are cut
	const int KEEP_RUNS = 20;							///< logs of this many runs are kept
	const ULONGLONG KEEP_TOTAL_BYTES = 20ull << 20;	///< and together at most this much
	const ULONGLONG FILE_PERIODIC_LIMIT = 4ull << 20;	///< above this the 10 s lines stop, events go on
	const ULONGLONG FILE_LIMIT = 6ull << 20;			///< above this nothing more is written
	const DWORD PERIODIC_MS = 10000;					///< the line with frame, memory and frame rate
	const DWORD REPLAY_FLUSH_MS = 3000;				///< the replay is forced to the disk this often
	const DWORD RECORD_SIZE = 16384;

	struct Line
	{
		char text[LINE_SIZE];
		ULONGLONG queuedAt;
	};

	CRITICAL_SECTION s_lock;
	bool s_lockReady = false;
	HANDLE s_wake = nullptr;
	HANDLE s_thread = nullptr;
	volatile LONG s_stop = 0;
	HANDLE s_log = INVALID_HANDLE_VALUE;
	char s_path[MAX_PATH] = "";
	ULONGLONG s_logBytes = 0;
	bool s_full = false;

	Line s_queue[QUEUE_LINES];
	int s_head = 0;		///< next line to write
	int s_count = 0;	///< lines waiting
	volatile LONG s_dropped = 0;
	volatile LONG s_droppedReported = 0;

	volatile LONG s_frame = 0;
	ULONGLONG s_nextPeriodic = 0;
	int s_testDelay = 0;

	// the record of the run, waiting for the writer
	wchar_t s_recordPath[MAX_PATH] = L"";
	char s_recordText[RECORD_SIZE];
	DWORD s_recordLength = 0;
	bool s_recordPending = false;
	// the writer's own copy, so the lock is not held during the disk work
	// TheSuperHackers @feature DarBaala 26/12/2026 The private side file (MatchReturn.dat): one pending write or delete.
	const DWORD SIDE_SIZE = 8192;
	wchar_t s_sidePath[MAX_PATH] = L"";
	char s_sideData[SIDE_SIZE];
	DWORD s_sideLength = 0;
	bool s_sidePending = false;
	bool s_sideDelete = false;
	wchar_t s_sidePathOut[MAX_PATH];
	char s_sideDataOut[SIDE_SIZE];
	wchar_t s_recordPathOut[MAX_PATH];
	char s_recordTextOut[RECORD_SIZE];

	HANDLE s_replay = INVALID_HANDLE_VALUE;
	bool s_replayInUse = false;					///< the writer flushes it right now, without the lock
	HANDLE s_replayDone = INVALID_HANDLE_VALUE;	///< let go by the game: the writer flushes it a last time and closes it
	HANDLE s_replayOrphan = INVALID_HANDLE_VALUE;	///< let go while the writer flushed it: closed by the writer after that flush
	ULONGLONG s_nextReplayFlush = 0;

	// what the writer did: written to the 10 s line, so a test can see that every event was forced to the disk
	volatile LONG s_events = 0;
	volatile LONG s_eventsFlushed = 0;
	volatile LONG64 s_bytesFlushed = 0;
	volatile LONG s_flushes = 0;
	volatile LONG s_replayFlushes = 0;
	volatile LONG64 s_replayBytes = 0;
	volatile LONG s_recordWrites = 0;
	volatile LONG s_longestDiskMs = 0;
	volatile LONG s_longestLineWaitMs = 0;	///< longest time from queueing a line to the end of its flush

	void timeText(char *dest, size_t size)
	{
		SYSTEMTIME t;
		GetLocalTime(&t);
		snprintf(dest, size, "%02u:%02u:%02u.%03u", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
	}

	void noteDiskTime(ULONGLONG start)
	{
		const LONG ms = (LONG)(GetTickCount64() - start);
		if (ms > s_longestDiskMs)
			InterlockedExchange(&s_longestDiskMs, ms);
	}

	/// Queues one finished line. Never blocks the caller for long.
	void queueLine(const char *text, bool isEvent)
	{
		if (!s_lockReady)
			return;
		EnterCriticalSection(&s_lock);
		if (s_count >= QUEUE_LINES)
		{
			InterlockedIncrement(&s_dropped);
		}
		else
		{
			Line &line = s_queue[(s_head + s_count) % QUEUE_LINES];
			strlcpy(line.text, text, sizeof(line.text));
			line.queuedAt = GetTickCount64();
			++s_count;
			if (isEvent)
				InterlockedIncrement(&s_events);
		}
		LeaveCriticalSection(&s_lock);
		if (s_wake != nullptr)
			SetEvent(s_wake);
	}

	/// Formats "time f<frame> text" with the line end.
	void formatLine(char *dest, size_t size, const char *format, va_list args)
	{
		char now[24];
		timeText(now, sizeof(now));
		int used = snprintf(dest, size, "%s f%ld ", now, (long)s_frame);
		if (used < 0 || (size_t)used >= size)
			used = 0;
		vsnprintf(dest + used, size - used - 3, format, args);
		// one line: line breaks become spaces
		for (char *c = dest; *c != '\0'; ++c)
			if (*c == '\r' || *c == '\n')
				*c = ' ';
		strlcat(dest, "\r\n", size);
	}

	void writeLines(const char *data, DWORD length, LONG eventsInBatch)
	{
		if (s_log == INVALID_HANDLE_VALUE || length == 0 || s_full)
			return;
		const ULONGLONG start = GetTickCount64();
		DWORD written = 0;
		WriteFile(s_log, data, length, &written, nullptr);
		const BOOL flushed = FlushFileBuffers(s_log);
		noteDiskTime(start);
		s_logBytes += written;
		if (flushed)
		{
			InterlockedAdd64(&s_bytesFlushed, written);
			InterlockedIncrement(&s_flushes);
			InterlockedAdd(&s_eventsFlushed, eventsInBatch);
		}
		if (s_logBytes > FILE_LIMIT)
		{
			const char *note = "-- the log is full, nothing more is written\r\n";
			WriteFile(s_log, note, (DWORD)strlen(note), &written, nullptr);
			FlushFileBuffers(s_log);
			s_full = true;
		}
	}

	/// The record: new file, forced to the disk, then put in place of the old one.
	bool writeRecordAtomic(const wchar_t *path, const char *text, DWORD length)
	{
		wchar_t temp[MAX_PATH + 8];
		if (wcslen(path) + 5 >= MAX_PATH)
			return false;
		wcscpy_s(temp, path);
		wcscat_s(temp, L".new");
		HANDLE file = CreateFileW(temp, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (file == INVALID_HANDLE_VALUE)
			return false;
		DWORD written = 0;
		const BOOL ok = WriteFile(file, text, length, &written, nullptr) && written == length && FlushFileBuffers(file);
		CloseHandle(file);
		if (!ok)
		{
			DeleteFileW(temp);
			return false;
		}
		return MoveFileExW(temp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
	}

	DWORD WINAPI writerThread(LPVOID)
	{
		std::vector<char> batch;
		batch.reserve(QUEUE_LINES * 64);
		for (;;)
		{
			WaitForSingleObject(s_wake, 500);
			const bool stopping = s_stop != 0;
			if (s_testDelay > 0 && !stopping)
				Sleep(s_testDelay);

			// the lines
			batch.clear();
			LONG eventsInBatch = 0;
			ULONGLONG oldestQueued = 0;
			EnterCriticalSection(&s_lock);
			while (s_count > 0)
			{
				const Line &line = s_queue[s_head];
				if (oldestQueued == 0)
					oldestQueued = line.queuedAt;
				batch.insert(batch.end(), line.text, line.text + strlen(line.text));
				s_head = (s_head + 1) % QUEUE_LINES;
				--s_count;
			}
			eventsInBatch = s_events - s_eventsFlushed;
			// the side file
			bool side = false;
			bool sideDelete = false;
			DWORD sideLength = 0;
			if (s_sidePending)
			{
				wcscpy_s(s_sidePathOut, s_sidePath);
				memcpy(s_sideDataOut, s_sideData, s_sideLength);
				sideLength = s_sideLength;
				sideDelete = s_sideDelete;
				s_sidePending = false;
				side = true;
			}
			// the record
			bool record = false;
			DWORD recordLength = 0;
			if (s_recordPending)
			{
				wcscpy_s(s_recordPathOut, s_recordPath);
				memcpy(s_recordTextOut, s_recordText, s_recordLength);
				recordLength = s_recordLength;
				s_recordPending = false;
				record = true;
			}
			LeaveCriticalSection(&s_lock);

			if (!batch.empty())
				writeLines(&batch[0], (DWORD)batch.size(), eventsInBatch);
				// from the queue to the disk: the longest wait of a line
				const LONG waited = (LONG)(GetTickCount64() - oldestQueued);
				if (oldestQueued != 0 && waited > s_longestLineWaitMs)
					InterlockedExchange(&s_longestLineWaitMs, waited);
			if (record)
			{
				const ULONGLONG start = GetTickCount64();
				if (writeRecordAtomic(s_recordPathOut, s_recordTextOut, recordLength))
					InterlockedIncrement(&s_recordWrites);
				noteDiskTime(start);
			}
			if (side)
			{
				const ULONGLONG start = GetTickCount64();
				if (sideDelete)
				{
					if (!DeleteFileW(s_sidePathOut) && GetLastError() != ERROR_FILE_NOT_FOUND)
						MatchLog::event("side file not deleted: error %lu", GetLastError());
				}
				else if (!writeRecordAtomic(s_sidePathOut, s_sideDataOut, sideLength))
				{
					// the folder may not be there yet (the local application data folder of the game)
					wchar_t dir[MAX_PATH];
					wcscpy_s(dir, s_sidePathOut);
					wchar_t *slash = wcsrchr(dir, L'\\');
					if (slash != nullptr)
						*slash = 0;
					if (slash == nullptr || !CreateDirectoryW(dir, nullptr) || !writeRecordAtomic(s_sidePathOut, s_sideDataOut, sideLength))
						MatchLog::event("side file not written: error %lu", GetLastError());
				}
				noteDiskTime(start);
			}

			// the replay: the handle is taken out under the lock, the disk work runs without it
			EnterCriticalSection(&s_lock);
			HANDLE replay = INVALID_HANDLE_VALUE;
			bool last = false;
			if (s_replayDone != INVALID_HANDLE_VALUE)
			{
				replay = s_replayDone;
				s_replayDone = INVALID_HANDLE_VALUE;
				last = true;
			}
			else if (s_replay != INVALID_HANDLE_VALUE && (GetTickCount64() >= s_nextReplayFlush || stopping))
			{
				replay = s_replay;
				s_replayInUse = true;
				s_nextReplayFlush = GetTickCount64() + REPLAY_FLUSH_MS;
			}
			LeaveCriticalSection(&s_lock);
			if (replay != INVALID_HANDLE_VALUE)
			{
				const ULONGLONG start = GetTickCount64();
				if (FlushFileBuffers(replay))
				{
					LARGE_INTEGER size;
					if (GetFileSizeEx(replay, &size))
						InterlockedExchange64(&s_replayBytes, size.QuadPart);
					InterlockedIncrement(&s_replayFlushes);
				}
				noteDiskTime(start);
				EnterCriticalSection(&s_lock);
				if (last)
				{
					CloseHandle(replay);
				}
				else
				{
					s_replayInUse = false;
					if (s_replayOrphan == replay)
					{
						CloseHandle(replay);
						s_replayOrphan = INVALID_HANDLE_VALUE;
					}
				}
				LeaveCriticalSection(&s_lock);
				if (last)
					continue;	// the current replay may be due as well
			}

			if (stopping)
				break;
		}
		return 0;
	}

	/// Removes the logs of old runs: more than KEEP_RUNS - 1, or together more than KEEP_TOTAL_BYTES.
	void removeOldLogs(const std::string &dir)
	{
		std::vector<std::pair<std::string, ULONGLONG> > files;
		WIN32_FIND_DATAA data;
		HANDLE find = FindFirstFileA((dir + "\\run_*.txt").c_str(), &data);
		if (find == INVALID_HANDLE_VALUE)
			return;
		do
		{
			files.push_back(std::make_pair(std::string(data.cFileName), ((ULONGLONG)data.nFileSizeHigh << 32) | data.nFileSizeLow));
		} while (FindNextFileA(find, &data));
		FindClose(find);
		std::sort(files.begin(), files.end());	// the names start with date and time
		ULONGLONG total = 0;
		for (size_t i = 0; i < files.size(); ++i)
			total += files[i].second;
		size_t remove = files.size() >= (size_t)KEEP_RUNS ? files.size() - (KEEP_RUNS - 1) : 0;
		for (size_t i = 0; i < files.size(); ++i)
		{
			if (i >= remove && total <= KEEP_TOTAL_BYTES)
				break;
			if (DeleteFileA((dir + "\\" + files[i].first).c_str()))
				total -= files[i].second;
		}
	}
}

namespace MatchLog
{

/// Hands a replay the game let go to the writer: flushed a last time and closed there. The game never waits for the disk.
static void clearReplayFileHandle(HANDLE handle)
{
	EnterCriticalSection(&s_lock);
	if (s_replayInUse && s_replayOrphan == INVALID_HANDLE_VALUE)
	{
		s_replayOrphan = handle;	// the flush running now is its last one
	}
	else
	{
		if (s_replayDone != INVALID_HANDLE_VALUE)
			CloseHandle(s_replayDone);	// two in a row before the writer came round: the older one was flushed every few seconds
		s_replayDone = handle;
	}
	LeaveCriticalSection(&s_lock);
	if (s_wake != nullptr)
		SetEvent(s_wake);
}

void init(const char *userDataDir)
{
	if (s_lockReady || userDataDir == nullptr)
		return;
	InitializeCriticalSection(&s_lock);
	s_lockReady = true;

	std::string dir = userDataDir;
	while (!dir.empty() && (dir[dir.size() - 1] == '\\' || dir[dir.size() - 1] == '/'))
		dir.erase(dir.size() - 1);
	dir += "\\Logs";
	CreateDirectoryA(dir.c_str(), nullptr);
	removeOldLogs(dir);

	SYSTEMTIME t;
	GetLocalTime(&t);
	snprintf(s_path, sizeof(s_path), "%s\\run_%04u%02u%02u_%02u%02u%02u_pid%lu.txt", dir.c_str(), t.wYear, t.wMonth, t.wDay, t.wHour,
		t.wMinute, t.wSecond, GetCurrentProcessId());
	s_log = CreateFileA(s_path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (s_log == INVALID_HANDLE_VALUE)
		s_path[0] = '\0';

	s_wake = CreateEventA(nullptr, FALSE, FALSE, nullptr);
	s_thread = CreateThread(nullptr, 256 * 1024, writerThread, nullptr, 0, nullptr);

	event("run starts: version %s (%s), %s, pid %lu, %04u-%02u-%02u", GitShortSHA1, NMTEG_VERSION, GameChoice::isContra() ? "Contra" : "Zero Hour", GetCurrentProcessId(), t.wYear, t.wMonth, t.wDay);
}

void shutdown()
{
	if (!s_lockReady || s_thread == nullptr)
		return;
	InterlockedExchange(&s_stop, 1);
	SetEvent(s_wake);
	WaitForSingleObject(s_thread, 5000);
	CloseHandle(s_thread);
	s_thread = nullptr;
	EnterCriticalSection(&s_lock);
	if (s_replay != INVALID_HANDLE_VALUE)
	{
		CloseHandle(s_replay);
		s_replay = INVALID_HANDLE_VALUE;
	}
	if (s_log != INVALID_HANDLE_VALUE)
	{
		CloseHandle(s_log);
		s_log = INVALID_HANDLE_VALUE;
	}
	LeaveCriticalSection(&s_lock);
}

void event(const char *format, ...)
{
	if (!s_lockReady)
		return;
	char text[LINE_SIZE];
	va_list args;
	va_start(args, format);
	formatLine(text, sizeof(text), format, args);
	va_end(args);
	const LONG dropped = s_dropped;
	if (dropped != s_droppedReported)
	{
		char note[LINE_SIZE];
		snprintf(note, sizeof(note), "-- %ld lines did not fit into the queue of the writer\r\n", (long)(dropped - s_droppedReported));
		InterlockedExchange(&s_droppedReported, dropped);
		queueLine(note, false);
	}
	queueLine(text, true);
}

static void periodicLine(const char *format, ...)
{
	char text[LINE_SIZE];
	va_list args;
	va_start(args, format);
	formatLine(text, sizeof(text), format, args);
	va_end(args);
	queueLine(text, true);
}

void periodic(unsigned int frame, float framesPerSecond, float longestFrameMs, const char *network)
{
	if (!s_lockReady)
		return;
	setFrame(frame);
	const ULONGLONG now = GetTickCount64();
	if (now < s_nextPeriodic)
		return;
	s_nextPeriodic = now + PERIODIC_MS;
	if (s_logBytes > FILE_PERIODIC_LIMIT)
		return;

	PROCESS_MEMORY_COUNTERS_EX counters;
	counters.cb = sizeof(counters);
	unsigned long long priv = 0;
	if (K32GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&counters, sizeof(counters)))
		priv = counters.PrivateUsage >> 20;
	MEMORYSTATUSEX status;
	status.dwLength = sizeof(status);
	unsigned long long freeRam = 0, freeCommit = 0;
	if (GlobalMemoryStatusEx(&status))
	{
		freeRam = status.ullAvailPhys >> 20;
		freeCommit = status.ullAvailPageFile >> 20;
	}
	DWORD handles = 0;
	GetProcessHandleCount(GetCurrentProcess(), &handles);
	const DWORD gdi = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
	const DWORD user = GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS);
	periodicLine("every 10 s: private %llu MB, free RAM %llu MB, free commit %llu MB, handles %lu, GDI %lu, USER %lu, %.1f fps, longest frame %.0f ms,"
		" disk: %ld of %ld events flushed, %lld bytes in %ld flushes, replay %lld bytes in %ld flushes, %ld records, longest disk write %ld ms, longest wait of a line for the disk %ld ms%s%s",
		priv, freeRam, freeCommit, (unsigned long)handles, (unsigned long)gdi, (unsigned long)user, framesPerSecond, longestFrameMs,
		(long)s_eventsFlushed, (long)s_events, (long long)s_bytesFlushed, (long)s_flushes, (long long)s_replayBytes, (long)s_replayFlushes,
		(long)s_recordWrites, (long)s_longestDiskMs, (long)s_longestLineWaitMs, (network != nullptr && network[0] != '\0') ? "; " : "", network != nullptr ? network : "");
}

bool isPeriodicDue()
{
	return s_lockReady && GetTickCount64() >= s_nextPeriodic;
}

void setFrame(unsigned int frame)
{
	InterlockedExchange(&s_frame, (LONG)frame);
}

void setReplayFile(void *osHandle)
{
	if (!s_lockReady)
		return;
	HANDLE copy = INVALID_HANDLE_VALUE;
	if (osHandle != nullptr && osHandle != INVALID_HANDLE_VALUE)
		DuplicateHandle(GetCurrentProcess(), (HANDLE)osHandle, GetCurrentProcess(), &copy, 0, FALSE, DUPLICATE_SAME_ACCESS);
	EnterCriticalSection(&s_lock);
	HANDLE old = s_replay;
	s_replay = copy;
	s_nextReplayFlush = GetTickCount64() + REPLAY_FLUSH_MS;
	LeaveCriticalSection(&s_lock);
	if (old != INVALID_HANDLE_VALUE)
	{
		clearReplayFileHandle(old);
	}
}

void clearReplayFile()
{
	if (!s_lockReady)
		return;
	EnterCriticalSection(&s_lock);
	HANDLE old = s_replay;
	s_replay = INVALID_HANDLE_VALUE;
	LeaveCriticalSection(&s_lock);
	if (old != INVALID_HANDLE_VALUE)
		clearReplayFileHandle(old);
}

void writeRecordFile(const wchar_t *path, const char *text, unsigned int length)
{
	if (!s_lockReady || s_thread == nullptr)
	{
		writeRecordAtomic(path, text, length);
		return;
	}
	if (length > RECORD_SIZE)
		length = RECORD_SIZE;
	EnterCriticalSection(&s_lock);
	wcscpy_s(s_recordPath, path);
	memcpy(s_recordText, text, length);
	s_recordLength = length;
	s_recordPending = true;
	LeaveCriticalSection(&s_lock);
	SetEvent(s_wake);
}

static void queueSideFile(const wchar_t *path, const void *data, unsigned int length, bool isDelete)
{
	if (path == nullptr || wcslen(path) >= MAX_PATH || length > SIDE_SIZE)
		return;
	if (!s_lockReady || s_thread == nullptr)
	{
		if (isDelete)
			DeleteFileW(path);
		else
			writeRecordAtomic(path, (const char *)data, length);
		return;
	}
	EnterCriticalSection(&s_lock);
	wcscpy_s(s_sidePath, path);
	if (!isDelete)
		memcpy(s_sideData, data, length);
	s_sideLength = isDelete ? 0 : length;
	s_sideDelete = isDelete;
	s_sidePending = true;
	LeaveCriticalSection(&s_lock);
	SetEvent(s_wake);
}

void writeSideFile(const wchar_t *path, const void *data, unsigned int length)
{
	queueSideFile(path, data, length, false);
}

void deleteSideFile(const wchar_t *path)
{
	queueSideFile(path, nullptr, 0, true);
}

void writeRecordFileNow(const wchar_t *path, const char *text, unsigned int length)
{
	// A fatal error can come while the writer holds the lock; the record matters more than the order of the files.
	bool locked = false;
	if (s_lockReady)
	{
		for (int i = 0; i < 100; ++i)
		{
			locked = TryEnterCriticalSection(&s_lock) != FALSE;
			if (locked)
				break;
			Sleep(2);
		}
		if (locked)
			s_recordPending = false;	// this one is newer
	}
	if (!writeRecordAtomic(path, text, length))
	{
		// the last way: in place
		HANDLE file = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (file != INVALID_HANDLE_VALUE)
		{
			DWORD written = 0;
			WriteFile(file, text, length, &written, nullptr);
			SetEndOfFile(file);
			FlushFileBuffers(file);
			CloseHandle(file);
		}
	}
	if (locked)
		LeaveCriticalSection(&s_lock);
}

void setTestDelay(int milliseconds)
{
	s_testDelay = milliseconds;
}

const char *getPath()
{
	return s_path;
}

} // namespace MatchLog
