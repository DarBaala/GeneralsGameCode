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

#include "Common/CrashRecord.h"
#include "Common/GlobalData.h"
#include "Common/Recorder.h"
#include "GameLogic/GameLogic.h"

// TheSuperHackers @feature The record of this run says what the game does, at most once per second.
void CrashRecord::updateFromGame()
{
	if (!isDue())
		return;
	const char *mode = "shell";
	UnsignedInt frame = 0;
	AsciiString replay;
	if (TheGameLogic != nullptr)
	{
		frame = TheGameLogic->getFrame();
		if (TheRecorder != nullptr && TheRecorder->isPlaybackMode())
			mode = "replay";
		else if (!TheGameLogic->isInGame() || TheGameLogic->isInShellGame())
			mode = "shell";
		else if (TheGameLogic->isInSkirmishGame())
			mode = "skirmish";
		else if (TheGameLogic->isInLanGame())
			mode = "lan";
		else if (TheGameLogic->isInInternetGame())
			mode = "online";
		else if (TheGameLogic->isInSinglePlayerGame())
			mode = "campaign";
		else
			mode = "game";
	}
	if (TheRecorder != nullptr)
	{
		if (TheRecorder->getMode() == RECORDERMODETYPE_RECORD)
		{
			replay = TheRecorder->getReplayDir();
			replay.concat(TheRecorder->getLastReplayFileName());
			replay.concat(TheRecorder->getReplayExtention());
		}
		else if (TheRecorder->isPlaybackMode())
		{
			replay = TheRecorder->getCurrentReplayFilename();
		}
	}
	const char *map = (TheGlobalData != nullptr && strcmp(mode, "shell") != 0) ? TheGlobalData->m_mapName.str() : "";
	CrashRecord::update(frame, mode, map, replay.str());
}
