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

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameClient/Supporters.h"
#include "GameClient/SupportersLogic.h"

#include "Common/GameChoice.h"
#include "Common/MatchLog.h"
#include "GameClient/UpdateCheck.h"

#include <wininet.h>

#pragma comment(lib, "wininet")

namespace Supporters
{
using namespace SupportersLogic;

namespace
{
	const char *const ADDRESS = "https://raw.githubusercontent.com/DarBaala/generals-nmteg/main/supporters.txt";
	const char *const FILE_NAME = "supporters.txt";
	const UnsignedInt WAIT_MS = 4000;				///< the card stays away so long, then it shows the list of this computer
	const UnsignedInt GIVE_UP_MS = 60000;		///< for the whole file, a server may also send it byte by byte

	enum State { STATE_NONE, STATE_WORKING, STATE_READ, STATE_FAILED };

	// Written by the worker before it sets s_state, read by the main thread after that.
	char s_text[MAX_FILE_SIZE + 1];
	DWORD s_length = 0;
	DWORD s_error = 0;
	volatile LONG s_state = STATE_NONE;

	Bool s_started = FALSE;
	Bool s_waiting = FALSE;					///< the list of this computer is not shown yet, the current one may come in a moment
	UnsignedInt s_startTime = 0;
	std::vector<UnicodeString> s_local;
	std::vector<UnicodeString> s_names;

	const char *getAddress()
	{
#if RTS_NETWORK_SIMULATION
		// test builds only: a server of the test on this computer
		static char testAddress[160] = "";
		if (testAddress[0] == 0)
			GetEnvironmentVariableA("NMTEG_SUPPORTERS_URL", testAddress, sizeof(testAddress));
		if (strncmp(testAddress, "http://127.0.0.1:", 17) == 0)
			return testAddress;
#endif
		return ADDRESS;
	}

	// ------------------------------------------------------------------------------------------------ worker thread
	// No game strings and no game memory here.

	struct InternetHandle
	{
		HINTERNET h;
		explicit InternetHandle(HINTERNET handle) : h(handle) {}
		~InternetHandle() { if (h != nullptr) InternetCloseHandle(h); }
	};

	Bool fail(DWORD error)
	{
		s_error = error;
		return FALSE;
	}

	Bool download()
	{
		const UnsignedInt begin = timeGetTime();
		InternetHandle session(InternetOpenA("NMTEG-ZH64", INTERNET_OPEN_TYPE_PRECONFIG, nullptr, nullptr, 0));
		if (session.h == nullptr)
			return fail(GetLastError());
		DWORD connectTime = 15000, dataTime = 30000;
		InternetSetOption(session.h, INTERNET_OPTION_CONNECT_TIMEOUT, &connectTime, sizeof(connectTime));
		InternetSetOption(session.h, INTERNET_OPTION_SEND_TIMEOUT, &dataTime, sizeof(dataTime));
		InternetSetOption(session.h, INTERNET_OPTION_RECEIVE_TIMEOUT, &dataTime, sizeof(dataTime));

		DWORD flags = INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_NO_COOKIES | INTERNET_FLAG_NO_UI | INTERNET_FLAG_NO_AUTH
			| INTERNET_FLAG_NO_AUTO_REDIRECT;
		if (strncmp(getAddress(), "https://", 8) == 0)
			flags |= INTERNET_FLAG_SECURE;
		InternetHandle file(InternetOpenUrlA(session.h, getAddress(), nullptr, 0, flags, 0));
		if (file.h == nullptr)
			return fail(GetLastError());
		DWORD status = 0, size = sizeof(status);
		if (!HttpQueryInfoA(file.h, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &status, &size, nullptr))
			return fail(GetLastError());
		if (status != 200)
			return fail(status);
		DWORD promised = 0;
		size = sizeof(promised);
		const Bool isPromised = HttpQueryInfoA(file.h, HTTP_QUERY_CONTENT_LENGTH | HTTP_QUERY_FLAG_NUMBER, &promised, &size, nullptr);

		DWORD length = 0;
		for (;;)
		{
			DWORD got = 0;
			if (!InternetReadFile(file.h, s_text + length, min((DWORD)4096, (DWORD)sizeof(s_text) - length), &got))
				return fail(GetLastError());
			if (got == 0)
				break;
			length += got;
			if (length > MAX_FILE_SIZE)
				return fail(ERROR_FILE_TOO_LARGE);
			if (timeGetTime() - begin > GIVE_UP_MS)
				return fail(ERROR_TIMEOUT);
		}
		if (isPromised && length != promised)
			return fail(ERROR_HANDLE_EOF);	// cut off
		s_length = length;
		return TRUE;
	}

	DWORD WINAPI workerMain(LPVOID)
	{
		InterlockedExchange(&s_state, download() ? STATE_READ : STATE_FAILED);
		return 0;
	}

	// ------------------------------------------------------------------------------------------------ main thread

	struct ListFile
	{
		ListFile() : written() {}
		std::vector<char> text;		///< empty: there is none
		FILETIME written;
	};

	void readFile(const char *path, ListFile &list)
	{
		HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (file == INVALID_HANDLE_VALUE)
			return;
		LARGE_INTEGER size;
		if (GetFileSizeEx(file, &size) && size.QuadPart > 0 && size.QuadPart <= MAX_FILE_SIZE)
		{
			list.text.resize((size_t)size.QuadPart);
			DWORD got = 0;
			if (!ReadFile(file, &list.text[0], (DWORD)list.text.size(), &got, nullptr) || got != list.text.size()
				|| !GetFileTime(file, nullptr, nullptr, &list.written))
				list.text.clear();
		}
		CloseHandle(file);
	}

	Bool getOwnPath(char (&path)[MAX_PATH])
	{
#if RTS_NETWORK_SIMULATION
		if (GetEnvironmentVariableA("NMTEG_SUPPORTERS_FILE", path, MAX_PATH) != 0)
			return TRUE;
#endif
		// beside the exe
		const DWORD length = GetModuleFileNameA(nullptr, path, MAX_PATH);
		if (length == 0 || length >= MAX_PATH)
			return FALSE;
		char *const slash = strrchr(path, '\\');
		if (slash == nullptr)
			return FALSE;
		slash[1] = 0;
		return strcat_s(path, FILE_NAME) == 0;
	}

	AsciiString getCopyPath()
	{
		AsciiString path = GameChoice::getCommonUserDataDir();
		path.concat(FILE_NAME);
		return path;
	}

	/// The last list from the network, as it came.
	void writeCopy()
	{
		const AsciiString path = getCopyPath();
		ListFile old;
		readFile(path.str(), old);
		if (old.text.size() == s_length && s_length != 0 && memcmp(&old.text[0], s_text, s_length) == 0)
			return;
		AsciiString part = path;
		part.concat(".new");
		HANDLE file = CreateFileA(part.str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (file == INVALID_HANDLE_VALUE)
			return;
		DWORD written = 0;
		const Bool ok = WriteFile(file, s_text, s_length, &written, nullptr) && written == s_length;
		CloseHandle(file);
		if (!ok || !MoveFileExA(part.str(), path.str(), MOVEFILE_REPLACE_EXISTING))
			DeleteFileA(part.str());
	}

	Bool parseNames(const char *text, size_t length, Int today, std::vector<UnicodeString> &names)
	{
		Names found;
		if (!parse(text, length, today, found))
			return FALSE;
		names.clear();
		for (size_t i = 0; i < found.size(); ++i)
			names.push_back(UnicodeString(found[i].c_str()));
		return TRUE;
	}

	Int getToday()
	{
		SYSTEMTIME now;
		GetLocalTime(&now);
		return now.wYear * 10000 + now.wMonth * 100 + now.wDay;
	}

	/** For players without internet: the newer one of the last list from the network and the one of this version. When the last
		* day of all of them is over, all are shown: otherwise a month without internet would leave nobody. */
	void readLocal()
	{
		ListFile copy, own;
		char path[MAX_PATH];
		if (getOwnPath(path))
			readFile(path, own);
		readFile(getCopyPath().str(), copy);
		const Bool copyFirst = CompareFileTime(&copy.written, &own.written) >= 0;
		const ListFile *const files[] = { copyFirst ? &copy : &own, copyFirst ? &own : &copy };
		for (const ListFile *file : files)
		{
			if (file->text.empty() || !parseNames(&file->text[0], file->text.size(), getToday(), s_local))
				continue;
			if (s_local.empty())
				parseNames(&file->text[0], file->text.size(), 0, s_local);
			return;
		}
	}
}

//-------------------------------------------------------------------------------------------------
void start()
{
	if (s_started)
		return;
	s_started = TRUE;
	readLocal();
	// Only installed copies ask, as for a newer version: no test copy and no build folder.
	if (UpdateCheck::canCheck() || getAddress() != ADDRESS)
	{
		s_startTime = timeGetTime();
		InterlockedExchange(&s_state, STATE_WORKING);
		HANDLE thread = CreateThread(nullptr, 0, workerMain, nullptr, 0, nullptr);
		if (thread != nullptr)
		{
			CloseHandle(thread);
			s_waiting = TRUE;
			return;
		}
		InterlockedExchange(&s_state, STATE_NONE);
	}
	s_names = s_local;
}

//-------------------------------------------------------------------------------------------------
Bool update()
{
	const LONG state = s_state;
	if (state == STATE_READ || state == STATE_FAILED)
	{
		InterlockedExchange(&s_state, STATE_NONE);
		std::vector<UnicodeString> names;
		const Bool isList = state == STATE_READ && parseNames(s_text, s_length, getToday(), names);
		if (isList)
			writeCopy();
		else if (s_waiting)
			names = s_local;
		else
			names = s_names;
		s_waiting = FALSE;
		MatchLog::event("supporters: %s, error %u, %d names", isList ? "current list" : state == STATE_READ ? "the answer is no list" : "no answer", s_error, (Int)names.size());
		const Bool changed = names != s_names;
		s_names.swap(names);
		return changed;
	}
	if (s_waiting && timeGetTime() - s_startTime > WAIT_MS)
	{
		s_waiting = FALSE;
		s_names = s_local;
		return !s_names.empty();
	}
	return FALSE;
}

//-------------------------------------------------------------------------------------------------
const std::vector<UnicodeString> &getNames()
{
	return s_names;
}
}
