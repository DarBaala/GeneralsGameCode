// Test of UpdateLogic.h alone (no game, no window, no network):
//   cl /nologo /EHsc /std:c++17 /I Core\GameEngine\Include\GameClient NMTEG\tests\update_logic.cpp
//   update_logic.exe [update.txt]      with a file it also shows what the game reads from it
// Prints every text of the progress box; the exit code is the number of failed checks.
#include "UpdateLogic.h"
#include <fcntl.h>
#include <io.h>
#include <math.h>
#include <string>
using namespace UpdateLogic;

static int s_failed = 0;
#define CHECK(x) do { if (!(x)) { ++s_failed; wprintf(L"FAILED line %d: %hs\n", __LINE__, #x); } } while (0)

static const std::string SUM(64, 'a'), HEAD = "NMTEG-UPDATE 1\nversion 3.0.1\nsize 1000000000\nsha256 " + SUM + "\n";
static const std::string LIGHT = "light-size 9000000\nlight-sha256 " + SUM + "\n", NEED = "need 879920048 " + SUM + " NMTEG64/Contra/Contra1_Data.ctr\n";

static bool parse(std::string text, Info &info) { return parseManifest(&text[0], info); }

static void testManifest()
{
	Info info;
	CHECK(parse(HEAD, info) && info.full.size == 1000000000 && info.light.size == 0);
	CHECK(parse(HEAD + LIGHT + NEED + "need 5 " + SUM + " !ZH_HD_Textures.big\n", info) && info.light.size == 9000000 && info.neededCount == 2);
	CHECK(strcmp(info.needed[0].path, "NMTEG64\\Contra\\Contra1_Data.ctr") == 0 && info.needed[0].size == 879920048 && info.needed[0].sha256[31] == 0xaa);
	CHECK(strcmp(info.needed[1].path, "!ZH_HD_Textures.big") == 0);
	// a wrong light part leaves the full setup
	const std::string wrong[] = { LIGHT, NEED, "light-size 9000000\n" + NEED, LIGHT + "need 5 " + SUM + " ..\\x\n", LIGHT + "need 5 " + SUM + " C:\\x\n",
		LIGHT + "need 5 " + SUM + " \\x\n", LIGHT + "need 5 " + SUM + " \n", LIGHT + "need 5 " + SUM + "\n", LIGHT + "need 0 " + SUM + " x\n",
		LIGHT + "need 5 abc x\n", LIGHT + "need\t5\nneed \n", LIGHT + NEED + "need 5 " + SUM + " " + std::string(96, 'x') + "\n",
		"light-size 9000000x\nlight-sha256 " + SUM + "\n" + NEED, "light-size 1000000001\nlight-sha256 " + SUM + "\n" + NEED,
		"light-size 9000000\nlight-sha256 " + SUM.substr(1) + "g\n" + NEED, LIGHT + NEED + NEED + NEED + NEED + NEED + NEED + NEED + NEED + NEED + NEED + NEED };
	for (const std::string &text : wrong)
		CHECK(parse(HEAD + text, info) && info.light.size == 0 && info.full.size == 1000000000);
	// a wrong full part is no update at all
	CHECK(!parse("", info) && !parse("<html>", info) && !parse("NMTEG-UPDATE 2\n" + HEAD, info));
	CHECK(!parse("NMTEG-UPDATE 1\nversion 3.0.1\nsize 1000000000\n" + LIGHT + NEED, info));
	CHECK(!parse("NMTEG-UPDATE 1\nversion 3.0\nsize 1000000000\nsha256 " + SUM + "\n", info));
	CHECK(!parse("NMTEG-UPDATE 1\nversion 3.0.1\nsize 3000000000\nsha256 " + SUM + "\n", info));
	CHECK(compareVersions("3.0.10", "3.0.9") == 1 && compareVersions("2.8.1", "3.0.0") == -1 && compareVersions("3.0.0", "3.0.0") == 0);
}

struct Box
{
	SpeedMeter meter;
	wchar_t text[512];
	unsigned now = 0xfffff000u;	// the clock of Windows wraps around during the test
	double done = 0;
	/// Runs like the game, four looks a second. Returns TRUE if the speed was there all the time.
	bool run(double seconds, double perSecond, Bytes total, double wobble = 0)
	{
		bool known = true;
		for (int i = 0; i < seconds * 4; ++i)
		{
			now += 250 + (i % 3) * 16;
			done += perSecond * (1 + wobble * ((i / 5) % 2 ? 1 : -1)) * (250 + (i % 3) * 16) / 1000;
			if (done > (double)total)
				done = (double)total;
			meter.add(now, (Bytes)done);
			known = known && meter.getSpeed() > 0;
		}
		describeProgress(text, PHASE_DOWNLOAD, "3.0.1", (Bytes)done, total, meter);
		return known;
	}
	void show(const wchar_t *what)
	{
		std::wstring line(text);
		for (size_t p; (p = line.find(L'\n')) != line.npos; )
			line.replace(p, 1, L" | ");
		wprintf(L"%-28ls %ls\n", what, line.c_str());
	}
};

static void testProgress()
{
	const Bytes total = 690 * MEGABYTE;
	const double speed = 4.2 * MEGABYTE;
	Box box;
	box.run(1, 0, total); box.show(L"start, no byte yet"); CHECK(box.meter.getSpeed() == 0 && !box.meter.isStalled());
	box.run(2, speed, total); box.show(L"after 2 s"); CHECK(box.meter.getSpeed() == 0);
	box.run(4, speed, total); box.show(L"after 6 s"); CHECK(fabs(box.meter.getSpeed() / speed - 1) < 0.03);
	CHECK(box.run(60, speed, total, 0.5)); box.show(L"middle, uneven"); CHECK(fabs(box.meter.getSpeed() / speed - 1) < 0.15);
	box.run(3, 0, total); box.show(L"nothing for 3 s"); CHECK(!box.meter.isStalled());
	box.run(5, 0, total); box.show(L"nothing for 8 s"); CHECK(box.meter.isStalled() && wcsstr(box.text, L"\x0441\x0435\x043A") == nullptr);
	box.run(2, speed, total); box.show(L"goes on, 2 s"); CHECK(box.meter.getSpeed() == 0 && !box.meter.isStalled());
	box.run(3, speed, total); box.show(L"goes on, 5 s"); CHECK(fabs(box.meter.getSpeed() / speed - 1) < 0.05);
	box.run(60, 300 * 1024, total); box.show(L"slow line");
	box.run((total - box.done) / speed - 20, speed, total); box.show(L"near the end");
	box.run(17, speed, total); box.show(L"last seconds");
	box.run(10, speed, total); box.show(L"all there"); CHECK(wcsstr(box.text, L"100%") != nullptr);

	Box again;	// 500 MB are on the disk already
	again.done = 500.0 * MEGABYTE;
	again.run(3, 0, total); again.show(L"continued at 500 MB"); CHECK(wcsstr(again.text, L"72%") != nullptr && again.meter.getSpeed() == 0);
	again.run(5, speed, total); again.show(L"continued, 5 s"); CHECK(fabs(again.meter.getSpeed() / speed - 1) < 0.05);
	again.done = 0;	// the server sends everything again
	again.run(1, 0, total); CHECK(again.meter.getSpeed() == 0);
	again.run(5, speed, total); again.show(L"from 0 again, 5 s"); CHECK(fabs(again.meter.getSpeed() / speed - 1) < 0.05);

	Box waiting;
	waiting.run(7, 0, total); waiting.show(L"server never answers"); CHECK(waiting.meter.isStalled());

	SpeedMeter none;
	const Bytes game = 2100240311ull;
	for (Bytes done : { (Bytes)0, game / 2, game - 1, game })
	{
		describeProgress(box.text, PHASE_CHECK_GAME, "3.0.1", done, game, none); box.show(L"game files");
		CHECK((wcsstr(box.text, L"100%") != nullptr) == (done == game));
	}
	describeProgress(box.text, PHASE_CHECK_SETUP, "3.0.1", total / 3, total, none); box.show(L"setup file");
	const double times[] = { 0, 4.9, 5, 42, 55.9, 56, 89, 91, 3569, 3570, 7260, 400000 };
	for (double seconds : times)
	{
		wchar_t left[64];
		describeTimeLeft(left, seconds);
		wprintf(L"%.1f s: %ls\n", seconds, left);
	}
}

int main(int argc, char **argv)
{
	_setmode(_fileno(stdout), _O_U8TEXT);
	testManifest();
	testProgress();
	FILE *file = nullptr;
	if (argc > 1 && fopen_s(&file, argv[1], "rb") == 0)
	{
		char text[2048] = "";
		const size_t length = fread(text, 1, sizeof(text), file);
		fclose(file);
		CHECK(length < 2047);	// the versions 2.7.0 to 2.8.1 read no more
		text[2047] = 0;
		Info info;
		CHECK(parseManifest(text, info));
		wprintf(L"%hs: %u bytes, version %hs, full %llu, light %llu\n", argv[1], (unsigned)length, info.version, info.full.size, info.light.size);
		for (int i = 0; i < info.neededCount; ++i)
			wprintf(L"  needs %llu %hs\n", info.needed[i].size, info.needed[i].path);
	}
	wprintf(L"failed checks: %d\n", s_failed);
	return s_failed;
}
