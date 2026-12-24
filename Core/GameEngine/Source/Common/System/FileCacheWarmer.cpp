// TheSuperHackers @feature Warm file cache, see FileCacheWarmer.h.
#include "PreRTS.h"
#include "Common/FileCacheWarmer.h"
#include "Common/FrameProfile.h"

#include <windows.h>
#include <atomic>
#include <cstdio>

namespace
{
	// Free memory that must remain after an archive is read. The pages read here are file cache: Windows counts them as
	// available and gives them back to any program that needs memory, so they cost the game nothing. But with less free
	// memory than this, Windows would have to drop the cache of other programs (or our own first archives) to keep them,
	// so reading would bring nothing and could slow other programs. 4 GB is the peak of the game itself (under 2 GB) plus
	// room for Windows and programs running beside the game. On a PC with 16 GB everything is read; with 8 GB mostly nothing.
	const unsigned long long RESERVE_BYTES = 4ull << 30;
	const DWORD CHUNK_BYTES = 1u << 20;

	struct Job
	{
		std::vector<std::string> paths;
	};

	HANDLE s_thread = nullptr;
	std::atomic<bool> s_stop(false);
	// results, written by the thread and read by the main thread for the -perfLog note
	std::atomic<unsigned long long> s_bytesRead(0);
	std::atomic<unsigned> s_filesRead(0);
	std::atomic<unsigned> s_filesSkipped(0);
	std::atomic<unsigned> s_errors(0);
	std::atomic<unsigned> s_doneMs(0);
	std::atomic<bool> s_done(false);

	unsigned long long availablePhysicalMemory()
	{
		MEMORYSTATUSEX status;
		status.dwLength = sizeof(status);
		return GlobalMemoryStatusEx(&status) ? status.ullAvailPhys : 0;
	}

	// Pages read by this thread are pages the game will read: normal memory priority like the game's own reads, instead
	// of the low priority that background mode sets, which Windows reuses first when other programs allocate memory.
	// Looked up at run time; without it the thread keeps the low priority.
	void setNormalMemoryPriority()
	{
		struct MemoryPriorityInformation { ULONG MemoryPriority; };
		typedef BOOL (WINAPI *SetThreadInformationFn)(HANDLE, int, LPVOID, DWORD);
		const int threadMemoryPriority = 0; // THREAD_INFORMATION_CLASS ThreadMemoryPriority
		const ULONG memoryPriorityNormal = 5;
		HMODULE kernel = GetModuleHandleA("kernel32.dll");
		SetThreadInformationFn setInfo = kernel != nullptr ? (SetThreadInformationFn)GetProcAddress(kernel, "SetThreadInformation") : nullptr;
		if (setInfo != nullptr)
		{
			MemoryPriorityInformation info = { memoryPriorityNormal };
			setInfo(GetCurrentThread(), threadMemoryPriority, &info, sizeof(info));
		}
	}

	DWORD WINAPI warmMain(void *param)
	{
		Job *job = (Job *)param;
		const ULONGLONG start = GetTickCount64();

		// lowest CPU priority, very low I/O priority
		SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_BEGIN);
		SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
		setNormalMemoryPriority();

		void *buffer = VirtualAlloc(nullptr, CHUNK_BYTES, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
		const unsigned long long availableAtStart = availablePhysicalMemory();
		unsigned long long budget = availableAtStart > RESERVE_BYTES ? availableAtStart - RESERVE_BYTES : 0;

		for (size_t i = 0; buffer != nullptr && i < job->paths.size() && !s_stop.load(); ++i)
		{
			HANDLE file = CreateFileA(job->paths[i].c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
				nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
			if (file == INVALID_HANDLE_VALUE)
			{
				++s_errors;
				continue;
			}
			LARGE_INTEGER size;
			const unsigned long long available = availablePhysicalMemory();
			if (!GetFileSizeEx(file, &size) || (unsigned long long)size.QuadPart > budget
				|| available < (unsigned long long)size.QuadPart + RESERVE_BYTES)
			{
				++s_filesSkipped;
				CloseHandle(file);
				continue;
			}
			budget -= (unsigned long long)size.QuadPart;

			bool ok = true;
			while (!s_stop.load())
			{
				DWORD got = 0;
				if (!ReadFile(file, buffer, CHUNK_BYTES, &got, nullptr))
				{
					ok = false;
					break;
				}
				if (got == 0)
					break;
				s_bytesRead += got;
			}
			CloseHandle(file);
			if (ok)
				++s_filesRead;
			else if (!s_stop.load())
				++s_errors;
		}

		if (buffer != nullptr)
			VirtualFree(buffer, 0, MEM_RELEASE);
		else
			++s_errors;
		delete job;
		s_doneMs = (unsigned)(GetTickCount64() - start);
		s_done = true;
		return 0;
	}

	// Sounds and speech first: they are read on the main thread at their first use and no preload covers them (a sound
	// of the Generals archive once took 1.4 s there). Then the HD textures, models and textures, which the preload on the
	// loading screen also reads. Zero Hour before Generals.
	int archiveRank(const std::string &path)
	{
		std::string name = path.substr(path.find_last_of("\\/") + 1);
		for (size_t i = 0; i < name.size(); ++i)
			name[i] = (char)tolower((unsigned char)name[i]);
		const bool zeroHour = name.find("zh") != std::string::npos;
		int rank;
		if (name.find("audio") != std::string::npos)
			rank = 0;
		else if (name.find("speech") != std::string::npos)
			rank = 1;
		else if (name.find("hd_textures") != std::string::npos)
			rank = 2;
		else if (name.find("w3d") != std::string::npos)
			rank = 3;
		else if (name.find("texture") != std::string::npos)
			rank = 4;
		else
			return -1; // INI, maps, terrain, windows and music are read at start, at map load or streamed
		return rank * 2 + (zeroHour ? 0 : 1);
	}
}

void FileCacheWarmer::start(const std::vector<std::string> &archivePaths)
{
	if (s_thread != nullptr)
		return;

	Job *job = new Job;
	for (int rank = 0; rank < 10; ++rank)
		for (size_t i = 0; i < archivePaths.size(); ++i)
			if (archiveRank(archivePaths[i]) == rank)
				job->paths.push_back(archivePaths[i]);

	if (job->paths.empty())
	{
		delete job;
		return;
	}

	char text[96];
	snprintf(text, sizeof(text), "warm start archives=%u available_mb=%llu", (unsigned)job->paths.size(), availablePhysicalMemory() >> 20);
	FrameProfile::note(text);

	s_stop = false;
	s_thread = CreateThread(nullptr, 64 * 1024, warmMain, job, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
	if (s_thread == nullptr)
		delete job;
}

void FileCacheWarmer::stop()
{
	if (s_thread == nullptr)
		return;
	s_stop = true;
	if (WaitForSingleObject(s_thread, 0) != WAIT_OBJECT_0)
	{
		// a read that waits for the drive is cancelled, the thread then sees the stop flag
		CancelSynchronousIo(s_thread);
		WaitForSingleObject(s_thread, 500);
	}

	char text[192];
	snprintf(text, sizeof(text), "warm %s done_ms=%u read_mb=%llu files=%u skipped=%u errors=%u",
		s_done.load() ? "finished" : "stopped", s_doneMs.load(), s_bytesRead.load() >> 20, s_filesRead.load(), s_filesSkipped.load(), s_errors.load());
	FrameProfile::note(text);

	CloseHandle(s_thread);
	s_thread = nullptr;
}
