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

#include "GameClient/UpdateCheck.h"
#include "GameClient/UpdateLogic.h"

#include "Common/CommandLine.h"
#include "Common/GameChoice.h"
#include "Common/GameEngine.h"
#include "Common/GlobalData.h"
#include "Common/MatchLog.h"
#include "Common/NameKeyGenerator.h"
#include "Common/NmtegVersion.h"
#include "GameClient/GadgetProgressBar.h"
#include "GameClient/GadgetStaticText.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/MenuStyle.h"
#include "GameClient/MessageBox.h"

#include <bcrypt.h>
#include <shellapi.h>
#include <wininet.h>

#pragma comment(lib, "bcrypt")
#pragma comment(lib, "shell32")
#pragma comment(lib, "wininet")

namespace UpdateCheck
{
using namespace UpdateLogic;

namespace
{
	const char *const RELEASES = "https://github.com/DarBaala/GeneralsGameCode/releases";
	const WideChar *const GAME_SUBFOLDER = L"NMTEG64";
	const Int DOWNLOAD_TRIES = 6;	// each goes on where the last one stopped

	enum Result
	{
		RESULT_NONE,
		RESULT_CURRENT,			// nothing newer
		RESULT_NEWER,				// s_info holds it
		RESULT_READY,				// downloaded and checked, s_setupPath
		RESULT_NO_NETWORK,
		RESULT_NO_DISK,
		RESULT_DAMAGED,			// size or checksum differ
		RESULT_CANCELLED,
		RESULT_NEED_FULL,		// the light setup does not suit this copy and the player only agreed to that one
	};

	// Written by the worker before it sets s_result, read by the main thread after that.
	Info s_info;
	WideChar s_setupPath[MAX_PATH];
	HANDLE s_setupFile = INVALID_HANDLE_VALUE;	// kept open without write sharing from the check until the setup runs
	DWORD s_error = 0;
	Bool s_useLight = FALSE;					///< the light setup (only what changed) instead of the full one
	char s_lightRefusal[160] = "";		///< why the light setup is not used, for the log
	char s_refusedLight[VERSION_TEXT_SIZE] = "";	///< its version, when it turned out in this run that it does not suit

	Bool s_agreedLight = FALSE;				///< the player was told the size of the light setup. Written while no worker runs.

	volatile LONG s_working = 0;
	volatile LONG s_result = RESULT_NONE;
	volatile LONG s_cancel = 0;
	volatile LONG s_phase = PHASE_SEARCH;
	volatile LONG64 s_doneBytes = 0;
	volatile LONG64 s_totalBytes = 0;

	Bool s_started = FALSE;
	Bool s_offer = FALSE;							// a newer version was found and the player was not asked yet
	Bool s_wantDownload = FALSE;			// waits for an earlier worker to end
	GameWindow *s_box = nullptr;			// the progress box
	GameWindow *s_bar = nullptr;			// in it
	SpeedMeter s_meter;
	Int s_meterPhase = -1;
	GameWindow *s_mismatchBox = nullptr;
	UnsignedInt s_boxNextText = 0;

	// ------------------------------------------------------------------------------------------------ worker thread
	// No game strings and no game memory here.

	const char *baseUrl()
	{
#if RTS_NETWORK_SIMULATION
		// test builds only: a server of the test on this computer
		static char testUrl[128] = "";
		if (testUrl[0] == 0)
			GetEnvironmentVariableA("NMTEG_UPDATE_URL", testUrl, sizeof(testUrl));
		if (strncmp(testUrl, "http://127.0.0.1:", 17) == 0)
			return testUrl;
#endif
		return RELEASES;
	}

	struct InternetHandle
	{
		HINTERNET h;
		explicit InternetHandle(HINTERNET handle) : h(handle) {}
		~InternetHandle() { if (h != nullptr) InternetCloseHandle(h); }
	};

	HINTERNET openSession()
	{
		HINTERNET session = InternetOpenA("NMTEG-ZH64", INTERNET_OPEN_TYPE_PRECONFIG, nullptr, nullptr, 0);
		if (session != nullptr)
		{
			DWORD connectTime = 15000, dataTime = 30000;
			InternetSetOption(session, INTERNET_OPTION_CONNECT_TIMEOUT, &connectTime, sizeof(connectTime));
			InternetSetOption(session, INTERNET_OPTION_SEND_TIMEOUT, &dataTime, sizeof(dataTime));
			InternetSetOption(session, INTERNET_OPTION_RECEIVE_TIMEOUT, &dataTime, sizeof(dataTime));
		}
		return session;
	}

	/// Opens url from byte "from" on. status: 200 whole file, 206 the rest; else null.
	HINTERNET openUrl(HINTERNET session, const char *url, UnsignedInt from, DWORD &status)
	{
		DWORD flags = INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_NO_COOKIES | INTERNET_FLAG_NO_UI | INTERNET_FLAG_NO_AUTH;
		if (strncmp(url, "https://", 8) == 0)
			flags |= INTERNET_FLAG_SECURE;	// a redirect to plain http is refused by WinINet
		char headers[64] = "";
		if (from != 0)
			sprintf_s(headers, "Range: bytes=%u-\r\n", from);
		HINTERNET file = InternetOpenUrlA(session, url, from != 0 ? headers : nullptr, from != 0 ? (DWORD)-1 : 0, flags, 0);
		if (file == nullptr)
		{
			s_error = GetLastError();
			return nullptr;
		}
		status = 0;
		DWORD size = sizeof(status);
		if (!HttpQueryInfoA(file, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &status, &size, nullptr) || (status != 200 && status != 206))
		{
			s_error = status;
			InternetCloseHandle(file);
			return nullptr;
		}
		return file;
	}

	Result readManifest(HINTERNET session)
	{
		char url[256];
		sprintf_s(url, "%s/latest/download/update.txt", baseUrl());
		DWORD status = 0;
		InternetHandle file(openUrl(session, url, 0, status));
		if (file.h == nullptr)
			return s_error == 404 ? RESULT_CURRENT : RESULT_NO_NETWORK;	// 404: a release without the file
		char text[2048];
		DWORD length = 0;
		for (;;)
		{
			DWORD got = 0;
			if (!InternetReadFile(file.h, text + length, sizeof(text) - 1 - length, &got))
			{
				s_error = GetLastError();
				return RESULT_NO_NETWORK;
			}
			if (got == 0)
				break;
			length += got;
			if (length >= sizeof(text) - 1)
				return RESULT_DAMAGED;
		}
		text[length] = 0;
		if (!parseManifest(text, s_info))
			return RESULT_DAMAGED;
		return compareVersions(s_info.version, NMTEG_VERSION) > 0 ? RESULT_NEWER : RESULT_CURRENT;
	}

	/// The folder of Zero Hour when this is an installed copy (<Zero Hour>\NMTEG64\zh_nmteg64.exe)
	Bool getGameFolder(WideChar (&folder)[MAX_PATH])
	{
#if RTS_NETWORK_SIMULATION
		if (baseUrl() != RELEASES)
			return GetEnvironmentVariableW(L"NMTEG_UPDATE_GAME", folder, MAX_PATH) != 0;
#endif
		const DWORD length = GetModuleFileNameW(nullptr, folder, MAX_PATH);
		if (length == 0 || length >= MAX_PATH)
			return FALSE;
		WideChar *slash = wcsrchr(folder, L'\\');
		if (slash == nullptr)
			return FALSE;
		*slash = 0;
		slash = wcsrchr(folder, L'\\');
		if (slash == nullptr || _wcsicmp(slash + 1, GAME_SUBFOLDER) != 0)
			return FALSE;
		*slash = 0;
		return TRUE;
	}

	/// %LOCALAPPDATA%\NMTEG\Update
	Bool getFolder(WideChar (&folder)[MAX_PATH])
	{
		WideChar local[MAX_PATH];
		const DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH);
		if (length == 0 || length > MAX_PATH - 64)
			return FALSE;
		swprintf_s(folder, L"%ls\\NMTEG", local);
		CreateDirectoryW(folder, nullptr);
		wcscat_s(folder, L"\\Update");
		CreateDirectoryW(folder, nullptr);
		const DWORD attributes = GetFileAttributesW(folder);
		return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
	}

	void beginPhase(Phase phase, Bytes done, Bytes total)
	{
		InterlockedExchange64(&s_totalBytes, 0);	// the main thread shows nothing until all three are right
		InterlockedExchange(&s_phase, phase);
		InterlockedExchange64(&s_doneBytes, (LONG64)done);
		InterlockedExchange64(&s_totalBytes, (LONG64)total);
	}

	/** The version whose light setup was started. The game ends before the setup does, so it cannot see how that went: when an
		* older game still finds its light setup here, it did not work, and the full one is taken. */
	Bool getTriedFile(WideChar (&path)[MAX_PATH])
	{
		return getFolder(path) && wcscat_s(path, L"\\light-tried.txt") == 0;
	}

	void readTriedLight(char (&version)[VERSION_TEXT_SIZE])
	{
		memset(version, 0, sizeof(version));
		WideChar path[MAX_PATH];
		if (!getTriedFile(path))
			return;
		HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (file == INVALID_HANDLE_VALUE)
			return;
		DWORD got = 0;
		if (!ReadFile(file, version, sizeof(version) - 1, &got, nullptr))
			got = 0;
		version[got] = 0;
		CloseHandle(file);
	}

	/// nullptr: takes the mark away
	Bool writeTriedLight(const char *version)
	{
		WideChar path[MAX_PATH];
		if (!getTriedFile(path))
			return FALSE;
		if (version == nullptr)
			return DeleteFileW(path);
		HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (file == INVALID_HANDLE_VALUE)
			return FALSE;
		DWORD written = 0;
		const Bool ok = WriteFile(file, version, (DWORD)strlen(version), &written, nullptr) && written == strlen(version);
		CloseHandle(file);
		return ok;
	}

	/// Setups of earlier updates; "keep" is the unfinished file that the next try goes on with.
	void deleteOldSetups(const WideChar *folder, const WideChar *keep)
	{
		WideChar path[MAX_PATH];
		swprintf_s(path, L"%ls\\NMTEG-ZH64-*", folder);
		WIN32_FIND_DATAW found;
		HANDLE search = FindFirstFileW(path, &found);
		if (search == INVALID_HANDLE_VALUE)
			return;
		do
		{
			if (keep != nullptr && _wcsicmp(found.cFileName, keep) == 0)
				continue;
			if (swprintf_s(path, L"%ls\\%ls", folder, found.cFileName) > 0)
				DeleteFileW(path);
		} while (FindNextFileW(search, &found));
		FindClose(search);
	}

	/// Appends to the file until it has all bytes. RESULT_NONE: complete.
	Result fetch(HINTERNET session, const char *url, HANDLE out, const Package &package)
	{
		static UnsignedByte buffer[64 * 1024];
		for (Int attempt = 0; attempt < DOWNLOAD_TRIES; ++attempt)
		{
			for (Int wait = 0; attempt > 0 && wait < 20 && !s_cancel; ++wait)
				Sleep(100);
			LARGE_INTEGER have, zero;
			zero.QuadPart = 0;
			if (!SetFilePointerEx(out, zero, &have, FILE_END) || have.QuadPart > (LONG64)package.size)
				have.QuadPart = 0;
			// what is here from an earlier try counts as done
			if (attempt == 0)
				beginPhase(PHASE_DOWNLOAD, (Bytes)have.QuadPart, package.size);
			if (have.QuadPart == (LONG64)package.size)
				return RESULT_NONE;
			DWORD status = 0;
			InternetHandle file(openUrl(session, url, have.LowPart, status));
			if (file.h == nullptr)
			{
				if (s_cancel)
					return RESULT_CANCELLED;
				if (s_error == 404 && &package == &s_info.light)
					return RESULT_DAMAGED;	// not published: the full setup is
				continue;
			}
			if (status == 200)
				have.QuadPart = 0;	// the server sends the whole file again
			if (!SetFilePointerEx(out, have, nullptr, FILE_BEGIN) || !SetEndOfFile(out))
			{
				s_error = GetLastError();
				return RESULT_NO_DISK;
			}
			Bytes done = (Bytes)have.QuadPart;
			for (;;)
			{
				InterlockedExchange64(&s_doneBytes, (LONG64)done);
				if (s_cancel)
					return RESULT_CANCELLED;
				DWORD got = 0, written = 0;
				if (!InternetReadFile(file.h, buffer, sizeof(buffer), &got))
				{
					s_error = GetLastError();
					break;
				}
				if (got == 0)
					break;
				if (got > package.size - done)
					return RESULT_DAMAGED;
				if (!WriteFile(out, buffer, got, &written, nullptr) || written != got)
				{
					s_error = GetLastError();
					return RESULT_NO_DISK;
				}
				done += got;
			}
			if (done == package.size)
				return RESULT_NONE;
		}
		return RESULT_NO_NETWORK;
	}

	/// Reads the whole file and adds it to s_doneBytes. RESULT_NONE: size and sum are right.
	Result checkSum(HANDLE file, Bytes wantedSize, const UnsignedByte (&wantedSum)[SUM_SIZE])
	{
		static UnsignedByte buffer[1024 * 1024];
		LARGE_INTEGER zero, size;
		zero.QuadPart = 0;
		if (!GetFileSizeEx(file, &size) || size.QuadPart != (LONG64)wantedSize || !SetFilePointerEx(file, zero, nullptr, FILE_BEGIN))
			return RESULT_DAMAGED;
		BCRYPT_ALG_HANDLE algorithm = nullptr;
		if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0)
			return RESULT_DAMAGED;
		BCRYPT_HASH_HANDLE hash = nullptr;
		UnsignedByte sum[SUM_SIZE];
		Bool ok = BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0) >= 0;
		DWORD got = 0;
		while (ok && !s_cancel)
		{
			ok = ReadFile(file, buffer, sizeof(buffer), &got, nullptr) != 0;
			if (!ok || got == 0)
				break;
			ok = BCryptHashData(hash, buffer, got, 0) >= 0;
			InterlockedExchangeAdd64(&s_doneBytes, got);
		}
		ok = ok && !s_cancel && BCryptFinishHash(hash, sum, sizeof(sum), 0) >= 0 && memcmp(sum, wantedSum, sizeof(sum)) == 0;
		if (hash != nullptr)
			BCryptDestroyHash(hash);
		BCryptCloseAlgorithmProvider(algorithm, 0);
		return ok ? RESULT_NONE : s_cancel ? RESULT_CANCELLED : RESULT_DAMAGED;
	}

	Bool refuseLight(const char *reason, const char *detail = "")
	{
		sprintf_s(s_lightRefusal, "%s%s", reason, detail);
		return FALSE;
	}

	/// The quick look: is there a light setup, and does this copy have the big files that it leaves out? Only their sizes here.
	Bool mayUseLight()
	{
		s_lightRefusal[0] = 0;
		if (s_info.light.size == 0)
			return refuseLight("there is none");
		if (strcmp(s_refusedLight, s_info.version) == 0)
			return refuseLight("it did not suit before");
		char tried[VERSION_TEXT_SIZE];
		readTriedLight(tried);
		if (strcmp(tried, s_info.version) == 0)
			return refuseLight("it was started once and this is still the old version");
		WideChar folder[MAX_PATH], path[MAX_PATH];
		if (!getGameFolder(folder))
			return refuseLight("no game folder");
		for (Int i = 0; i < s_info.neededCount; ++i)
		{
			const NeededFile &needed = s_info.needed[i];
			WIN32_FILE_ATTRIBUTE_DATA found;
			if (_snwprintf_s(path, _TRUNCATE, L"%ls\\%hs", folder, needed.path) < 0 || !GetFileAttributesExW(path, GetFileExInfoStandard, &found))
				return refuseLight("missing: ", needed.path);
			if ((((Bytes)found.nFileSizeHigh << 32) | found.nFileSizeLow) != needed.size)
				return refuseLight("other size: ", needed.path);
		}
		return TRUE;
	}

	/// The thorough look, after the player agreed. RESULT_NONE: all big files are exactly right.
	Result checkNeededFiles()
	{
		// a file that was right in this run and has not been written since is not read again, for a second try after a lost connection
		static struct { UnsignedByte sha256[SUM_SIZE]; FILETIME written; } known[MAX_NEEDED];
		static Int knownCount = 0;

		WideChar folder[MAX_PATH], path[MAX_PATH];
		if (!getGameFolder(folder))
			return RESULT_DAMAGED;
		Bytes total = 0;
		for (Int i = 0; i < s_info.neededCount; ++i)
			total += s_info.needed[i].size;
		beginPhase(PHASE_CHECK_GAME, 0, total);
		for (Int i = 0; i < s_info.neededCount; ++i)
		{
			const NeededFile &needed = s_info.needed[i];
			_snwprintf_s(path, _TRUNCATE, L"%ls\\%hs", folder, needed.path);
			HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
			if (file == INVALID_HANDLE_VALUE)
			{
				s_error = GetLastError();
				refuseLight("cannot be read: ", needed.path);
				return RESULT_DAMAGED;
			}
			FILETIME written;
			memset(&written, 0, sizeof(written));
			GetFileTime(file, nullptr, nullptr, &written);
			Bool isKnown = FALSE;
			for (Int k = 0; k < knownCount; ++k)
				isKnown |= memcmp(known[k].sha256, needed.sha256, SUM_SIZE) == 0 && CompareFileTime(&known[k].written, &written) == 0;
			Result result = RESULT_NONE;
			if (isKnown)
				InterlockedExchangeAdd64(&s_doneBytes, (LONG64)needed.size);
			else
				result = checkSum(file, needed.size, needed.sha256);
			CloseHandle(file);
			if (result == RESULT_DAMAGED)
				refuseLight("other content: ", needed.path);
			if (result != RESULT_NONE)
				return result;
			if (!isKnown && knownCount < MAX_NEEDED)
			{
				memcpy(known[knownCount].sha256, needed.sha256, SUM_SIZE);
				known[knownCount++].written = written;
			}
		}
		return RESULT_NONE;
	}

	/// Downloads and checks one setup. RESULT_DAMAGED: it is not what update.txt says, and gone again.
	Result downloadPackage(HINTERNET session, const Package &package)
	{
		WideChar folder[MAX_PATH], name[64], part[MAX_PATH];
		if (!getFolder(folder))
			return RESULT_NO_DISK;
		// the name is made here and never taken from the net
		const char *const kind = &package == &s_info.light ? "Update" : "Setup";
		swprintf_s(name, L"NMTEG-ZH64-%hs-%hs.exe", kind, s_info.version);
		swprintf_s(s_setupPath, L"%ls\\%ls", folder, name);
		wcscat_s(name, L".part");
		swprintf_s(part, L"%ls\\%ls", folder, name);
		MoveFileExW(s_setupPath, part, 0);	// complete, but never run (cancelled while it was checked, no permission): only checked again
		deleteOldSetups(folder, name);

		char url[256];
		sprintf_s(url, "%s/download/nmteg-%s/NMTEG-ZH64-%s-%s.exe", baseUrl(), s_info.version, kind, s_info.version);

		HANDLE out = CreateFileW(part, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (out == INVALID_HANDLE_VALUE)
		{
			s_error = GetLastError();
			return RESULT_NO_DISK;
		}
		const Result fetched = fetch(session, url, out, package);
		CloseHandle(out);
		if (fetched != RESULT_NONE)
			return fetched;

		if (!MoveFileExW(part, s_setupPath, MOVEFILE_REPLACE_EXISTING))
		{
			s_error = GetLastError();
			return RESULT_NO_DISK;
		}
		// nobody can change the file between this check and the start of the setup
		s_setupFile = CreateFileW(s_setupPath, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (s_setupFile == INVALID_HANDLE_VALUE)
		{
			s_error = GetLastError();
			return RESULT_NO_DISK;
		}
		beginPhase(PHASE_CHECK_SETUP, 0, package.size);
		const Result checked = checkSum(s_setupFile, package.size, package.sha256);
		if (checked != RESULT_NONE)
		{
			CloseHandle(s_setupFile);
			s_setupFile = INVALID_HANDLE_VALUE;
			if (checked == RESULT_DAMAGED)
				DeleteFileW(s_setupPath);
			return checked;
		}
		return RESULT_READY;
	}

	Result download(HINTERNET session)
	{
		s_useLight = mayUseLight();
		if (s_useLight)
		{
			Result result = checkNeededFiles();
			if (result == RESULT_NONE)
			{
				result = downloadPackage(session, s_info.light);
				if (result == RESULT_DAMAGED)
					refuseLight("the download was damaged or missing");
			}
			if (result != RESULT_DAMAGED)
				return result;
			strcpy_s(s_refusedLight, s_info.version);
			s_useLight = FALSE;
		}
		// the full setup is much bigger: nobody gets it who was told the size of the light one
		return s_agreedLight ? RESULT_NEED_FULL : downloadPackage(session, s_info.full);
	}

	DWORD WINAPI workerMain(LPVOID wantsDownload)
	{
		Result result = RESULT_NO_NETWORK;
		{
			InternetHandle session(openSession());
			if (session.h != nullptr)
			{
				result = readManifest(session.h);
				if (result == RESULT_NEWER && wantsDownload != nullptr)
					result = s_cancel ? RESULT_CANCELLED : download(session.h);
				else if (result == RESULT_CURRENT && wantsDownload == nullptr)
				{
					WideChar folder[MAX_PATH];
					if (getFolder(folder))
						deleteOldSetups(folder, nullptr);
					writeTriedLight(nullptr);
				}
				else if (result == RESULT_NEWER)
					s_useLight = mayUseLight();
			}
		}
		InterlockedExchange(&s_result, result);
		InterlockedExchange(&s_working, 0);
		return 0;
	}

	// ------------------------------------------------------------------------------------------------ main thread

	Bool startWorker(Bool wantsDownload)
	{
		if (s_setupFile != INVALID_HANDLE_VALUE)
		{
			CloseHandle(s_setupFile);	// checked in the moment in which the player cancelled
			s_setupFile = INVALID_HANDLE_VALUE;
		}
		InterlockedExchange(&s_result, RESULT_NONE);
		InterlockedExchange(&s_cancel, 0);
		InterlockedExchange(&s_phase, PHASE_SEARCH);
		InterlockedExchange64(&s_doneBytes, 0);
		InterlockedExchange64(&s_totalBytes, 0);
		InterlockedExchange(&s_working, 1);
		s_error = 0;
		HANDLE thread = CreateThread(nullptr, 0, workerMain, wantsDownload ? &s_info : nullptr, 0, nullptr);
		if (thread == nullptr)
		{
			InterlockedExchange(&s_working, 0);
			InterlockedExchange(&s_result, RESULT_NO_NETWORK);
			return FALSE;
		}
		CloseHandle(thread);
		return TRUE;
	}

	/// Installed copies only: no test copy and no build folder ever asks GitHub.
	Bool isEnabled()
	{
		WideChar folder[MAX_PATH];
		if (TheGlobalData->m_headless || !getGameFolder(folder))
			return FALSE;
		return baseUrl() != RELEASES || CommandLine::getUserDataDirOverride() == nullptr;
	}

	Bool canWriteTo(const WideChar *folder)
	{
		WideChar path[MAX_PATH];
		if (swprintf_s(path, L"%ls\\%ls\\update.tmp", folder, GAME_SUBFOLDER) <= 0)
			return FALSE;
		HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
		if (file == INVALID_HANDLE_VALUE)
			return FALSE;
		CloseHandle(file);
		return TRUE;
	}

	void beginDownload()
	{
		s_wantDownload = TRUE;
	}

	void cancelDownload()
	{
		s_box = nullptr;	// the message box destroys itself after this
		s_wantDownload = FALSE;
		InterlockedExchange(&s_cancel, 1);
		MatchLog::event("update: cancelled by the player");
	}

	UnicodeString titleText()
	{
		return UnicodeString(L"\x041E\x0431\x043D\x043E\x0432\x043B\x0435\x043D\x0438\x0435 \x0438\x0433\x0440\x044B");
	}

	/// The bar takes the lower end of the place for the text.
	GameWindow *addBar(GameWindow *box)
	{
		static const NameKeyType textID = TheNameKeyGenerator->nameToKey("MessageBox.wnd:StaticTextMessage");
		GameWindow *text = TheWindowManager->winGetWindowFromId(box, textID);
		if (text == nullptr || text->winGetParent() == nullptr)
			return nullptr;
		Int x, y, width, height;
		text->winGetPosition(&x, &y);
		text->winGetSize(&width, &height);
		const Int barHeight = height / 14, space = barHeight * 2;
		text->winSetSize(width, height - space);
		WinInstanceData data;
		data.init();
		data.m_style = GWS_PROGRESS_BAR;
		GameWindow *bar = TheWindowManager->gogoGadgetProgressBar(text->winGetParent(), WIN_STATUS_ENABLED | WIN_STATUS_NO_INPUT,
			x, y + height - space + barHeight / 2, width, barHeight, &data, nullptr, FALSE);
		if (bar == nullptr)
			return nullptr;
		GadgetProgressBarSetEnabledColor(bar, GameMakeColor(10, 20, 40, 220));
		GadgetProgressBarSetEnabledBorderColor(bar, GameMakeColor(110, 130, 170, 255));
		GadgetProgressBarSetEnabledBarColor(bar, GameMakeColor(70, 120, 200, 255));
		GadgetProgressBarSetEnabledBarBorderColor(bar, GameMakeColor(110, 130, 170, 255));
		GadgetProgressBarSetProgress(bar, 0);
		if (MenuStyle::isActive())
			MenuStyle::dress(bar, MenuStyle::PROGRESS);
		bar->winHide(TRUE);	// until there is something to show
		return bar;
	}

	void showBox()
	{
		if (s_box == nullptr)
		{
			s_bar = nullptr;
			s_meterPhase = -1;
			s_box = MessageBoxCancel(titleText(), UnicodeString(L"\x0418\x0449\x0443 \x043D\x043E\x0432\x0443\x044E \x0432\x0435\x0440\x0441\x0438\x044E..."), cancelDownload);
			if (s_box != nullptr)
				s_bar = addBar(s_box);
		}
		s_boxNextText = 0;
	}

	void closeBox()
	{
		if (s_box != nullptr)
			TheWindowManager->winDestroy(s_box);
		s_box = nullptr;
	}

	/// A box can go with all other windows, for example when a match starts.
	Bool isThere(const GameWindow *box)
	{
		for (GameWindow *window = TheWindowManager->winGetWindowList(); window != nullptr; window = window->winGetNext())
			if (window == box)
				return TRUE;
		return FALSE;
	}

	void updateBoxText()
	{
		const UnsignedInt now = timeGetTime();
		if (s_totalBytes == 0 || (s_boxNextText != 0 && (Int)(now - s_boxNextText) < 0))
			return;
		s_boxNextText = (now + 250) | 1;
		static const NameKeyType textID = TheNameKeyGenerator->nameToKey("MessageBox.wnd:StaticTextMessage");
		GameWindow *text = TheWindowManager->winGetWindowFromId(s_box, textID);
		if (text == nullptr)
			return;
		const Phase phase = (Phase)s_phase;
		const Bytes total = (Bytes)s_totalBytes;
		const Bytes done = min((Bytes)s_doneBytes, total);
		if (s_meterPhase != phase)
			s_meter.reset();
		s_meterPhase = phase;
		s_meter.add(now, done);
		wchar_t body[512];
		describeProgress(body, phase, s_info.version, done, total, s_meter);
		GadgetStaticTextSetText(text, UnicodeString(body));
		if (s_bar != nullptr)
		{
			s_bar->winHide(FALSE);
			GadgetProgressBarSetProgress(s_bar, percentOf(done, total));
		}
	}

	void startSetup()
	{
		WideChar folder[MAX_PATH], arguments[1024];
		if (!getGameFolder(folder))
			return;
		swprintf_s(arguments, L"/SILENT /NORESTART /UPDATE=1 \"/GameDir=%ls\"", folder);
#if RTS_NETWORK_SIMULATION
		WideChar extra[512];
		if (GetEnvironmentVariableW(L"NMTEG_UPDATE_ARGS", extra, 512) != 0)
		{
			wcscat_s(arguments, L" ");
			wcscat_s(arguments, extra);
		}
#endif
		const Bool needsAdmin = !canWriteTo(folder);
		SHELLEXECUTEINFOW run;
		memset(&run, 0, sizeof(run));
		run.cbSize = sizeof(run);
		run.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
		run.lpVerb = needsAdmin ? L"runas" : L"open";
		run.lpFile = s_setupPath;
		run.lpParameters = arguments;
		run.nShow = SW_SHOWNORMAL;
		if (s_useLight && !writeTriedLight(s_info.version))
			MatchLog::event("update: the mark of the light setup could not be written, error %u", GetLastError());
		if (ShellExecuteExW(&run))
		{
			MatchLog::event("update: the %s setup of %s was started%s, the game ends", s_useLight ? "light" : "full", s_info.version, needsAdmin ? " as administrator" : "");
			TheGameEngine->setQuitting(TRUE);
			return;
		}
		const DWORD error = GetLastError();
		if (s_useLight)
			writeTriedLight(nullptr);
		MatchLog::event("update: the setup did not start, error %u", error);
		CloseHandle(s_setupFile);
		s_setupFile = INVALID_HANDLE_VALUE;
		if (error == ERROR_CANCELLED)
			MessageBoxOk(titleText(), UnicodeString(L"Windows \x043D\x0435 \x043F\x043E\x043B\x0443\x0447\x0438\x043B\x0430 \x0440\x0430\x0437\x0440\x0435\x0448\x0435\x043D\x0438\x044F, \x0438\x0433\x0440\x0430 \x043D\x0435 \x043E\x0431\x043D\x043E\x0432\x043B\x0435\x043D\x0430. \x041E\x0431\x043D\x043E\x0432\x0438\x0442\x044C \x043C\x043E\x0436\x043D\x043E \x043F\x0440\x0438 \x0441\x043B\x0435\x0434\x0443\x044E\x0449\x0435\x043C \x0437\x0430\x043F\x0443\x0441\x043A\x0435 \x0438\x0433\x0440\x044B."), nullptr);
		else
			MessageBoxOk(titleText(), UnicodeString(L"\x041D\x0435 \x0443\x0434\x0430\x043B\x043E\x0441\x044C \x0437\x0430\x043F\x0443\x0441\x0442\x0438\x0442\x044C \x0443\x0441\x0442\x0430\x043D\x043E\x0432\x043A\x0443, \x0438\x0433\x0440\x0430 \x043D\x0435 \x0438\x0437\x043C\x0435\x043D\x0438\x043B\x0430\x0441\x044C. \x0421\x043A\x0430\x0447\x0430\x0439\x0442\x0435 \x043D\x043E\x0432\x0443\x044E \x0432\x0435\x0440\x0441\x0438\x044E \x0441\x0430\x043C\x0438: \x0441\x0441\x044B\x043B\x043A\x0430 \x0435\x0441\x0442\x044C \x043D\x0430 t.me/nmteg"), nullptr);
	}

	void askForFull()
	{
		s_agreedLight = FALSE;
		UnicodeString body;
		body.format(L"\x0411\x044B\x0441\x0442\x0440\x043E\x0435 \x043E\x0431\x043D\x043E\x0432\x043B\x0435\x043D\x0438\x0435 \x043D\x0435 \x043F\x043E\x043B\x0443\x0447\x0438\x043B\x043E\x0441\x044C, \x043D\x0443\x0436\x043D\x043E \x043F\x043E\x043B\x043D\x043E\x0435: \x044D\x0442\x043E %d \x041C\x0411. \x0418\x0433\x0440\x0430 \x043F\x043E\x043A\x0430 \x043D\x0435 \x0438\x0437\x043C\x0435\x043D\x0438\x043B\x0430\x0441\x044C.\n\n\x0421\x043A\x0430\x0447\x0430\x0442\x044C \x043F\x043E\x043B\x043D\x043E\x0435 \x043E\x0431\x043D\x043E\x0432\x043B\x0435\x043D\x0438\x0435?",
			megabytesUp(s_info.full.size));
		MessageBoxYesNo(titleText(), body, beginDownload, nullptr);
	}

	void showFailure(Result result)
	{
		if (result == RESULT_NEED_FULL)
			askForFull();
		else if (result == RESULT_CURRENT)
			MessageBoxOk(titleText(), UnicodeString(L"\x041D\x043E\x0432\x043E\x0439 \x0432\x0435\x0440\x0441\x0438\x0438 \x043F\x043E\x043A\x0430 \x043D\x0435\x0442."), nullptr);
		else if (result == RESULT_NO_DISK)
			MessageBoxOk(titleText(), UnicodeString(L"\x041D\x0435 \x0443\x0434\x0430\x043B\x043E\x0441\x044C \x0441\x043E\x0445\x0440\x0430\x043D\x0438\x0442\x044C \x0444\x0430\x0439\x043B \x043E\x0431\x043D\x043E\x0432\x043B\x0435\x043D\x0438\x044F. \x041F\x0440\x043E\x0432\x0435\x0440\x044C\x0442\x0435, \x0435\x0441\x0442\x044C \x043B\x0438 \x043C\x0435\x0441\x0442\x043E \x043D\x0430 \x0434\x0438\x0441\x043A\x0435 C."), nullptr);
		else if (result == RESULT_DAMAGED)
			MessageBoxYesNo(titleText(), UnicodeString(L"\x0424\x0430\x0439\x043B \x0441\x043A\x0430\x0447\x0430\x043B\x0441\x044F \x0441 \x043E\x0448\x0438\x0431\x043A\x043E\x0439, \x043F\x043E\x044D\x0442\x043E\x043C\x0443 \x043E\x043D \x0443\x0434\x0430\x043B\x0451\x043D. \x0418\x0433\x0440\x0430 \x043D\x0435 \x0438\x0437\x043C\x0435\x043D\x0438\x043B\x0430\x0441\x044C.\n\n\x0421\x043A\x0430\x0447\x0430\x0442\x044C \x0435\x0449\x0451 \x0440\x0430\x0437?"), beginDownload, nullptr);
		else
			MessageBoxYesNo(titleText(), UnicodeString(L"\x041D\x0435 \x0443\x0434\x0430\x043B\x043E\x0441\x044C \x0441\x043A\x0430\x0447\x0430\x0442\x044C \x043E\x0431\x043D\x043E\x0432\x043B\x0435\x043D\x0438\x0435. \x041F\x0440\x043E\x0432\x0435\x0440\x044C\x0442\x0435 \x0438\x043D\x0442\x0435\x0440\x043D\x0435\x0442.\n\n\x041F\x043E\x043F\x0440\x043E\x0431\x043E\x0432\x0430\x0442\x044C \x0435\x0449\x0451 \x0440\x0430\x0437? \x0421\x043A\x0430\x0447\x0430\x043D\x043D\x043E\x0435 \x043D\x0435 \x043F\x0440\x043E\x043F\x0430\x0434\x0451\x0442."), beginDownload, nullptr);
	}
}

//-------------------------------------------------------------------------------------------------
Bool parseVersion(const char *text, Int parts[3])
{
	return UpdateLogic::parseVersion(text, parts);
}

//-------------------------------------------------------------------------------------------------
void writeWireVersion(char (&field)[VERSION_TEXT_SIZE])
{
	memset(field, 0, sizeof(field));
	snprintf(field, sizeof(field), "NM%s", GameChoice::getWireVersion());
}

//-------------------------------------------------------------------------------------------------
void readWireVersion(const char (&field)[VERSION_TEXT_SIZE], char (&version)[VERSION_TEXT_SIZE])
{
	memset(version, 0, sizeof(version));
	if (field[0] != 'N' || field[1] != 'M')
		return;
	memcpy(version, field + 2, sizeof(version) - 2);
	Int parts[3];
	if (!parseVersion(version, parts))
		version[0] = 0;
}

//-------------------------------------------------------------------------------------------------
void start()
{
	if (s_started)
		return;
	s_started = TRUE;
	if (isEnabled())
		startWorker(FALSE);
}

//-------------------------------------------------------------------------------------------------
void ask()
{
	if (!s_offer || s_box != nullptr)
		return;
	s_offer = FALSE;
	s_agreedLight = s_useLight;
	UnicodeString body;
	body.format(L"\x0412\x044B\x0448\x043B\x0430 \x0432\x0435\x0440\x0441\x0438\x044F %hs, \x0443 \x0432\x0430\x0441 %hs.\n\n\x041E\x0431\x043D\x043E\x0432\x0438\x0442\x044C \x0438\x0433\x0440\x0443? \x041D\x0443\x0436\x043D\x043E \x0441\x043A\x0430\x0447\x0430\x0442\x044C %d \x041C\x0411. \x0421 \x0440\x0430\x0437\x043D\x044B\x043C\x0438 \x0432\x0435\x0440\x0441\x0438\x044F\x043C\x0438 \x0438\x0433\x0440\x0430\x0442\x044C \x0432\x043C\x0435\x0441\x0442\x0435 \x043D\x0435\x043B\x044C\x0437\x044F.",
		s_info.version, NMTEG_VERSION, megabytesUp(s_useLight ? s_info.light.size : s_info.full.size));
	MatchLog::event("update: the player is asked about %s, %s setup (%s)", s_info.version, s_useLight ? "light" : "full", s_useLight ? "only what changed" : s_lightRefusal);
	MessageBoxYesNo(titleText(), body, beginDownload, nullptr);
}

//-------------------------------------------------------------------------------------------------
void update()
{
	if (s_box != nullptr)
	{
		if (!isThere(s_box))
			cancelDownload();	// as if the player had pressed Cancel
		else if (!s_wantDownload)
			updateBoxText();
	}
	if (s_wantDownload)
	{
		showBox();
		if (s_working)
			return;	// the look at the start, or a cancelled download that still waits for the server
		s_wantDownload = FALSE;
		s_offer = FALSE;
		MatchLog::event("update: the download starts");
		startWorker(TRUE);
		return;
	}
	if (s_working || s_result == RESULT_NONE)
		return;

	const Result result = (Result)InterlockedExchange(&s_result, RESULT_NONE);
	static const char *const names[] = { "none", "up to date", "newer version", "downloaded", "no network", "no disk", "damaged", "cancelled", "the full setup is needed" };
	MatchLog::event("update: %s, this is %s, latest %s, error %u, light setup: %s", names[result], NMTEG_VERSION, s_info.version, s_error,
		s_useLight ? "yes" : s_lightRefusal);
	if (s_box == nullptr)
	{
		// the look at the start is silent when it finds nothing; a cancelled download never starts the setup
		if (result == RESULT_NEWER)
			s_offer = TRUE;
		if (s_setupFile != INVALID_HANDLE_VALUE)
		{
			CloseHandle(s_setupFile);
			s_setupFile = INVALID_HANDLE_VALUE;
		}
		return;
	}
	closeBox();
	if (result == RESULT_READY)
		startSetup();
	else
		showFailure(result);
}

//-------------------------------------------------------------------------------------------------
void showMismatch(const char *hostVersion)
{
	if (s_box != nullptr || (s_mismatchBox != nullptr && isThere(s_mismatchBox)))
		return;	// a game in a room asks again every two seconds
	const UnicodeString title(L"\x0420\x0430\x0437\x043D\x044B\x0435 \x0432\x0435\x0440\x0441\x0438\x0438 \x0438\x0433\x0440\x044B");
	Int parts[3];
	const Bool known = parseVersion(hostVersion, parts);
	const Int order = known ? compareVersions(hostVersion, NMTEG_VERSION) : -1;
	MatchLog::event("update: not let in, this is %s, the host has %s", NMTEG_VERSION, known ? hostVersion : "an older one");
	UnicodeString body;
	if (known && GameChoice::isContraVersion(hostVersion) != GameChoice::isContra())
		body = GameChoice::isContra() ? L"\x0412\x043E\x0439\x0442\x0438 \x043D\x0435\x043B\x044C\x0437\x044F: \x0445\x043E\x0437\x044F\x0438\x043D \x0438\x0433\x0440\x0430\x0435\x0442 \x0432 \x043E\x0431\x044B\x0447\x043D\x0443\x044E Zero Hour, \x0430 \x0443 \x0432\x0430\x0441 \x0437\x0430\x043F\x0443\x0449\x0435\x043D\x0430 Contra.\n\n\x041F\x0435\x0440\x0435\x0439\x0434\x0438\x0442\x0435 \x0432 Zero Hour: \x0442\x0430\x043A\x0430\x044F \x043A\x043D\x043E\x043F\x043A\x0430 \x0435\x0441\x0442\x044C \x0432 \x0433\x043B\x0430\x0432\x043D\x043E\x043C \x043C\x0435\x043D\x044E."
			: L"\x0412\x043E\x0439\x0442\x0438 \x043D\x0435\x043B\x044C\x0437\x044F: \x0445\x043E\x0437\x044F\x0438\x043D \x0438\x0433\x0440\x0430\x0435\x0442 \x0432 Contra, \x0430 \x0443 \x0432\x0430\x0441 \x0437\x0430\x043F\x0443\x0449\x0435\x043D\x0430 \x043E\x0431\x044B\x0447\x043D\x0430\x044F Zero Hour.\n\n\x041F\x0435\x0440\x0435\x0439\x0434\x0438\x0442\x0435 \x0432 Contra: \x0442\x0430\x043A\x0430\x044F \x043A\x043D\x043E\x043F\x043A\x0430 \x0435\x0441\x0442\x044C \x0432 \x0433\x043B\x0430\x0432\x043D\x043E\x043C \x043C\x0435\x043D\x044E.";
	else if (!known)
		body.format(L"\x0412\x043E\x0439\x0442\x0438 \x043D\x0435\x043B\x044C\x0437\x044F: \x0443 \x0432\x0430\x0441 \x0432\x0435\x0440\x0441\x0438\x044F %hs, \x0430 \x0443 \x0445\x043E\x0437\x044F\x0438\x043D\x0430 \x0438\x0433\x0440\x044B \x0431\x043E\x043B\x0435\x0435 \x0441\x0442\x0430\x0440\x0430\x044F.\n\n\x041F\x043E\x043F\x0440\x043E\x0441\x0438\x0442\x0435 \x0435\x0433\x043E \x043E\x0431\x043D\x043E\x0432\x0438\x0442\x044C \x0438\x0433\x0440\x0443: t.me/nmteg", NMTEG_VERSION);
	else if (order < 0)
		body.format(L"\x0412\x043E\x0439\x0442\x0438 \x043D\x0435\x043B\x044C\x0437\x044F: \x0443 \x0432\x0430\x0441 \x0432\x0435\x0440\x0441\x0438\x044F %hs, \x0430 \x0443 \x0445\x043E\x0437\x044F\x0438\x043D\x0430 \x0438\x0433\x0440\x044B %hs.\n\n\x041F\x043E\x043F\x0440\x043E\x0441\x0438\x0442\x0435 \x0435\x0433\x043E \x043E\x0431\x043D\x043E\x0432\x0438\x0442\x044C \x0438\x0433\x0440\x0443: \x043F\x0440\x0438 \x0437\x0430\x043F\x0443\x0441\x043A\x0435 \x043E\x043D\x0430 \x043F\x0440\x0435\x0434\x043B\x043E\x0436\x0438\x0442 \x044D\x0442\x043E \x0441\x0430\x043C\x0430.", NMTEG_VERSION, hostVersion);
	else if (order == 0)
		body.format(L"\x0412\x043E\x0439\x0442\x0438 \x043D\x0435\x043B\x044C\x0437\x044F: \x0432\x0435\x0440\x0441\x0438\x044F \x0443 \x0432\x0430\x0441 \x043E\x0434\x043D\x0430, %hs, \x043D\x043E \x0444\x0430\x0439\x043B\x044B \x0438\x0433\x0440\x044B \x043E\x0442\x043B\x0438\x0447\x0430\x044E\x0442\x0441\x044F. \x041E\x0431\x044B\x0447\x043D\x043E \x044D\x0442\x043E \x043C\x043E\x0434 \x0438\x043B\x0438 \x0438\x0437\x043C\x0435\x043D\x0451\x043D\x043D\x044B\x0439 \x0444\x0430\x0439\x043B \x0443 \x043A\x043E\x0433\x043E-\x0442\x043E \x0438\x0437 \x0432\x0430\x0441.\n\n\x0423\x0441\x0442\x0430\x043D\x043E\x0432\x0438\x0442\x0435 \x0432\x0435\x0440\x0441\x0438\x044E %hs \x0437\x0430\x043D\x043E\x0432\x043E.", NMTEG_VERSION, NMTEG_VERSION);
	else
	{
		body.format(L"\x0412\x043E\x0439\x0442\x0438 \x043D\x0435\x043B\x044C\x0437\x044F: \x0443 \x0432\x0430\x0441 \x0432\x0435\x0440\x0441\x0438\x044F %hs, \x0430 \x0443 \x0445\x043E\x0437\x044F\x0438\x043D\x0430 \x0438\x0433\x0440\x044B %hs.\n\n", NMTEG_VERSION, hostVersion);
		if (isEnabled())
		{
			body.concat(L"\x041E\x0431\x043D\x043E\x0432\x0438\x0442\x044C \x0432\x0430\x0448\x0443 \x0438\x0433\x0440\x0443 \x0441\x0435\x0439\x0447\x0430\x0441?");
			s_mismatchBox = MessageBoxYesNo(title, body, beginDownload, nullptr);
			return;
		}
		body.concat(L"\x041E\x0431\x043D\x043E\x0432\x0438\x0442\x0435 \x0441\x0432\x043E\x044E \x0438\x0433\x0440\x0443: t.me/nmteg");
	}
	s_mismatchBox = MessageBoxOk(title, body, nullptr);
}

//-------------------------------------------------------------------------------------------------
UnicodeString describeRefusedPlayer(const UnicodeString &name, const char *version)
{
	Int parts[3];
	const Bool known = parseVersion(version, parts);
	const Int order = known ? compareVersions(version, NMTEG_VERSION) : -1;
	UnicodeString text;
	if (known && GameChoice::isContraVersion(version) != GameChoice::isContra())
		text.format(GameChoice::isContra() ? L"%ls \x043D\x0435 \x043C\x043E\x0436\x0435\x0442 \x0432\x043E\x0439\x0442\x0438: \x0443 \x044D\x0442\x043E\x0433\x043E \x0438\x0433\x0440\x043E\x043A\x0430 \x0437\x0430\x043F\x0443\x0449\x0435\x043D\x0430 \x043E\x0431\x044B\x0447\x043D\x0430\x044F Zero Hour, \x0430 \x0443 \x0432\x0430\x0441 Contra."
			: L"%ls \x043D\x0435 \x043C\x043E\x0436\x0435\x0442 \x0432\x043E\x0439\x0442\x0438: \x0443 \x044D\x0442\x043E\x0433\x043E \x0438\x0433\x0440\x043E\x043A\x0430 \x0437\x0430\x043F\x0443\x0449\x0435\x043D\x0430 Contra, \x0430 \x0443 \x0432\x0430\x0441 \x043E\x0431\x044B\x0447\x043D\x0430\x044F Zero Hour.", name.str());
	else if (!known)
		text.format(L"%ls \x043D\x0435 \x043C\x043E\x0436\x0435\x0442 \x0432\x043E\x0439\x0442\x0438: \x0443 \x044D\x0442\x043E\x0433\x043E \x0438\x0433\x0440\x043E\x043A\x0430 \x0431\x043E\x043B\x0435\x0435 \x0441\x0442\x0430\x0440\x0430\x044F \x0432\x0435\x0440\x0441\x0438\x044F, \x0443 \x0432\x0430\x0441 %hs. \x042D\x0442\x043E\x043C\x0443 \x0438\x0433\x0440\x043E\x043A\x0443 \x043D\x0443\x0436\x043D\x043E \x043E\x0431\x043D\x043E\x0432\x0438\x0442\x044C \x0438\x0433\x0440\x0443.", name.str(), NMTEG_VERSION);
	else if (order == 0)
		text.format(L"%ls \x043D\x0435 \x043C\x043E\x0436\x0435\x0442 \x0432\x043E\x0439\x0442\x0438: \x0432\x0435\x0440\x0441\x0438\x044F \x0442\x0430 \x0436\x0435, %hs, \x043D\x043E \x0444\x0430\x0439\x043B\x044B \x0438\x0433\x0440\x044B \x043E\x0442\x043B\x0438\x0447\x0430\x044E\x0442\x0441\x044F (\x043C\x043E\x0434?).", name.str(), NMTEG_VERSION);
	else
		text.format(order < 0 ? L"%ls \x043D\x0435 \x043C\x043E\x0436\x0435\x0442 \x0432\x043E\x0439\x0442\x0438: \x0443 \x044D\x0442\x043E\x0433\x043E \x0438\x0433\x0440\x043E\x043A\x0430 \x0432\x0435\x0440\x0441\x0438\x044F %hs, \x0443 \x0432\x0430\x0441 %hs. \x042D\x0442\x043E\x043C\x0443 \x0438\x0433\x0440\x043E\x043A\x0443 \x043D\x0443\x0436\x043D\x043E \x043E\x0431\x043D\x043E\x0432\x0438\x0442\x044C \x0438\x0433\x0440\x0443."
			: L"%ls \x043D\x0435 \x043C\x043E\x0436\x0435\x0442 \x0432\x043E\x0439\x0442\x0438: \x0443 \x044D\x0442\x043E\x0433\x043E \x0438\x0433\x0440\x043E\x043A\x0430 \x0432\x0435\x0440\x0441\x0438\x044F %hs, \x0443 \x0432\x0430\x0441 %hs. \x0412\x0430\x043C \x043D\x0443\x0436\x043D\x043E \x043E\x0431\x043D\x043E\x0432\x0438\x0442\x044C \x0438\x0433\x0440\x0443.", name.str(), version, NMTEG_VERSION);
	return text;
}
}
