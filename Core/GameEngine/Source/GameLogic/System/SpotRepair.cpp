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

// TheSuperHackers @feature Spot repair, see SpotRepair.h.
//
// Every computer hashes the save data of every object and of some parts of the match. The packet router compares the
// tables of all players and sends the save data of every object that differs anywhere. Everybody, the packet router too,
// loads this data into the running match the same way, so that what loading does on the side happens everywhere.

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameLogic/SpotRepair.h"

#include "Common/crc.h"
#include "Common/FrameShots.h"
#include "Common/GameState.h"
#include "Common/Money.h"
#include "Common/NameKeyGenerator.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/Radar.h"
#include "Common/RandomValue.h"
#include "Common/ScoreKeeper.h"
#include "Common/Team.h"
#include "Common/ThingFactory.h"
#include "Common/ThingTemplate.h"
#include "Common/WellKnownKeys.h"
#include "Common/XferCRC.h"
#include "Common/XferLoad.h"
#include "Common/XferSave.h"
#include "GameLogic/AI.h"
#include "GameLogic/AIPathfind.h"
#include "GameLogic/AIPlayer.h"
#include "GameLogic/CaveSystem.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Module/BehaviorModule.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/ContainModule.h"
#include "GameLogic/Object.h"
#include "GameLogic/PartitionManager.h"
#include "GameLogic/ScriptEngine.h"
#include "GameLogic/Scripts.h"
#include "GameLogic/SidesList.h"

#include <map>
#include <typeinfo>
#include <set>

namespace
{
	using SpotRepair::Bytes;

	enum
	{
		TABLE_MAGIC = 0x31545053,		// "SPT1"
		PACKET_MAGIC = 0x31505053,	// "SPP1"
		MODE_FULL = 0,
		MODE_SPOT = 1,
		SPOT_MAX_PACKET_SIZE = 8 * 1024 * 1024,	// before compression: the shroud of a big map alone is ~2 MB, compressed ~40 KB
		MIN_OBJECT_LIMIT = 40,			// a spot repair may always replace this many objects
		OBJECT_LIMIT_SHARE = 5,			// and more only up to one in this many
		OBJECT_FLAG_STRUCTURE = 1
	};

	// Parts of the match with a hash of their own.
	enum
	{
		SUB_SEED,				// random numbers of the logic: repaired
		SUB_NEXT_ID,		// next object id: repaired
		SUB_ORDER,			// order of the object list: repaired
		SUB_PARTITION,	// shroud of the cells: repaired
		SUB_TEAMS,			// teams: repaired
		SUB_AI,					// the light checksum of the AI without the pathfinder: its groups are repaired
		SUB_CAVES,			// not repaired
		SUB_SCRIPTS,		// the script engine, only logged: it has values of the local player
		SUB_PATHFINDER,	// the light checksum of the pathfinder (its queue of path requests): repaired
		SUB_GRID,				// the marks of the units in the pathfinder grid: repaired
		SUB_AI_SCRIPTS,	// the state of the scripts of the computer players: repaired
		SUB_SEQUENTIAL,	// the scripts that teams and units run step by step: repaired
		SUB_COUNT
	};

	const char *const SUB_NAMES[SUB_COUNT] = { "seed", "next id", "object order", "shroud", "teams", "AI", "caves", "scripts", "pathfinder", "pathfinder grid", "AI scripts", "sequential scripts" };

	Bool isRepairedPart(Int sub)
	{
		if (sub == SUB_AI)
			return AI::friend_canLoadGroups();
		return sub == SUB_SEED || sub == SUB_NEXT_ID || sub == SUB_ORDER || sub == SUB_PARTITION || sub == SUB_PATHFINDER || sub == SUB_TEAMS || sub == SUB_GRID
			|| sub == SUB_AI_SCRIPTS || sub == SUB_SEQUENTIAL;
	}

	// The scripts of the skirmish AI players run the same everywhere. The neutral and civilian sides also have scripts
	// for the local player only (music, sounds), whose state differs between the computers.
	ScriptList *computerScripts(Int side)
	{
		SidesInfo *info = TheSidesList->getSideInfo(side);
		if (info == nullptr || info->getScriptList() == nullptr)
			return nullptr;
		Player *player = ThePlayerList->findPlayerWithNameKey(NAMEKEY(info->getDict()->getAsciiString(TheKey_playerName)));
		if (player == nullptr || !player->isSkirmishAIPlayer())
			return nullptr;
		return info->getScriptList();
	}

	void forgetConditionResults(Script *script)
	{
		for (; script != nullptr; script = script->getNext())
		{
			for (OrCondition *orCondition = script->getOrCondition(); orCondition; orCondition = orCondition->getNextOrCondition())
			{
				for (Condition *condition = orCondition->getFirstAndCondition(); condition; condition = condition->getNext())
					condition->setCustomData(0);	// 0: no result kept
			}
		}
	}

	void forgetConditionResults()
	{
		for (Int side = 0; side < TheSidesList->getNumSides(); ++side)
		{
			ScriptList *scripts = TheSidesList->getSideInfo(side)->getScriptList();
			if (scripts == nullptr)
				continue;
			forgetConditionResults(scripts->getScript());
			for (ScriptGroup *group = scripts->getScriptGroup(); group; group = group->getNext())
				forgetConditionResults(group->getScript());
		}
	}

	void saveAiScripts(Bytes &data);
	void loadAiScripts(const UnsignedByte *data, UnsignedInt size);

	Bool isComparedPart(Int sub)
	{
		return sub != SUB_SCRIPTS;
	}

	// Per player: everything except money, score and AI player (repaired by loading the whole player), money, score, AI player.
	enum
	{
		PLAYER_REST,
		PLAYER_MONEY,
		PLAYER_SCORE,
		PLAYER_AI,
		PLAYER_HASH_COUNT
	};

	const char *const PLAYER_PART_NAMES[PLAYER_HASH_COUNT] = { "player", "money", "score", "AI player" };

	Snapshot *playerPart(Player *player, Int part)
	{
		switch (part)
		{
			case PLAYER_MONEY: return player->getMoney();
			case PLAYER_SCORE: return player->getScoreKeeper();
			case PLAYER_AI: return player->friend_getAIPlayer();
			case PLAYER_REST: return player;
			default: return nullptr;
		}
	}

	//-------------------------------------------------------------------------------------------------
	// Saves into memory. Can keep the data of up to two snapshots apart and remembers where the direct parts of the
	// snapshot that is saved first begin and end.
	//-------------------------------------------------------------------------------------------------
	class XferMemorySave : public XferSave
	{
	public:
		struct Part
		{
			Snapshot *snapshot;
			size_t begin;
			size_t end;
		};

		XferMemorySave() : m_depth(0)
		{
			for (Int i = 0; i < EXCLUDE_COUNT; ++i)
				m_exclude[i] = nullptr;
			setOptions(XO_SPOT_REPAIR);
		}

		virtual void open(AsciiString identifier) override
		{
			Xfer::open(identifier);
			m_data.clear();
			m_blocks.clear();
			m_parts.clear();
			for (Int i = 0; i < EXCLUDE_COUNT; ++i)
				m_excluded[i].clear();
			m_depth = 0;
		}

		virtual void close() override {}

		virtual Int beginBlock() override
		{
			m_blocks.push_back(m_data.size());
			XferBlockSize size = 0;
			append(&size, sizeof(size));
			return XFER_OK;
		}

		virtual void endBlock() override
		{
			if (m_blocks.empty())
				throw XFER_BEGIN_END_MISMATCH;
			const size_t pos = m_blocks.back();
			m_blocks.pop_back();
			const XferBlockSize size = (XferBlockSize)(m_data.size() - pos - sizeof(XferBlockSize));
			memcpy(&m_data[pos], &size, sizeof(size));
		}

		virtual void skip(Int dataSize) override
		{
			m_data.resize(m_data.size() + dataSize, 0);
		}

		virtual void xferSnapshot(Snapshot *snapshot) override
		{
			for (Int i = 0; i < EXCLUDE_COUNT; ++i)
			{
				if (snapshot != nullptr && snapshot == m_exclude[i])
				{
					Bytes saved;
					saved.swap(m_data);
					std::vector<size_t> savedBlocks;
					savedBlocks.swap(m_blocks);
					++m_depth;
					XferSave::xferSnapshot(snapshot);
					--m_depth;
					m_excluded[i].swap(m_data);
					m_data.swap(saved);
					m_blocks.swap(savedBlocks);
					return;
				}
			}

			const Bool isPart = m_depth == 1;
			const size_t begin = m_data.size();
			++m_depth;
			XferSave::xferSnapshot(snapshot);
			--m_depth;
			if (isPart)
			{
				Part part = { snapshot, begin, m_data.size() };
				m_parts.push_back(part);
			}
			if (m_depth > 0)
			{
				Part part = { snapshot, begin, m_data.size() };
				m_allParts.push_back(part);
			}
		}

		Bytes m_data;
		std::vector<Part> m_parts;
		std::vector<Part> m_allParts;	///< every snapshot inside the first one
		enum { EXCLUDE_COUNT = 3 };
		Snapshot *m_exclude[EXCLUDE_COUNT];
		Bytes m_excluded[EXCLUDE_COUNT];

	protected:
		virtual void xferImplementation(void *data, Int dataSize) override
		{
			append(data, dataSize);
		}

	private:
		void append(const void *data, size_t size)
		{
			const UnsignedByte *bytes = (const UnsignedByte *)data;
			m_data.insert(m_data.end(), bytes, bytes + size);
		}

		std::vector<size_t> m_blocks;
		Int m_depth;
	};

	//-------------------------------------------------------------------------------------------------
	// Loads from memory, like a save game is loaded.
	//-------------------------------------------------------------------------------------------------
	class XferMemoryLoad : public XferLoad
	{
	public:
		XferMemoryLoad(const UnsignedByte *data, size_t size) : m_data(data), m_size(size), m_pos(0)
		{
			setOptions(XO_SPOT_REPAIR);
		}

		virtual void open(AsciiString identifier) override
		{
			Xfer::open(identifier);
			m_pos = 0;
		}

		virtual void close() override {}

		virtual Int beginBlock() override
		{
			XferBlockSize size;
			xferImplementation(&size, sizeof(size));
			return size;
		}

		virtual void endBlock() override {}

		virtual void skip(Int dataSize) override
		{
			if (dataSize < 0 || m_pos + dataSize > m_size)
				throw XFER_READ_ERROR;
			m_pos += dataSize;
		}

		// Remembers the snapshots that are being loaded, to tell which one failed.
		virtual void xferSnapshot(Snapshot *snapshot) override
		{
			m_stack.push_back(snapshot);
			XferLoad::xferSnapshot(snapshot);
			m_stack.pop_back();
		}

		AsciiString describeStack() const
		{
			AsciiString text;
			for (size_t i = 0; i < m_stack.size(); ++i)
			{
				if (i > 0)
					text.concat(" > ");
				text.concat(typeid(*m_stack[i]).name());
			}
			AsciiString pos;
			pos.format(" at byte %d of %d", (Int)m_pos, (Int)m_size);
			text.concat(pos);
			return text;
		}

		Bool isAtEnd() const { return m_pos == m_size; }

	protected:
		virtual void xferImplementation(void *data, Int dataSize) override
		{
			if (dataSize < 0 || m_pos + dataSize > m_size)
				throw XFER_READ_ERROR;
			memcpy(data, m_data + m_pos, dataSize);
			m_pos += dataSize;
		}

	private:
		const UnsignedByte *m_data;
		size_t m_size;
		size_t m_pos;
		std::vector<Snapshot *> m_stack;
	};

	//-------------------------------------------------------------------------------------------------
	UnsignedInt hashBytes(const UnsignedByte *data, size_t size, UnsignedInt start = 0)
	{
		CRC crc;
		if (start != 0)
			crc.computeCRC(&start, sizeof(start));
		if (size > 0)
			crc.computeCRC(data, (Int)size);
		return crc.get();
	}

	UnsignedInt hashBytes(const Bytes &data)
	{
		return hashBytes(data.empty() ? nullptr : &data[0], data.size());
	}

	UnsignedInt hashSnapshot(Snapshot *snapshot)
	{
		if (snapshot == nullptr)
			return 0;
		XferMemorySave xfer;
		xfer.open("spot");
		xfer.xferSnapshot(snapshot);
		xfer.close();
		return hashBytes(xfer.m_data);
	}

	// The bytes of the light checksum: the AI and the pathfinder save nothing in a save game, but they are in the
	// checksum of the match.
	class XferCRCBytes : public XferCRC
	{
	public:
		XferCRCBytes(Snapshot *skip = nullptr) : m_skip(skip) {}
		virtual void xferSnapshot(Snapshot *snapshot) override
		{
			if (snapshot != m_skip)
				XferCRC::xferSnapshot(snapshot);
		}
		Bytes m_data;
	protected:
		virtual void xferImplementation(void *data, Int dataSize) override
		{
			if (data != nullptr && dataSize > 0)
				m_data.insert(m_data.end(), (const UnsignedByte *)data, (const UnsignedByte *)data + dataSize);
		}
		Snapshot *m_skip;
	};

	void saveLightState(Snapshot *snapshot, Bytes &data, Snapshot *skip = nullptr)
	{
		data.clear();
		if (snapshot == nullptr)
			return;
		XferCRCBytes xfer(skip);
		xfer.open("spot");
		xfer.xferSnapshot(snapshot);
		xfer.close();
		data.swap(xfer.m_data);
	}

	UnsignedInt hashLightState(Snapshot *snapshot, Snapshot *skip = nullptr)
	{
		Bytes data;
		saveLightState(snapshot, data, skip);
		return hashBytes(data);
	}

	void loadTeams(const UnsignedByte *data, UnsignedInt size)
	{
		XferMemoryLoad xfer(data, size);
		xfer.open("spot");
		xfer.setOptions(XO_NO_POST_PROCESSING | XO_IN_PLACE);
		xfer.xferSnapshot(TheTeamFactory);
		xfer.close();
	}

	// The marks of the units in the pathfinder grid are in no save game: a full load makes them new from the
	// objects. Here they come from the packet router, as they are, because their history matters.
	enum { GRID_VALUES = 5 };

	template <class F> void forEachMarkedCell(F f)
	{
		Pathfinder *pathfinder = TheAI->pathfinder();
		const ICoord2D *extent = pathfinder->getExtent();
		for (Int layer = LAYER_GROUND; layer <= LAYER_LAST; ++layer)
		{
			if (!pathfinder->friend_isLayerUsed(layer))
				continue;
			for (Int y = 0; y <= extent->y; ++y)
			{
				for (Int x = 0; x <= extent->x; ++x)
				{
					PathfindCell *cell = pathfinder->getCell((PathfindLayerEnum)layer, x, y);
					if (cell != nullptr && cell->hasInfo()
						&& (cell->getPosUnit() != INVALID_ID || cell->getGoalUnit() != INVALID_ID || cell->getGoalAircraft() != INVALID_ID))
						f(cell, layer, x, y);
				}
			}
		}
	}

	struct GridSaver
	{
		std::vector<UnsignedInt> *values;
		void operator()(PathfindCell *cell, Int layer, Int x, Int y)
		{
			values->push_back((UnsignedInt)layer);
			values->push_back((UnsignedInt)(x | (y << 16)));
			values->push_back((UnsignedInt)cell->getPosUnit());
			values->push_back((UnsignedInt)cell->getGoalUnit());
			values->push_back((UnsignedInt)cell->getGoalAircraft());
		}
	};

	struct GridClearer
	{
		void operator()(PathfindCell *cell, Int layer, Int x, Int y)
		{
			ICoord2D pos;
			pos.x = x;
			pos.y = y;
			if (cell->getGoalUnit() != INVALID_ID)
				cell->setGoalUnit(INVALID_ID, pos);
			if (cell->getPosUnit() != INVALID_ID)
				cell->setPosUnit(INVALID_ID, pos);
			if (cell->getGoalAircraft() != INVALID_ID)
				cell->setGoalAircraft(INVALID_ID, pos);
		}
	};

	void saveGrid(Bytes &data)
	{
		std::vector<UnsignedInt> values;
		values.reserve(4096);
		GridSaver saver;
		saver.values = &values;
		forEachMarkedCell(saver);
		data.resize(values.size() * sizeof(UnsignedInt));
		if (!values.empty())
			memcpy(&data[0], &values[0], data.size());
	}

	UnsignedInt hashGrid()
	{
		Bytes data;
		saveGrid(data);
		return hashBytes(data);
	}

	void loadGrid(const UnsignedByte *data, UnsignedInt size)
	{
		GridClearer clearer;
		forEachMarkedCell(clearer);
		Pathfinder *pathfinder = TheAI->pathfinder();
		const UnsignedInt count = size / (GRID_VALUES * sizeof(UnsignedInt));
		for (UnsignedInt i = 0; i < count; ++i)
		{
			UnsignedInt v[GRID_VALUES];
			memcpy(v, data + i * sizeof(v), sizeof(v));
			ICoord2D pos;
			pos.x = (Int)(v[1] & 0xFFFF);
			pos.y = (Int)(v[1] >> 16);
			PathfindCell *cell = v[0] <= (UnsignedInt)LAYER_LAST ? pathfinder->getCell((PathfindLayerEnum)v[0], pos.x, pos.y) : nullptr;
			if (cell == nullptr)
				continue;
			if ((ObjectID)v[3] != INVALID_ID)
				cell->setGoalUnit((ObjectID)v[3], pos);
			if ((ObjectID)v[2] != INVALID_ID)
				cell->setPosUnit((ObjectID)v[2], pos);
			if ((ObjectID)v[4] != INVALID_ID)
				cell->setGoalAircraft((ObjectID)v[4], pos);
		}
	}

	// A cell under a structure keeps its search record after the last unit or aircraft has left it. The rough path search may
	// leave a block only at a cell with a record, so records that only one computer has would lead units another way there.
	void releaseUnmarkedCells()
	{
		Pathfinder *pathfinder = TheAI->pathfinder();
		const ICoord2D *extent = pathfinder->getExtent();
		for (Int layer = LAYER_GROUND; layer <= LAYER_LAST; ++layer)
		{
			if (!pathfinder->friend_isLayerUsed(layer))
				continue;
			for (Int y = 0; y <= extent->y; ++y)
			{
				for (Int x = 0; x <= extent->x; ++x)
				{
					PathfindCell *cell = pathfinder->getCell((PathfindLayerEnum)layer, x, y);
					if (cell != nullptr)
						cell->friend_releaseUnmarkedInfo();
				}
			}
		}
	}

	void saveSnapshot(Snapshot *snapshot, Bytes &data)
	{
		XferMemorySave xfer;
		xfer.open("spot");
		xfer.xferSnapshot(snapshot);
		xfer.close();
		data.swap(xfer.m_data);
	}

	void saveAiScripts(Bytes &data)
	{
		XferMemorySave xfer;
		xfer.open("spot");
		for (Int side = 0; side < TheSidesList->getNumSides(); ++side)
		{
			ScriptList *scripts = computerScripts(side);
			if (scripts == nullptr)
				continue;
			Int index = side;
			xfer.xferInt(&index);
			xfer.xferSnapshot(scripts);
		}
		xfer.close();
		data.swap(xfer.m_data);
	}

	void loadAiScripts(const UnsignedByte *data, UnsignedInt size)
	{
		XferMemoryLoad xfer(data, size);
		xfer.open("spot");
		xfer.setOptions(XO_NO_POST_PROCESSING | XO_IN_PLACE);
		while (!xfer.isAtEnd())
		{
			Int side = -1;
			xfer.xferInt(&side);
			ScriptList *scripts = side >= 0 && side < TheSidesList->getNumSides() ? computerScripts(side) : nullptr;
			if (scripts == nullptr)
				throw SC_INVALID_DATA;
			xfer.xferSnapshot(scripts);
		}
		xfer.close();
	}

	void saveSequentialScripts(Bytes &data)
	{
		XferMemorySave xfer;
		xfer.open("spot");
		TheScriptEngine->friend_saveSequentialScripts(&xfer);
		xfer.close();
		data.swap(xfer.m_data);
	}

	UnsignedInt hashObject(Object *obj)
	{
		XferMemorySave xfer;
		xfer.open("spot");
		xfer.xferSnapshot(obj);
		xfer.close();
		const AsciiString &name = obj->getTemplate()->getName();
		return hashBytes(xfer.m_data.empty() ? nullptr : &xfer.m_data[0], xfer.m_data.size(), hashBytes((const UnsignedByte *)name.str(), name.getLength()));
	}

	// Name of a direct part of an object: the tag of its module, or its number.
	template <class T> const char *className(T *p)
	{
		const char *name = typeid(*p).name();
		if (strncmp(name, "class ", 6) == 0)
			return name + 6;
		if (strncmp(name, "struct ", 7) == 0)
			return name + 7;
		return name;
	}

	AsciiString partName(Object *obj, Snapshot *snapshot, size_t index)
	{
		for (BehaviorModule **b = obj->getBehaviorModules(); *b; ++b)
		{
			if (static_cast<Snapshot *>(*b) == snapshot)
			{
				AsciiString name;
				name.format("%s (%s)", TheNameKeyGenerator->keyToName((*b)->getModuleTagNameKey()).str(), className(*b));
				return name;
			}
		}
		AsciiString name;
		name.format("part %d (%s)", (Int)index, snapshot != nullptr ? className(snapshot) : "?");
		return name;
	}

	// Hash of every direct part of an object, the rest of the object as the last value.
	void hashObjectParts(Object *obj, std::vector<UnsignedInt> &hashes, std::vector<AsciiString> *names, std::vector<Bytes> *bytes = nullptr)
	{
		XferMemorySave xfer;
		xfer.open("spot");
		xfer.xferSnapshot(obj);
		xfer.close();
		hashes.clear();
		Bytes rest;
		size_t pos = 0;
		for (size_t i = 0; i < xfer.m_parts.size(); ++i)
		{
			const XferMemorySave::Part &part = xfer.m_parts[i];
			hashes.push_back(hashBytes(&xfer.m_data[0] + part.begin, part.end - part.begin));
			if (names != nullptr)
				names->push_back(partName(obj, part.snapshot, i));
			if (bytes != nullptr)
				bytes->push_back(Bytes(xfer.m_data.begin() + part.begin, xfer.m_data.begin() + part.end));
			rest.insert(rest.end(), xfer.m_data.begin() + pos, xfer.m_data.begin() + part.begin);
			pos = part.end;
		}
		rest.insert(rest.end(), xfer.m_data.begin() + pos, xfer.m_data.end());
		hashes.push_back(hashBytes(rest));
		if (names != nullptr)
			names->push_back("object");
		if (bytes != nullptr)
			bytes->push_back(rest);
	}

	//-------------------------------------------------------------------------------------------------
	// Writing and reading of tables and packets.
	//-------------------------------------------------------------------------------------------------
	class Writer
	{
	public:
		explicit Writer(Bytes &data) : m_data(data) {}
		void put(const void *data, size_t size)
		{
			const UnsignedByte *bytes = (const UnsignedByte *)data;
			m_data.insert(m_data.end(), bytes, bytes + size);
		}
		void putInt(UnsignedInt value) { put(&value, sizeof(value)); }
		void putBytes(const Bytes &data)
		{
			putInt((UnsignedInt)data.size());
			if (!data.empty())
				put(&data[0], data.size());
		}
		void putString(const AsciiString &text)
		{
			putInt((UnsignedInt)text.getLength());
			put(text.str(), text.getLength());
		}
	private:
		Bytes &m_data;
	};

	class Reader
	{
	public:
		Reader(const Bytes &data) : m_data(data.empty() ? nullptr : &data[0]), m_size(data.size()), m_pos(0), m_ok(TRUE) {}
		Reader(const UnsignedByte *data, size_t size) : m_data(data), m_size(size), m_pos(0), m_ok(TRUE) {}
		Bool get(void *data, size_t size)
		{
			if (!m_ok || m_pos + size > m_size)
			{
				m_ok = FALSE;
				memset(data, 0, size);
				return FALSE;
			}
			memcpy(data, m_data + m_pos, size);
			m_pos += size;
			return TRUE;
		}
		UnsignedInt getInt()
		{
			UnsignedInt value = 0;
			get(&value, sizeof(value));
			return value;
		}
		// Points into the data, without a copy.
		const UnsignedByte *getBlock(UnsignedInt &size)
		{
			size = getInt();
			if (!m_ok || m_pos + size > m_size)
			{
				m_ok = FALSE;
				size = 0;
				return nullptr;
			}
			const UnsignedByte *block = m_data + m_pos;
			m_pos += size;
			return block;
		}
		AsciiString getString()
		{
			UnsignedInt size;
			const UnsignedByte *text = getBlock(size);
			AsciiString result;
			if (text != nullptr && size < 1024)
			{
				char buffer[1024];
				memcpy(buffer, text, size);
				buffer[size] = 0;
				result = buffer;
			}
			else if (size != 0)
				m_ok = FALSE;
			return result;
		}
		Bool isOk() const { return m_ok; }
		Bool isAtEnd() const { return m_ok && m_pos == m_size; }
	private:
		const UnsignedByte *m_data;
		size_t m_size;
		size_t m_pos;
		Bool m_ok;
	};

	struct ObjectEntry
	{
		UnsignedInt id;
		UnsignedInt hash;
		UnsignedInt flags;
	};

	struct Table
	{
		UnsignedInt frame;
		UnsignedInt sub[SUB_COUNT];
		std::vector<UnsignedInt> players;	// PLAYER_HASH_COUNT per player
		std::vector<ObjectEntry> objects;	// in the order of the object list
	};

	Bool readTable(const UnsignedByte *data, size_t size, Table &table)
	{
		Reader reader(data, size);
		if (reader.getInt() != TABLE_MAGIC)
			return FALSE;
		table.frame = reader.getInt();
		const UnsignedInt playerCount = reader.getInt();
		const UnsignedInt objectCount = reader.getInt();
		if (playerCount > MAX_PLAYER_COUNT || objectCount > 1000000)
			return FALSE;
		for (Int i = 0; i < SUB_COUNT; ++i)
			table.sub[i] = reader.getInt();
		table.players.resize(playerCount * PLAYER_HASH_COUNT);
		for (size_t i = 0; i < table.players.size(); ++i)
			table.players[i] = reader.getInt();
		table.objects.resize(objectCount);
		for (size_t i = 0; i < table.objects.size(); ++i)
		{
			table.objects[i].id = reader.getInt();
			table.objects[i].hash = reader.getInt();
			table.objects[i].flags = reader.getInt();
		}
		return reader.isAtEnd();
	}

	Bool readTable(const Bytes &data, Table &table)
	{
		return readTable(data.empty() ? nullptr : &data[0], data.size(), table);
	}

	UnsignedInt hashObjectOrder()
	{
		CRC crc;
		for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
		{
			const ObjectID id = obj->getID();
			crc.computeCRC(&id, sizeof(id));
		}
		return crc.get();
	}

	void hashPlayer(Player *player, UnsignedInt hashes[PLAYER_HASH_COUNT])
	{
		XferMemorySave xfer;
		xfer.m_exclude[0] = player->getMoney();
		xfer.m_exclude[1] = player->getScoreKeeper();
		xfer.m_exclude[2] = player->friend_getAIPlayer();
		xfer.open("spot");
		xfer.xferSnapshot(player);
		xfer.close();
		hashes[PLAYER_REST] = hashBytes(xfer.m_data);
		hashes[PLAYER_MONEY] = hashBytes(xfer.m_excluded[0]);
		hashes[PLAYER_SCORE] = hashBytes(xfer.m_excluded[1]);
		hashes[PLAYER_AI] = hashBytes(xfer.m_excluded[2]);
	}

	// Lines for the log, kept short.
	void addLine(AsciiString &report, const char *format, ...)
	{
		if (report.getLength() > 4000)
			return;
		char buffer[512];
		va_list args;
		va_start(args, format);
		vsnprintf(buffer, sizeof(buffer), format, args);
		va_end(args);
		buffer[sizeof(buffer) - 1] = 0;
		report.concat(buffer);
		report.concat("\n");
	}

	// The pathfinder marks the cells of every unit. Loading sets the cells of the unit anew, so the old marks go first, and the
	// unit is marked again where it is after loading.
	void unmarkInPathfinder(Object *obj)
	{
		if (obj->getAIUpdateInterface() != nullptr)
		{
			TheAI->pathfinder()->removeGoal(obj);
			TheAI->pathfinder()->removePos(obj);
		}
	}

	void markInPathfinder(Object *obj)
	{
		AIUpdateInterface *ai = obj->getAIUpdateInterface();
		if (ai != nullptr)
		{
			ICoord2D none;
			none.x = none.y = -1;
			ai->setCurPathfindCell(none);
			TheAI->pathfinder()->updatePos(obj, obj->getPosition());
		}
	}

	// Saves an object and remembers its nested parts.
	struct SavedObject
	{
		Bytes data;
		std::vector<XferMemorySave::Part> parts;
	};

	void saveObject(Object *obj, SavedObject &saved)
	{
		XferMemorySave xfer;
		xfer.open("spot");
		xfer.xferSnapshot(obj);
		xfer.close();
		saved.data.swap(xfer.m_data);
		saved.parts.swap(xfer.m_allParts);
	}

	// The smallest nested part that changed, for the log.
	AsciiString describeChange(const SavedObject &before, const SavedObject &after)
	{
		const XferMemorySave::Part *best = nullptr;
		const XferMemorySave::Part *bestAfter = nullptr;
		for (size_t k = 0; k < before.parts.size() && k < after.parts.size(); ++k)
		{
			const XferMemorySave::Part &a = before.parts[k];
			const XferMemorySave::Part &b = after.parts[k];
			const Bool same = a.end - a.begin == b.end - b.begin
				&& memcmp(&before.data[0] + a.begin, &after.data[0] + b.begin, a.end - a.begin) == 0;
			if (!same && (best == nullptr || a.end - a.begin < best->end - best->begin))
			{
				best = &a;
				bestAfter = &b;
			}
		}
		AsciiString text;
		if (best == nullptr)
		{
			text = "the object itself";
			return text;
		}
		size_t first = 0;
		while (first < best->end - best->begin && first < bestAfter->end - bestAfter->begin
				&& before.data[best->begin + first] == after.data[bestAfter->begin + first])
			++first;
		text.format("%s, %d -> %d bytes, first difference at byte %d:", typeid(*best->snapshot).name(), (Int)(best->end - best->begin),
			(Int)(bestAfter->end - bestAfter->begin), (Int)first);
		for (Int side = 0; side < 2; ++side)
		{
			const SavedObject &saved = side == 0 ? before : after;
			const XferMemorySave::Part &part = side == 0 ? *best : *bestAfter;
			text.concat(side == 0 ? " " : " -> ");
			for (size_t k = first; k < first + 12 && part.begin + k < part.end; ++k)
			{
				AsciiString b;
				b.format("%02X", saved.data[part.begin + k]);
				text.concat(b);
			}
		}
		return text;
	}

	// The objects that the last packet loaded, for the parts in finishPacket.
	std::vector<ObjectID> s_lastLoaded;
	UnsignedInt s_lastApplyFrame = 0;

	// Ids of objects that were repaired before, to tell repeated differences.
	std::map<UnsignedInt, Int> s_repairCount;

	// After a load that stopped half way: the update lists again from the modules of the objects, so that the game goes
	// on until the full resync puts the whole match right.
	void keepRunningAfterFailedLoad()
	{
		try
		{
			TheGameLogic->friend_rebuildSleepyUpdates();
		}
		catch (...)
		{
		}
	}
}

//-------------------------------------------------------------------------------------------------
void SpotRepair::buildTable(Bytes &table, AsciiString *timing)
{
	LARGE_INTEGER freq, t0, t1;
	QueryPerformanceFrequency(&freq);
	QueryPerformanceCounter(&t0);
#define SPOT_LAP(name) if (timing != nullptr) { QueryPerformanceCounter(&t1); AsciiString lap; lap.format("%s %.1f ms, ", name, 1000.0 * (double)(t1.QuadPart - t0.QuadPart) / (double)freq.QuadPart); timing->concat(lap); t0 = t1; }
	table.clear();
	Writer writer(table);
	writer.putInt(TABLE_MAGIC);
	writer.putInt(TheGameLogic->getFrame());
	const Int playerCount = ThePlayerList->getPlayerCount();
	writer.putInt((UnsignedInt)playerCount);
	writer.putInt(TheGameLogic->getObjectCount());

	UnsignedInt sub[SUB_COUNT];
	{
		UnsignedInt seed[6];
		GetGameLogicRandomState(seed);
		sub[SUB_SEED] = hashBytes((const UnsignedByte *)seed, sizeof(seed));
	}
	sub[SUB_NEXT_ID] = (UnsignedInt)TheGameLogic->getObjectIDCounter();
	sub[SUB_ORDER] = hashObjectOrder();
	SPOT_LAP("start");
	sub[SUB_PARTITION] = hashSnapshot(ThePartitionManager);
	SPOT_LAP("shroud");
	sub[SUB_TEAMS] = hashSnapshot(TheTeamFactory);
	SPOT_LAP("teams");
	sub[SUB_AI] = hashLightState(TheAI, TheAI->pathfinder());
	sub[SUB_PATHFINDER] = hashLightState(TheAI->pathfinder());
	sub[SUB_GRID] = hashGrid();
	SPOT_LAP("grid");
	SPOT_LAP("AI");
	sub[SUB_CAVES] = hashSnapshot(TheCaveSystem);
	sub[SUB_SCRIPTS] = hashSnapshot(TheScriptEngine);
	{
		Bytes data;
		saveAiScripts(data);
		sub[SUB_AI_SCRIPTS] = hashBytes(data);
		saveSequentialScripts(data);
		sub[SUB_SEQUENTIAL] = hashBytes(data);
	}
	SPOT_LAP("scripts");
	for (Int i = 0; i < SUB_COUNT; ++i)
		writer.putInt(sub[i]);

	for (Int i = 0; i < playerCount; ++i)
	{
		UnsignedInt hashes[PLAYER_HASH_COUNT];
		hashPlayer(ThePlayerList->getNthPlayer(i), hashes);
		for (Int k = 0; k < PLAYER_HASH_COUNT; ++k)
			writer.putInt(hashes[k]);
	}
	SPOT_LAP("players");

	UnsignedInt count = 0;
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		writer.putInt((UnsignedInt)obj->getID());
		writer.putInt(hashObject(obj));
		writer.putInt(obj->isKindOf(KINDOF_STRUCTURE) ? OBJECT_FLAG_STRUCTURE : 0);
		++count;
	}
	SPOT_LAP("objects");
#undef SPOT_LAP
	// the object count in the header must be right
	memcpy(&table[3 * sizeof(UnsignedInt)], &count, sizeof(count));
}

//-------------------------------------------------------------------------------------------------
Bool SpotRepair::buildPacket(const Bytes &hostTableData, const std::vector<Bytes> &clientTableData, Bytes &packet, AsciiString &report)
{
	packet.clear();
	Writer writer(packet);
	writer.putInt(PACKET_MAGIC);
	writer.putInt(TheGameLogic->getFrame());

	Table host;
	Bool full = !readTable(hostTableData, host);
	if (full)
		addLine(report, "host table broken");

	std::set<UnsignedInt> objectsToSend;
	Bool sendPartition = FALSE;
	Bool sendPathfinder = FALSE;
	Bool sendTeams = FALSE;
	Bool sendGrid = FALSE;
	Bool sendGroups = FALSE;
	Bool sendAiScripts = FALSE;
	Bool sendSequential = FALSE;
	Bool structuresDiffer = FALSE;
	std::set<Int> playerParts;	// player * PLAYER_HASH_COUNT + part
	Int extraCount = 0;

	std::map<UnsignedInt, size_t> hostIndex;
	for (size_t i = 0; i < host.objects.size(); ++i)
		hostIndex[host.objects[i].id] = i;

	for (size_t c = 0; c < clientTableData.size() && !full; ++c)
	{
		Table client;
		if (!readTable(clientTableData[c], client) || client.frame != host.frame || client.players.size() != host.players.size())
		{
			addLine(report, "table %d broken or of another frame", (Int)c);
			full = TRUE;
			break;
		}

		for (Int i = 0; i < SUB_COUNT; ++i)
		{
			if (client.sub[i] == host.sub[i] || !isComparedPart(i))
				continue;
			addLine(report, "table %d: %s differs", (Int)c, SUB_NAMES[i]);
			if (i == SUB_PARTITION)
				sendPartition = TRUE;
			else if (i == SUB_PATHFINDER)
				sendPathfinder = TRUE;
			else if (i == SUB_TEAMS)
				sendTeams = TRUE;
			else if (i == SUB_GRID)
				sendGrid = TRUE;
			else if (i == SUB_AI && isRepairedPart(i))
				sendGroups = TRUE;
			else if (i == SUB_AI_SCRIPTS)
				sendAiScripts = TRUE;
			else if (i == SUB_SEQUENTIAL)
				sendSequential = TRUE;
			else if (!isRepairedPart(i))
				full = TRUE;
		}

		for (size_t i = 0; i < host.players.size(); ++i)
		{
			if (client.players[i] == host.players[i])
				continue;
			const Int part = (Int)(i % PLAYER_HASH_COUNT);
			addLine(report, "table %d: %s %d differs", (Int)c, PLAYER_PART_NAMES[part], (Int)(i / PLAYER_HASH_COUNT));
			playerParts.insert((Int)i);
			// An AI player refers to the teams it builds, a player to its team prototypes and default team.
			if (part == PLAYER_AI || part == PLAYER_REST)
				sendTeams = TRUE;
		}

		std::set<UnsignedInt> clientIds;
		for (size_t i = 0; i < client.objects.size(); ++i)
		{
			const ObjectEntry &entry = client.objects[i];
			clientIds.insert(entry.id);
			std::map<UnsignedInt, size_t>::const_iterator it = hostIndex.find(entry.id);
			if (it == hostIndex.end())
			{
				++extraCount;
				if (entry.flags & OBJECT_FLAG_STRUCTURE)
				{
					addLine(report, "table %d: extra structure %u", (Int)c, entry.id);
					structuresDiffer = TRUE;
				}
			}
			else if (host.objects[it->second].hash != entry.hash)
				objectsToSend.insert(entry.id);
		}
		for (size_t i = 0; i < host.objects.size(); ++i)
		{
			if (clientIds.count(host.objects[i].id) == 0)
			{
				objectsToSend.insert(host.objects[i].id);
				if (host.objects[i].flags & OBJECT_FLAG_STRUCTURE)
				{
					addLine(report, "table %d: missing structure %u", (Int)c, host.objects[i].id);
					structuresDiffer = TRUE;
				}
			}
		}
	}

	// Making or removing a structure there changes the data of its player (power, build list), whichever player it is.
	if (structuresDiffer)
	{
		for (size_t i = 0; i < host.players.size(); i += PLAYER_HASH_COUNT)
			playerParts.insert((Int)i + PLAYER_REST);
		sendTeams = TRUE;
	}

	const size_t limit = max((size_t)MIN_OBJECT_LIMIT, host.objects.size() / OBJECT_LIMIT_SHARE);
	if (!full && objectsToSend.size() + extraCount > limit)
	{
		addLine(report, "too many objects differ: %d, %d extra", (Int)objectsToSend.size(), extraCount);
		full = TRUE;
	}

	// The objects in and around a container are repaired together, their lists point at each other.
	if (!full)
	{
		std::set<UnsignedInt> more;
		for (std::set<UnsignedInt>::const_iterator it = objectsToSend.begin(); it != objectsToSend.end(); ++it)
		{
			Object *obj = TheGameLogic->findObjectByID((ObjectID)*it);
			if (obj == nullptr)
				continue;
			if (obj->getContainedBy() != nullptr)
				more.insert((UnsignedInt)obj->getContainedBy()->getID());
			ContainModuleInterface *contain = obj->getContain();
			if (contain != nullptr)
			{
				const ContainedItemsList *items = contain->getContainedItemsList();
				if (items != nullptr)
				{
					for (ContainedItemsList::const_iterator item = items->begin(); item != items->end(); ++item)
						more.insert((UnsignedInt)(*item)->getID());
				}
			}
		}
		objectsToSend.insert(more.begin(), more.end());
	}

	if (full)
	{
		writer.putInt(MODE_FULL);
		return FALSE;
	}

	writer.putInt(MODE_SPOT);
	{
		UnsignedInt seed[6];
		GetGameLogicRandomState(seed);
		writer.put(seed, sizeof(seed));
	}
	writer.putInt((UnsignedInt)TheGameLogic->getObjectIDCounter());
	writer.putBytes(hostTableData);

	// money and score
	writer.putInt((UnsignedInt)playerParts.size());
	for (std::set<Int>::const_iterator it = playerParts.begin(); it != playerParts.end(); ++it)
	{
		Player *player = ThePlayerList->getNthPlayer(*it / PLAYER_HASH_COUNT);
		Bytes data;
		saveSnapshot(playerPart(player, *it % PLAYER_HASH_COUNT), data);
		writer.putInt((UnsignedInt)*it);
		writer.putBytes(data);
	}

	{
		Bytes data;
		if (sendPartition)
			saveSnapshot(ThePartitionManager, data);
		writer.putBytes(data);
	}
	{
		Bytes data;
		if (sendPathfinder)
			saveLightState(TheAI->pathfinder(), data);
		writer.putBytes(data);
	}
	{
		Bytes data;
		if (sendTeams)
			saveSnapshot(TheTeamFactory, data);
		writer.putBytes(data);
		std::vector<TeamID> ids;
		if (sendTeams)
			TheTeamFactory->friend_getTeamIDs(ids);
		writer.putInt((UnsignedInt)ids.size());
		for (size_t i = 0; i < ids.size(); ++i)
			writer.putInt((UnsignedInt)ids[i]);
	}
	{
		Bytes data;
		if (sendGrid)
			saveGrid(data);
		writer.putInt(sendGrid ? 1 : 0);
		writer.putBytes(data);
	}
	{
		Bytes data;
		if (sendGroups)
		{
			XferMemorySave xfer;
			xfer.open("spot");
			TheAI->friend_saveGroups(&xfer);
			xfer.close();
			data.swap(xfer.m_data);
		}
		writer.putBytes(data);
	}
	{
		Bytes data;
		if (sendAiScripts)
			saveAiScripts(data);
		writer.putBytes(data);
	}
	{
		Bytes data;
		if (sendSequential)
			saveSequentialScripts(data);
		writer.putBytes(data);
	}

	// objects, in the order of the object list
	UnsignedInt objectCount = 0;
	const size_t countPos = packet.size();
	writer.putInt(0);
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		const UnsignedInt id = (UnsignedInt)obj->getID();
		if (objectsToSend.count(id) == 0)
			continue;
		Bytes data;
		saveSnapshot(obj, data);
		std::vector<UnsignedInt> parts;
		hashObjectParts(obj, parts, nullptr);
		writer.putInt(id);
		writer.putString(obj->getTemplate()->getName());
		writer.putBytes(data);
		writer.putInt((UnsignedInt)parts.size());
		for (size_t i = 0; i < parts.size(); ++i)
			writer.putInt(parts[i]);
		++objectCount;
		if (++s_repairCount[id] > 1)
			addLine(report, "object %u %s differs again (%d times)", id, obj->getTemplate()->getName().str(), s_repairCount[id]);
	}
	memcpy(&packet[countPos], &objectCount, sizeof(objectCount));

	if (packet.size() > SPOT_MAX_PACKET_SIZE)
	{
		addLine(report, "packet too big: %d bytes", (Int)packet.size());
		packet.resize(3 * sizeof(UnsignedInt));
		const UnsignedInt mode = MODE_FULL;
		memcpy(&packet[2 * sizeof(UnsignedInt)], &mode, sizeof(mode));
		return FALSE;
	}

	addLine(report, "spot repair: %d objects, %d extra, %d player parts, shroud %s, groups %s, %d bytes", (Int)objectCount, extraCount,
		(Int)playerParts.size(), sendPartition ? "yes" : "no", sendGroups ? "yes" : "no", (Int)packet.size());
	return TRUE;
}

//-------------------------------------------------------------------------------------------------
void SpotRepair::finishPacket(Bytes &packet)
{
	Bytes table;
	buildTable(table);
	Writer writer(packet);
	writer.putBytes(table);

	// the parts of the loaded objects, to tell what still differs
	Bytes parts;
	Writer partWriter(parts);
	for (size_t i = 0; i < s_lastLoaded.size(); ++i)
	{
		Object *obj = TheGameLogic->findObjectByID(s_lastLoaded[i]);
		if (obj == nullptr)
			continue;
		std::vector<UnsignedInt> hashes;
		hashObjectParts(obj, hashes, nullptr);
		partWriter.putInt((UnsignedInt)obj->getID());
		partWriter.putInt((UnsignedInt)hashes.size());
		for (size_t k = 0; k < hashes.size(); ++k)
			partWriter.putInt(hashes[k]);
	}
	writer.putBytes(parts);
}

//-------------------------------------------------------------------------------------------------
Bool SpotRepair::isSpotPacket(const Bytes &packet, UnsignedInt frame)
{
	Reader reader(packet);
	return reader.getInt() == PACKET_MAGIC && reader.getInt() == frame && reader.getInt() == MODE_SPOT && reader.isOk();
}

//-------------------------------------------------------------------------------------------------
Bool SpotRepair::applyPacket(const Bytes &packet, AsciiString &report)
{
	Reader reader(packet);
	if (reader.getInt() != PACKET_MAGIC || reader.getInt() != TheGameLogic->getFrame() || reader.getInt() != MODE_SPOT)
	{
		addLine(report, "packet broken");
		return FALSE;
	}

	UnsignedInt seed[6];
	reader.get(seed, sizeof(seed));
	const UnsignedInt nextId = reader.getInt();
	UnsignedInt hostTableSize;
	const UnsignedByte *hostTableData = reader.getBlock(hostTableSize);
	Table host;
	if (!reader.isOk() || !readTable(hostTableData, hostTableSize, host))
	{
		addLine(report, "packet broken");
		return FALSE;
	}

	Bool ok = TRUE;
	const UnsignedByte *expectedData = nullptr;
	UnsignedInt expectedSize = 0;
	const UnsignedByte *expectedParts = nullptr;
	UnsignedInt expectedPartsSize = 0;
	try
	{
		// Objects the packet router doesn't have go away, without dying.
		std::set<UnsignedInt> hostIds;
		for (size_t i = 0; i < host.objects.size(); ++i)
			hostIds.insert(host.objects[i].id);
		std::vector<Object *> extra;
		for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
		{
			if (hostIds.count((UnsignedInt)obj->getID()) == 0)
				extra.push_back(obj);
		}
		for (size_t i = 0; i < extra.size(); ++i)
		{
			addLine(report, "removed extra object %u %s", (UnsignedInt)extra[i]->getID(), extra[i]->getTemplate()->getName().str());
			// Its marks in the pathfinder grid would block the others here only.
			unmarkInPathfinder(extra[i]);
			TheGameLogic->destroyObject(extra[i]);
		}
		TheGameLogic->friend_processDestroyList();

		// money and score; the AI players later, after the teams they build
		struct DeferredPart { Snapshot *snapshot; const UnsignedByte *data; UnsignedInt size; };
		std::vector<DeferredPart> aiParts;
		const UnsignedInt playerPartCount = reader.getInt();
		for (UnsignedInt i = 0; i < playerPartCount && reader.isOk(); ++i)
		{
			const UnsignedInt index = reader.getInt();
			UnsignedInt size;
			const UnsignedByte *data = reader.getBlock(size);
			Player *player = ThePlayerList->getNthPlayer((Int)(index / PLAYER_HASH_COUNT));
			if (data == nullptr || player == nullptr)
				continue;
			Snapshot *snapshot = playerPart(player, (Int)(index % PLAYER_HASH_COUNT));
			if (snapshot == nullptr)
				continue;
			if ((index % PLAYER_HASH_COUNT) == PLAYER_AI || (index % PLAYER_HASH_COUNT) == PLAYER_REST)
			{
				DeferredPart part = { snapshot, data, size };
				aiParts.push_back(part);
				continue;
			}
			XferMemoryLoad xfer(data, size);
			xfer.open("spot");
			xfer.setOptions(XO_NO_POST_PROCESSING | XO_IN_PLACE);
			xfer.xferSnapshot(snapshot);
			xfer.close();
		}

		UnsignedInt partitionSize;
		const UnsignedByte *partitionData = reader.getBlock(partitionSize);
		UnsignedInt pathfinderSize;
		const UnsignedByte *pathfinderData = reader.getBlock(pathfinderSize);
		UnsignedInt teamsSize;
		const UnsignedByte *teamsData = reader.getBlock(teamsSize);
		std::vector<TeamID> hostTeamIds(min(reader.getInt(), (UnsignedInt)100000));
		for (size_t i = 0; i < hostTeamIds.size() && reader.isOk(); ++i)
			hostTeamIds[i] = (TeamID)reader.getInt();
		const Bool gridSent = reader.getInt() != 0;
		UnsignedInt gridSize;
		const UnsignedByte *gridData = reader.getBlock(gridSize);
		UnsignedInt groupsSize;
		const UnsignedByte *groupsData = reader.getBlock(groupsSize);
		UnsignedInt aiScriptsSize;
		const UnsignedByte *aiScriptsData = reader.getBlock(aiScriptsSize);
		UnsignedInt sequentialSize;
		const UnsignedByte *sequentialData = reader.getBlock(sequentialSize);

		// Teams before the objects, so that a team only the packet router has exists when its members come, and
		// again after them, because the objects join their teams when they load.
		if (teamsData != nullptr && teamsSize > 0)
			loadTeams(teamsData, teamsSize);

		// The objects, loaded like from a save game. Objects that this computer doesn't have are made new.
		const UnsignedInt objectCount = reader.getInt();
		std::vector<Object *> loaded;
		Team *defaultTeam = ThePlayerList->getNeutralPlayer()->getDefaultTeam();
		for (UnsignedInt i = 0; i < objectCount && reader.isOk(); ++i)
		{
			const UnsignedInt id = reader.getInt();
			const AsciiString templateName = reader.getString();
			UnsignedInt size;
			const UnsignedByte *data = reader.getBlock(size);
			const UnsignedInt partCount = reader.getInt();
			std::vector<UnsignedInt> hostParts(min(partCount, (UnsignedInt)1024));
			for (UnsignedInt k = 0; k < partCount; ++k)
			{
				const UnsignedInt value = reader.getInt();
				if (k < hostParts.size())
					hostParts[k] = value;
			}
			if (!reader.isOk() || data == nullptr)
				break;

			Object *obj = TheGameLogic->findObjectByID((ObjectID)id);
			if (obj != nullptr && obj->getTemplate()->getName() != templateName)
			{
				addLine(report, "object %u is %s here, %s at the host", id, obj->getTemplate()->getName().str(), templateName.str());
				unmarkInPathfinder(obj);
				TheGameLogic->destroyObject(obj);
				TheGameLogic->friend_processDestroyList();
				obj = nullptr;
			}

			if (obj != nullptr)
			{
				// tell what differs, the most useful hint at the cause of a mismatch
				std::vector<UnsignedInt> parts;
				std::vector<AsciiString> names;
				hashObjectParts(obj, parts, &names);
				AsciiString differing;
				for (size_t k = 0; k < parts.size(); ++k)
				{
					if (k >= hostParts.size() || parts.size() != hostParts.size() || parts[k] != hostParts[k])
					{
						if (differing.isNotEmpty())
							differing.concat(", ");
						differing.concat(names[k]);
					}
				}
				if (differing.isNotEmpty())
					addLine(report, "object %u %s: %s", id, templateName.str(), differing.str());

				const Bool wasOnRadar = obj->friend_getRadarData() != nullptr;
				unmarkInPathfinder(obj);
				loaded.push_back(obj);
				XferMemoryLoad xfer(data, size);
				xfer.open("spot");
				xfer.setOptions(XO_IN_PLACE);
				xfer.xferSnapshot(obj);
				xfer.close();
				if (wasOnRadar && obj->friend_getRadarData() == nullptr)
					TheRadar->addObject(obj);
				if (FrameShots::spotTestBreakLoad())
					throw SC_INVALID_DATA;
			}
			else
			{
				const ThingTemplate *thing = TheThingFactory->findTemplate(templateName);
				if (thing == nullptr)
				{
					addLine(report, "unknown object type %s", templateName.str());
					ok = FALSE;
					continue;
				}
				addLine(report, "made missing object %u %s", id, templateName.str());
				obj = TheThingFactory->newObject(thing, defaultTeam);
				XferMemoryLoad xfer(data, size);
				xfer.open("spot");
				xfer.xferSnapshot(obj);
				xfer.close();
				if (obj->isKindOf(KINDOF_WALK_ON_TOP_OF_WALL))
					TheAI->pathfinder()->addWallPiece(obj);
				// a structure blocks the cells under it, as when it was placed
				TheAI->pathfinder()->addObjectToPathfindMap(obj);
				loaded.push_back(obj);
			}
		}
		if (!reader.isOk())
		{
			addLine(report, "packet broken");
			ok = FALSE;
		}

		if (teamsData != nullptr && teamsSize > 0)
			loadTeams(teamsData, teamsSize);
		for (size_t i = 0; i < aiParts.size(); ++i)
		{
			XferMemoryLoad xfer(aiParts[i].data, aiParts[i].size);
			xfer.open("spot");
			xfer.setOptions(XO_NO_POST_PROCESSING | XO_IN_PLACE);
			xfer.xferSnapshot(aiParts[i].snapshot);
			xfer.close();
		}

		// The groups, after all objects are there.
		if (groupsData != nullptr && groupsSize > 0)
		{
			XferMemoryLoad xfer(groupsData, groupsSize);
			xfer.open("spot");
			TheAI->friend_loadGroups(&xfer);
			xfer.close();
		}
		if (aiScriptsData != nullptr && aiScriptsSize > 0)
			loadAiScripts(aiScriptsData, aiScriptsSize);
		// They refer to teams, so after the teams. A unit or team that died only here has lost its scripts.
		if (sequentialData != nullptr && sequentialSize > 0)
		{
			XferMemoryLoad xfer(sequentialData, sequentialSize);
			xfer.open("spot");
			xfer.setOptions(XO_NO_POST_PROCESSING);
			TheScriptEngine->friend_loadSequentialScripts(&xfer);
			xfer.close();
		}

		// The packet router adds its table after the repair to the packet it sends.
		if (reader.isOk() && !reader.isAtEnd())
		{
			expectedData = reader.getBlock(expectedSize);
			expectedParts = reader.getBlock(expectedPartsSize);
			if (!reader.isAtEnd())
			{
				addLine(report, "packet broken");
				ok = FALSE;
			}
		}

		// The loaded objects take their new cells now, keeping the loaded looks: only here the cells change, at the
		// packet router they stay. Then the shroud of the packet router fits the loaded looks.
		Object::friend_setKeepLooks(TRUE);
		for (size_t i = 0; i < loaded.size(); ++i)
		{
			if (loaded[i]->friend_getPartitionData() != nullptr)
				loaded[i]->friend_getPartitionData()->friend_updateCellsTouched();
		}
		Object::friend_setKeepLooks(FALSE);
		if (partitionData != nullptr && partitionSize > 0)
		{
			ThePartitionManager->friend_resetPendingUndoShroudRevealQueue();
			XferMemoryLoad xfer(partitionData, partitionSize);
			xfer.open("spot");
			xfer.setOptions(XO_NO_POST_PROCESSING | XO_IN_PLACE);
			xfer.xferSnapshot(ThePartitionManager);
			xfer.close();
		}
		for (size_t i = 0; i < loaded.size(); ++i)
		{
			if (loaded[i]->friend_getPartitionData() != nullptr)
				loaded[i]->friend_getPartitionData()->makeDirty(true);
		}

		TheGameState->friend_runPostProcessLoad();
		if (teamsData != nullptr && teamsSize > 0)
		{
			TheTeamFactory->friend_orderMembersAsLoaded();
			const Int removed = TheTeamFactory->friend_removeEmptyTeamsNotIn(hostTeamIds);
			if (removed > 0)
				addLine(report, "removed %d empty teams", removed);
		}
		s_lastLoaded.clear();
		for (size_t i = 0; i < loaded.size(); ++i)
		{
			markInPathfinder(loaded[i]);
			s_lastLoaded.push_back(loaded[i]->getID());
		}

		// The queue of path requests of the packet router, through the light checksum code that has all of it.
		if (pathfinderData != nullptr && pathfinderSize > 0)
		{
			XferMemoryLoad xfer(pathfinderData, pathfinderSize);
			xfer.open("spot");
			TheAI->pathfinder()->crc(&xfer);
			xfer.close();
		}

		// Last, after everything that marks in the grid.
		if (gridSent)
			loadGrid(gridData, gridData != nullptr ? gridSize : 0);
		releaseUnmarkedCells();

		// The same order of objects and updates as at the packet router.
		std::vector<Object *> order;
		order.reserve(host.objects.size());
		for (size_t i = 0; i < host.objects.size(); ++i)
		{
			Object *obj = TheGameLogic->findObjectByID((ObjectID)host.objects[i].id);
			if (obj != nullptr)
				order.push_back(obj);
		}
		TheGameLogic->friend_setObjectOrder(order);
		TheGameLogic->friend_rebuildSleepyUpdates();

		// Script conditions keep results until the objects change. Those of a computer that differed were made from its
		// own match, so everybody, the packet router too, forgets them now and evaluates them again from the same match.
		forgetConditionResults();
		TheScriptEngine->notifyOfObjectCreationOrDestruction();
		TheGameLogic->updateObjectsChangedTriggerAreas();
		TheGameLogic->setObjectIDCounter((ObjectID)nextId);
		SetGameLogicRandomState(seed);
		s_lastApplyFrame = TheGameLogic->getFrame();
	}
	catch (...)
	{
		// A module that failed to load may have left its update off the update lists or on a wrong place there, which
		// stops the game at the next update. The match still differs and goes to the full resync at the next mismatch.
		addLine(report, "loading failed");
		keepRunningAfterFailedLoad();
		return FALSE;
	}

	// Compare with the packet router after its repair.
	if (expectedData == nullptr)
		return ok;
	if (!readTable(expectedData, expectedSize, host))
	{
		addLine(report, "packet broken");
		return FALSE;
	}
	Bytes tableData;
	buildTable(tableData);
	Table local;
	readTable(tableData, local);
	Int differences = 0;
	for (Int i = 0; i < SUB_COUNT; ++i)
	{
		if (isComparedPart(i) && local.sub[i] != host.sub[i])
		{
			addLine(report, "after the repair: %s differs", SUB_NAMES[i]);
			++differences;
		}
	}
	for (size_t i = 0; i < host.players.size() && i < local.players.size(); ++i)
	{
		if (local.players[i] != host.players[i])
		{
			addLine(report, "after the repair: %s %d differs", PLAYER_PART_NAMES[i % PLAYER_HASH_COUNT], (Int)(i / PLAYER_HASH_COUNT));
			++differences;
		}
	}
	if (local.objects.size() != host.objects.size())
	{
		addLine(report, "after the repair: %d objects here, %d at the host", (Int)local.objects.size(), (Int)host.objects.size());
		++differences;
	}
	for (size_t i = 0; i < host.objects.size() && i < local.objects.size(); ++i)
	{
		if (local.objects[i].id != host.objects[i].id || local.objects[i].hash != host.objects[i].hash)
		{
			Object *obj = TheGameLogic->findObjectByID((ObjectID)local.objects[i].id);
			AsciiString differing;
			if (obj != nullptr && expectedParts != nullptr)
			{
				std::vector<UnsignedInt> hashes;
				std::vector<AsciiString> names;
				hashObjectParts(obj, hashes, &names);
				Reader partReader(expectedParts, expectedPartsSize);
				while (partReader.isOk() && !partReader.isAtEnd())
				{
					const UnsignedInt id = partReader.getInt();
					const UnsignedInt count = partReader.getInt();
					for (UnsignedInt k = 0; k < count && partReader.isOk(); ++k)
					{
						const UnsignedInt value = partReader.getInt();
						if (id == local.objects[i].id && (count != hashes.size() || value != hashes[k]))
						{
							differing.concat(differing.isEmpty() ? ": " : ", ");
							differing.concat(k < names.size() ? names[k].str() : "?");
						}
					}
				}
			}
			addLine(report, "after the repair: object %u %s differs%s", local.objects[i].id, obj ? obj->getTemplate()->getName().str() : "?", differing.str());
			++differences;
		}
	}
	return ok && differences == 0;
}

//-------------------------------------------------------------------------------------------------
void SpotRepair::describeObjects(AsciiString &result)
{
	std::string out;
	static const char HEX[] = "0123456789abcdef";
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		std::vector<UnsignedInt> parts;
		std::vector<AsciiString> names;
		std::vector<Bytes> bytes;
		hashObjectParts(obj, parts, &names, &bytes);
		for (size_t i = 0; i < parts.size(); ++i)
		{
			AsciiString line;
			line.format("%u %s %d %s %08X ", (UnsignedInt)obj->getID(), obj->getTemplate()->getName().str(), (Int)i, names[i].str(), parts[i]);
			out += line.str();
			for (size_t k = 0; k < bytes[i].size(); ++k)
			{
				out += HEX[bytes[i][k] >> 4];
				out += HEX[bytes[i][k] & 15];
			}
			out += '\n';
		}
	}
	for (Int i = 0; i < ThePlayerList->getPlayerCount(); ++i)
	{
		Player *player = ThePlayerList->getNthPlayer(i);
		XferMemorySave xfer;
		xfer.m_exclude[0] = player->getMoney();
		xfer.m_exclude[1] = player->getScoreKeeper();
		xfer.m_exclude[2] = player->friend_getAIPlayer();
		xfer.open("spot");
		xfer.xferSnapshot(player);
		xfer.close();
		AsciiString line;
		for (size_t p = 0; p < xfer.m_parts.size(); ++p)
		{
			const XferMemorySave::Part &part = xfer.m_parts[p];
			line.format("player %d %d %s ", i, (Int)p, part.snapshot != nullptr ? className(part.snapshot) : "?");
			out += line.str();
			for (size_t k = part.begin; k < part.end; ++k)
			{
				out += HEX[xfer.m_data[k] >> 4];
				out += HEX[xfer.m_data[k] & 15];
			}
			out += '\n';
		}
	}
	{
		// the script state, for finding what differs there
		Snapshot *const scriptParts[2] = { TheScriptEngine, TheSidesList };
		const char *const scriptNames[2] = { "scriptengine", "sideslist" };
		for (Int k = 0; k < 2; ++k)
		{
			Bytes data;
			saveSnapshot(scriptParts[k], data);
			out += scriptNames[k];
			out += ' ';
			for (size_t i = 0; i < data.size(); ++i)
			{
				out += HEX[data[i] >> 4];
				out += HEX[data[i] & 15];
			}
			out += '\n';
		}
	}
	{
		// the AI groups, one line each: id, speed, dirty bit, members
		XferMemorySave xfer;
		xfer.open("spot");
		TheAI->friend_saveGroups(&xfer);
		xfer.close();
		const Bytes &data = xfer.m_data;
		size_t at = 0;
		struct Local
		{
			static UnsignedInt get(const Bytes &d, size_t &pos, size_t size)
			{
				UnsignedInt value = 0;
				if (pos + size <= d.size())
					memcpy(&value, &d[pos], size);
				pos += size;
				return value;
			}
		};
		AsciiString line;
		const UnsignedInt next = Local::get(data, at, 4);
		const UnsignedInt count = Local::get(data, at, 4);
		line.format("groups next %u count %u\n", next, count);
		out += line.str();
		for (UnsignedInt g = 0; g < count && at < data.size(); ++g)
		{
			const UnsignedInt id = Local::get(data, at, 4);
			const UnsignedInt speedBits = Local::get(data, at, 4);
			Real speed;
			memcpy(&speed, &speedBits, sizeof(speed));
			const UnsignedInt dirty = Local::get(data, at, 1);
			const UnsignedInt members = Local::get(data, at, 4);
			line.format("group %u speed %g dirty %u members", id, speed, dirty);
			out += line.str();
			for (UnsignedInt m = 0; m < members && at < data.size(); ++m)
			{
				line.format(" %u", Local::get(data, at, 4));
				out += line.str();
			}
			out += '\n';
		}
	}
	{
		XferMemorySave xfer;
		xfer.open("spot");
		xfer.xferSnapshot(TheTeamFactory);
		xfer.close();
		for (size_t p = 0; p < xfer.m_allParts.size(); ++p)
		{
			const XferMemorySave::Part &part = xfer.m_allParts[p];
			if (part.snapshot == nullptr || strcmp(className(part.snapshot), "Team") != 0)
				continue;
			AsciiString line;
			line.format("team %d ", (Int)p);
			out += line.str();
			for (size_t k = part.begin; k < part.end; ++k)
			{
				out += HEX[xfer.m_data[k] >> 4];
				out += HEX[xfer.m_data[k] & 15];
			}
			out += '\n';
		}
	}
	result = out.c_str();
}

UnsignedInt SpotRepair::getLastApplyFrame()
{
	return s_lastApplyFrame;
}

Int SpotRepair::selfTest(AsciiString &report)
{
	std::vector<Object *> objects;
	std::vector<SavedObject> before;
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		objects.push_back(obj);
		before.push_back(SavedObject());
		saveObject(obj, before.back());
	}
	const UnsignedInt orderBefore = hashObjectOrder();

	Int failures = 0;
	try
	{
		for (size_t i = 0; i < objects.size(); ++i)
		{
			const Bool wasOnRadar = objects[i]->friend_getRadarData() != nullptr;
			unmarkInPathfinder(objects[i]);
			XferMemoryLoad xfer(&before[i].data[0], before[i].data.size());
			try
			{
				xfer.open("spot");
				xfer.setOptions(XO_IN_PLACE);
				xfer.xferSnapshot(objects[i]);
				xfer.close();
			}
			catch (...)
			{
				addLine(report, "self test: loading object %u %s failed in %s", (UnsignedInt)objects[i]->getID(), objects[i]->getTemplate()->getName().str(), xfer.describeStack().str());
				++failures;
			}
			if (wasOnRadar && objects[i]->friend_getRadarData() == nullptr)
				TheRadar->addObject(objects[i]);
		}
		if (failures > 0)
		{
			keepRunningAfterFailedLoad();
			return -failures;
		}
		TheGameState->friend_runPostProcessLoad();
		for (size_t i = 0; i < objects.size(); ++i)
			markInPathfinder(objects[i]);
		TheGameLogic->friend_setObjectOrder(objects);
		TheGameLogic->friend_rebuildSleepyUpdates();
	}
	catch (...)
	{
		addLine(report, "self test: loading failed");
		keepRunningAfterFailedLoad();
		return -1;
	}

	Int changed = 0;
	for (size_t i = 0; i < objects.size(); ++i)
	{
		SavedObject after;
		saveObject(objects[i], after);
		if (after.data == before[i].data)
			continue;
		++changed;
		addLine(report, "self test: object %u %s changed: %s", (UnsignedInt)objects[i]->getID(), objects[i]->getTemplate()->getName().str(),
			describeChange(before[i], after).str());
	}
	if (hashObjectOrder() != orderBefore)
		addLine(report, "self test: object order changed");
	return changed;
}
