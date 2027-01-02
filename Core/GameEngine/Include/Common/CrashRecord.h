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

// TheSuperHackers @feature The record of a run: <user data>\CrashDumps\lastrun_<pid>.txt says what the game was doing
// (mode, map, frame) and how it ended: state=clean_exit after a normal end, state=fatal with the reason after a fatal
// error. A run that ended without either was ended from outside or by an error that no handler saw. The format is
// described in the interface of the crash reporter (NMTEGReport.exe), which this also starts when it lies next to the game.
// Nothing here sends anything anywhere, and nothing waits for the reporter.

#pragma once

struct _EXCEPTION_POINTERS;

namespace CrashRecord
{
	/// Opens the record and writes state=running. Starts the reporter if it is there. Call once, early.
	void init(const char *userDataDir);

	/// TRUE when the next update would be written: at most once per second.
	bool isDue();
	/// The current state of the game. Cheap to call when isDue() said so.
	void update(unsigned int frame, const char *mode, const char *map, const char *replay);
	/// Reads frame, mode, map and replay from the game and calls update() when it is due. Call once per frame.
	void updateFromGame();

	/// Returns a short text about the graphics device for the record of a fatal error, or nullptr.
	typedef const char *(*DeviceStatusFunction)();
	void setDeviceStatusFunction(DeviceStatusFunction function);
	/// What the graphics card was drawing when it was lost, asked for once after the record with the cause is written.
	void setDeviceTrailFunction(DeviceStatusFunction function);
	/// TRUE when this version lost the graphics card on this computer before: the drawing steps are recorded (they cost speed) until
	/// DEVICE_TRAIL_MATCHES matches went well. The note about it is the file gpu_lost.txt beside the records.
	bool isDeviceTrailWanted(unsigned int *cleanMatches);
	/// Gives the desktop its own display mode back after the first fatal error. Runs on its own thread, waited for at most 2 seconds.
	typedef void (*DisplayRestoreFunction)();
	void setDisplayRestoreFunction(DisplayRestoreFunction function);

	/// The graphics cards of the computer in one line, when none of them could be used. Written with the next update.
	void setCards(const char *text);

	/// A fatal error: writes state=fatal with the reason at once. Safe to call from any thread and from an exception filter.
	void fatal(const char *reason, const char *where);
	/// A fatal exception: the reason comes from the exception record, the place from its address.
	void fatalException(const _EXCEPTION_POINTERS *e_info, const char *note, unsigned long threadId);
	/// The files of the dumps written for the fatal error, or nullptr.
	void setDumps(const char *smallDump, const char *fullDump);
	/// TRUE once a fatal error was written.
	bool isFatal();

	/// The very last thing of a normal end. Exit code 0 writes state=clean_exit, others state=fatal unless that was written already.
	/// An end before the game began gives its reason (end=...): the end of a second start is no error and no crash report.
	void finish(int exitCode, const char *endReason = nullptr);

	/// Gives the calling thread room to handle its own stack overflow.
	void guardThreadStack();

	/// Why the match stands right now (frame, since when, who is silent), or nullptr when it runs. Written with the next update.
	void setStall(const char *text);

	/// Starts the watchdog on the main thread: see the watchdog in CrashRecord.cpp. Also watches the memory limit.
	void startWatchdog();
	/// The main thread came round to the Windows messages. Call it from the message loop.
	void heartbeat();
	/// A map or a save loads: the watchdog waits longer.
	void setLoading(bool loading);
	/// The game window, for the watchdog.
	void setWindow(void *window);
	/// The limit of the game's own memory (private bytes) in MB; 0 = none.
	void setMemoryLimitMB(unsigned limit);
	unsigned getMemoryLimitMB();
}
