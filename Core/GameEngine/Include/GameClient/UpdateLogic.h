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

// The parts of UpdateCheck that need neither the game nor a network: what update.txt says, and the text and numbers of the
// progress box. No game headers here, so that NMTEG/tests/update_logic.cpp can test them alone.

#pragma once

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace UpdateLogic
{
typedef unsigned long long Bytes;

enum
{
	VERSION_SIZE = 16,
	PATH_SIZE = 96,
	MAX_NEEDED = 10,
	SUM_SIZE = 32,
};

const Bytes MEGABYTE = 1024 * 1024;
const Bytes MIN_SETUP_SIZE = MEGABYTE;
const Bytes MAX_SETUP_SIZE = 2047 * MEGABYTE;	///< GitHub takes files below 2 GB; up to 2.8.1 the limit was 1 GB

struct Package
{
	Bytes size;		///< 0: there is none
	unsigned char sha256[SUM_SIZE];
};

/// A big file that the light setup does not hold: it must be in the game folder already, exactly like this.
struct NeededFile
{
	Bytes size;
	unsigned char sha256[SUM_SIZE];
	char path[PATH_SIZE];		///< below the game folder, with backslashes
};

struct Info
{
	char version[VERSION_SIZE];
	Package full;
	Package light;
	NeededFile needed[MAX_NEEDED];
	int neededCount;
};

//-------------------------------------------------------------------------------------------------
inline bool parseVersion(const char *text, int parts[3])
{
	const char *p = text;
	for (int i = 0; i < 3; ++i)
	{
		int value = 0, digits = 0;
		for (; *p >= '0' && *p <= '9' && digits < 4; ++p, ++digits)
			value = value * 10 + (*p - '0');
		if (digits == 0 || *p != (i < 2 ? '.' : 0))
			return false;
		parts[i] = value;
		++p;
	}
	return true;
}

//-------------------------------------------------------------------------------------------------
inline int compareVersions(const char *a, const char *b)
{
	int partsA[3], partsB[3];
	if (!parseVersion(a, partsA) || !parseVersion(b, partsB))
		return 0;
	for (int i = 0; i < 3; ++i)
		if (partsA[i] != partsB[i])
			return partsA[i] < partsB[i] ? -1 : 1;
	return 0;
}

//-------------------------------------------------------------------------------------------------
/// 64 hex digits, then "end"
inline bool parseSum(const char *text, unsigned char (&sum)[SUM_SIZE], char end)
{
	for (int i = 0; i < 2 * SUM_SIZE; ++i)
	{
		const char c = text[i];
		const int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
		if (digit < 0)
			return false;
		sum[i / 2] = (unsigned char)((i & 1) ? sum[i / 2] | digit : digit << 4);
	}
	return text[2 * SUM_SIZE] == end;
}

//-------------------------------------------------------------------------------------------------
/// Digits, then "end"; next: behind the end
inline bool parseSize(const char *text, Bytes &size, char end, const char **next = nullptr)
{
	int digits = 0;
	size = 0;
	for (; *text >= '0' && *text <= '9' && digits < 12; ++text, ++digits)
		size = size * 10 + (*text - '0');
	if (next != nullptr)
		*next = text + 1;
	return digits != 0 && *text == end;
}

//-------------------------------------------------------------------------------------------------
/// "<size> <sha256> <path below the game folder>"
inline bool parseNeeded(const char *text, NeededFile &file)
{
	const char *sum = nullptr;
	if (!parseSize(text, file.size, ' ', &sum) || file.size == 0 || !parseSum(sum, file.sha256, ' '))
		return false;
	const char *path = sum + 2 * SUM_SIZE + 1;
	const size_t length = strlen(path);
	if (length == 0 || length >= PATH_SIZE || path[0] == '\\' || path[0] == '/' || strstr(path, "..") != nullptr)
		return false;
	for (size_t i = 0; i <= length; ++i)
	{
		const char c = path[i];
		if (c != 0 && !((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || strchr("._-! \\/", c) != nullptr))
			return false;
		file.path[i] = c == '/' ? '\\' : c;
	}
	return true;
}

//-------------------------------------------------------------------------------------------------
/** update.txt: "NMTEG-UPDATE 1", then lines
	*   version 3.0.1
	*   size <bytes>          sha256 <64 hex digits>          the full setup, all that versions 2.7.0 to 2.8.1 understand
	*   light-size <bytes>    light-sha256 <64 hex digits>    the light setup
	*   need <bytes> <64 hex digits> <path>                   for each big file that the light setup leaves out
	* Other lines are ignored. Anything wrong with the light lines only means that there is no light setup.
	* Up to 2.8.1 the whole file must stay below 2047 bytes. The text is changed by this function. */
inline bool parseManifest(char *text, Info &info)
{
	memset(&info, 0, sizeof(info));
	bool hasHead = false, hasSum = false, hasLightSum = false, lightWrong = false;
	char *next = nullptr;
	for (char *line = strtok_s(text, "\r\n", &next); line != nullptr; line = strtok_s(nullptr, "\r\n", &next))
	{
		if (!hasHead)
		{
			if (strcmp(line, "NMTEG-UPDATE 1") != 0)
				return false;
			hasHead = true;
		}
		else if (strncmp(line, "version ", 8) == 0)
			strncpy_s(info.version, line + 8, _TRUNCATE);
		else if (strncmp(line, "size ", 5) == 0)
		{
			if (!parseSize(line + 5, info.full.size, 0))
				return false;
		}
		else if (strncmp(line, "sha256 ", 7) == 0)
		{
			hasSum = parseSum(line + 7, info.full.sha256, 0);
			if (!hasSum)
				return false;
		}
		else if (strncmp(line, "light-size ", 11) == 0)
			lightWrong |= !parseSize(line + 11, info.light.size, 0);
		else if (strncmp(line, "light-sha256 ", 13) == 0)
		{
			hasLightSum = parseSum(line + 13, info.light.sha256, 0);
			lightWrong |= !hasLightSum;
		}
		else if (strncmp(line, "need ", 5) == 0)
		{
			if (info.neededCount < MAX_NEEDED && parseNeeded(line + 5, info.needed[info.neededCount]))
				++info.neededCount;
			else
				lightWrong = true;
		}
	}
	int parts[3];
	if (lightWrong || !hasLightSum || info.neededCount == 0 || info.light.size < MIN_SETUP_SIZE || info.light.size >= info.full.size)
		info.light.size = 0;
	return hasSum && parseVersion(info.version, parts) && info.full.size >= MIN_SETUP_SIZE && info.full.size <= MAX_SETUP_SIZE;
}

//-------------------------------------------------------------------------------------------------
inline int percentOf(Bytes done, Bytes total)
{
	return total == 0 || done >= total ? 100 : (int)(done * 100 / total);
}

//-------------------------------------------------------------------------------------------------
inline int megabytesUp(Bytes bytes)
{
	return (int)((bytes + MEGABYTE - 1) / MEGABYTE);
}

//-------------------------------------------------------------------------------------------------
/** The speed over the last ten seconds. The time counts from the first byte that arrives, so neither the connecting nor what
	* was on the disk already is part of it, and after a pause it starts anew. */
class SpeedMeter
{
public:
	SpeedMeter() { reset(); }

	void reset()
	{
		m_count = 0;
		m_shown = 0;
		m_lastMove = 0;
		m_lastShown = 0;
	}

	/// To be called about four times a second. now: milliseconds, may wrap around
	void add(unsigned now, Bytes done)
	{
		if (m_count != 0 && done < newest().done)
			reset();	// the server began again with the whole file
		if (m_count == 0)
			m_lastMove = now;
		else if (done != newest().done)
		{
			if (m_count == 1 || now - m_lastMove >= STALL_TIME)
			{
				const Sample before = { m_lastSeen, newest().done };
				m_count = 0;
				m_shown = 0;
				push(before);
			}
			m_lastMove = now;
		}
		else if (m_count == 1)
		{
			m_lastSeen = now;
			return;	// still waiting for the first byte
		}
		m_lastSeen = now;
		const Sample sample = { now, done };
		push(sample);
		while (m_count > 2 && now - m_samples[1].time >= WINDOW)
			drop();
		const unsigned span = now - m_samples[0].time;
		if (span < FIRST_SHOWN || (m_shown != 0 && now - m_lastShown < 1000))
			return;
		const double speed = (double)(done - m_samples[0].done) * 1000.0 / span;
		m_shown = m_shown == 0 ? speed : m_shown + (speed - m_shown) * 0.3;
		m_lastShown = now;
	}

	bool isStalled() const { return m_count != 0 && m_lastSeen - m_lastMove >= STALL_TIME; }

	/// Bytes per second; 0: not known yet, or nothing arrives
	double getSpeed() const { return isStalled() ? 0 : m_shown; }

private:
	enum { WINDOW = 10000, FIRST_SHOWN = 3000, STALL_TIME = 5000, MAX_SAMPLES = 64 };
	struct Sample { unsigned time; Bytes done; };

	const Sample &newest() const { return m_samples[m_count - 1]; }
	void drop() { memmove(m_samples, m_samples + 1, --m_count * sizeof(Sample)); }
	void push(const Sample &sample)
	{
		if (m_count == MAX_SAMPLES)
			drop();
		m_samples[m_count++] = sample;
	}

	Sample m_samples[MAX_SAMPLES];
	int m_count;
	double m_shown;
	unsigned m_lastSeen, m_lastMove, m_lastShown;
};

//-------------------------------------------------------------------------------------------------
enum Phase
{
	PHASE_SEARCH,					// asks the server
	PHASE_CHECK_GAME,			// the big files of the game, before the light setup is loaded
	PHASE_DOWNLOAD,
	PHASE_CHECK_SETUP,		// the file that was loaded
};

inline void describeTimeLeft(wchar_t (&out)[64], double seconds, bool russian = true)
{
	if (seconds < 5)
		wcscpy_s(out, russian ? L"\x043E\x0441\x0442\x0430\x043B\x043E\x0441\x044C \x043D\x0435\x0441\x043A\x043E\x043B\x044C\x043A\x043E \x0441\x0435\x043A\x0443\x043D\x0434" : L"a few seconds left");
	else if (seconds < 56)
		swprintf_s(out, russian ? L"\x043E\x0441\x0442\x0430\x043B\x043E\x0441\x044C %d \x0441\x0435\x043A" : L"%d s left", ((int)seconds + 4) / 5 * 5);
	else if (seconds < 3570)
		swprintf_s(out, russian ? L"\x043E\x0441\x0442\x0430\x043B\x043E\x0441\x044C %d \x043C\x0438\x043D" : L"%d min left", ((int)seconds + 30) / 60 > 0 ? ((int)seconds + 30) / 60 : 1);
	else
		swprintf_s(out, russian ? L"\x043E\x0441\x0442\x0430\x043B\x043E\x0441\x044C %d \x0447 %d \x043C\x0438\x043D" : L"%d h %d min left", ((int)seconds + 30) / 3600, ((int)seconds + 30) % 3600 / 60);
}

/// The text of the progress box; always the same number of lines within a phase, so nothing jumps.
inline void describeProgress(wchar_t (&out)[512], Phase phase, const char *version, Bytes done, Bytes total, const SpeedMeter &meter, bool russian = true)
{
	const int percent = percentOf(done, total);
	if (phase == PHASE_SEARCH)
		wcscpy_s(out, russian ? L"\x0418\x0449\x0443 \x043D\x043E\x0432\x0443\x044E \x0432\x0435\x0440\x0441\x0438\x044E..." : L"Looking for a new version...");
	else if (phase == PHASE_CHECK_GAME)
		swprintf_s(out, russian ? L"\x041F\x0440\x043E\x0432\x0435\x0440\x044F\x044E \x0444\x0430\x0439\x043B\x044B \x0438\x0433\x0440\x044B: %d%%\n\n\x042D\x0442\x043E \x043D\x0443\x0436\x043D\x043E, \x0447\x0442\x043E\x0431\x044B \x0441\x043A\x0430\x0447\x0430\x0442\x044C \x0442\x043E\x043B\x044C\x043A\x043E \x0442\x043E, \x0447\x0442\x043E \x0438\x0437\x043C\x0435\x043D\x0438\x043B\x043E\x0441\x044C." : L"Checking the game files: %d%%\n\nThis is needed to download only what changed.", percent);
	else if (phase == PHASE_CHECK_SETUP)
		swprintf_s(out, russian ? L"\x041F\x0440\x043E\x0432\x0435\x0440\x044F\x044E \x0441\x043A\x0430\x0447\x0430\x043D\x043D\x044B\x0439 \x0444\x0430\x0439\x043B: %d%%\n\n\x041F\x043E\x0442\x043E\x043C \x0438\x0433\x0440\x0430 \x0437\x0430\x043A\x0440\x043E\x0435\x0442\x0441\x044F, \x043E\x0431\x043D\x043E\x0432\x0438\x0442\x0441\x044F \x0438 \x043E\x0442\x043A\x0440\x043E\x0435\x0442\x0441\x044F \x0441\x043D\x043E\x0432\x0430." : L"Checking the downloaded file: %d%%\n\nThen the game closes, updates and opens again.", percent);
	else
	{
		wchar_t speed[128] = L" ";
		const double perSecond = meter.getSpeed();
		if (done >= total)
			;	// the check comes next
		else if (meter.isStalled())
			wcscpy_s(speed, russian ? L"\x0421\x0435\x0440\x0432\x0435\x0440 \x043D\x0435 \x043E\x0442\x0432\x0435\x0447\x0430\x0435\x0442, \x0436\x0434\x0443..." : L"The server does not answer, waiting...");
		else if (perSecond >= 1024)
		{
			wchar_t left[64];
			describeTimeLeft(left, (double)(total - done) / perSecond, russian);
			const int tenths = (int)(perSecond * 10 / MEGABYTE);
			if (tenths >= 10)
				swprintf_s(speed, russian ? L"%d,%d \x041C\x0411/\x0441, %ls" : L"%d.%d MB/s, %ls", tenths / 10, tenths % 10, left);
			else
				swprintf_s(speed, russian ? L"%d \x041A\x0411/\x0441, %ls" : L"%d KB/s, %ls", (int)(perSecond / 1024), left);
		}
		swprintf_s(out, russian ? L"\x0421\x043A\x0430\x0447\x0438\x0432\x0430\x044E \x0432\x0435\x0440\x0441\x0438\x044E %hs: %d%%\n%d \x0438\x0437 %d \x041C\x0411\n%ls\n\n\x041F\x043E\x0442\x043E\x043C \x0438\x0433\x0440\x0430 \x0437\x0430\x043A\x0440\x043E\x0435\x0442\x0441\x044F, \x043E\x0431\x043D\x043E\x0432\x0438\x0442\x0441\x044F \x0438 \x043E\x0442\x043A\x0440\x043E\x0435\x0442\x0441\x044F \x0441\x043D\x043E\x0432\x0430." : L"Downloading version %hs: %d%%\n%d of %d MB\n%ls\n\nThen the game closes, updates and opens again.",
			version, percent, done >= total ? megabytesUp(total) : (int)(done / MEGABYTE), megabytesUp(total), speed);
	}
}
}
