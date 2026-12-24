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

// TheSuperHackers @feature Spot repair. After a checksum mismatch in a network match only the objects and parts of the
// match that differ from the packet router are replaced with its state. The full resync stays for everything else.

#pragma once

#include <vector>

namespace SpotRepair
{
	typedef std::vector<UnsignedByte> Bytes;

	/// Hashes of the local match: some parts of the match and every object.
	void buildTable(Bytes &table, AsciiString *timing = nullptr);

	/// Packet router: compares its table with the tables of the others and writes the repair packet. Returns FALSE when only
	/// a full resync can help; the packet then says so too.
	Bool buildPacket(const Bytes &hostTable, const std::vector<Bytes> &clientTables, Bytes &packet, AsciiString &report);

	/// Packet router, after it applied the packet itself: adds its table, so that the others can check their repair.
	void finishPacket(Bytes &packet);

	/// Everybody: TRUE if the packet asks for a spot repair, FALSE for a full resync or a broken packet.
	Bool isSpotPacket(const Bytes &packet, UnsignedInt frame);

	/// Everybody, the packet router too: applies the packet. Returns FALSE if the match still differs from the packet router.
	Bool applyPacket(const Bytes &packet, AsciiString &report);

	/// Test: every object is loaded again from its own data. Returns the number of objects that changed by it.
	Int selfTest(AsciiString &report);

	/// The frame of the last spot repair on this computer, 0 before the first.
	UnsignedInt getLastApplyFrame();

	/// For tests: the hash of every saved part of every object, one line per part.
	void describeObjects(AsciiString &out);
}
