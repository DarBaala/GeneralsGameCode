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

#include "PreRTS.h"

#include "Common/FrameShots.h"

#include "Common/FramePacer.h"
#include "Common/GameEngine.h"
#include "Common/GameState.h"
#include "Common/GlobalData.h"
#include "Common/RandomValue.h"
#include "Common/Recorder.h"

#include "GameClient/Display.h"
#include "GameClient/KeyDefs.h"
#include "GameClient/LookAtXlat.h"
#include "GameClient/View.h"

#include "Common/MessageStream.h"
#include "Common/MatchLog.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/PlayerTemplate.h"
#include "GameClient/CampaignManager.h"
#include "GameClient/ChallengeGenerals.h"
#include "GameNetwork/GameInfo.h"
#include "GameNetwork/NetworkDefs.h"

#include "GameLogic/GameLogic.h"
#include "GameLogic/Object.h"
#include "GameLogic/AI.h"
#include "GameLogic/Weapon.h"
#include "GameLogic/SpotRepair.h"
#include "GameLogic/VictoryConditions.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/BodyModule.h"
#include "GameLogic/Module/ContainModule.h"
#include "GameLogic/Module/ProductionUpdate.h"
#include "Common/Money.h"
#include "Common/ThingFactory.h"
#include "Common/ThingTemplate.h"

#include <psapi.h>
#include <exception>
#include <algorithm>
#include <vector>



Bool FrameShots::s_enabled = FALSE;
Int FrameShots::s_failureExitCode = 0;
Int FrameShots::s_lanTestSlot = -1;
const char *FrameShots::s_startTest = nullptr;
Int FrameShots::s_lanTestPlayers = 0;
Int FrameShots::s_lanTestNet = 0;
Int FrameShots::s_lanTestObserver = -1;
Bool FrameShots::s_lanTestAI = FALSE;

namespace
{
	std::vector<UnsignedInt> s_frames; ///< Listed logic frames, ascending and unique.
	std::vector<UnsignedInt> s_saveFrames; ///< Logic frames of the test saves (-saveFrames), ascending and unique.
	size_t s_nextSaveIndex = 0; ///< First listed save frame that the logic has not reached yet.
	std::vector<UnsignedInt> s_desyncFrames; ///< Logic frames at which this copy damages its match (-desyncFrames), ascending and unique.
	size_t s_nextDesyncIndex = 0;
	std::vector<AsciiString> s_desyncKinds; ///< -desyncKind, one entry per desync frame, the last one repeats.
	UnsignedInt s_spotSetupFrame = 0;
	UnsignedInt s_recoilTestFrame = 0; ///< -recoilTest
	char s_crashTestKind[16] = { 0 }; ///< -crashTest
	UnsignedInt s_crashTestFrame = 0;
	UnsignedInt s_soakFrames = 0; ///< -soak
	Int s_soakMatches = 1;
	Int s_soakMatch = 1;
	Bool s_soakEnding = FALSE;
	Bool s_soakInMatch = FALSE;
	Bool s_soakRestartPending = FALSE;
	Int s_soakObjectsStart = 0; ///< -soak: objects at frame 1.
	Int s_soakObjectsMax = 0; ///< -soak: most objects so far, counted every 30 frames.
	Int64 s_soakExitTicks = 0; ///< -soak with -lanTest: when the copy quits after the end, so the others reach the end too.
	Int s_soakWait = 0;
	Int64 s_soakLastTicks = 0;
	double s_soakMaxMs = 0.0;
	UnsignedInt s_soakMaxFrame = 0;
	std::vector<AsciiString> s_skirmishSides; ///< -skirmishSides
	ObjectID s_recoilShooter = INVALID_ID;
	ObjectID s_recoilTarget = INVALID_ID;
	std::vector<UnsignedInt> s_spotTestFrames;
	std::vector<UnsignedInt> s_spotTestAfter;
	size_t s_nextSpotTestIndex = 0;
	Bool s_spotSelfTest = FALSE;
	Int s_testPacketLoss = 0; ///< Percent (-lanLoss).
	Int s_spotStopPhase = 0; ///< -spotTestStop, 0 when there is none.
	Int s_spotStopSeconds = 0;
	UnsignedInt s_lastOrderFrame = 0; ///< Logic frame of the last -lanTest order.
	UnsignedInt s_reloadFrame = 0; ///< Logic frame of the test reload (-reloadFrame), 0 when there is none.
	FILE *s_savesCsv = nullptr;
	size_t s_nextFrameIndex = 0; ///< First listed frame that the logic has not reached yet.
	std::vector<UnsignedInt> s_pendingFrames; ///< Listed frames reached by the logic, waiting for the next render.
	UnsignedInt s_renderCountAtLogicUpdate = 0; ///< Rendered frame count when the last pending frame was reached.

	AsciiString s_directory;
	Bool s_exitWhenDone = FALSE;
	Bool s_outputReady = FALSE;
	Bool s_outputFailed = FALSE;
	FILE *s_csv = nullptr;

	Bool s_gameStarted = FALSE;
	UnsignedInt s_lastLogicFrame = 0;
	Int64 s_gameStartTicks = 0;
	UnsignedInt s_engineUpdatesSinceGameStart = 0;
	Bool s_exitRequested = FALSE;
	Bool s_noImage = FALSE;

	struct TestInputSpec
	{
		enum Kind { KIND_KEY, KIND_RMB, KIND_EDGE };
		Kind kind;
		Int key; ///< KEY_* for KIND_KEY
		Int keyState; ///< KEY_STATE_* modifiers for KIND_KEY, such as alt+s
		Int dirX, dirY; ///< -1, 0, 1 for KIND_EDGE; the drag vector in pixels for KIND_RMB
		UnsignedInt from, to;
		Bool active;
		Bool pendingRelease; ///< KIND_EDGE: the forced screen edge mode is released one update after the pointer left the edge
	};
	std::vector<TestInputSpec> s_testInputs;
	Int s_testLogicFps = 0;

	Int64 queryTicks()
	{
		LARGE_INTEGER ticks;
		QueryPerformanceCounter(&ticks);
		return ticks.QuadPart;
	}

	double ticksToMilliseconds(Int64 ticks)
	{
		LARGE_INTEGER freq;
		QueryPerformanceFrequency(&freq);
		return (double)ticks * 1000.0 / (double)freq.QuadPart;
	}

	// Reads "300,900,1800" into an ascending list without duplicates.
	void parseFrameList(const char *commaSeparatedFrames, std::vector<UnsignedInt> &frames)
	{
		frames.clear();
		const char *p = commaSeparatedFrames;
		while (p != nullptr && *p != '\0')
		{
			char *end = nullptr;
			const unsigned long value = strtoul(p, &end, 10);
			if (end == p)
			{
				++p; // skip a separator
				continue;
			}
			frames.push_back((UnsignedInt)value);
			p = end;
		}
		std::sort(frames.begin(), frames.end());
		frames.erase(std::unique(frames.begin(), frames.end()), frames.end());
	}

	// Creates each folder of the path in turn. Existing folders are fine.
	void createDirectories(const AsciiString &path)
	{
		char buffer[_MAX_PATH];
		strlcpy(buffer, path.str(), ARRAY_SIZE(buffer));
		for (char *p = buffer; *p != '\0'; ++p)
		{
			if ((*p == '\\' || *p == '/') && p != buffer && *(p - 1) != ':')
			{
				const char c = *p;
				*p = '\0';
				CreateDirectory(buffer, nullptr);
				*p = c;
			}
		}
		CreateDirectory(buffer, nullptr);
	}
}

void FrameShots::setFrames(const char *commaSeparatedFrames)
{
	parseFrameList(commaSeparatedFrames, s_frames);
	s_nextFrameIndex = 0;
	updateEnabled();
}

void FrameShots::setSaveFrames(const char *commaSeparatedFrames)
{
	parseFrameList(commaSeparatedFrames, s_saveFrames);
	s_nextSaveIndex = 0;
	updateEnabled();
}

void FrameShots::setReloadFrame(UnsignedInt frame)
{
	s_reloadFrame = frame;
	updateEnabled();
}

void FrameShots::setDesyncFrames(const char *commaSeparatedFrames)
{
	parseFrameList(commaSeparatedFrames, s_desyncFrames);
	s_nextDesyncIndex = 0;
	updateEnabled();
}

void FrameShots::setDesyncKinds(const char *kinds)
{
	s_desyncKinds.clear();
	AsciiString rest = kinds;
	AsciiString token;
	while (rest.nextToken(&token, ","))
		s_desyncKinds.push_back(token);
}

void FrameShots::setSpotSetupFrame(UnsignedInt frame)
{
	s_spotSetupFrame = frame;
	updateEnabled();
}

namespace
{
	// -crashTest helpers. They must not be found out by the compiler, so they go through volatile values.
	volatile Int s_crashZero = 0;
	void (*s_crashTestRemoveDevice)() = nullptr;

#pragma warning(push)
#pragma warning(disable : 4717) // recursive on all control paths: that is the point
	Int crashRecurse(Int depth)
	{
		volatile char pad[4096];
		pad[depth & 4095] = (char)depth;
		return crashRecurse(depth + 1) + pad[(depth * 7) & 4095];
	}
#pragma warning(pop)

	struct CrashPureBase
	{
		CrashPureBase() { callIt(); }
		void callIt() { if (s_crashZero == 0) f(); }
		virtual void f() = 0;
		virtual ~CrashPureBase() {}
	};
	struct CrashPureDerived : public CrashPureBase
	{
		virtual void f() override {}
	};

	DWORD WINAPI crashThreadProc(LPVOID)
	{
		*(volatile Int *)(intptr_t)s_crashZero = 1;
		return 0;
	}

	void runCrashTest(const char *kind, UnsignedInt frame)
	{
		printf("Crash test '%s' at frame %u\n", kind, frame);
		fflush(stdout);
		if (strcmp(kind, "av") == 0)
			*(volatile Int *)(intptr_t)s_crashZero = 1;
		else if (strcmp(kind, "stack") == 0)
			printf("%d\n", crashRecurse(0));
		else if (strcmp(kind, "purecall") == 0)
			delete new CrashPureDerived;
		else if (strcmp(kind, "invparam") == 0)
		{
			char tiny[4];
			strcpy_s(tiny, sizeof(tiny) - s_crashZero, "much too long");
			printf("%s\n", tiny);
		}
		else if (strcmp(kind, "terminate") == 0)
			std::terminate();
		else if (strcmp(kind, "abort") == 0)
			abort();
		else if (strcmp(kind, "heap") == 0)
		{
			void *p = HeapAlloc(GetProcessHeap(), 0, 64);
			HeapFree(GetProcessHeap(), 0, p);
			HeapFree(GetProcessHeap(), 0, p);
		}
		else if (strcmp(kind, "fastfail") == 0)
			__fastfail(7); // FAST_FAIL_FATAL_APP_EXIT
		else if (strcmp(kind, "thread") == 0)
		{
			HANDLE h = CreateThread(nullptr, 0, crashThreadProc, nullptr, 0, nullptr);
			if (h != nullptr)
			{
				WaitForSingleObject(h, 10000);
				CloseHandle(h);
			}
		}
		else if (strcmp(kind, "throw") == 0)
			throw (Int)(42 + s_crashZero);
		else if (strcmp(kind, "exit") == 0)
			ExitProcess(5);
		else if (strcmp(kind, "gpu") == 0)
		{
			// Ends the graphics device; the next drawn frame ends the game.
			if (s_crashTestRemoveDevice != nullptr)
				s_crashTestRemoveDevice();
			return;
		}
		printf("Crash test '%s' did not end the game\n", kind);
		fflush(stdout);
	}
}

void FrameShots::setRemoveDeviceFunction(void (*function)())
{
	s_crashTestRemoveDevice = function;
}

void FrameShots::setCrashTest(const char *kindAndFrame)
{
	unsigned int frame = 0;
	char kind[16] = { 0 };
	sscanf(kindAndFrame, "%15[a-z]:%u", kind, &frame);
	strlcpy(s_crashTestKind, kind, sizeof(s_crashTestKind));
	s_crashTestFrame = frame;
	updateEnabled();
}

void FrameShots::setRecoilTestFrame(UnsignedInt frame)
{
	s_recoilTestFrame = frame;
	updateEnabled();
}

static void runRecoilTest(UnsignedInt frame)
{
	if (frame == s_recoilTestFrame)
	{
		Object *unit = nullptr;
		for (Object *obj = TheGameLogic->getFirstObject(); obj != nullptr && unit == nullptr; obj = obj->getNextObject())
			if (obj->isKindOf(KINDOF_VEHICLE) && !obj->isEffectivelyDead())
				unit = obj;
		Object *target = nullptr;
		for (Object *obj = TheGameLogic->getFirstObject(); obj != nullptr && unit != nullptr && target == nullptr; obj = obj->getNextObject())
			if (obj->isKindOf(KINDOF_COMMANDCENTER) && !obj->isEffectivelyDead() && unit->getRelationship(obj) == ENEMIES)
				target = obj;
		const ThingTemplate *humvee = TheThingFactory->findTemplate("AmericaVehicleHumvee");
		if (unit == nullptr || target == nullptr || humvee == nullptr)
		{
			printf("Recoil test at frame %u: nothing made\n", frame);
			fflush(stdout);
			return;
		}
		Object *driver = TheThingFactory->newObject(humvee, unit->getTeam());
		Coord3D pos = *unit->getPosition();
		pos.x += 40.0f;
		driver->setPosition(&pos);
		pos.x += 60.0f;
		driver->getAIUpdateInterface()->aiMoveToPosition(&pos, CMD_FROM_AI);
		Object *shooter = TheThingFactory->newObject(humvee, unit->getTeam());
		pos = *target->getPosition();
		pos.x += target->getGeometryInfo().getBoundingCircleRadius() + 40.0f;
		shooter->setPosition(&pos);
		s_recoilShooter = shooter->getID();
		s_recoilTarget = target->getID();
		printf("Recoil test at frame %u: driver %u, shooter %u next to %s %u\n", frame, (UnsignedInt)driver->getID(),
			(UnsignedInt)shooter->getID(), target->getTemplate()->getName().str(), (UnsignedInt)target->getID());
		fflush(stdout);
	}
	else if (frame == s_recoilTestFrame + 60)
	{
		Object *shooter = TheGameLogic->findObjectByID(s_recoilShooter);
		Object *target = TheGameLogic->findObjectByID(s_recoilTarget);
		if (shooter != nullptr && target != nullptr && shooter->getAIUpdateInterface() != nullptr)
			shooter->getAIUpdateInterface()->aiAttackObject(target, NO_MAX_SHOTS_LIMIT, CMD_FROM_AI);
		printf("Recoil test at frame %u: attack %s (shooter %s, target %s)\n", frame, shooter != nullptr && target != nullptr ? "ordered" : "not possible", shooter ? "there" : "gone", target ? "there" : "gone");
		fflush(stdout);
	}
}

void FrameShots::setSpotTestFrames(const char *commaSeparatedFrames)
{
	parseFrameList(commaSeparatedFrames, s_spotTestFrames);
	s_nextSpotTestIndex = 0;
	updateEnabled();
}

void FrameShots::setSpotTestAfter(const char *commaSeparatedFrames)
{
	parseFrameList(commaSeparatedFrames, s_spotTestAfter);
	updateEnabled();
}

void FrameShots::setSpotSelfTest(Bool on)
{
	s_spotSelfTest = on;
}

void FrameShots::setLanTest(const char *slotAndPlayers)
{
	int slot = 0;
	int players = 2;
	int net = 0;
	int observer = -1;
	sscanf(slotAndPlayers, "%d/%d/%d/%d", &slot, &players, &net, &observer);
	s_lanTestObserver = observer;
	s_lanTestNet = clamp(0, (Int)net, 255);
	s_lanTestPlayers = clamp(1, (Int)players, (Int)MAX_SLOTS);
	s_lanTestSlot = clamp(0, (Int)slot, s_lanTestPlayers - 1);
}

void FrameShots::setSpotTestStop(const char *phaseAndSeconds)
{
	int phase = 0;
	int seconds = 0;
	sscanf(phaseAndSeconds, "%d:%d", &phase, &seconds);
	s_spotStopPhase = phase;
	s_spotStopSeconds = seconds;
}

void FrameShots::spotTestStop(Int phase)
{
	if (phase != s_spotStopPhase)
		return;
	s_spotStopPhase = 0;
	printf("Spot test stop at phase %d for %d s\n", phase, s_spotStopSeconds);
	fflush(stdout);
	if (s_spotStopSeconds <= 0)
		ExitProcess(3);
	Sleep(s_spotStopSeconds * 1000);
}

Bool FrameShots::spotTestBreakLoad()
{
	if (s_spotStopPhase != 4)
		return FALSE;
	s_spotStopPhase = 0;
	printf("Spot test: the load stops half way\n");
	fflush(stdout);
	return TRUE;
}

void FrameShots::setTestPacketLoss(Int percent)
{
	s_testPacketLoss = percent;
}

Bool FrameShots::isTestPacketLost()
{
	if (s_testPacketLoss <= 0)
		return FALSE;
	static UnsignedInt value = 12345 + 7919 * s_lanTestSlot; // not a random number of the game
	value = value * 1664525 + 1013904223;
	return (Int)((value >> 16) % 100) < s_testPacketLoss;
}

Bool FrameShots::isUnlimitedSpeedTest()
{
	return s_testLogicFps > 10000;
}

// Kills a unit, changes the money and uses up a random number.
void FrameShots::breakSync(UnsignedInt frame)
{
	for (Object *obj = TheGameLogic->getFirstObject(); obj != nullptr; obj = obj->getNextObject())
	{
		if (obj->isKindOf(KINDOF_VEHICLE) && !obj->isEffectivelyDead() && !obj->isLocallyControlled())
		{
			printf("Desync at frame %u: killed object %d\n", frame, (Int)obj->getID());
			obj->kill();
			break;
		}
	}
	ThePlayerList->getLocalPlayer()->getMoney()->deposit(777, FALSE);
	GameLogicRandomValue(0, 1000);
	fflush(stdout);
}

namespace
{
	// A unit that is not controlled here, so that no order of this computer touches it.
	Object *findTestUnit(Bool needsAI)
	{
		for (Object *obj = TheGameLogic->getFirstObject(); obj != nullptr; obj = obj->getNextObject())
		{
			if (obj->isKindOf(KINDOF_VEHICLE) && !obj->isEffectivelyDead() && !obj->isLocallyControlled() && obj->getContainedBy() == nullptr
					&& (!needsAI || obj->getAIUpdateInterface() != nullptr))
				return obj;
		}
		return nullptr;
	}
}

// Damages one part of the match of this copy, see -desyncKind. Several kinds are joined with '+'.
void FrameShots::breakSync(UnsignedInt frame, const AsciiString &kinds)
{
	AsciiString rest = kinds;
	AsciiString kind;
	while (rest.nextToken(&kind, "+"))
	{
		Object *unit = findTestUnit(kind == "ai");
		AsciiString done;
		if (kind == "kill")
		{
			breakSync(frame);
			continue;
		}
		else if (kind == "pos" && unit != nullptr)
		{
			Coord3D pos = *unit->getPosition();
			pos.x += 25.0f;
			pos.y += 25.0f;
			unit->setPosition(&pos);
			done.format("moved object %d", (Int)unit->getID());
		}
		else if (kind == "health" && unit != nullptr && unit->getBodyModule() != nullptr)
		{
			unit->getBodyModule()->internalChangeHealth(-30.0f);
			done.format("hurt object %d", (Int)unit->getID());
		}
		else if (kind == "money")
		{
			ThePlayerList->getLocalPlayer()->getMoney()->deposit(777, FALSE);
			done = "added money";
		}
		else if (kind == "ai" && unit != nullptr)
		{
			Coord3D pos = *unit->getPosition();
			pos.x += 200.0f;
			unit->getAIUpdateInterface()->aiMoveToPosition(&pos, CMD_FROM_AI);
			done.format("sent object %d away", (Int)unit->getID());
		}
		else if (kind == "seed")
		{
			GameLogicRandomValue(0, 1000);
			done = "used a random number";
		}
		else if (kind == "missing" && unit != nullptr)
		{
			done.format("removed object %d", (Int)unit->getID());
			TheGameLogic->destroyObject(unit);
		}
		else if (kind == "extra" && unit != nullptr)
		{
			Object *extra = TheThingFactory->newObject(unit->getTemplate(), unit->getTeam());
			Coord3D pos = *unit->getPosition();
			pos.x += 30.0f;
			extra->setPosition(&pos);
			done.format("made extra object %d", (Int)extra->getID());
		}
		else if (kind == "transport")
		{
			for (Object *obj = TheGameLogic->getFirstObject(); obj != nullptr; obj = obj->getNextObject())
			{
				ContainModuleInterface *contain = obj->getContain();
				if (contain == nullptr || contain->getContainCount() == 0 || obj->isKindOf(KINDOF_STRUCTURE))
					continue;
				Object *passenger = contain->getContainedItemsList()->front();
				contain->removeFromContain(passenger);
				done.format("let object %d out of object %d", (Int)passenger->getID(), (Int)obj->getID());
				break;
			}
		}
		else if (kind == "production")
		{
			for (Object *obj = TheGameLogic->getFirstObject(); obj != nullptr; obj = obj->getNextObject())
			{
				ProductionUpdateInterface *production = obj->getProductionUpdateInterface();
				if (production == nullptr || production->getProductionCount() == 0)
					continue;
				production->cancelAndRefundAllProduction();
				done.format("cancelled the production of object %d", (Int)obj->getID());
				break;
			}
		}
		if (done.isEmpty())
			done.format("nothing to damage for %s", kind.str());
		printf("Desync at frame %u: %s\n", frame, done.str());
	}
	fflush(stdout);
}

// The same on every copy: a transport of the owner of the first unit with two passengers next to that unit.
void FrameShots::setUpSpotTest(UnsignedInt frame)
{
	Object *unit = nullptr;
	for (Object *obj = TheGameLogic->getFirstObject(); obj != nullptr; obj = obj->getNextObject())
	{
		if (obj->isKindOf(KINDOF_VEHICLE) && !obj->isEffectivelyDead())
		{
			unit = obj;
			break;
		}
	}
	const ThingTemplate *transportType = TheThingFactory->findTemplate("AmericaVehicleHumvee");
	const ThingTemplate *passengerType = TheThingFactory->findTemplate("AmericaInfantryRanger");
	if (unit == nullptr || transportType == nullptr || passengerType == nullptr)
	{
		printf("Spot setup at frame %u: nothing made\n", frame);
		return;
	}
	Object *transport = TheThingFactory->newObject(transportType, unit->getTeam());
	Coord3D pos = *unit->getPosition();
	pos.x += 40.0f;
	transport->setPosition(&pos);
	for (Int i = 0; i < 2; ++i)
	{
		Object *passenger = TheThingFactory->newObject(passengerType, unit->getTeam());
		passenger->setPosition(&pos);
		if (transport->getContain() != nullptr && transport->getContain()->isValidContainerFor(passenger, TRUE))
			transport->getContain()->addToContain(passenger);
	}
	printf("Spot setup at frame %u: transport %d with %d passengers\n", frame, (Int)transport->getID(),
		transport->getContain() ? (Int)transport->getContain()->getContainCount() : 0);
	fflush(stdout);
}

void FrameShots::runSpotTest(UnsignedInt frame)
{
	const Int64 start = queryTicks();
	SpotRepair::Bytes table;
	AsciiString timing;
	SpotRepair::buildTable(table, &timing);
	const Int64 built = queryTicks();
	AsciiString name;
	name.format("spot_%u.tbl", frame);
	FILE *fp = fopen(TheGameState->getFilePathInSaveDirectory(name).str(), "wb");
	if (fp != nullptr)
	{
		fwrite(&table[0], 1, table.size(), fp);
		fclose(fp);
	}
	{
		AsciiString parts;
		SpotRepair::describeObjects(parts);
		name.format("spot_%u.txt", frame);
		FILE *partsFile = fopen(TheGameState->getFilePathInSaveDirectory(name).str(), "wb");
		if (partsFile != nullptr)
		{
			fwrite(parts.str(), 1, parts.getLength(), partsFile);
			fclose(partsFile);
		}
	}
	printf("Spot table at frame %u: %u objects, %d bytes, %.1f ms (%s)\n", frame, TheGameLogic->getObjectCount(), (Int)table.size(),
		ticksToMilliseconds(built - start), timing.str());
	if (s_spotSelfTest)
	{
		AsciiString report;
		const Int64 testStart = queryTicks();
		const Int changed = SpotRepair::selfTest(report);
		printf("Spot self test at frame %u: %d objects changed, %.1f ms\n%s", frame, changed, ticksToMilliseconds(queryTicks() - testStart), report.str());
	}
	fflush(stdout);
}

// Selects the first unit of the local player and sends it to changing places, through the network like the orders of a person.
void FrameShots::giveLanTestOrders()
{
	const UnsignedInt frame = TheGameLogic->getFrame();
	const UnsignedInt pause = s_lanTestAI ? 150 : 7; // fewer orders when the computer plays the slot, so that it can play
	if (frame < 60 || (frame >= s_lastOrderFrame && frame < s_lastOrderFrame + pause))
		return;
	s_lastOrderFrame = frame;

	for (Object *obj = TheGameLogic->getFirstObject(); obj != nullptr; obj = obj->getNextObject())
	{
		if (!obj->isLocallyControlled() || obj->isEffectivelyDead() || !obj->isKindOf(KINDOF_VEHICLE))
			continue;

		GameMessage *select = TheMessageStream->appendMessage(GameMessage::MSG_CREATE_SELECTED_GROUP);
		select->appendBooleanArgument(TRUE);
		select->appendObjectIDArgument(obj->getID());

		Coord3D pos = *obj->getPosition();
		pos.x += (Real)((Int)(frame * 37 % 241) - 120);
		pos.y += (Real)((Int)(frame * 53 % 241) - 120);
		GameMessage *move = TheMessageStream->appendMessage(GameMessage::MSG_DO_MOVETO);
		move->appendLocationArgument(pos);
		return;
	}
}

void FrameShots::setSoak(const char *framesAndMatches)
{
	int frames = 0;
	int matches = 1;
	sscanf(framesAndMatches, "%d:%d", &frames, &matches);
	s_soakFrames = (UnsignedInt)max(frames, 0);
	s_soakMatches = max(matches, 1);
	updateEnabled();
}

void FrameShots::setSkirmishSides(const char *commaSeparatedSides)
{
	s_skirmishSides.clear();
	AsciiString rest = commaSeparatedSides;
	AsciiString side;
	while (rest.nextToken(&side, ","))
		s_skirmishSides.push_back(side);
}

AsciiString FrameShots::getSkirmishSide(Int slot, const char *fallback)
{
	if (s_skirmishSides.empty())
		return AsciiString(fallback);
	return s_skirmishSides[(size_t)(slot + s_soakMatch - 1) % s_skirmishSides.size()];
}

Bool FrameShots::isSoakRestartPending()
{
	// Clearing a match also happens when the next one starts, so this holds for the whole run; the end quits with s_exitRequested.
	return s_soakFrames != 0 && s_soakMatches > 1;
}

static double getPrivateMegabytes()
{
	PROCESS_MEMORY_COUNTERS_EX counters;
	counters.cb = sizeof(counters);
	if (!K32GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&counters, sizeof(counters)))
		return 0.0;
	return counters.PrivateUsage / (1024.0 * 1024.0);
}

static Int countObjects()
{
	Int objects = 0;
	for (Object *obj = TheGameLogic->getFirstObject(); obj != nullptr; obj = obj->getNextObject())
		++objects;
	return objects;
}

static void printSoakLine(const char *what, UnsignedInt frame)
{
	const Int objects = countObjects();
	if (objects > s_soakObjectsMax)
		s_soakObjectsMax = objects;
	Int alive = 0;
	AsciiString players;
	for (Int i = 0; i < ThePlayerList->getPlayerCount(); ++i)
	{
		Player *player = ThePlayerList->getNthPlayer(i);
		if (player == nullptr || player->getPlayerTemplate() == nullptr || !player->isPlayerActive())
			continue;
		const AsciiString side = player->getSide();
		if (side.isEmpty() || side.compareNoCase("Civilian") == 0 || side.compareNoCase("Observer") == 0)
			continue;
		const Bool defeated = TheVictoryConditions->hasSinglePlayerBeenDefeated(player);
		if (!defeated)
			++alive;
		players.concat(side);
		players.concat(defeated ? "- " : " ");
	}
	printf("Soak match %d %s at frame %u: slowest frame %.1f ms at %u, objects %d (start %d, most %d), players alive %d (%s), memory %.0f MB\n",
		s_soakMatch, what, frame, s_soakMaxMs, s_soakMaxFrame, objects, s_soakObjectsStart, s_soakObjectsMax, alive, players.str(), getPrivateMegabytes());
	fflush(stdout);
}

static void updateSoak(UnsignedInt frame)
{
	const Int64 now = queryTicks();
	if (frame == 0 || !TheGameLogic->isInGame())
	{
		s_soakLastTicks = 0;
		return;
	}
	if (frame == 1)
	{
		s_soakEnding = FALSE;
		s_soakInMatch = TRUE;
		s_soakMaxMs = 0.0;
		s_soakMaxFrame = 0;
		s_soakObjectsStart = countObjects();
		s_soakObjectsMax = s_soakObjectsStart;
		printSoakLine("starts", frame);
	}
	else if (s_soakLastTicks != 0)
	{
		LARGE_INTEGER frequency;
		QueryPerformanceFrequency(&frequency);
		const double ms = 1000.0 * (double)(now - s_soakLastTicks) / (double)frequency.QuadPart;
		if (ms > s_soakMaxMs)
		{
			s_soakMaxMs = ms;
			s_soakMaxFrame = frame;
		}
	}
	s_soakLastTicks = now;

	if (s_soakEnding)
		return;
	if (frame % 30 == 0)
	{
		const Int objects = countObjects();
		if (objects > s_soakObjectsMax)
			s_soakObjectsMax = objects;
	}
	if (frame % 1800 == 0)
		printSoakLine("runs", frame);
	const UnsignedInt endFrame = TheVictoryConditions != nullptr ? TheVictoryConditions->getEndFrame() : 0;
	const Bool won = endFrame != 0 && frame >= endFrame + 300;
	if (frame >= s_soakFrames || won)
	{
		s_soakEnding = TRUE;
		printSoakLine(won ? "won" : "ends", frame);
		if (s_soakMatch < s_soakMatches)
		{
			TheGameLogic->exitGame();
			s_soakRestartPending = TRUE;
			s_soakWait = 0;
		}
		else if (FrameShots::getLanTestSlot() >= 0)
		{
			// The other copies may be a frame or two behind and need the orders of this copy to reach the end as well.
			LARGE_INTEGER frequency;
			QueryPerformanceFrequency(&frequency);
			s_soakExitTicks = now + 10 * frequency.QuadPart;
		}
		else
		{
			s_exitRequested = TRUE;	// quits after the next client update
		}
	}
}

void FrameShots::updateEnabled()
{
	s_enabled = !s_frames.empty() || !s_saveFrames.empty() || !s_desyncFrames.empty() || s_reloadFrame != 0
		|| s_spotSetupFrame != 0 || s_recoilTestFrame != 0 || s_crashTestFrame != 0 || s_soakFrames != 0 || !s_spotTestFrames.empty() || !s_spotTestAfter.empty();
}

void FrameShots::setNoImage(Bool noImage)
{
	s_noImage = noImage;
}

void FrameShots::setTestInput(const char *specs)
{
	s_testInputs.clear();
	const char *p = specs;
	while (p != nullptr && *p != '\0')
	{
		const char *end = strchr(p, ';');
		const size_t len = (end != nullptr) ? (size_t)(end - p) : strlen(p);
		char spec[128];
		const size_t copyLen = std::min(len, sizeof(spec) - 1);
		memcpy(spec, p, copyLen);
		spec[copyLen] = '\0';
		p = (end != nullptr) ? end + 1 : p + len;

		TestInputSpec in = {};
		char kind[16] = {};
		char arg[48] = {};
		unsigned from = 0, to = 0;
		if (sscanf(spec, "%15[^:]:%47[^@]@%u-%u", kind, arg, &from, &to) != 4)
			continue;
		in.from = from;
		in.to = to;
		if (stricmp(kind, "rmb") == 0)
		{
			in.kind = TestInputSpec::KIND_RMB;
			int dx = 0, dy = 0;
			if (sscanf(arg, "%d,%d", &dx, &dy) != 2)
				continue;
			in.dirX = dx;
			in.dirY = dy;
		}
		else
		{
			Int dirX = 0, dirY = 0, key = KEY_NONE, keyState = 0;
			const char *name = arg;
			for (;;)
			{
				if (strnicmp(name, "alt+", 4) == 0) { keyState |= KEY_STATE_LALT; name += 4; }
				else if (strnicmp(name, "ctrl+", 5) == 0) { keyState |= KEY_STATE_LCONTROL; name += 5; }
				else if (strnicmp(name, "shift+", 6) == 0) { keyState |= KEY_STATE_LSHIFT; name += 6; }
				else break;
			}
			if (stricmp(name, "left") == 0) { dirX = -1; key = KEY_LEFT; }
			else if (stricmp(name, "right") == 0) { dirX = 1; key = KEY_RIGHT; }
			else if (stricmp(name, "up") == 0) { dirY = -1; key = KEY_UP; }
			else if (stricmp(name, "down") == 0) { dirY = 1; key = KEY_DOWN; }
			else if (stricmp(name, "w") == 0) key = KEY_W;
			else if (stricmp(name, "a") == 0) key = KEY_A;
			else if (stricmp(name, "s") == 0) key = KEY_S;
			else if (stricmp(name, "d") == 0) key = KEY_D;
			else continue;
			in.keyState = keyState;
			if (stricmp(kind, "key") == 0)
				in.kind = TestInputSpec::KIND_KEY;
			else if (stricmp(kind, "edge") == 0)
				in.kind = TestInputSpec::KIND_EDGE;
			else
				continue;
			in.key = key;
			in.dirX = dirX;
			in.dirY = dirY;
		}
		s_testInputs.push_back(in);
	}
}

namespace
{
	// Prints what reaches its place in the translator chain, so a headless test shows what a key turned into.
	class InputSpyTranslator : public GameMessageTranslator
	{
	public:
		explicit InputSpyTranslator(const char *label) : m_label(label), m_lastCameraFrame(~0u) {}
		virtual GameMessageDisposition translateGameMessage(const GameMessage *msg) override
		{
			const GameMessage::Type t = msg->getType();
			const UnsignedInt frame = TheGameLogic != nullptr ? TheGameLogic->getFrame() : 0;
			if (t == GameMessage::MSG_RAW_KEY_DOWN || t == GameMessage::MSG_RAW_KEY_UP)
			{
				const Bool made = msg->getArgumentCount() >= 3;
				const Bool fromCamera = made && msg->getArgument(2)->integer == CameraKeyTranslator::CAMERA_KEY_MARKER;
				printf("input frame %u %s: %s key 0x%02X state 0x%04X%s\n", frame, m_label,
					t == GameMessage::MSG_RAW_KEY_DOWN ? "down" : "up", (unsigned)msg->getArgument(0)->integer,
					(unsigned)msg->getArgument(1)->integer, fromCamera ? " (from a camera key)" : (made ? " (from Alt)" : ""));
				fflush(stdout);
			}
			else if (t == GameMessage::MSG_FRAME_TICK && frame % 50 == 0 && frame != m_lastCameraFrame && TheTacticalView != nullptr)
			{
				m_lastCameraFrame = frame;
				const Coord3D cam = TheTacticalView->getPosition();
				printf("input frame %u %s: camera %.1f %.1f\n", frame, m_label, (double)cam.x, (double)cam.y);
				fflush(stdout);
			}
			else if (t > GameMessage::MSG_BEGIN_META_MESSAGES && t < GameMessage::MSG_END_META_MESSAGES)
			{
				printf("input frame %u %s: command %s\n", frame, m_label, GameMessage::getCommandTypeAsString(t));
				fflush(stdout);
			}
			return KEEP_MESSAGE;
		}
	private:
		const char *m_label;
		UnsignedInt m_lastCameraFrame;
	};
}

GameMessageTranslator *FrameShots::createInputSpy(const char *label)
{
	if (s_testInputs.empty())
		return nullptr;
	return MSGNEW("GameClientSubsystem") InputSpyTranslator(label);
}

void FrameShots::setTestLogicFps(Int fps)
{
	s_testLogicFps = fps;
}

void FrameShots::injectTestInput()
{
	if (s_testLogicFps > 0 && TheGameLogic != nullptr && TheGameLogic->isInGame() && TheFramePacer != nullptr)
		TheFramePacer->setLogicTimeScaleFps(s_testLogicFps);

	if (s_lanTestSlot >= 0 && TheGameLogic != nullptr && TheGameLogic->isInMultiplayerGame() && TheMessageStream != nullptr)
		giveLanTestOrders();

	if (s_testInputs.empty() || TheGameLogic == nullptr || !TheGameLogic->isInGame() || TheMessageStream == nullptr)
		return;

	const UnsignedInt frame = TheGameLogic->getFrame();
	const Int width = TheDisplay->getWidth();
	const Int height = TheDisplay->getHeight();
	ICoord2D center;
	center.x = width / 2;
	center.y = height / 2;

	for (size_t i = 0; i < s_testInputs.size(); ++i)
	{
		TestInputSpec &in = s_testInputs[i];
		const Bool wantActive = (frame >= in.from && frame < in.to);

		switch (in.kind)
		{
		case TestInputSpec::KIND_KEY:
			if (wantActive != in.active)
			{
				GameMessage *msg = TheMessageStream->appendMessage(wantActive ? GameMessage::MSG_RAW_KEY_DOWN : GameMessage::MSG_RAW_KEY_UP);
				msg->appendIntegerArgument(in.key);
				msg->appendIntegerArgument((wantActive ? KEY_STATE_DOWN : KEY_STATE_UP) | in.keyState);
			}
			break;

		case TestInputSpec::KIND_RMB:
			{
				if (wantActive != in.active)
				{
					GameMessage *msg = TheMessageStream->appendMessage(wantActive ? GameMessage::MSG_RAW_MOUSE_RIGHT_BUTTON_DOWN : GameMessage::MSG_RAW_MOUSE_RIGHT_BUTTON_UP);
					msg->appendPixelArgument(center);
					msg->appendIntegerArgument(0);
					msg->appendIntegerArgument((Int)timeGetTime());
				}
				ICoord2D pos = center;
				if (wantActive)
				{
					pos.x += in.dirX;
					pos.y += in.dirY;
				}
				if (wantActive || in.active)
				{
					GameMessage *msg = TheMessageStream->appendMessage(GameMessage::MSG_RAW_MOUSE_POSITION);
					msg->appendPixelArgument(pos);
					msg->appendIntegerArgument(0);
				}
			}
			break;

		case TestInputSpec::KIND_EDGE:
			{
				// The messages are translated after this call, so the pointer's move away from the edge must still be
				// handled with the mode forced. It is released on the next update.
				if (TheLookAtTranslator != nullptr)
				{
					if (wantActive && !in.active)
						TheLookAtTranslator->setTestForceScreenEdge(true);
					else if (!wantActive && in.active)
						in.pendingRelease = TRUE;
					else if (!wantActive && in.pendingRelease)
					{
						TheLookAtTranslator->setTestForceScreenEdge(false);
						in.pendingRelease = FALSE;
					}
				}
				ICoord2D pos = center;
				if (wantActive)
				{
					pos.x = (in.dirX < 0) ? 0 : (in.dirX > 0) ? width - 1 : center.x;
					pos.y = (in.dirY < 0) ? 0 : (in.dirY > 0) ? height - 1 : center.y;
				}
				if (wantActive || in.active)
				{
					GameMessage *msg = TheMessageStream->appendMessage(GameMessage::MSG_RAW_MOUSE_POSITION);
					msg->appendPixelArgument(pos);
					msg->appendIntegerArgument(0);
				}
			}
			break;
		}
		in.active = wantActive;
	}
}

void FrameShots::setDirectory(const char *path)
{
	s_directory = path;
}

void FrameShots::setExitWhenDone(Bool exitWhenDone)
{
	s_exitWhenDone = exitWhenDone;
}

void FrameShots::beginGame()
{
	s_gameStarted = TRUE;
	s_gameStartTicks = queryTicks();
	s_engineUpdatesSinceGameStart = 0;
}

void FrameShots::onLogicUpdated()
{
	if (!s_enabled && s_lanTestSlot < 0)
		return;

	const UnsignedInt frame = TheGameLogic->getFrame();

	// The time base is the first logic update of a game. A new game counts its frames from the start again.
	if (!s_gameStarted || frame < s_lastLogicFrame)
	{
		beginGame();
	}
	s_lastLogicFrame = frame;

	// Every listed frame at or below the current frame becomes pending. The logic frame grows by one per
	// update and the comparison is <=, so no listed frame is skipped, even when more than one logic update
	// passes before the next render; those frames then share the first render after them.
	Bool reachedListedFrame = FALSE;
	while (s_nextFrameIndex < s_frames.size() && s_frames[s_nextFrameIndex] <= frame)
	{
		s_pendingFrames.push_back(s_frames[s_nextFrameIndex]);
		++s_nextFrameIndex;
		reachedListedFrame = TRUE;
	}

	if (reachedListedFrame && TheDisplay != nullptr)
	{
		s_renderCountAtLogicUpdate = TheDisplay->getRenderedFrameCount();
	}

	// Test saves run here, between two logic updates, as a save from the menu does. A listed frame below the
	// current one was never reached in this game (it started later, for example from a save) and is skipped.
	while (s_nextSaveIndex < s_saveFrames.size() && s_saveFrames[s_nextSaveIndex] <= frame)
	{
		const UnsignedInt saveFrame = s_saveFrames[s_nextSaveIndex];
		++s_nextSaveIndex;
		if (saveFrame == frame)
		{
			writeSave(frame);
		}
		else
		{
			DEBUG_LOG(("FrameShots: save frame %u skipped, the game is at frame %u", saveFrame, frame));
		}
	}

	if (s_spotSetupFrame != 0 && s_spotSetupFrame == frame)
		setUpSpotTest(frame);
	if (s_recoilTestFrame != 0)
		runRecoilTest(frame);
	if (s_crashTestFrame != 0 && frame == s_crashTestFrame)
		runCrashTest(s_crashTestKind, frame);
	if (s_soakFrames != 0)
		updateSoak(frame);

	while (s_nextDesyncIndex < s_desyncFrames.size() && s_desyncFrames[s_nextDesyncIndex] <= frame)
	{
		if (s_desyncKinds.empty())
			breakSync(frame);
		else
			breakSync(frame, s_desyncKinds[min(s_nextDesyncIndex, s_desyncKinds.size() - 1)]);
		++s_nextDesyncIndex;
	}

	while (s_nextSpotTestIndex < s_spotTestFrames.size() && s_spotTestFrames[s_nextSpotTestIndex] <= frame)
	{
		++s_nextSpotTestIndex;
		runSpotTest(frame);
	}

	if (!s_spotTestAfter.empty())
	{
		const UnsignedInt repairFrame = SpotRepair::getLastApplyFrame();
		if (repairFrame != 0 && frame >= repairFrame && std::binary_search(s_spotTestAfter.begin(), s_spotTestAfter.end(), frame - repairFrame))
			runSpotTest(frame);
	}

	if (s_reloadFrame != 0 && s_reloadFrame == frame)
	{
		s_reloadFrame = 0;
		reloadSave(frame);
	}
}

void FrameShots::reloadSave(UnsignedInt frame)
{
	const Int64 startTicks = queryTicks();
	writeSave(frame);
	const Int64 savedTicks = queryTicks();

	AvailableGameInfo gameInfo;
	gameInfo.filename.format("frame_%08u.sav", frame);
	gameInfo.next = nullptr;
	gameInfo.prev = nullptr;
	TheGameState->getSaveGameInfoFromFile(gameInfo.filename, &gameInfo.saveGameInfo);

	if (TheGlobalData->m_fixedSeed >= 0)
		InitRandom(TheGlobalData->m_fixedSeed);

	const SaveCode code = TheGameState->loadGame(gameInfo);
	const Int64 loadedTicks = queryTicks();

	LARGE_INTEGER frequency;
	QueryPerformanceFrequency(&frequency);
	printf("Reload at frame %u: code %d, save %.0f ms, load %.0f ms\n", frame, (Int)code,
		1000.0 * (double)(savedTicks - startTicks) / (double)frequency.QuadPart,
		1000.0 * (double)(loadedTicks - savedTicks) / (double)frequency.QuadPart);
	fflush(stdout);
}

void FrameShots::writeSave(UnsignedInt frame)
{
	AsciiString fileName;
	fileName.format("frame_%08u.sav", frame);
	UnicodeString description;
	description.format(L"Test save at logic frame %u", frame);

	const SaveResult result = TheGameState->saveGame(fileName, description, SAVE_FILE_TYPE_NORMAL);
	DEBUG_LOG(("FrameShots: save at frame %u to '%s', code %d", frame, fileName.str(), (Int)result.saveCode));

	if (!prepareOutput())
		return;
	if (s_savesCsv == nullptr)
	{
		AsciiString csvPath = s_directory;
		csvPath.concat("\\saves.csv");
		s_savesCsv = fopen(csvPath.str(), "w");
		if (s_savesCsv == nullptr)
			return;
		fprintf(s_savesCsv, "logic_frame,save_code,file\n");
	}
	fprintf(s_savesCsv, "%u,%d,%s\n", frame, (Int)result.saveCode, TheGameState->getFilePathInSaveDirectory(fileName).str());
	fflush(s_savesCsv);
}

#if RTS_NETWORK_SIMULATION
// Test builds, -lanTest copies only: a picture on request of a test script. The script writes shot.req (a short Latin name)
// into the user data folder; the last rendered image goes to shot_<name>.png there. Pictures of a window on a hidden desktop
// cannot be taken from outside: the Direct3D image never reaches the window there.
static void serviceShotRequest()
{
	static UnsignedInt s_lastCheck = 0;
	const UnsignedInt now = timeGetTime();
	if (now - s_lastCheck < 500 || TheDisplay == nullptr)
		return;
	s_lastCheck = now;
	AsciiString request = TheGlobalData->getPath_UserData();
	request.concat("shot.req");
	FILE *f = fopen(request.str(), "rb");
	if (f == nullptr)
		return;
	char name[40] = {};
	const size_t n = fread(name, 1, sizeof(name) - 1, f);
	fclose(f);
	DeleteFileA(request.str());
	for (size_t i = 0; i < n; ++i)
	{
		const char c = name[i];
		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'))
		{
			name[i] = '\0';
			break;
		}
	}
	if (name[0] == '\0')
		return;
	AsciiString path = TheGlobalData->getPath_UserData();
	path.concat("shot_");
	path.concat(name);
	path.concat(".png");
	TheDisplay->takeScreenShotToFile(SCREENSHOT_PNG, path.str());
}

// TheSuperHackers @test <userData>click.req with "x y": a left click at that pixel, put into the message stream where the mouse puts
// its messages (position, button down, button up). The window system then hit-tests and handles it as a real click; no window
// message of the operating system is needed (a hidden test desktop delivers none to the game).
// For the map sending screen, which has its own loop.
static Bool takeClickRequest(ICoord2D &pos)
{
	static UnsignedInt s_lastCheck = 0;
	const UnsignedInt now = timeGetTime();
	if (now - s_lastCheck < 500 || TheMessageStream == nullptr)
		return FALSE;
	s_lastCheck = now;
	AsciiString request = TheGlobalData->getPath_UserData();
	request.concat("click.req");
	FILE *f = fopen(request.str(), "rb");
	if (f == nullptr)
		return FALSE;
	char text[32] = {};
	fread(text, 1, sizeof(text) - 1, f);
	fclose(f);
	DeleteFileA(request.str());
	if (sscanf(text, "%d %d", &pos.x, &pos.y) != 2 || pos.x < 0 || pos.y < 0 || pos.x > 16384 || pos.y > 16384)
		return FALSE;
	MatchLog::event("test: left click at %d,%d", pos.x, pos.y);
	return TRUE;
}

// TheSuperHackers @test <userData>click.req with "x y": a left click at that pixel, put into the message stream where the mouse puts
// its messages (position, button down, button up). The window system then hit-tests and handles it as a real click; no window
// message of the operating system is needed (a hidden test desktop delivers none to the game). "x y wheel n" turns the wheel there
// by n lines (negative: down), "x y drag x2 y2" pulls with the left button, "hold" does not let it go until the next click. Also without -lanTest when CLICKTEST is set.
static void serviceClickRequest()
{
	static UnsignedInt s_lastCheck = 0;
	const UnsignedInt now = timeGetTime();
	if (now - s_lastCheck < 500 || TheMessageStream == nullptr)
		return;
	s_lastCheck = now;
	AsciiString request = TheGlobalData->getPath_UserData();
	request.concat("click.req");
	FILE *f = fopen(request.str(), "rb");
	if (f == nullptr)
		return;
	char text[64] = {};
	fread(text, 1, sizeof(text) - 1, f);
	fclose(f);
	DeleteFileA(request.str());
	ICoord2D pos;
	if (sscanf(text, "%d %d", &pos.x, &pos.y) != 2 || pos.x < 0 || pos.y < 0 || pos.x > 16384 || pos.y > 16384)
		return;
	char action[8] = "";
	ICoord2D to = { 0, 0 };
	const Int count = sscanf(text, "%*d %*d %7s %d %d", action, &to.x, &to.y);
	if (count >= 2 && strcmp(action, "wheel") == 0)
	{
		MatchLog::event("test: wheel %d at %d,%d", to.x, pos.x, pos.y);
		for (Int i = 0; i < abs(to.x) && i < 100; ++i)
		{
			GameMessage *wheel = TheMessageStream->appendMessage(GameMessage::MSG_RAW_MOUSE_WHEEL);
			wheel->appendPixelArgument(pos);
			wheel->appendRealArgument(to.x > 0 ? 1.0f : -1.0f);
			wheel->appendIntegerArgument(0);
		}
		return;
	}
	const Bool isHold = count == 3 && strcmp(action, "hold") == 0;
	const Bool isDrag = isHold || (count == 3 && strcmp(action, "drag") == 0);
	MatchLog::event("test: left click at %d,%d%s", pos.x, pos.y, isDrag ? ", dragged" : "");
	GameMessage *msg = TheMessageStream->appendMessage(GameMessage::MSG_RAW_MOUSE_POSITION);
	msg->appendPixelArgument(pos);
	msg->appendIntegerArgument(0);
	msg = TheMessageStream->appendMessage(GameMessage::MSG_RAW_MOUSE_LEFT_BUTTON_DOWN);
	msg->appendPixelArgument(pos);
	msg->appendIntegerArgument(0);
	msg->appendIntegerArgument((Int)now);
	if (isDrag)
	{
		ICoord2D delta = { to.x - pos.x, to.y - pos.y };
		msg = TheMessageStream->appendMessage(GameMessage::MSG_RAW_MOUSE_LEFT_DRAG);
		msg->appendPixelArgument(to);
		msg->appendPixelArgument(delta);
		msg->appendIntegerArgument(0);
		pos = to;
	}
	if (isHold)
		return;
	msg = TheMessageStream->appendMessage(GameMessage::MSG_RAW_MOUSE_LEFT_BUTTON_UP);
	msg->appendPixelArgument(pos);
	msg->appendIntegerArgument(0);
	msg->appendIntegerArgument((Int)now + 50);
}

Bool FrameShots::serviceLoopRequests(ICoord2D *click)
{
	if (s_lanTestSlot < 0)
		return FALSE;
	serviceShotRequest();
	return takeClickRequest(*click);
}
#endif

#if RTS_TEST_SYNC_CHECK
// TheSuperHackers @test SOAKMAPS=<map>;<map> in the environment: the matches of -soak go through these maps in turn, the first one is
// that of the command line. TRUE when the map (not a skirmish, -file) is started here. SOAKCAMPAIGN=CHALLENGE_0: the maps are missions of
// that challenge and start with its general, as from the menu.
static void chooseSoakMission(const char *campaignName)
{
	TheCampaignManager->setCampaign(campaignName);
	while (TheCampaignManager->getCurrentMission() != nullptr
		&& TheCampaignManager->getCurrentMap().compareNoCase(TheGlobalData->m_initialFile) != 0)
		TheCampaignManager->gotoNextMission();
	Campaign *campaign = TheCampaignManager->getCurrentCampaign();
	if (campaign == nullptr || TheCampaignManager->getCurrentMission() == nullptr)
	{
		printf("Soak: the map is no mission of %s\n", campaignName);
		return;
	}
	const GeneralPersona *general = TheChallengeGenerals->getPlayerGeneralByCampaignName(campaign->m_name);
	const AsciiString &side = general != nullptr ? general->getPlayerTemplateName() : campaign->m_playerFactionName;
	const Int templateNum = ThePlayerTemplateStore->getTemplateNumByName(side);
	TheChallengeGenerals->setCurrentPlayerTemplateNum(templateNum);
	if (TheChallengeGameInfo == nullptr)
		TheChallengeGameInfo = NEW SkirmishGameInfo;
	TheChallengeGameInfo->init();
	TheChallengeGameInfo->clearSlotList();
	TheChallengeGameInfo->reset();
	TheChallengeGameInfo->enterGame();
	TheChallengeGameInfo->setMap(TheCampaignManager->getCurrentMap());
	GameSlot slot;
	slot.setState(SLOT_PLAYER, UnicodeString(L"Soak"));
	slot.setPlayerTemplate(templateNum);
	TheChallengeGameInfo->setSlot(0, slot);
	printf("Soak: mission of %s, general %s\n", campaignName, side.str());
}

static Bool chooseSoakMap()
{
	const char *maps = getenv("SOAKMAPS");
	if (maps == nullptr)
		return FALSE;
	AsciiString rest = maps;
	AsciiString map;
	std::vector<AsciiString> list;
	while (rest.nextToken(&map, ";"))
		list.push_back(map);
	if (list.empty())
		return FALSE;
	TheWritableGlobalData->m_initialFile = list[(size_t)(s_soakMatch - 1) % list.size()];
	printf("Soak match %d uses %s\n", s_soakMatch, TheGlobalData->m_initialFile.str());
	fflush(stdout);
	if (TheGlobalData->m_initialFileIsSkirmish)
		return FALSE;
	if (const char *campaign = getenv("SOAKCAMPAIGN"))
		chooseSoakMission(campaign);
	fflush(stdout);
	TheWritableGlobalData->m_pendingFile = TheGlobalData->m_initialFile;
	GameMessage *msg = TheMessageStream->appendMessage(GameMessage::MSG_NEW_GAME);
	msg->appendIntegerArgument(GAME_SINGLE_PLAYER);
	msg->appendIntegerArgument(DIFFICULTY_NORMAL);
	msg->appendIntegerArgument(0);
	return TRUE;
}
#endif

void FrameShots::onClientUpdated()
{
#if RTS_NETWORK_SIMULATION
	static const Bool s_isClickTest = getenv("CLICKTEST") != nullptr;
	if (s_lanTestSlot >= 0 || s_isClickTest)
	{
		serviceShotRequest();
		serviceClickRequest();
	}
#endif
	if (s_lanTestSlot >= 0)
		UpdateCommandLineRoomTest();
	if (!s_enabled && s_lanTestSlot < 0)
		return;

	if (s_gameStarted)
	{
		++s_engineUpdatesSinceGameStart;
	}

#if RTS_TEST_SYNC_CHECK
	// The intro leaves this set and nothing is drawn any more, when -file starts a mission without the shell.
	if (s_soakFrames != 0 && TheGameLogic->isInGame())
		TheWritableGlobalData->m_breakTheMovie = FALSE;
#endif

	// -soak: a match that the game ended itself, for example after the victory screen.
	if (s_soakInMatch && !TheGameLogic->isInGame() && !TheGameLogic->isLoadingMap())
	{
		s_soakInMatch = FALSE;
		if (!s_soakEnding)
		{
			printf("Soak match %d was ended by the game after frame %u, memory %.0f MB\n", s_soakMatch, s_lastLogicFrame, getPrivateMegabytes());
			fflush(stdout);
			s_soakEnding = TRUE;
			if (s_soakMatch < s_soakMatches)
			{
				s_soakRestartPending = TRUE;
				s_soakWait = 0;
			}
			else
			{
				s_exitRequested = TRUE;
			}
		}
	}

	if (s_soakExitTicks != 0 && queryTicks() >= s_soakExitTicks)
	{
		s_soakExitTicks = 0;
		s_exitRequested = TRUE;
	}

	// -soak: the next match, once the last one is cleared away and the menu had a moment.
	if (s_soakRestartPending && !TheGameLogic->isInGame() && !TheGameLogic->isLoadingMap() && ++s_soakWait > 30)
	{
		s_soakRestartPending = FALSE;
		++s_soakMatch;
		if (TheGlobalData->m_fixedSeed >= 0)
			++TheWritableGlobalData->m_fixedSeed;
		s_gameStarted = FALSE;
		s_soakLastTicks = 0;
#if RTS_TEST_SYNC_CHECK
		if (chooseSoakMap())
			return;
#endif
		StartCommandLineSkirmish();
	}

	if (s_exitRequested)
	{
		// Wait until the screenshot threads have written their files before the process ends.
		if (TheDisplay == nullptr || !TheDisplay->isScreenShotWritePending())
		{
			s_exitRequested = FALSE;
			s_enabled = FALSE;
			exitGame();
		}
		return;
	}

	if (s_pendingFrames.empty() || TheDisplay == nullptr)
		return;

	// Capture after the first render that completed after the logic update which reached the listed frame.
	// The image is read back from the last presented frame, as the screenshot key does after the client
	// update, so it includes the HUD. A render that was skipped (minimized window, time multiplier) does not
	// count. When the render rate is above the logic rate, this render draws the logic frame phase
	// FramePacer::getLogicFramePhase() = min(1, logic fps / update fps), for example 0.5 at 60 render fps and
	// 30 logic fps: the client side interpolation (drawable tilt, particles) is halfway from the previous
	// logic frame to the listed one. At or below the logic rate the phase is 1, the exact logic frame.
	if (TheDisplay->getRenderedFrameCount() == s_renderCountAtLogicUpdate)
		return;

	for (size_t i = 0; i < s_pendingFrames.size(); ++i)
	{
		capture(s_pendingFrames[i]);
	}
	s_pendingFrames.clear();

	if (s_exitWhenDone && s_nextFrameIndex >= s_frames.size() && s_nextSaveIndex >= s_saveFrames.size())
	{
		s_exitRequested = TRUE;
	}
}

Bool FrameShots::prepareOutput()
{
	if (s_outputReady)
		return TRUE;
	if (s_outputFailed)
		return FALSE;

	if (s_directory.isEmpty())
	{
		s_directory = TheGlobalData->getPath_UserData();
		s_directory.concat("FrameShots");
	}
	while (s_directory.endsWith("\\") || s_directory.endsWith("/"))
	{
		s_directory.removeLastChar();
	}
	createDirectories(s_directory);

	AsciiString csvPath = s_directory;
	csvPath.concat("\\frames.csv");
	s_csv = fopen(csvPath.str(), "w");
	if (s_csv == nullptr)
	{
		s_outputFailed = TRUE;
		return FALSE;
	}
	fprintf(s_csv, "logic_frame,ms_since_game_start,engine_updates_since_game_start,render_fps_limit,"
		"actual_update_fps_limit,logic_time_scale_fps,actual_logic_time_scale_fps,current_logic_frame,logic_frame_phase,"
		"camera_x,camera_y,camera_z,camera_zoom,camera_angle,camera_pitch,update_time_ms,base_ratio,render_frames\n");
	fflush(s_csv);

	s_outputReady = TRUE;
	return TRUE;
}

void FrameShots::capture(UnsignedInt listedFrame)
{
	if (!prepareOutput())
		return;

	if (!s_noImage)
	{
		AsciiString filePath;
		filePath.format("%s\\frame_%08u.png", s_directory.str(), listedFrame);
		TheDisplay->takeScreenShotToFile(SCREENSHOT_PNG, filePath.str());
	}

	const double ms = ticksToMilliseconds(queryTicks() - s_gameStartTicks);
	Coord3D cam = {};
	Real camZoom = 0.0f, camAngle = 0.0f, camPitch = 0.0f;
	if (TheTacticalView != nullptr)
	{
		cam = TheTacticalView->getPosition();
		camZoom = TheTacticalView->getZoom();
		camAngle = TheTacticalView->getAngle();
		camPitch = TheTacticalView->getPitch();
	}
	fprintf(s_csv, "%u,%.3f,%u,%d,%d,%d,%d,%u,%.3f,%.4f,%.4f,%.4f,%.5f,%.5f,%.5f,%.4f,%.5f,%u\n",
		listedFrame,
		ms,
		s_engineUpdatesSinceGameStart,
		TheFramePacer->getFramesPerSecondLimit(),
		TheFramePacer->getActualFramesPerSecondLimit(),
		TheFramePacer->getLogicTimeScaleFps(),
		TheFramePacer->getActualLogicTimeScaleFps(),
		TheGameLogic->getFrame(),
		(double)TheFramePacer->getLogicFramePhase(),
		(double)cam.x, (double)cam.y, (double)cam.z, (double)camZoom, (double)camAngle, (double)camPitch,
		(double)TheFramePacer->getUpdateTime() * 1000.0,
		(double)TheFramePacer->getBaseOverUpdateFpsRatio(),
		(unsigned)TheDisplay->getRenderedFrameCount());
	fflush(s_csv);
}

void FrameShots::failStartup(const char *message, Int exitCode)
{
	DEBUG_LOG(("Startup failure: %s", message));
	s_failureExitCode = (exitCode != 0) ? exitCode : 1;
	if (!s_enabled && s_lanTestSlot < 0)
	{
		// A person is probably watching. With -shotFrames or -lanTest nobody may be there, so no dialog then: the copy ends by itself.
		MessageBoxA(nullptr, message, "Command & Conquer", MB_OK | MB_ICONERROR);
	}
	if (TheGameEngine != nullptr)
	{
		TheGameEngine->setQuitting(TRUE);
	}
}

void FrameShots::exitGame()
{
	if (s_csv != nullptr)
	{
		fclose(s_csv);
		s_csv = nullptr;
	}
	if (s_savesCsv != nullptr)
	{
		fclose(s_savesCsv);
		s_savesCsv = nullptr;
	}

	// The normal quit path, as used by the benchmark timer in GameEngine::execute.
	if (TheGameLogic->isInGame())
	{
		if (TheRecorder != nullptr && TheRecorder->getMode() == RECORDERMODETYPE_RECORD)
		{
			TheRecorder->stopRecording();
		}
		TheGameLogic->clearGameData();
	}
	TheGameEngine->setQuitting(TRUE);
}
