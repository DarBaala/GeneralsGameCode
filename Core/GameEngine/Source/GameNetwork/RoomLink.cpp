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

// TheSuperHackers @feature DarBaala 26/12/2026 The link to the helper program of the rooms, see RoomLink.h.

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameClient/MenuText.h"
#include "GameNetwork/RoomLink.h"
#include "GameNetwork/udp.h"
#include "Common/GameChoice.h"
#include "Common/GlobalData.h"
#include "Common/MatchLog.h"
#include "Common/NmtegVersion.h"
#include "GameClient/UpdateCheck.h"
#include "Common/FrameShots.h"
#include "GameNetwork/NetworkInterface.h"

#include <vector>

namespace RoomLink
{
namespace
{
	const UnsignedInt ROOM_NET = 0x0A4D0000;					// 10.77.0.0
	const UnsignedInt READY_TIMEOUT = 20 * 1000;			// the helper says ready (no network needed for that)
	const UnsignedInt REQUEST_TIMEOUT = 60 * 1000;				// create or join: the helper answers itself before, this is the last guard
	const UnsignedInt STOP_WAIT = 1500;								// stop: the helper may take this long to leave the room
	const UnsignedInt OWNER_LINK_HINT = 40 * 1000;		// a guest without a link to the owner is told what to try after this
	const Int MAX_LINE = 512;
	const Int BUFFER_SIZE = 64 * 1024;
	const Int MAX_SOCKETS = 8;

	struct Lock
	{
		CRITICAL_SECTION cs;
		Lock() { InitializeCriticalSection(&cs); }
		~Lock() { DeleteCriticalSection(&cs); }
	};
	struct Hold
	{
		CRITICAL_SECTION *m_cs;
		explicit Hold(Lock &lock) : m_cs(&lock.cs) { EnterCriticalSection(m_cs); }
		~Hold() { LeaveCriticalSection(m_cs); }
	};

	/// A byte queue between a pipe thread and the main thread.
	struct Pipe
	{
		Lock lock;
		char data[BUFFER_SIZE];
		Int length;
		Bool closed;		///< the pipe ended (helper gone) or the writer was told to end
	};

	AsciiString s_helperCommand;
	AsciiString s_helperConfig;

	State s_state = STATE_OFF;
	UnicodeString s_error;
	UnsignedInt s_stateTime = 0;
	UnsignedInt s_changes = 0;
	AsciiString s_code;
	Int s_myNumber = 0;
	Int s_ownerNumber = 0;
	PeerState s_peers[MAX_NUMBER + 1];
	UnsignedInt s_joins[MAX_NUMBER + 1];
	Bool s_meshKnown = FALSE;				///< the helper sends mesh lines
	Bool s_meshOk = FALSE;
	enum { MAX_PAIRS = MAX_NUMBER * (MAX_NUMBER - 1) / 2 };
	Int s_meshPairs[MAX_PAIRS][2];		///< the pairs without a link, from the last "mesh wait"
	Int s_meshPairCount = 0;
	UnsignedInt s_meshWaitSince = 0;	///< when the mesh stopped being ready, 0 while it is ready
	AsciiString s_pendingRequest;		///< create / join asked before ready
	Bool s_wsaStarted = FALSE;
	Bool s_locked = FALSE;						///< the helper was told that a match runs
	UnsignedInt s_matchCount = 0;
	Bool s_lastMatchRuns = FALSE;
	Bool s_open = FALSE;							///< the room is an open one
	AsciiString s_info;								///< what the helper was told about it, empty until the game of the room is there
	std::vector<OpenRoom> s_list;
	std::vector<OpenRoom> s_nextList;	///< filled line by line
	ListState s_listState = LIST_NONE;
	UnsignedInt s_listChange = 0;
	// The helper died or the room was closed while a match runs: the helper is started again and the room entered again, so
	// that the match goes on (the others see a lost player meanwhile, as on a LAN). The sockets of the match stay open.
	AsciiString s_recoverCode;
	UnsignedInt s_recoverNext = 0;
	UnsignedInt s_recoverUntil = 0;
	const UnsignedInt RECOVER_PAUSE = 5 * 1000;
	const UnsignedInt RECOVER_TIME = 6 * 60 * 1000;	// a little more than the 5 minutes the army of a lost player waits

	HANDLE s_process = nullptr;
	HANDLE s_job = nullptr;
	HANDLE s_toHelper = nullptr;		///< our end of its standard input
	HANDLE s_fromHelper = nullptr;		///< our end of its standard output
	HANDLE s_readerThread = nullptr;
	HANDLE s_writerThread = nullptr;
	HANDLE s_writerEvent = nullptr;
	Pipe s_in;
	Pipe s_out;
	/// Grows with every helper started. A pipe thread of an earlier helper that ends late (stuck in a read or write) no longer
	/// touches the queues of the next one.
	volatile LONG s_generation = 0;

	/// What a pipe thread owns: its pipe handle (and for the writer its event), closed by the thread itself when it ends.
	struct PipeThread
	{
		LONG generation;
		HANDLE pipe;
		HANDLE event;
	};
	char s_lineBuffer[MAX_LINE + 1];
	Int s_lineLength = 0;

	// the sockets; s_sockets[0] is the parking socket of the link itself, the last one is the newest and receives
	Lock s_socketLock;
	SOCKET s_parking = INVALID_SOCKET;
	SOCKET s_sockets[MAX_SOCKETS];
	UnsignedShort s_socketPorts[MAX_SOCKETS];
	Int s_socketCount = 0;
	volatile UnsignedShort s_helperPort = 0;
	UnsignedShort s_announcedPort = 0;

	void changed()
	{
		++s_changes;
	}

	void endList(ListState state)
	{
		s_listState = state;
		s_nextList.clear();
		++s_listChange;
	}

	void setState(State state)
	{
		if (s_state != state)
		{
			s_state = state;
			s_stateTime = timeGetTime();
			changed();
		}
	}

	const WideChar *errorText(const char *word)
	{
		if (strcmp(word, "login") == 0)
			return MenuText::get(MenuText::ROOM_ERROR_LOGIN);
		if (strcmp(word, "notfound") == 0)
			return MenuText::get(MenuText::ROOM_ERROR_NOT_FOUND);
		if (strcmp(word, "full") == 0)
			return MenuText::get(MenuText::ROOM_ERROR_FULL);
		if (strcmp(word, "locked") == 0)
			return MenuText::get(MenuText::ROOM_ERROR_LOCKED);
		if (strcmp(word, "network") == 0)
			return MenuText::get(MenuText::ROOM_ERROR_NETWORK);
		if (strcmp(word, "removed") == 0)
			return MenuText::get(MenuText::OPEN_ROOM_REMOVED);
		return MenuText::get(MenuText::ROOM_ERROR_INTERNAL);
	}

	// ------------------------------------------------------------------------------------------------ pipe threads

	DWORD WINAPI readerMain(LPVOID param)
	{
		PipeThread *me = (PipeThread *)param;
		char buffer[4096];
		for (;;)
		{
			DWORD got = 0;
			if (!ReadFile(me->pipe, buffer, sizeof(buffer), &got, nullptr) || got == 0)
				break;
			Hold hold(s_in.lock);
			if (me->generation != s_generation)
				break;
			const Int room = BUFFER_SIZE - s_in.length;
			const Int take = min((Int)got, room);	// a helper that floods us loses lines, never the game its memory
			memcpy(s_in.data + s_in.length, buffer, take);
			s_in.length += take;
		}
		{
			Hold hold(s_in.lock);
			if (me->generation == s_generation)
				s_in.closed = TRUE;
		}
		CloseHandle(me->pipe);
		delete me;
		return 0;
	}

	DWORD WINAPI writerMain(LPVOID param)
	{
		PipeThread *me = (PipeThread *)param;
		char buffer[BUFFER_SIZE];
		for (;;)
		{
			WaitForSingleObject(me->event, 500);
			Int length = 0;
			Bool closing = FALSE;
			{
				Hold hold(s_out.lock);
				if (me->generation != s_generation)
					break;
				length = s_out.length;
				memcpy(buffer, s_out.data, length);
				s_out.length = 0;
				closing = s_out.closed;
			}
			Int done = 0;
			while (done < length)
			{
				DWORD wrote = 0;
				if (!WriteFile(me->pipe, buffer + done, length - done, &wrote, nullptr) || wrote == 0)
				{
					closing = TRUE;
					break;
				}
				done += (Int)wrote;
			}
			if (closing)
				break;
		}
		// its standard input closes: the helper ends
		CloseHandle(me->pipe);
		CloseHandle(me->event);
		delete me;
		return 0;
	}

	void sendLine(const char *format, ...)
	{
		if (s_writerThread == nullptr)
			return;
		char line[MAX_LINE];
		va_list args;
		va_start(args, format);
		const int length = _vsnprintf_s(line, sizeof(line) - 1, _TRUNCATE, format, args);
		va_end(args);
		if (length < 0)
			return;
		{
			Hold hold(s_out.lock);
			if (s_out.closed || s_out.length + length + 1 > BUFFER_SIZE)
				return;
			memcpy(s_out.data + s_out.length, line, length);
			s_out.data[s_out.length + length] = '\n';
			s_out.length += length + 1;
		}
		SetEvent(s_writerEvent);
	}

	// ------------------------------------------------------------------------------------------------ sockets

	void announcePort()
	{
		UnsignedShort port = 0;
		{
			Hold hold(s_socketLock);
			if (s_socketCount > 0)
				port = s_socketPorts[s_socketCount - 1];
		}
		if (port != 0 && port != s_announcedPort && s_announcedPort != 0)
			sendLine("myport %u", (unsigned)port);
		if (port != 0)
			s_announcedPort = port;
	}

	SOCKET openParking(UnsignedShort *port)
	{
		SOCKET fd = socket(AF_INET, SOCK_DGRAM, 0);
		if (fd == INVALID_SOCKET)
			return INVALID_SOCKET;
		sockaddr_in addr;
		memset(&addr, 0, sizeof(addr));
		addr.sin_family = AF_INET;
		addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		addr.sin_port = 0;
		int length = sizeof(addr);
		unsigned long nonBlocking = 1;
		if (bind(fd, (sockaddr *)&addr, sizeof(addr)) != 0 || getsockname(fd, (sockaddr *)&addr, &length) != 0
				|| ioctlsocket(fd, FIONBIO, &nonBlocking) != 0)
		{
			closesocket(fd);
			return INVALID_SOCKET;
		}
		*port = ntohs(addr.sin_port);
		return fd;
	}

	// ------------------------------------------------------------------------------------------------ process

	void closeHandle(HANDLE &handle)
	{
		if (handle != nullptr)
		{
			CloseHandle(handle);
			handle = nullptr;
		}
	}

	/// Ends the helper and everything around it. With wait, the helper gets a moment to leave the room.
	void shutdownHelper(Bool wait)
	{
		if (s_writerThread != nullptr)
		{
			{
				Hold hold(s_out.lock);
				s_out.closed = TRUE;
			}
			SetEvent(s_writerEvent);
			// the writer may be stuck in a write to a hung helper: then the process is killed below, which frees it
		}
		if (s_process != nullptr)
		{
			if (WaitForSingleObject(s_process, wait ? STOP_WAIT : 0) != WAIT_OBJECT_0)
				TerminateProcess(s_process, 1);
			WaitForSingleObject(s_process, 1000);
		}
		if (s_job != nullptr)
			TerminateJobObject(s_job, 1);	// what is left of it, including children of the helper
		closeHandle(s_job);
		// The pipe threads own their pipe handles and close them when they end. A thread still stuck after its pipe broke is
		// asked to stop its blocking call and then left alone (never TerminateThread: it might hold a queue lock); the next
		// generation keeps it away from the queues of the next helper.
		HANDLE threads[] = { s_writerThread, s_readerThread };
		for (HANDLE thread : threads)
		{
			if (thread == nullptr)
				continue;
			if (WaitForSingleObject(thread, 1000) != WAIT_OBJECT_0)
			{
				CancelSynchronousIo(thread);
				WaitForSingleObject(thread, 500);
			}
			CloseHandle(thread);
		}
		InterlockedIncrement(&s_generation);
		s_writerThread = nullptr;
		s_readerThread = nullptr;
		s_toHelper = nullptr;
		s_fromHelper = nullptr;
		s_writerEvent = nullptr;
		closeHandle(s_process);
		s_helperPort = 0;
	}

	void startRecovery(const AsciiString &code)
	{
		if (code.isEmpty() || TheNetwork == nullptr)
			return;
		if (s_recoverCode.isEmpty())
		{
			s_recoverUntil = timeGetTime() + RECOVER_TIME;
			MatchLog::event("rooms: the room is lost during the match, entering it again");
		}
		s_recoverCode = code;
		s_recoverNext = timeGetTime() + 2000;
	}

	void fail(const WideChar *text)
	{
		MatchLog::event("rooms: %ls", text);
		startRecovery(s_state == STATE_IN_ROOM ? s_code : s_recoverCode);
		shutdownHelper(FALSE);
		s_error = text;
		s_myNumber = 0;
		s_ownerNumber = 0;
		s_code.clear();
		s_open = FALSE;
		s_info.clear();
		s_list.clear();
		endList(LIST_NONE);
		setState(STATE_FAILED);
	}

	void resetRoom()
	{
		s_locked = FALSE;
		s_code.clear();
		s_myNumber = 0;
		s_ownerNumber = 0;
		for (Int i = 0; i <= MAX_NUMBER; ++i)
			s_peers[i] = PEER_NONE;
		s_meshKnown = FALSE;
		s_meshOk = FALSE;
		s_meshPairCount = 0;
		s_meshWaitSince = 0;
		s_open = FALSE;
		s_info.clear();
		changed();
	}

	/// A line about the open rooms: words with tabs between them.
	void handleListLine(char *line)
	{
		const char *words[12];
		Int count = 0;
		for (char *p = line; p != nullptr && count < ARRAY_SIZE(words); )
		{
			words[count++] = p;
			p = strchr(p, '\t');
			if (p != nullptr)
				*p++ = 0;
		}
		if (count >= 2 && strcmp(words[1], "end") == 0)
		{
			s_list.swap(s_nextList);
			endList(LIST_DONE);
		}
		else if (count >= 2 && strcmp(words[1], "error") == 0)
		{
			s_list.clear();
			endList(LIST_FAILED);
		}
		else if (count == 12 && strcmp(words[1], "room") == 0 && s_nextList.size() < MAX_OPEN_ROOMS)
		{
			OpenRoom room;
			room.code = words[2];
			const Int kind = atoi(words[3]);
			room.kind = kind == 0 ? ROOM_CAN_JOIN : kind == 1 ? ROOM_OTHER_GAME : ROOM_OTHER_VERSION;
			room.players = clamp(0, atoi(words[5]), (Int)MAX_NUMBER);
			room.places = clamp(1, atoi(words[6]), (Int)MAX_NUMBER);
			room.isContra = atoi(words[7]) == 2;
			room.mapCRC = strtoul(words[8], nullptr, 16);
			UnicodeString *const texts[] = { &room.map, &room.owner, &room.title };
			for (Int i = 0; i < ARRAY_SIZE(texts); ++i)
			{
				if (strcmp(words[9 + i], "-") != 0)
					texts[i]->translate(AsciiString(words[9 + i]));
			}
			s_nextList.push_back(room);
		}
	}

	Int parseNumber(const char *text)
	{
		const Int n = atoi(text);
		return (n >= 1 && n <= MAX_NUMBER) ? n : 0;
	}

	void handleLine(char *line)
	{
		// something for the log only: the type of the router, why a link is missing
		if (strncmp(line, "note ", 5) == 0)
		{
			MatchLog::event("rooms: %s", line + 5);
			return;
		}
		if (strncmp(line, "list\t", 5) == 0)
		{
			handleListLine(line);
			return;
		}
		char *words[4] = { nullptr, nullptr, nullptr, nullptr };
		Int count = 0;
		char *p = line;
		while (*p != 0 && count < 4)
		{
			while (*p == ' ')
				++p;
			if (*p == 0)
				break;
			words[count++] = p;
			if (count == 4)
				break;	// the rest of the line stays together (texts)
			while (*p != 0 && *p != ' ')
				++p;
			if (*p != 0)
				*p++ = 0;
		}
		if (count == 0)
			return;
		const char *word = words[0];

		if (strcmp(word, "ready") == 0 && count >= 2)
		{
			const Int port = atoi(words[1]);
			if (port <= 0 || port > 65535)
				return;
			s_helperPort = (UnsignedShort)port;
			MatchLog::event("rooms: the helper is ready");
			if (s_state == STATE_STARTING)
			{
				setState(STATE_READY);
				if (s_pendingRequest.isNotEmpty())
				{
					sendLine("%s", s_pendingRequest.str());
					s_pendingRequest.clear();
					setState(STATE_WAITING);
				}
			}
		}
		else if (strcmp(word, "room") == 0 && count >= 4)
		{
			const Int me = parseNumber(words[2]);
			const Int owner = parseNumber(words[3]);
			if (me == 0 || owner == 0 || strlen(words[1]) > 32)
				return;
			s_code = words[1];
			s_myNumber = me;
			s_ownerNumber = owner;
			s_error.clear();
			if (s_recoverCode.isNotEmpty())
			{
				MatchLog::event("rooms: back in the room of the match");
				s_recoverCode.clear();
			}
			// TheSuperHackers @bugfix DarBaala 01/01/2027 Who comes into a room that is already its own (the last other player left at that moment)
			// takes over the lock of the old owner as well. Counted as locked here, update() opens it; in a match it is locked again.
			s_locked = me == owner && TheNetwork == nullptr;
			MatchLog::event("rooms: in a room as number %d, owner %d", me, owner);
			setState(STATE_IN_ROOM);
			changed();
		}
		else if (strcmp(word, "kind") == 0 && count >= 2)
		{
			s_open = strcmp(words[1], "open") == 0;
			MatchLog::event("rooms: the room is %s", s_open ? "open" : "closed");
		}
		else if (strcmp(word, "peer") == 0 && count >= 3)
		{
			const Int n = parseNumber(words[1]);
			if (n == 0)
				return;
			PeerState state = s_peers[n];
			if (strcmp(words[2], "joined") == 0)
			{
				state = PEER_JOINED;
				++s_joins[n];
			}
			else if (strcmp(words[2], "connected") == 0)
				state = (count >= 4 && strncmp(words[3], "relay", 5) == 0) ? PEER_RELAY : PEER_DIRECT;
			else if (strcmp(words[2], "interrupted") == 0 && state != PEER_LEFT)	// in a match the link of a player who left ends later
				state = PEER_INTERRUPTED;
			else if (strcmp(words[2], "left") == 0)
				state = PEER_LEFT;
			if (state != s_peers[n])
			{
				MatchLog::event("rooms: player %d %s %s", n, words[2], count >= 4 ? words[3] : "");
				s_peers[n] = state;
				changed();
			}
		}
		else if (strcmp(word, "mesh") == 0 && count >= 2)
		{
			// mesh ok | mesh wait A-B C-D ...: the pairs of room numbers that are not linked both ways yet
			Int pairs[MAX_PAIRS][2];
			Int pairCount = 0;
			const Bool ok = strcmp(words[1], "ok") == 0;
			// words[3] holds the whole rest of the line: every pair is read, not only the first two
			for (Int i = 2; !ok && i < count; ++i)
			{
				const char *q = words[i];
				while (*q != 0 && pairCount < MAX_PAIRS)
				{
					while (*q == ' ')
						++q;
					Int a = 0, b = 0;
					if (*q != 0 && sscanf(q, "%d-%d", &a, &b) == 2 && a >= 1 && a <= MAX_NUMBER && b >= 1 && b <= MAX_NUMBER && a != b)
					{
						pairs[pairCount][0] = a;
						pairs[pairCount][1] = b;
						++pairCount;
					}
					while (*q != 0 && *q != ' ')
						++q;
				}
			}
			const Bool same = s_meshKnown && ok == s_meshOk && pairCount == s_meshPairCount
				&& memcmp(pairs, s_meshPairs, sizeof(pairs[0]) * pairCount) == 0;
			if (!same)
			{
				char names[200] = "";
				for (Int i = 0, used = 0; i < pairCount && used < (Int)sizeof(names) - 8; ++i)
					used += snprintf(names + used, sizeof(names) - used, "%s%d-%d", i == 0 ? ": " : ", ", pairs[i][0], pairs[i][1]);
				MatchLog::event("rooms: mesh %s, %d pairs without a link%s", ok ? "ok" : "wait", pairCount, names);
				s_meshKnown = TRUE;
				s_meshOk = ok;
				s_meshPairCount = pairCount;
				memcpy(s_meshPairs, pairs, sizeof(pairs[0]) * pairCount);
				changed();
			}
		}
		else if (strcmp(word, "owner") == 0 && count >= 2)
		{
			const Int n = parseNumber(words[1]);
			if (n != 0 && n != s_ownerNumber)
			{
				MatchLog::event("rooms: the owner is now %d", n);
				s_ownerNumber = n;
				// TheSuperHackers @bugfix DarBaala 29/12/2026 The old owner may have left the room locked, for example at the results of a match.
				// Counted as locked here, update() unlocks it for the game of this player.
				if (n == s_myNumber)
					s_locked = TRUE;
				changed();
			}
		}
		else if (strcmp(word, "closed") == 0)
		{
			MatchLog::event("rooms: the room was closed (%s)", count >= 2 ? words[1] : "");
			// the answer to our own "leave" (the player pressed Back): nothing was lost, so no message
			if (s_state != STATE_IN_ROOM && s_state != STATE_WAITING && s_recoverCode.isEmpty())
				return;
			startRecovery(s_state == STATE_IN_ROOM ? s_code : s_recoverCode);
			const Bool removed = s_open && count >= 2 && strcmp(words[1], "kicked") == 0;
			resetRoom();
			s_error = MenuText::get(removed ? MenuText::OPEN_ROOM_REMOVED : MenuText::ROOM_CLOSED);
			if (s_state == STATE_IN_ROOM || s_state == STATE_WAITING)
				setState(STATE_READY);
		}
		else if (strcmp(word, "error") == 0 && count >= 2)
		{
			MatchLog::event("rooms: error %s", words[1]);
			if (s_recoverCode.isEmpty())
			{
				// TheSuperHackers @feature DarBaala 27/12/2026 the helper adds the version of the room
				if (strcmp(words[1], "version") == 0)
					UpdateCheck::showMismatch(count >= 3 ? words[2] : "");
				else
					s_error = errorText(words[1]);
			}
			changed();
			if (s_state == STATE_WAITING)
				setState(STATE_READY);
			else if (s_state == STATE_STARTING && strcmp(words[1], "login") == 0)
				fail(s_error.str());
		}
	}

	void takeLines()
	{
		char data[BUFFER_SIZE];
		Int length = 0;
		{
			Hold hold(s_in.lock);
			length = s_in.length;
			memcpy(data, s_in.data, length);
			s_in.length = 0;
		}
		for (Int i = 0; i < length; ++i)
		{
			const char c = data[i];
			if (c == '\n')
			{
				if (s_lineLength > 0 && s_lineBuffer[s_lineLength - 1] == '\r')
					--s_lineLength;
				s_lineBuffer[s_lineLength] = 0;
				s_lineLength = 0;
				handleLine(s_lineBuffer);
				if (s_state == STATE_FAILED || s_state == STATE_OFF)
					return;
			}
			else if (s_lineLength < MAX_LINE)
			{
				s_lineBuffer[s_lineLength++] = c;
			}
		}
	}

	Bool buildCommand(wchar_t *command, size_t size, Bool *missing)
	{
		*missing = FALSE;
		wchar_t config[MAX_PATH * 2] = L"";
		if (s_helperConfig.isNotEmpty())
		{
			wchar_t path[MAX_PATH];
			if (MultiByteToWideChar(CP_ACP, 0, s_helperConfig.str(), -1, path, MAX_PATH) == 0)
				return FALSE;
			swprintf_s(config, ARRAY_SIZE(config), L" --config \"%s\"", path);
		}
		// test copies only: the helper may then take more switches from NMTEGROOMS_ARGS (never for a normal player)
		if (FrameShots::getLanTestSlot() >= 0)
			wcscat_s(config, ARRAY_SIZE(config), L" --allow-env-args");
		if (s_helperCommand.isNotEmpty())
		{
			wchar_t given[1024];
			if (MultiByteToWideChar(CP_ACP, 0, s_helperCommand.str(), -1, given, ARRAY_SIZE(given)) == 0)
				return FALSE;
			return swprintf_s(command, size, L"%s%s", given, config) > 0;
		}
		wchar_t exe[MAX_PATH];
		const DWORD length = GetModuleFileNameW(nullptr, exe, MAX_PATH);
		if (length == 0 || length >= MAX_PATH)
			return FALSE;
		wchar_t *slash = wcsrchr(exe, L'\\');
		if (slash == nullptr)
			return FALSE;
		slash[1] = 0;
		wchar_t helper[MAX_PATH];
		if (swprintf_s(helper, MAX_PATH, L"%sNMTEGRooms.exe", exe) <= 0)
			return FALSE;
		if (GetFileAttributesW(helper) == INVALID_FILE_ATTRIBUTES)
		{
			*missing = TRUE;
			return FALSE;
		}
		return swprintf_s(command, size, L"\"%s\"%s", helper, config) > 0;
	}

	Bool startProcess(Bool *missing)
	{
		wchar_t command[2048];
		if (!buildCommand(command, ARRAY_SIZE(command), missing))
			return FALSE;

		SECURITY_ATTRIBUTES inherit = { sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE };
		HANDLE childIn = nullptr;
		HANDLE childOut = nullptr;
		if (!CreatePipe(&childIn, &s_toHelper, &inherit, BUFFER_SIZE))
			return FALSE;
		if (!CreatePipe(&s_fromHelper, &childOut, &inherit, BUFFER_SIZE))
		{
			CloseHandle(childIn);
			return FALSE;
		}
		SetHandleInformation(s_toHelper, HANDLE_FLAG_INHERIT, 0);
		SetHandleInformation(s_fromHelper, HANDLE_FLAG_INHERIT, 0);
		HANDLE childErr = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit, OPEN_EXISTING, 0, nullptr);

		STARTUPINFOW si;
		memset(&si, 0, sizeof(si));
		si.cb = sizeof(si);
		si.dwFlags = STARTF_USESTDHANDLES | STARTF_FORCEOFFFEEDBACK | STARTF_USESHOWWINDOW;
		si.wShowWindow = SW_HIDE;
		si.hStdInput = childIn;
		si.hStdOutput = childOut;
		si.hStdError = (childErr != INVALID_HANDLE_VALUE) ? childErr : childOut;
		PROCESS_INFORMATION pi;
		memset(&pi, 0, sizeof(pi));
		const BOOL started = CreateProcessW(nullptr, command, nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED,
			nullptr, nullptr, &si, &pi);
		CloseHandle(childIn);
		CloseHandle(childOut);
		if (childErr != INVALID_HANDLE_VALUE)
			CloseHandle(childErr);
		if (!started)
		{
			closeHandle(s_toHelper);
			closeHandle(s_fromHelper);
			*missing = GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND;
			return FALSE;
		}
		// TheSuperHackers @bugfix DarBaala 01/01/2027 The helper ends by itself when its pipe to the game breaks, and leaves the room before.
		// It was killed together with a crashed or killed game (KILL_ON_JOB_CLOSE), so the others kept a silent player for up to 13 seconds.
		s_job = CreateJobObjectW(nullptr, nullptr);
		if (s_job != nullptr && !AssignProcessToJobObject(s_job, pi.hProcess))
			closeHandle(s_job);
		ResumeThread(pi.hThread);
		CloseHandle(pi.hThread);
		s_process = pi.hProcess;

		{
			Hold holdIn(s_in.lock);
			Hold holdOut(s_out.lock);
			s_in.length = 0;
			s_in.closed = FALSE;
			s_out.length = 0;
			s_out.closed = FALSE;
		}
		s_lineLength = 0;
		s_writerEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
		PipeThread *reader = new PipeThread{ s_generation, s_fromHelper, nullptr };
		PipeThread *writer = new PipeThread{ s_generation, s_toHelper, s_writerEvent };
		s_readerThread = CreateThread(nullptr, 0, readerMain, reader, 0, nullptr);
		if (s_readerThread == nullptr)
		{
			CloseHandle(s_fromHelper);
			delete reader;
		}
		s_writerThread = (s_writerEvent != nullptr) ? CreateThread(nullptr, 0, writerMain, writer, 0, nullptr) : nullptr;
		if (s_writerThread == nullptr)
		{
			CloseHandle(s_toHelper);
			closeHandle(s_writerEvent);
			delete writer;
		}
		if (s_readerThread == nullptr || s_writerThread == nullptr)
		{
			shutdownHelper(FALSE);
			return FALSE;
		}
		return TRUE;
	}

	void closeAllSockets()
	{
		Hold hold(s_socketLock);
		if (s_parking != INVALID_SOCKET)
			closesocket(s_parking);
		s_parking = INVALID_SOCKET;
		s_socketCount = 0;
		s_announcedPort = 0;
	}
}

void setHelperCommand(const char *commandLine)
{
	s_helperCommand = commandLine;
}

void setHelperConfig(const char *path)
{
	s_helperConfig = path;
}

Bool start()
{
	if (s_state != STATE_OFF && s_state != STATE_FAILED)
		return TRUE;
	shutdownHelper(FALSE);
	s_error.clear();
	resetRoom();

	if (!s_wsaStarted)
	{
		WSADATA data;
		if (WSAStartup(MAKEWORD(2, 2), &data) != 0)
		{
			fail(MenuText::get(MenuText::ROOM_ERROR_WINDOWS));
			return FALSE;
		}
		s_wsaStarted = TRUE;
	}
	UnsignedShort parkingPort = 0;
	const SOCKET parking = (s_parking != INVALID_SOCKET) ? s_parking : openParking(&parkingPort);
	if (parking == INVALID_SOCKET)
	{
		fail(MenuText::get(MenuText::ROOM_ERROR_WINDOWS));
		return FALSE;
	}
	UnsignedShort gamePort = 0;
	{
		Hold hold(s_socketLock);
		if (s_parking == INVALID_SOCKET)
		{
			s_parking = parking;
			s_sockets[0] = parking;
			s_socketPorts[0] = parkingPort;
			s_socketCount = 1;
		}
		// a helper started again during a match: the newest socket of the match receives
		gamePort = s_socketPorts[s_socketCount - 1];
	}
	s_announcedPort = gamePort;

	Bool missing = FALSE;
	if (!startProcess(&missing))
	{
		if (s_recoverCode.isEmpty())
			closeAllSockets();
		fail(missing ? MenuText::get(MenuText::ROOM_ERROR_NO_PROGRAM)
			: MenuText::get(MenuText::ROOM_ERROR_START));
		return FALSE;
	}
	MatchLog::event("rooms: the helper was started");
	setState(STATE_STARTING);
	sendLine("hello 1 %u %08X%08X %s", (unsigned)gamePort, TheGlobalData->m_exeCRC, TheGlobalData->m_iniCRC, GameChoice::getWireVersion());
	return TRUE;
}

void stop()
{
	if (s_state == STATE_OFF)
		return;
	const Bool running = s_process != nullptr;
	if (running && s_state == STATE_IN_ROOM)
		sendLine("leave");
	if (running)
		sendLine("quit");
	shutdownHelper(running);
	closeAllSockets();
	resetRoom();
	s_list.clear();
	endList(LIST_NONE);
	s_pendingRequest.clear();
	s_recoverCode.clear();
	if (s_wsaStarted)
	{
		WSACleanup();
		s_wsaStarted = FALSE;
	}
	if (running)
		MatchLog::event("rooms: the helper was ended");
	setState(STATE_OFF);
}

void update()
{
	const UnsignedInt now = timeGetTime();
	const Bool matchRuns = TheNetwork != nullptr;
	if (matchRuns && !s_lastMatchRuns)
		++s_matchCount;
	s_lastMatchRuns = matchRuns;
	getMeshWaitTime();	// keeps the start of a wait for the mesh
	if (s_recoverCode.isNotEmpty() && (!matchRuns || (Int)(now - s_recoverUntil) > 0))
	{
		MatchLog::event("rooms: the room of the match was not entered again");
		s_recoverCode.clear();
	}
	if (s_state == STATE_FAILED && s_recoverCode.isNotEmpty() && (Int)(now - s_recoverNext) >= 0)
	{
		s_recoverNext = now + RECOVER_PAUSE;
		const AsciiString code = s_recoverCode;
		if (start())
		{
			s_pendingRequest.format("join %s", code.str());
			s_recoverCode = code;
		}
	}
	if (s_state == STATE_OFF || s_state == STATE_FAILED)
		return;
	takeLines();
	if (s_state == STATE_OFF || s_state == STATE_FAILED)
		return;

	Bool ended = FALSE;
	{
		Hold hold(s_in.lock);
		ended = s_in.closed && s_in.length == 0;
	}
	if (ended || (s_process != nullptr && WaitForSingleObject(s_process, 0) == WAIT_OBJECT_0))
	{
		fail(MenuText::get(MenuText::ROOM_ERROR_ENDED));
		return;
	}
	// the room of the match again, after a failed attempt
	if (s_state == STATE_READY && s_recoverCode.isNotEmpty() && (Int)(now - s_recoverNext) >= 0)
	{
		s_recoverNext = now + RECOVER_PAUSE;
		sendLine("join %s", s_recoverCode.str());
		setState(STATE_WAITING);
	}

	// while a match runs nobody new may enter the room; a player of the match may come back
	// TheSuperHackers @feature DarBaala 29/12/2026 An open room comes back into the list when its owner has made the next game, not
	// while the owner still looks at the results: strangers would wait for nothing.
	if (matchRuns)
		s_info.clear();
	const Bool locked = matchRuns || (s_locked && s_open && s_myNumber == s_ownerNumber && s_info.isEmpty());
	if (s_state == STATE_IN_ROOM && locked != s_locked)
	{
		s_locked = locked;
		sendLine(locked ? "lock" : "unlock");
		MatchLog::event("rooms: %s", locked ? "lock" : "unlock");
	}

	const UnsignedInt waited = now - s_stateTime;
	if (s_state == STATE_STARTING && waited > READY_TIMEOUT)
		fail(MenuText::get(MenuText::ROOM_ERROR_SILENT));
	else if (s_state == STATE_WAITING && waited > REQUEST_TIMEOUT)
	{
		s_error = errorText("network");
		setState(STATE_READY);
	}
}

void create(Bool open)
{
	const char *const request = open ? "create open" : "create";
	s_error.clear();
	if (s_state == STATE_STARTING)
	{
		s_pendingRequest = request;
		changed();
		return;
	}
	if (s_state != STATE_READY)
		return;
	sendLine("%s", request);
	setState(STATE_WAITING);
}

void join(const AsciiString &code)
{
	s_error.clear();
	// codes are capital letters and digits; a code copied from a chat often has spaces or small letters
	AsciiString clean;
	for (const char *p = code.str(); *p != 0; ++p)
	{
		if (isalnum((unsigned char)*p) && clean.getLength() < 32)
			clean.concat((char)toupper((unsigned char)*p));
	}
	if (clean.isEmpty())
	{
		s_error = MenuText::get(MenuText::ROOM_NO_CODE);
		changed();
		return;
	}
	// never the code itself: it opens the room
	static char s_lastCode[40] = "";
	MatchLog::event("rooms: a code of %d characters is tried%s", clean.getLength(), strcmp(clean.str(), s_lastCode) == 0 ? ", the same as before" : "");
	strlcpy(s_lastCode, clean.str(), ARRAY_SIZE(s_lastCode));
	AsciiString request;
	request.format("join %s", clean.str());
	if (s_state == STATE_STARTING)
	{
		s_pendingRequest = request;
		changed();
		return;
	}
	if (s_state != STATE_READY)
		return;
	sendLine("%s", request.str());
	setState(STATE_WAITING);
}

void leave()
{
	s_pendingRequest.clear();
	if (s_state == STATE_IN_ROOM || s_state == STATE_WAITING)
	{
		sendLine("leave");
		resetRoom();
		setState(STATE_READY);
	}
}

void setLocked(Bool locked)
{
	if (s_state == STATE_IN_ROOM && locked != s_locked)
	{
		s_locked = locked;
		sendLine(locked ? "lock" : "unlock");
	}
}

void requestList()
{
	if (s_state == STATE_OFF || s_state == STATE_STARTING || s_state == STATE_FAILED)
		return;
	s_nextList.clear();
	s_listState = LIST_WAITING;
	sendLine("list %d", GameChoice::isContra() ? 2 : 1);
}

ListState getListState()
{
	return s_listState;
}

Int getListCount()
{
	return (Int)s_list.size();
}

const OpenRoom &getListRoom(Int index)
{
	return s_list[index];
}

UnsignedInt getListChange()
{
	return s_listChange;
}

Bool isOpen()
{
	return s_state == STATE_IN_ROOM && s_open;
}

/// For a line with tabs: UTF-8 without the letters that end a word or the line.
static AsciiString getWireText(const UnicodeString &text, Int maxLetters)
{
	UnicodeString clean;
	for (Int i = 0; i < text.getLength() && clean.getLength() < maxLetters; ++i)
		clean.concat(text.getCharAt(i) < L' ' ? L' ' : text.getCharAt(i));
	clean.trim();
	AsciiString result;
	result.translate(clean);
	return result;
}

void setInfo(Int players, Int places, UnsignedInt mapCRC, const UnicodeString &map, const UnicodeString &owner, const UnicodeString &title)
{
	if (!isOpen() || s_myNumber != s_ownerNumber)
		return;
	AsciiString info;
	info.format("info\t%d\t%d\t%d\t%08X\t%s\t%s\t%s", players, places, GameChoice::isContra() ? 2 : 1, mapCRC,
		getWireText(map, 40).str(), getWireText(owner, 12).str(), getWireText(title, 28).str());
	if (info == s_info)
		return;
	s_info = info;
	sendLine("%s", info.str());
}

void kick(Int number)
{
	if (!isOpen() || s_myNumber != s_ownerNumber || number == s_myNumber || number < 1 || number > MAX_NUMBER)
		return;
	MatchLog::event("rooms: player %d is removed from the open room", number);
	sendLine("kick %d", number);
}

State getState()
{
	return s_state;
}

Bool isInRoom()
{
	return s_state == STATE_IN_ROOM;
}

UnicodeString getStatusText()
{
	UnicodeString text;
	switch (s_state)
	{
		case STATE_OFF: break;
		case STATE_STARTING: text = MenuText::get(MenuText::ROOM_STARTING); break;
		case STATE_READY: text = MenuText::get(MenuText::ROOM_READY); break;
		case STATE_WAITING: text = MenuText::get(MenuText::ROOM_WAITING); break;
		case STATE_IN_ROOM:
		{
			UnicodeString code;
			code.translate(s_code);
			// TheSuperHackers @tweak DarBaala 27/12/2026 In the room but without a link to its owner the screen seemed to do nothing.
			const PeerState owner = s_peers[s_ownerNumber];
			if (s_ownerNumber != s_myNumber && owner != PEER_DIRECT && owner != PEER_RELAY)
			{
				if (timeGetTime() - s_stateTime < OWNER_LINK_HINT)
					text.format(MenuText::get(MenuText::ROOM_JOINING), code.str());
				else
					text = MenuText::get(MenuText::ROOM_NO_LINK);
				break;
			}
			text.format(MenuText::get(MenuText::ROOM_NAME), code.str());
			break;
		}
		case STATE_FAILED:
			// "Something went wrong. Try again." (the message box shows the full error; the state line has two lines only)
			text = MenuText::get(MenuText::ROOM_FAILED);
			break;
	}
	return text;
}

UnicodeString getErrorText()
{
	return s_error;
}

AsciiString getCode()
{
	return s_code;
}

Int getMyNumber()
{
	return s_state == STATE_IN_ROOM ? s_myNumber : 0;
}

Int getOwnerNumber()
{
	return s_state == STATE_IN_ROOM ? s_ownerNumber : 0;
}

PeerState getPeerState(Int number)
{
	return (number >= 1 && number <= MAX_NUMBER) ? s_peers[number] : PEER_NONE;
}

UnsignedInt getJoinCount(Int number)
{
	return (number >= 1 && number <= MAX_NUMBER) ? s_joins[number] : 0;
}

UnsignedInt getMeshMissing(UnsignedInt members)
{
	if (s_state != STATE_IN_ROOM)
		return 0;
	UnsignedInt missing = 0;
	if (s_meshKnown)
	{
		for (Int i = 0; !s_meshOk && i < s_meshPairCount; ++i)
		{
			const UnsignedInt pair = (1u << s_meshPairs[i][0]) | (1u << s_meshPairs[i][1]);
			if ((pair & members) == pair)
				missing |= pair;
		}
		return missing;
	}
	// a helper without mesh lines: the players not connected to this one
	for (Int n = 1; n <= MAX_NUMBER; ++n)
	{
		const UnsignedInt pair = (1u << n) | (1u << s_myNumber);
		if (n != s_myNumber && (s_peers[n] == PEER_JOINED || s_peers[n] == PEER_INTERRUPTED) && (pair & members) == pair)
			missing |= pair;
	}
	return missing;
}

Bool isMeshReady(UnsignedInt members)
{
	return s_state == STATE_IN_ROOM && getMeshMissing(members) == 0;
}

UnsignedInt getMeshWaitTime()
{
	const UnsignedInt now = timeGetTime();
	if (isMeshReady() || s_state != STATE_IN_ROOM)
	{
		s_meshWaitSince = 0;
		return 0;
	}
	if (s_meshWaitSince == 0)
		s_meshWaitSince = now;
	return now - s_meshWaitSince;
}

UnsignedInt getChangeCount()
{
	return s_changes;
}

UnsignedInt getMatchCount()
{
	return s_matchCount;
}

UnsignedInt addressOf(Int number)
{
	return ROOM_NET | (UnsignedInt)number;
}

Bool isRoomAddress(UnsignedInt ip)
{
	return (ip & 0xFFFFFF00) == ROOM_NET && (ip & 0xFF) >= 1 && (ip & 0xFF) <= MAX_NUMBER;
}

Int numberOf(UnsignedInt ip)
{
	return isRoomAddress(ip) ? (Int)(ip & 0xFF) : 0;
}

Bool wantsRoomSocket(UnsignedInt ip)
{
	return isRoomAddress(ip) && s_helperPort != 0;
}

void socketOpened(Int fd, UnsignedShort loopbackPort)
{
	{
		Hold hold(s_socketLock);
		if (s_socketCount >= MAX_SOCKETS)
		{
			// should not happen: forget the oldest after the parking socket
			memmove(&s_sockets[1], &s_sockets[2], (MAX_SOCKETS - 2) * sizeof(s_sockets[0]));
			memmove(&s_socketPorts[1], &s_socketPorts[2], (MAX_SOCKETS - 2) * sizeof(s_socketPorts[0]));
			--s_socketCount;
		}
		s_sockets[s_socketCount] = (SOCKET)fd;
		s_socketPorts[s_socketCount] = loopbackPort;
		++s_socketCount;
	}
	announcePort();
}

void socketClosed(Int fd)
{
	{
		Hold hold(s_socketLock);
		for (Int i = s_socketCount - 1; i >= 1; --i)
		{
			if (s_sockets[i] == (SOCKET)fd)
			{
				memmove(&s_sockets[i], &s_sockets[i + 1], (s_socketCount - i - 1) * sizeof(s_sockets[0]));
				memmove(&s_socketPorts[i], &s_socketPorts[i + 1], (s_socketCount - i - 1) * sizeof(s_socketPorts[0]));
				--s_socketCount;
				break;
			}
		}
	}
	announcePort();
}

// TheSuperHackers @bugfix DarBaala 26/12/2026 The helper brings every packet of a player to the newest socket, whatever it is for.
// The lobby messages of a game that was started again so came into the running match: they looked like life signs of the old copy,
// which was then not removed for 5 s more. Each packet now carries the low byte of its port (lobby 8086, match 8088), and a
// socket takes only what is for its own port, as on a LAN.
Int send(const unsigned char *msg, UnsignedInt len, UnsignedInt ip, UnsignedShort port)
{
	Int number = 0;
	if (ip == 0xFFFFFFFF || ip == (ROOM_NET | 0xFF))
		number = BROADCAST_NUMBER;
	else
		number = numberOf(ip);
	if (number == 0)
		return -1;
	if (number == s_myNumber)
		return (Int)len;	// the LAN code ignores its own packets anyway
	unsigned char data[2 + 2048];
	if (len > sizeof(data) - 2)
		return -1;
	data[0] = (unsigned char)number;
	data[1] = (unsigned char)(port & 0xFF);
	memcpy(data + 2, msg, len);

	Hold hold(s_socketLock);
	const UnsignedShort helperPort = s_helperPort;
	if (helperPort == 0 || s_socketCount == 0)
		return -1;
	sockaddr_in to;
	memset(&to, 0, sizeof(to));
	to.sin_family = AF_INET;
	to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	to.sin_port = htons(helperPort);
	const int sent = sendto(s_sockets[s_socketCount - 1], (const char *)data, (int)len + 2, 0, (const sockaddr *)&to, sizeof(to));
	return (sent == (int)len + 2) ? (Int)len : -1;
}

Int receive(Int fd, unsigned char *msg, UnsignedInt len, UnsignedShort port, Int *senderNumber)
{
	unsigned char data[2 + 2048];
	// Limits the time spent here, as UDP::Read does for the errors of earlier sends.
	for (Int i = 0; i < 1024; ++i)
	{
		sockaddr_in from;
		int fromLength = sizeof(from);
		const int got = recvfrom((SOCKET)fd, (char *)data, sizeof(data), 0, (sockaddr *)&from, &fromLength);
		if (got == SOCKET_ERROR)
		{
			const int error = WSAGetLastError();
			if (error == WSAECONNRESET || error == WSAENETRESET || error == WSAEMSGSIZE)
				continue;
			return (error == WSAEWOULDBLOCK) ? 0 : -1;
		}
		const UnsignedShort helperPort = s_helperPort;
		if (helperPort == 0 || from.sin_addr.s_addr != htonl(INADDR_LOOPBACK) || from.sin_port != htons(helperPort))
			continue;	// only the helper talks to a room socket
		if (got < 3 || data[0] < 1 || data[0] > MAX_NUMBER || (UnsignedInt)(got - 2) > len)
			continue;
		if (data[1] != (unsigned char)(port & 0xFF))
			continue;	// for the other socket of the game (lobby or match)
		memcpy(msg, data + 2, got - 2);
		*senderNumber = data[0];
		return got - 2;
	}
	return 0;
}
}
