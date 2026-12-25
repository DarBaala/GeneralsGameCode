/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2025 Electronic Arts Inc.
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

class PathfindCell;

// TheSuperHackers @info The PathfindCellList class acts as a new management class for the pathfindcell open and closed lists
class PathfindCellInfo;

class PathfindCellList
{
	friend class PathfindCell;

public:
	PathfindCellList() : m_head(nullptr), m_tail(nullptr), m_costIndex(nullptr) {}
	~PathfindCellList();

#if RETAIL_COMPATIBLE_PATHFINDING
	void reset(PathfindCell* newHead = nullptr) { m_head = newHead; m_tail = nullptr; }
#else
	void reset() { m_head = nullptr; m_tail = nullptr; clearCostIndex(); }

	// TheSuperHackers @performance For the sorted open list: an index of the last cell of every total cost on the list.
	// A new cell goes behind the last cell whose cost is not higher, exactly where the insertion sort put it, but the place
	// is found with two bit scans instead of a walk along the list. The list itself, and so every result, stays the same.
	void enableCostIndex();
	static void setCostIndexAllowed(Bool allowed) { s_costIndexAllowed = allowed; }
#endif

	PathfindCell* getHead() const { return m_head; }

	Bool empty() const { return m_head == nullptr; }

	Bool canReverseSort(PathfindCell& currentCell) const;

private:
	struct CostIndex;
#if !RETAIL_COMPATIBLE_PATHFINDING
	enum { COST_VALUES = 65536, COST_WORDS = COST_VALUES / 64, SUMMARY_WORDS = COST_WORDS / 64 };
	struct CostIndex
	{
		PathfindCellInfo *last[COST_VALUES];	///< last cell with this cost, valid where the bit is set
		UnsignedInt64 bits[COST_WORDS];				///< one bit per cost present on the list
		UnsignedInt64 summary[SUMMARY_WORDS];	///< one bit per non-empty word of bits
	};
	void clearCostIndex();
	Int highestCostAtMost(Int cost) const;	///< -1 when no cost on the list is that low
	void indexAdd(UnsignedShort cost, PathfindCellInfo *info);
	void indexRemove(UnsignedShort cost, PathfindCellInfo *info);
	static Bool s_costIndexAllowed;
#endif

	PathfindCell* m_head;
	PathfindCell* m_tail;
	CostIndex* m_costIndex;

	PathfindCellList(const PathfindCellList&);
	PathfindCellList& operator=(const PathfindCellList&);
};
