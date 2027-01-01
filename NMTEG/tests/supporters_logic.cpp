// Test of SupportersLogic.h alone (no game, no window, no network):
//   cl /nologo /EHsc /std:c++17 /I Core\GameEngine\Include\GameClient NMTEG\tests\supporters_logic.cpp
//   supporters_logic.exe [supporters.txt] [today as 20270101]      with a file it also shows the names that the game reads from it
// The exit code is the number of failed checks.
#include "SupportersLogic.h"
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <windows.h>
using namespace SupportersLogic;

static int s_failed = 0;
#define CHECK(x) do { if (!(x)) { ++s_failed; wprintf(L"FAILED line %d: %hs\n", __LINE__, #x); } } while (0)

static const std::string HEAD = "# comment\n", DAY = "2027-02-01\t";

static bool read(const std::string &text, Names &names, int today = 0) { return parse(text.data(), text.size(), today, names); }

/// The one name of a list with this nick, "?" when there is none.
static std::wstring one(const std::string &nick)
{
	Names names;
	return read(HEAD + DAY + nick + "\n" + DAY + "x\n", names) && names.size() == 2 ? names[0] : L"?";
}

static void testList()
{
	Names n;
	CHECK(read(HEAD + "2027-02-01\tSam McQueen\r\n\r\n# x\r\n2027-01-30\t\xD0\xA8\xD0\xB0 \xD0\x9C\xD0\xB8\xD0\xBB\xD1\x8C", n) && n.size() == 2 && n[0] == L"Sam McQueen" && n[1] == L"\x428\x430 \x41C\x438\x43B\x44C");
	CHECK(read("\xEF\xBB\xBF" + HEAD + DAY + "a\n", n) && n.size() == 1);
	// the last day itself still counts
	const std::string two = HEAD + "2027-02-01\ta\n2027-01-30\tb\n";
	CHECK(read(two, n, 20270130) && n.size() == 2);
	CHECK(read(two, n, 20270131) && n.size() == 1 && n[0] == L"a");
	CHECK(read(two, n, 20270201) && n.size() == 1);
	CHECK(read(two, n, 20270202) && n.empty());
	// a list without people is a list, other things are none
	CHECK(read(HEAD, n) && n.empty());
	CHECK(read("#", n) && n.empty());
	CHECK(!read("", n) && !read("\n", n) && !read("404: Not Found", n) && !read("<!DOCTYPE html>\n<html>", n) && !read(DAY + "a\n", n));
	CHECK(!read(HEAD + "2027-02-01 a\nfoo\n", n) && !read(HEAD + "<html>\n", n));
	CHECK(!read(HEAD + std::string(MAX_FILE_SIZE, '#'), n));
	CHECK(read(HEAD + std::string(MAX_FILE_SIZE - HEAD.size(), '#'), n));
	// wrong lines are left out, the others stay
	CHECK(read(HEAD + "2027-2-1\ta\n2027-13-01\tb\n2027-01-00\tc\n1999-01-01\td\n\te\n" + DAY + "\n" + DAY + "  \t\n" + DAY + "good\n2027-02-01x\tf\n", n) && n.size() == 1 && n[0] == L"good");
	std::string many = HEAD;
	for (int i = 0; i < 700; ++i)
		many += DAY + std::to_string(i) + "\n";
	CHECK(read(many, n) && n.size() == MAX_NAMES && n[0] == L"0" && n[499] == L"499");
}

static void testNick()
{
	CHECK(one("  a \t b  ") == L"a b");
	CHECK(one("%s%n%ls") == L"%s%n%ls");
	CHECK(one(std::string(200, 'w')) == std::wstring(MAX_LETTERS, L'w'));
	CHECK(one(std::string(39, 'w') + " ww") == std::wstring(39, L'w'));
	CHECK(one(std::string("a\0b\x01\x1b[0m\x7f", 9)) == L"ab[0m");
	CHECK(one("a\xE2\x80\xAE" "b\xE2\x80\x8B\xEF\xBB\xBF") == L"ab");			// turns the direction, has no width
	CHECK(one("a\xF0\x9F\x98\x80 b") == L"a b");													// a small picture
	CHECK(one("\xF0\x9F\x98\x80") == L"?");
	CHECK(one("a\xFF\xC3(\xE2\x82" "b\xC0\xAF\xED\xA0\x80z\xD0") == L"a(bz");		// broken
	CHECK(one("\xD0\xB8\xCC\x86") == L"\x438\x306");													// one sign over a letter stays
	CHECK(one("a\xCC\x86\xCC\x86\xCC\x86\xCC\x86" "b") == L"a\x306" L"b");
	CHECK(one("\xCC\x86" "a") == L"a");
	CHECK(one("a\xC2\xA0\xE3\x80\x80" "b") == L"a b");
}

/// Random bytes: nothing may be read behind the end, and what comes out keeps the limits.
static void testRubbish()
{
	static const char pieces[] = "2027-02-01\t\n\r# \xD0\xA8\xE2\x80\xAE\xF0\x9F\x98\x80\xCC\x86%sw\xFF";
	srand(1);
	// the text ends at the end of a page with nothing behind it: reading further would end the test
	char *const pageEnd = (char *)VirtualAlloc(nullptr, 0x2000, MEM_RESERVE, PAGE_READWRITE) + 0x1000;
	VirtualAlloc(pageEnd - 0x1000, 0x1000, MEM_COMMIT, PAGE_READWRITE);
	for (int round = 0; round < 200000; ++round)
	{
		const size_t length = rand() % 120;
		char *const text = pageEnd - length;
		for (size_t i = 0; i < length; ++i)
			text[i] = rand() % 4 != 0 ? pieces[rand() % (sizeof(pieces) - 1)] : (char)rand();
		if (length > 13 && rand() % 2 != 0)
			memcpy(text, "#\n2027-02-01\t", 13);
		Names names;
		parse(text, length, 0, names);
		for (const std::wstring &name : names)
		{
			bool ok = !name.empty() && name.size() <= MAX_LETTERS && name.front() != L' ' && name.back() != L' ';
			for (const wchar_t c : name)
				ok = ok && c >= 0x20 && !isUnwanted(c) && !(c >= 0xD800 && c <= 0xDFFF);
			if (!ok)
			{
				CHECK(!"limits");
				return;
			}
		}
	}
}

int main(int argc, char **argv)
{
	_setmode(_fileno(stdout), _O_U8TEXT);
	testList();
	testNick();
	testRubbish();
	if (argc > 1)
	{
		static char text[MAX_FILE_SIZE + 1];
		FILE *const file = fopen(argv[1], "rb");
		const size_t length = file != nullptr ? fread(text, 1, sizeof(text), file) : 0;
		Names names;
		const bool isList = parse(text, length, argc > 2 ? atoi(argv[2]) : 0, names);
		wprintf(L"%hs: %hs, %d names\n", argv[1], isList ? "a list" : "no list", (int)names.size());
		for (const std::wstring &name : names)
			wprintf(L"  %ls\n", name.c_str());
	}
	wprintf(L"%d failed\n", s_failed);
	return s_failed;
}
