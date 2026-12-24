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

// TheSuperHackers @feature The local address for LAN games when the player chose none, or the chosen one is gone.
// Friends play LAN games over Radmin VPN or Hamachi. Before, the game took the lowest address, which is Hamachi
// (25.x) on a computer with both, so players of Radmin did not see each other. The order now is: Radmin VPN,
// Hamachi, home network, the rest. Adapters that are down, loopback and 169.254.x.x are never taken.

#pragma once

namespace AdapterChoice
{
	enum Kind
	{
		KIND_RADMIN,
		KIND_HAMACHI,
		KIND_HOME,
		KIND_OTHER,
		KIND_IGNORED,
	};

	/// An IPv4 address of a network adapter. Name and description are in lower case.
	struct Adapter
	{
		UnsignedInt ip;				///< as from AssembleIp(a, b, c, d)
		const char *name;
		const char *description;
		bool up;
	};

	Kind classify(const Adapter &adapter);

	/// The address to use: the saved one while an adapter that is up has it, else the first adapter in the order of
	/// the kinds, in the order of the list within a kind. 0 when no adapter can be used. Never changes the saved choice.
	UnsignedInt choose(const Adapter *adapters, Int count, UnsignedInt savedIP);

	/// choose() with the adapters of this computer. 0 when they cannot be read.
	UnsignedInt chooseForThisComputer(UnsignedInt savedIP);

	/// The kind of the adapter of this computer that has the address. KIND_IGNORED for loopback and unknown addresses.
	Kind kindOfAddress(UnsignedInt ip);

	/// Short name of a kind for the LAN lobby, in Russian and English.
	const wchar_t *kindText(Kind kind);

	/// Tests choose() with made-up adapter lists. Prints each case and returns TRUE when all are right.
	Bool runSelfTest();
}
