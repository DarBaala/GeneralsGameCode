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

// TheSuperHackers @feature The log of a run and the disk writer of the game.
//
// <user data>\Logs\run_<date>_<time>_pid<pid>.txt gets short lines with the time and the logic frame: the start of a match,
// stalls and who is silent, players leaving, mismatches and repairs, the way back to the menu and why, and every 10 seconds
// the frame, the memory and the frame rate. Only slot numbers are written, no names and no addresses.
//
// One background thread does all the disk work of the game that has to survive a hard reset of the computer: the lines of
// the log, the record of the run (CrashRecord) and the replay. It forces them to the disk with FlushFileBuffers, an event at
// once and the replay every few seconds, so that a slow disk never stops the match. Lines wait in a bounded queue; a line
// that finds the queue full is counted, and the count is written with the next line.
//
// This protects against losing the logs when the game or Windows is ended. It cannot help when the disk itself stops
// taking writes; then the logs of the other players still show what happened.

#pragma once

namespace MatchLog
{
	/// Opens the log of this run and starts the writer thread. Keeps the logs of the last runs and removes older ones.
	void init(const char *userDataDir);
	/// Writes everything that is queued, forces it to the disk and stops the writer thread.
	void shutdown();

	/// An event: one line with time and frame, forced to the disk at once by the writer thread. Never blocks.
	void event(const char *format, ...);
	/// The line every 10 seconds; the game calls it once per frame, it does the work only when it is due.
	void periodic(unsigned int frame, float framesPerSecond, float longestFrameMs, const char *network);
	/// TRUE when the next periodic call writes the line, so the caller collects its text only then.
	bool isPeriodicDue();

	/// The logic frame written with every line.
	void setFrame(unsigned int frame);

	/// The replay that is being recorded: the writer forces it to the disk every few seconds. The handle is duplicated.
	void setReplayFile(void *osHandle);
	void clearReplayFile();

	/// The record of the run: the writer writes it to a new file, forces it and replaces the old one, so a reset never leaves
	/// half a record. The text is copied.
	void writeRecordFile(const wchar_t *path, const char *text, unsigned int length);
	/// The same on the calling thread, for a fatal error. Waits for the writer at most a little.
	void writeRecordFileNow(const wchar_t *path, const char *text, unsigned int length);

	/// A small private file of the game (the return into a match): written to a new file, forced and put in place of the old
	/// one by the writer thread, or deleted by it. The latest call counts. A failed write is one line in the log.
	void writeSideFile(const wchar_t *path, const void *data, unsigned int length);
	void deleteSideFile(const wchar_t *path);

	/// Test: the writer waits this long before each disk write (-logDelay).
	void setTestDelay(int milliseconds);

	/// The path of the log of this run, or an empty text.
	const char *getPath();
}
