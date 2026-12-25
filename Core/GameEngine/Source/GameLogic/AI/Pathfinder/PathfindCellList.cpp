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

#include "PreRTS.h"
#include "GameLogic/Pathfinder/PathfindCell.h"
#include "GameLogic/Pathfinder/PathfindCellList.h"

Bool PathfindCellList::canReverseSort(PathfindCell& currentCell) const
{
	if (m_head && m_tail)
		return m_head->getTotalCostDifference(currentCell) > m_tail->getTotalCostDifference(currentCell);

	return false;
}

PathfindCellList::~PathfindCellList()
{
	delete m_costIndex;
	m_costIndex = nullptr;
}

#if !RETAIL_COMPATIBLE_PATHFINDING
#include "GameLogic/Pathfinder/PathfindCellInfo.h"
#include <intrin.h>

Bool PathfindCellList::s_costIndexAllowed = TRUE;

namespace
{
	inline Int highestBit(UnsignedInt64 value)
	{
		unsigned long index;
		_BitScanReverse64(&index, value);
		return (Int)index;
	}
}

void PathfindCellList::enableCostIndex()
{
	if (m_costIndex == nullptr && s_costIndexAllowed)
	{
		m_costIndex = new CostIndex;
		memset(m_costIndex->bits, 0, sizeof(m_costIndex->bits));
		memset(m_costIndex->summary, 0, sizeof(m_costIndex->summary));
	}
}

void PathfindCellList::clearCostIndex()
{
	if (m_costIndex == nullptr)
		return;
	for (Int s = 0; s < SUMMARY_WORDS; ++s)
	{
		UnsignedInt64 words = m_costIndex->summary[s];
		while (words != 0)
		{
			const Int w = highestBit(words);
			words &= ~(1ull << w);
			m_costIndex->bits[s * 64 + w] = 0;
		}
		m_costIndex->summary[s] = 0;
	}
}

Int PathfindCellList::highestCostAtMost(Int cost) const
{
	const CostIndex &x = *m_costIndex;
	Int w = cost >> 6;
	const Int b = cost & 63;
	UnsignedInt64 m = x.bits[w] & (b == 63 ? ~0ull : ((2ull << b) - 1));
	if (m != 0)
		return (w << 6) | highestBit(m);
	// the highest non-empty word below w
	Int s = w >> 6;
	UnsignedInt64 sm = x.summary[s] & ((1ull << (w & 63)) - 1);
	while (sm == 0)
	{
		if (--s < 0)
			return -1;
		sm = x.summary[s];
	}
	w = (s << 6) | highestBit(sm);
	return (w << 6) | highestBit(x.bits[w]);
}

void PathfindCellList::indexAdd(UnsignedShort cost, PathfindCellInfo *info)
{
	CostIndex &x = *m_costIndex;
	const Int w = cost >> 6;
	x.bits[w] |= 1ull << (cost & 63);
	x.summary[w >> 6] |= 1ull << (w & 63);
	x.last[cost] = info;
}

void PathfindCellList::indexRemove(UnsignedShort cost, PathfindCellInfo *info)
{
	CostIndex &x = *m_costIndex;
	if (x.last[cost] != info)
		return;	// not the last of its cost: the run keeps its end
	if (info->m_prevOpen != nullptr && info->m_prevOpen->m_openCost == cost)
	{
		x.last[cost] = info->m_prevOpen;
		return;
	}
	const Int w = cost >> 6;
	x.bits[w] &= ~(1ull << (cost & 63));
	if (x.bits[w] == 0)
		x.summary[w >> 6] &= ~(1ull << (w & 63));
}
#endif
