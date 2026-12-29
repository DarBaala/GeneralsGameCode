// Test of FocusLogic.h alone (no game, no window, nothing of the desktop is touched):
//   cl /nologo /EHsc /std:c++17 /I Core\GameEngine\Include\Common NMTEG\tests\focus_logic.cpp
// A small imitation of the desktop drives the guard like FocusGuard.cpp does; the exit code is the number of failed checks.
#include "FocusLogic.h"
#include <stdio.h>
using namespace FocusLogic;

static int s_failed = 0;
#define CHECK(x) do { if (!(x)) { ++s_failed; printf("FAILED line %d: %s\n", __LINE__, #x); } } while (0)

struct Desktop
{
	Guard guard;
	Time now = 1000000, activeSince = 1000000;
	View view = {};
	bool active = true, shown = true, refuses = false, own = false;
	int takes = 0, minimized = 0;

	void act(Action action)
	{
		if (action == TAKE_BACK) { ++takes; if (!refuses) come(); }
		if (action == MINIMIZE) { ++minimized; shown = false; }
		if (action == LEAVE) shown = false;
	}
	void come() { active = shown = true; guard.returned(); }
	void restore() { come(); activeSince = now; view = View(); }
	void lose() { active = false; act(guard.lost(now, view, now - activeSince < EARLY_MS, own)); }
	void run(Time ms) { for (Time end = now + ms; now < end; ) { now += 100; if (guard.isWaiting()) act(guard.step(now, view)); } }
};

int main()
{
	{	// a program takes the front once, soon after the start or much later
		for (int late = 0; late < 2; ++late)
		{
			Desktop d; d.now += late ? 60000 : 500; d.lose();
			CHECK(d.shown && d.guard.isWaiting()); d.run(1000);
			CHECK(d.active && d.shown && d.takes == 1 && d.minimized == 0);
		}
	}
	{	// it comes back by itself: nothing is done
		Desktop d; d.lose(); d.run(200); d.come(); d.run(5000);
		CHECK(d.takes == 0 && d.minimized == 0 && d.active);
	}
	{	// the player switched: at once, and never taken back
		Desktop d; d.view.player = true; d.lose();
		CHECK(!d.shown && d.minimized == 1 && d.guard.getReason() == PLAYER_SWITCHED); d.run(60000);
		CHECK(d.takes == 0 && !d.active);
	}
	{	// the key is seen only after the loss
		Desktop d; d.lose(); d.run(100); d.view.player = true; d.run(100);
		CHECK(d.takes == 0 && !d.shown);
	}
	{	// Windows refuses: the desktop comes up after a moment and nothing more is tried
		Desktop d; d.refuses = true; d.lose(); d.run(60000);
		CHECK(d.takes == 3 && d.minimized == 1 && d.guard.getReason() == NOT_BACK);
	}
	{	// lost through the change of the display mode and refused: the picture stays for a click of the player
		Desktop d; d.refuses = d.own = true; d.view.shell = true; d.now += 60000; d.lose(); d.run(9000);
		CHECK(d.shown && d.minimized == 0); d.come(); d.run(60000); CHECK(d.active && d.shown && d.minimized == 0);
		d.lose(); d.run(9000); d.view.player = true; d.run(100); CHECK(!d.shown && d.guard.getReason() == PLAYER_SWITCHED);
		d.restore(); d.lose(); d.run(60000); CHECK(!d.shown && d.minimized == 2 && d.guard.getReason() == NOT_BACK);
	}
	{	// a program that insists wins after three tries, and once more after each return by the player
		Desktop d;
		for (int round = 1; round <= 2; ++round)
		{
			for (int i = 0; i < 20 && d.shown; ++i) { d.now += 200; d.lose(); d.run(700); }
			CHECK(d.takes == 3 * round && d.minimized == round && !d.shown && d.guard.getReason() == TOO_OFTEN);
			d.run(5000); CHECK(d.takes == 3 * round); d.restore();
		}
	}
	{	// rare losses are never too many
		Desktop d;
		for (int i = 0; i < 20; ++i) { d.now += 20000; d.lose(); d.run(700); }
		CHECK(d.takes == 20 && d.minimized == 0);
	}
	{	// the shell: sent back early, later it may be the wish of the player
		Desktop d; d.view.shell = true; d.lose(); d.run(1000); CHECK(d.takes == 1 && d.active);
		d.now += 60000; d.lose(); CHECK(d.shown); d.run(600);
		CHECK(d.takes == 1 && !d.shown && d.guard.getReason() == WINDOWS_ASKS);
	}
	{	// a question of the firewall gets the screen: early, later and after a change of the display mode
		for (int i = 0; i < 3; ++i)
		{
			Desktop d; d.now += i == 1 ? 60000 : 500; d.own = i == 2; d.view.asks = true; d.lose(); CHECK(d.shown); d.run(600);
			CHECK(d.takes == 0 && !d.shown && d.guard.getReason() == WINDOWS_ASKS); d.run(60000); CHECK(d.takes == 0);
		}
	}
	{	// it comes while the game still tries to get the front back from another program
		Desktop d; d.refuses = d.own = true; d.lose(); d.run(2000); CHECK(d.shown && d.takes > 0);
		const int before = d.takes; d.view.asks = true; d.run(700);
		CHECK(d.takes == before && !d.shown && d.guard.getReason() == WINDOWS_ASKS);
	}
	{	// it is gone again at once: nothing stays from it
		Desktop d; d.view.asks = true; d.lose(); d.run(300); d.view.asks = false; d.run(300);
		CHECK(d.takes == 1 && d.active && d.shown);
	}
	{	// the watchdog minimized the window: it stays there
		Desktop d; d.view.minimized = true; d.lose(); d.run(60000);
		CHECK(d.takes == 0 && d.minimized == 0 && !d.shown && d.guard.getReason() == MINIMIZED_BY_OTHER);
	}
	printf(s_failed ? "%d checks failed\n" : "all checks passed\n", s_failed);
	return s_failed;
}
