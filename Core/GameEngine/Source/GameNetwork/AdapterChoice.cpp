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

#include "GameNetwork/AdapterChoice.h"
#include "GameNetwork/networkutil.h"

#include <ipmib.h>	// MIB_IPADDRTABLE and MIB_IFROW, without the winsock2 headers that clash with the winsock.h of the game
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#pragma comment(lib, "iphlpapi.lib")

// From iphlpapi.h, which needs winsock2.h.
extern "C" DWORD WINAPI GetIpAddrTable(PMIB_IPADDRTABLE pIpAddrTable, PULONG pdwSize, BOOL bOrder);
extern "C" DWORD WINAPI GetIfEntry(PMIB_IFROW pIfRow);

namespace
{
	const Int MAX_ADAPTERS = 32;
	const Int TEXT_SIZE = 128;

	struct SystemAdapters
	{
		AdapterChoice::Adapter adapters[MAX_ADAPTERS];
		char names[MAX_ADAPTERS][TEXT_SIZE];
		char descriptions[MAX_ADAPTERS][TEXT_SIZE];
		Int count;
	};

	void toLowerAscii(char *dest, const unsigned char *source, Int length)
	{
		Int i = 0;
		for (; i < length && source[i] != 0 && i < TEXT_SIZE - 1; ++i)
		{
			const unsigned char c = source[i];
			dest[i] = (c < 128) ? (char)tolower((int)c) : '?';
		}
		dest[i] = '\0';
	}

	bool contains(const char *text, const char *part)
	{
		return text != nullptr && strstr(text, part) != nullptr;
	}

	// Reads the IPv4 addresses of all adapters of this computer with the description and state of their adapter.
	bool readSystemAdapters(SystemAdapters &out)
	{
		out.count = 0;
		ULONG size = 0;
		if (GetIpAddrTable(nullptr, &size, FALSE) != ERROR_INSUFFICIENT_BUFFER || size == 0)
			return false;
		size += 16 * sizeof(MIB_IPADDRROW);
		MIB_IPADDRTABLE *table = (MIB_IPADDRTABLE *)malloc(size);
		if (table == nullptr)
			return false;
		if (GetIpAddrTable(table, &size, FALSE) != NO_ERROR)
		{
			free(table);
			return false;
		}
		for (DWORD r = 0; r < table->dwNumEntries && out.count < MAX_ADAPTERS; ++r)
		{
			const MIB_IPADDRROW &row = table->table[r];
			const unsigned char *bytes = (const unsigned char *)&row.dwAddr;	// in network order
			const Int n = out.count++;
			out.adapters[n].ip = AssembleIp(bytes[0], bytes[1], bytes[2], bytes[3]);
			out.names[n][0] = '\0';
			out.descriptions[n][0] = '\0';
			out.adapters[n].up = false;
			MIB_IFROW adapter;
			memset(&adapter, 0, sizeof(adapter));
			adapter.dwIndex = row.dwIndex;
			if (GetIfEntry(&adapter) == NO_ERROR)
			{
				toLowerAscii(out.descriptions[n], adapter.bDescr, (Int)(adapter.dwDescrLen < MAXLEN_IFDESCR ? adapter.dwDescrLen : MAXLEN_IFDESCR));
				out.adapters[n].up = adapter.dwOperStatus == IF_OPER_STATUS_OPERATIONAL || adapter.dwOperStatus == IF_OPER_STATUS_CONNECTED;
			}
			out.adapters[n].name = out.names[n];
			out.adapters[n].description = out.descriptions[n];
		}
		free(table);
		return true;
	}
}

AdapterChoice::Kind AdapterChoice::classify(const Adapter &adapter)
{
	const UnsignedInt a = adapter.ip >> 24;
	const UnsignedInt b = (adapter.ip >> 16) & 0xff;
	if (!adapter.up || adapter.ip == 0 || a == 127 || (a == 169 && b == 254))
		return KIND_IGNORED;

	// The name of the adapter decides; the address ranges of the two services only when the name says nothing.
	if (contains(adapter.name, "radmin") || contains(adapter.description, "radmin"))
		return KIND_RADMIN;
	if (contains(adapter.name, "hamachi") || contains(adapter.description, "hamachi")
		|| contains(adapter.description, "logmein"))
		return KIND_HAMACHI;
	if (a == 26)
		return KIND_RADMIN;
	if (a == 25)
		return KIND_HAMACHI;

	if (a == 10 || (a == 172 && b >= 16 && b <= 31) || (a == 192 && b == 168))
		return KIND_HOME;
	return KIND_OTHER;
}

UnsignedInt AdapterChoice::choose(const Adapter *adapters, Int count, UnsignedInt savedIP)
{
	if (savedIP != 0)
	{
		for (Int i = 0; i < count; ++i)
		{
			if (adapters[i].ip == savedIP && classify(adapters[i]) != KIND_IGNORED)
				return savedIP;
		}
	}
	for (Int kind = KIND_RADMIN; kind < KIND_IGNORED; ++kind)
	{
		for (Int i = 0; i < count; ++i)
		{
			if (classify(adapters[i]) == (Kind)kind)
				return adapters[i].ip;
		}
	}
	return 0;
}

UnsignedInt AdapterChoice::chooseForThisComputer(UnsignedInt savedIP)
{
	static SystemAdapters system;
	if (!readSystemAdapters(system))
		return 0;
	const UnsignedInt ip = choose(system.adapters, system.count, savedIP);
	DEBUG_LOG(("AdapterChoice: %d addresses, saved %d.%d.%d.%d, chosen %d.%d.%d.%d", system.count,
		PRINTF_IP_AS_4_INTS(savedIP), PRINTF_IP_AS_4_INTS(ip)));
	return ip;
}

AdapterChoice::Kind AdapterChoice::kindOfAddress(UnsignedInt ip)
{
	static SystemAdapters system;
	if (!readSystemAdapters(system))
		return KIND_IGNORED;
	for (Int i = 0; i < system.count; ++i)
	{
		if (system.adapters[i].ip == ip)
			return classify(system.adapters[i]);
	}
	return KIND_IGNORED;
}

const wchar_t *AdapterChoice::kindText(Kind kind)
{
	switch (kind)
	{
	case KIND_RADMIN: return L"Radmin VPN";
	case KIND_HAMACHI: return L"Hamachi";
	case KIND_HOME: return L"\x0434\x043E\x043C\x0430\x0448\x043D\x044F\x044F \x0441\x0435\x0442\x044C / home network";
	case KIND_OTHER: return L"\x0434\x0440\x0443\x0433\x0430\x044F \x0441\x0435\x0442\x044C / other network";
	default: return L"\x044D\x0442\x043E\x0442 \x043A\x043E\x043C\x043F\x044C\x044E\x0442\x0435\x0440 / this computer";
	}
}

Bool AdapterChoice::runSelfTest()
{
	const UnsignedInt home = AssembleIp(192, 168, 1, 20);
	const UnsignedInt radmin = AssembleIp(26, 14, 3, 7);
	const UnsignedInt hamachi = AssembleIp(25, 40, 9, 2);
	const UnsignedInt loop = AssembleIp(127, 0, 0, 1);
	const UnsignedInt linkLocal = AssembleIp(169, 254, 3, 4);
	const UnsignedInt other = AssembleIp(85, 1, 2, 3);
	const UnsignedInt gone = AssembleIp(192, 168, 0, 99);

	const Adapter aLoop = { loop, "loopback pseudo-interface 1", "software loopback interface 1", true };
	const Adapter aLink = { linkLocal, "ethernet 3", "virtualbox host-only ethernet adapter", true };
	const Adapter aHome = { home, "ethernet", "realtek pcie gbe family controller", true };
	const Adapter aRadmin = { radmin, "radmin vpn", "famatech radmin vpn ethernet adapter", true };
	const Adapter aRadminDown = { radmin, "radmin vpn", "famatech radmin vpn ethernet adapter", false };
	const Adapter aHamachi = { hamachi, "hamachi", "logmein hamachi virtual ethernet adapter", true };
	const Adapter aRadminByRange = { radmin, "ethernet 5", "tap adapter", true };
	const Adapter aOther = { other, "wi-fi 2", "usb modem", true };

	struct Case
	{
		const char *name;
		Adapter list[6];
		Int count;
		UnsignedInt saved;
		UnsignedInt expected;
	};
	const Case cases[] =
	{
		{ "only home",                       { aLoop, aHome }, 2, 0, home },
		{ "home + Radmin",                   { aLoop, aHome, aRadmin }, 3, 0, radmin },
		{ "home + Hamachi",                  { aHome, aHamachi, aLoop }, 3, 0, hamachi },
		{ "all three",                       { aHome, aHamachi, aRadmin, aLoop }, 4, 0, radmin },
		{ "all three, Hamachi first",        { aHamachi, aHome, aRadmin }, 3, 0, radmin },
		{ "Radmin installed but down",       { aHome, aRadminDown, aHamachi }, 3, 0, hamachi },
		{ "Radmin down, no Hamachi",         { aLoop, aRadminDown, aHome }, 3, 0, home },
		{ "saved home address present",      { aHome, aHamachi, aRadmin }, 3, home, home },
		{ "saved Hamachi address present",   { aHome, aHamachi, aRadmin }, 3, hamachi, hamachi },
		{ "saved address gone",              { aHome, aHamachi, aRadmin }, 3, gone, radmin },
		{ "saved Radmin address but down",   { aHome, aRadminDown }, 2, radmin, home },
		{ "Radmin known by range only",      { aHome, aRadminByRange }, 2, 0, radmin },
		{ "link-local and loopback only",    { aLoop, aLink }, 2, 0, 0 },
		{ "other public network last",       { aOther, aLink, aHome }, 3, 0, home },
		{ "only other network",              { aLoop, aOther }, 2, 0, other },
		{ "no adapters",                     { aLoop }, 0, home, 0 },
	};

	Bool allRight = TRUE;
	for (size_t i = 0; i < ARRAY_SIZE(cases); ++i)
	{
		const Case &c = cases[i];
		const UnsignedInt got = choose(c.list, c.count, c.saved);
		const Bool right = got == c.expected;
		allRight = allRight && right;
		printf("%-34s saved %3d.%d.%d.%-3d -> %3d.%d.%d.%-3d %s\n", c.name, PRINTF_IP_AS_4_INTS(c.saved),
			PRINTF_IP_AS_4_INTS(got), right ? "right" : "WRONG");
	}
	printf("adapter choice self test: %s\n", allRight ? "all right" : "FAILED");
	fflush(stdout);
	return allRight;
}
