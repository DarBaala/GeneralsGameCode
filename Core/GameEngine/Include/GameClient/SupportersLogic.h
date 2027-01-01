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

// The part of Supporters that needs neither the game nor a network: it reads the list. The text may come from the network, so
// nothing in it is trusted. No game headers here, so that NMTEG/tests/supporters_logic.cpp can test it alone.

#pragma once

#include <string.h>
#include <string>
#include <vector>

namespace SupportersLogic
{
enum
{
	MAX_FILE_SIZE = 64 * 1024,
	MAX_NAMES = 500,
	MAX_LETTERS = 40,
};

typedef std::vector<std::wstring> Names;

/// "2027-02-01" to 20270201, 0 for anything else.
inline int parseDay(const char *text, size_t length)
{
	if (length != 10)
		return 0;
	int numbers[3] = { 0, 0, 0 };
	int part = 0;
	for (size_t i = 0; i < length; ++i)
	{
		const char c = text[i];
		if (i == 4 || i == 7)
		{
			if (c != '-')
				return 0;
			++part;
		}
		else if (c >= '0' && c <= '9')
			numbers[part] = numbers[part] * 10 + (c - '0');
		else
			return 0;
	}
	if (numbers[0] < 2000 || numbers[1] < 1 || numbers[1] > 12 || numbers[2] < 1 || numbers[2] > 31)
		return 0;
	return numbers[0] * 10000 + numbers[1] * 100 + numbers[2];
}

/// Takes one letter of UTF-8 from the text. 0xFFFFFFFF: broken, one byte is skipped.
inline unsigned takeLetter(const unsigned char *&at, const unsigned char *end)
{
	const unsigned first = *at++;
	if (first < 0x80)
		return first;
	const int more = first >= 0xC2 && first <= 0xDF ? 1 : first >= 0xE0 && first <= 0xEF ? 2 : first >= 0xF0 && first <= 0xF4 ? 3 : 0;
	if (more == 0 || end - at < more)
		return 0xFFFFFFFF;
	unsigned letter = first & (0x3F >> more);
	for (int i = 0; i < more; ++i)
	{
		if ((at[i] & 0xC0) != 0x80)
			return 0xFFFFFFFF;
		letter = (letter << 6) | (at[i] & 0x3F);
	}
	const bool isLongForm = (more == 2 && letter < 0x800) || (more == 3 && letter < 0x10000);
	if (isLongForm || letter > 0x10FFFF || (letter >= 0xD800 && letter <= 0xDFFF))
		return 0xFFFFFFFF;
	at += more;
	return letter;
}

inline bool isBlank(unsigned letter)
{
	return letter == ' ' || letter == '\t' || letter == 0xA0 || letter == 0x1680 || (letter >= 0x2000 && letter <= 0x200A)
		|| letter == 0x2028 || letter == 0x2029 || letter == 0x202F || letter == 0x205F || letter == 0x3000;
}

/// Letters that would change how the rest is drawn, or that nobody can see. Above 0xFFFF (small pictures) the font has nothing.
inline bool isUnwanted(unsigned letter)
{
	return letter < 0x20 || (letter >= 0x7F && letter <= 0x9F) || letter == 0xAD || letter == 0x61C || letter == 0x180E
		|| (letter >= 0x200B && letter <= 0x200F) || (letter >= 0x202A && letter <= 0x202E) || (letter >= 0x2060 && letter <= 0x206F)
		|| (letter >= 0xE000 && letter <= 0xF8FF) || (letter >= 0xFE00 && letter <= 0xFE0F) || letter == 0xFEFF || letter >= 0xFFF0;
}

/// A sign that stands over the letter before it. Many of them on one letter would reach over the other lines.
inline bool isMark(unsigned letter)
{
	return (letter >= 0x300 && letter <= 0x36F) || (letter >= 0x483 && letter <= 0x489) || (letter >= 0x1AB0 && letter <= 0x1AFF)
		|| (letter >= 0x1DC0 && letter <= 0x1DFF) || (letter >= 0x20D0 && letter <= 0x20FF) || (letter >= 0xFE20 && letter <= 0xFE2F);
}

inline std::wstring readName(const char *text, size_t length)
{
	const unsigned char *at = (const unsigned char *)text;
	const unsigned char *const end = at + length;
	std::wstring name;
	bool blank = false;
	bool lastIsMark = true;	// none may come first
	while (at < end && name.size() < MAX_LETTERS)
	{
		const unsigned letter = takeLetter(at, end);
		if (isBlank(letter))
		{
			blank = !name.empty();
			continue;
		}
		const bool mark = isMark(letter);
		if (isUnwanted(letter) || (mark && (lastIsMark || blank)))
			continue;
		if (blank)
		{
			if (name.size() + 2 > MAX_LETTERS)
				break;
			name += L' ';
		}
		blank = false;
		name += (wchar_t)letter;
		lastIsMark = mark;
	}
	return name;
}

/** Reads the list: "#" starts a comment, every other line is the last day, a tab and the nick. The order of the lines stays.
	* today: as from parseDay, people whose last day is over are left out. 0: the day is not looked at.
	* FALSE: this is no such list (the page of a server with an error, for example). A list without people is one. */
inline bool parse(const char *text, size_t length, int today, Names &names)
{
	names.clear();
	if (length > MAX_FILE_SIZE)
		return false;
	if (length >= 3 && memcmp(text, "\xEF\xBB\xBF", 3) == 0)
	{
		text += 3;
		length -= 3;
	}
	if (length == 0 || text[0] != '#')
		return false;	// the file begins with a comment
	size_t good = 0;
	size_t bad = 0;
	const char *const end = text + length;
	while (text < end)
	{
		const char *lineEnd = (const char *)memchr(text, '\n', end - text);
		if (lineEnd == nullptr)
			lineEnd = end;
		const char *const line = text;
		size_t lineLength = lineEnd - line;
		text = lineEnd < end ? lineEnd + 1 : end;
		while (lineLength > 0 && (line[lineLength - 1] == '\r' || line[lineLength - 1] == ' ' || line[lineLength - 1] == '\t'))
			--lineLength;
		if (lineLength == 0 || line[0] == '#')
			continue;
		const char *const tab = (const char *)memchr(line, '\t', lineLength);
		const int day = tab != nullptr ? parseDay(line, tab - line) : 0;
		if (day == 0)
		{
			++bad;
			continue;
		}
		const std::wstring name = readName(tab + 1, line + lineLength - (tab + 1));
		if (name.empty())
		{
			++bad;
			continue;
		}
		++good;
		if (day >= today && names.size() < MAX_NAMES)
			names.push_back(name);
	}
	return good > 0 || bad == 0;
}
}
