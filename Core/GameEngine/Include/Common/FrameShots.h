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

#pragma once

// TheSuperHackers @feature Frame shots save the rendered image at given logic frames, so that replay runs
// can be compared and timed without a person. Command line: -shotFrames <list> -shotDir <path> -shotExit.
// Client side only: nothing here touches the game logic state, its random generator, the CRC or the recorder.
class FrameShots
{
public:
	static void setFrames(const char *commaSeparatedFrames); ///< Logic frame numbers, for example "300,900,1800".
	static void setDirectory(const char *path); ///< Output folder, created if missing. Default: user data folder + "FrameShots".
	static void setExitWhenDone(Bool exitWhenDone); ///< Quit through the normal quit path after the last listed frame was written.

	static void setNoImage(Bool noImage); ///< Write the frames.csv rows but no image files (-shotNoImage). Cheap for long timing runs.

	/// Test saves: -saveFrames <list> writes a save game when the logic reaches each listed frame, as the save menu does, to
	/// Save\frame_<8 digits>.sav in the user data folder, and a row per save to saves.csv in the shot folder. Frames that a
	/// game starts after (for example in a loaded save) are skipped. With -shotExit, list a shot frame after the last save frame.
	/// Load a save without the menus with the existing -loadsave <file>.
	static void setSaveFrames(const char *commaSeparatedFrames);

	/// -reloadFrame <n>: saves the running battle at logic frame n and loads that save again in the same process, with the
	/// random seed of -seed. Together with -loadsave this checks that a battle continues identically on every computer.
	static void setReloadFrame(UnsignedInt frame);

	/// Test input: -testInput "<kind>:<arg>@<from>-<to>[;...]" injects the raw messages a device would create while the logic frame
	/// is in [from,to). Kinds: key:left|right|up|down, rmb:<dx>,<dy> (right button drag from the screen center), edge:left|right|up|down.
	static void setTestInput(const char *specs);
	/// Test input: a translator that prints the raw key messages and the command map messages it sees, or nullptr without -testInput.
	static class GameMessageTranslator *createInputSpy(const char *label);
	static void setTestLogicFps(Int fps); ///< -testLogicFps: forces the logic time scale fps while a game runs (1000000 = as fast as possible). Test only.
	static Bool isUnlimitedSpeedTest(); ///< -testLogicFps asks for more than a match can ever need: network matches don't wait for the clock then.
	static void injectTestInput(); ///< Call once per client update after the device messages were appended to the stream.

	/// Network matches between copies of the game on this computer: "-skirmish <map> -skirmishAI <n> -lanTest <slot>/<players>[/<net>[/<observer>]]"
	/// joins such a match without the menus. Copy <slot> has the address 127.0.<net>.<slot + 1>. The copies order their first unit
	/// around. The player in slot <observer> watches.
	static void setLanTest(const char *slotAndPlayers);
	static Int getLanTestSlot() { return s_lanTestSlot; } ///< -1 without -lanTest.
	/// -roomTest: the slot follows the number that the room gave to this copy.
	static void setLanTestSlot(Int slot) { s_lanTestSlot = slot; }
	static Int getLanTestPlayers() { return s_lanTestPlayers; }
	static Int getLanTestNet() { return s_lanTestNet; }
	static Int getLanTestObserver() { return s_lanTestObserver; } ///< The slot that watches, -1 without one.
	/// -lanTestAI: with -lanTest the computer plays the slots of the copies too, on every copy alike, so that the match is a real fight.
	static void setLanTestAI() { s_lanTestAI = TRUE; }
	static Bool isLanTestAI() { return s_lanTestAI; }

	/// -desyncFrames <list>: damages the match of this copy only at the listed logic frames, so that a mismatch follows.
	static void setDesyncFrames(const char *commaSeparatedFrames);

	/// -desyncKind <list>: what the n-th desync frame damages, for example "pos,money+seed": kill (the default: kills a unit, adds
	/// money, uses a random number), pos, health, money, ai, seed, missing, extra, transport, production.
	static void setDesyncKinds(const char *kinds);

	/// -spotSetup <frame>: every copy puts a transport with two passengers into the match at this frame, the same everywhere.
	static void setSpotSetupFrame(UnsignedInt frame);
	/// -recoilTest <frame>: every copy puts two Humvees into the match between two logic updates. One drives a bit and stops,
	/// the other stands next to an enemy command center and is told to attack it 60 frames later, without moving.
	static void setRecoilTestFrame(UnsignedInt frame);
	/// -crashTest <kind>:<frame>: ends the game on purpose at that logic frame, to see what each kind of fatal error leaves behind.
	/// Kinds: av, stack, purecall, invparam, terminate, abort, heap, fastfail, thread, throw, exit.
	static void setCrashTest(const char *kindAndFrame);
	static void setStartTest(const char *kind) { s_startTest = kind; } ///< -startTest oldcard|nodriver|othercard|later: Direct3D 12 does not start; refuse0|refuse1: one of two cards is refused.
	static const char *getStartTest() { return s_startTest; } ///< nullptr without -startTest.
	static Bool isUnattended() { return s_enabled || s_lanTestSlot >= 0; } ///< Nobody may be there to close a dialog.
	static void setRemoveDeviceFunction(void (*function)()); ///< for -crashTest gpu:<frame>
	/// -soak <frames>[:<matches>]: a status line every 1800 frames (slowest frame, objects, players, memory). The match ends
	/// at this frame or 300 frames after it is won; then the next command line skirmish starts in the same process, with the
	/// seed one higher and the sides moved on by one, until so many matches are played. Then the game quits.
	static void setSoak(const char *framesAndMatches);
	/// -skirmishSides <list>: the factions of the slots of -skirmish and -lanTest, comma separated, for example
	/// "FactionAmericaLaserGeneral,FactionGLAToxinGeneral". Slot i takes entry i (plus the match number of -soak).
	static void setSkirmishSides(const char *commaSeparatedSides);
	static AsciiString getSkirmishSide(Int slot, const char *fallback);
	/// -skirmishStarts / -skirmishTeams <list>: start position (0 = Player_1_Start) and team of the computer players of -skirmish,
	/// comma separated numbers; without a list the players stand in order and have no team.
	static void setSkirmishStarts(const char *commaSeparated);
	static void setSkirmishTeams(const char *commaSeparated);
	static Int getSkirmishStart(Int slot);
	static Int getSkirmishTeam(Int slot);
	/// -botLog <frames>: every so many frames a line for each computer player: what it owns, what it builds and why not.
	static void setBotLog(Int frames);
	static Bool isSoakRestartPending();

	/// -spotTest <list>: writes the spot repair table at the listed frames to Save\spot_<frame>.tbl; -spotSelfTest also loads every
	/// object again from its own data there and reports what changed.
	static void setSpotTestFrames(const char *commaSeparatedFrames);
	static void setSpotSelfTest(Bool on);
	/// -spotTestAfter <list>: the same, the listed numbers of frames after each spot repair.
	static void setSpotTestAfter(const char *commaSeparatedFrames);

	/// -lanLoss <percent>: loses this share of the received packets.
	static void setTestPacketLoss(Int percent);
	/// -spotTestStop <phase>:<seconds>: in a spot repair, this copy stops for so many seconds (0: quits at once, like a crash)
	/// at phase 1 (table made), 2 (tables and packet exchanged) or 3 (packet loaded, before the wait for everybody).
	/// Phase 4: the load of the packet stops half way, after the first object, as if its data could not be read.
	static void setSpotTestStop(const char *phaseAndSeconds);
	static void spotTestStop(Int phase);
	static Bool spotTestBreakLoad();
	static Bool isTestPacketLost();

	static Bool isEnabled() { return s_enabled; }

	/// Ends a command line started game that cannot run (for example the -file map does not exist): logs the
	/// message, shows it in a message box unless frame shots are on (unattended runs must not block), and makes the
	/// engine quit with a non-zero exit code, see getFailureExitCode().
	static void failStartup(const char *message, Int exitCode);
	static Int getFailureExitCode() { return s_failureExitCode; } ///< 0 unless failStartup was called.

	static void onLogicUpdated(); ///< Call after every regular logic update.
	static void onClientUpdated(); ///< Call once per engine update, after the client update that draws.

private:
	static void beginGame();
	static void capture(UnsignedInt listedFrame);
	static Bool prepareOutput();
	static void exitGame();
	static void writeSave(UnsignedInt frame);
	static void reloadSave(UnsignedInt frame);
	static void updateEnabled();
	static void breakSync(UnsignedInt frame);
	static void breakSync(UnsignedInt frame, const AsciiString &kind);
	static void setUpSpotTest(UnsignedInt frame);
	static void runSpotTest(UnsignedInt frame);
	static void giveLanTestOrders();

	static Bool s_enabled;
	static Int s_failureExitCode;
	static Int s_lanTestSlot;
	static const char *s_startTest;
	static Int s_lanTestPlayers;
	static Int s_lanTestNet;
	static Int s_lanTestObserver;
	static Bool s_lanTestAI;
};
