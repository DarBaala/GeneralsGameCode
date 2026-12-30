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

// TheSuperHackers @feature DarBaala 29/12/2026 The graphics cards that Windows knows, with their state in the Device Manager.
// Direct3D lists only the cards that work, so this tells of one that is switched off, has a fault or is gone. It only reads.
// The game and the crash reporter use it, so it needs nothing but Windows.

#pragma once

#include <windows.h>
#include <cfgmgr32.h>
#include <string>
#include <vector>

#pragma comment(lib, "cfgmgr32")

namespace DisplayCards
{
	enum State { WORKING, FAULT, SWITCHED_OFF, NOT_PRESENT };

	struct Card
	{
		std::wstring name;
		std::wstring id;				///< PCI\VEN_1002&DEV_699F&...
		std::wstring driverKey;	///< {class}\0000, the place of its driver in the registry
		State state;
		unsigned long problem;	///< problem code of the Device Manager, 0 without
		unsigned vendor;
		unsigned device;
	};

	inline std::wstring readProperty(DEVINST device, ULONG property)
	{
		wchar_t text[512] = L"";
		ULONG size = sizeof(text) - sizeof(wchar_t);
		if (CM_Get_DevNode_Registry_PropertyW(device, property, nullptr, text, &size, 0) != CR_SUCCESS)
			return std::wstring();
		text[511] = L'\0';
		return text;
	}

	inline unsigned readHex(const std::wstring &id, const wchar_t *key)
	{
		const size_t at = id.find(key);
		return at == std::wstring::npos ? 0 : (unsigned)wcstoul(id.c_str() + at + wcslen(key), nullptr, 16);
	}

	/// Graphics cards that Direct3D 12 still accepts but that are older than the game needs: Intel up to the 4th generation of the
	/// processors (Haswell, 2013). Intel itself switched Direct3D 12 off for them in its last drivers, because it is not safe there.
	/// Only to be asked when the card has failed already: one that works may play.
	inline bool isTooOld(unsigned vendor, unsigned device)
	{
		static const struct { unsigned first, last; } OLD[] =
		{
			{ 0x0042, 0x0046 },	// 1st generation
			{ 0x0102, 0x0126 },	// 2nd
			{ 0x0152, 0x016A },	// 3rd, and the Atom of its time
			{ 0x0F30, 0x0F33 },
			{ 0x0402, 0x042E },	// 4th
			{ 0x0A02, 0x0A2E },
			{ 0x0C02, 0x0C2E },
			{ 0x0D02, 0x0D2E },
		};
		if (vendor != 0x8086)
			return false;
		for (size_t i = 0; i < sizeof(OLD) / sizeof(OLD[0]); ++i)
			if (device >= OLD[i].first && device <= OLD[i].last)
				return true;
		return false;
	}

	/// The working cards come first, those that are gone last. Only cards on the PCI bus: remote desktops and
	/// virtual screens are no help to anybody.
	inline std::vector<Card> read()
	{
		static const wchar_t *const DISPLAY_CLASS = L"{4d36e968-e325-11ce-bfc1-08002be10318}";
		std::vector<Card> cards;
		std::vector<wchar_t> ids;
		CONFIGRET result = CR_BUFFER_SMALL;
		for (int tries = 0; tries < 3 && result == CR_BUFFER_SMALL; ++tries)
		{
			ULONG size = 0;
			if (CM_Get_Device_ID_List_SizeW(&size, DISPLAY_CLASS, CM_GETIDLIST_FILTER_CLASS) != CR_SUCCESS || size == 0)
				return cards;
			ids.assign(size + 1, L'\0');
			result = CM_Get_Device_ID_ListW(DISPLAY_CLASS, &ids[0], size, CM_GETIDLIST_FILTER_CLASS);
		}
		if (result != CR_SUCCESS)
			return cards;
		std::vector<Card> found;
		for (const wchar_t *id = &ids[0]; *id != L'\0'; id += wcslen(id) + 1)
		{
			if (_wcsnicmp(id, L"PCI\\", 4) != 0)
				continue;
			Card card;
			card.id = id;
			card.state = NOT_PRESENT;
			card.problem = 0;
			card.vendor = readHex(card.id, L"VEN_");
			card.device = readHex(card.id, L"DEV_");
			DEVINST device = 0;
			if (CM_Locate_DevNodeW(&device, const_cast<wchar_t *>(id), CM_LOCATE_DEVNODE_NORMAL) == CR_SUCCESS)
			{
				ULONG status = 0, problem = 0;
				if (CM_Get_DevNode_Status(&status, &problem, device, 0) == CR_SUCCESS)
				{
					card.problem = (status & DN_HAS_PROBLEM) ? problem : 0;
					card.state = card.problem == CM_PROB_DISABLED ? SWITCHED_OFF
						: card.problem != 0 || !(status & DN_STARTED) ? FAULT : WORKING;
				}
			}
			else if (CM_Locate_DevNodeW(&device, const_cast<wchar_t *>(id), CM_LOCATE_DEVNODE_PHANTOM) != CR_SUCCESS)
			{
				continue;
			}
			card.name = readProperty(device, CM_DRP_DEVICEDESC);
			card.driverKey = readProperty(device, CM_DRP_DRIVER);
			if (card.name.empty())
				card.name = card.id;
			found.push_back(card);
		}
		for (int state = WORKING; state <= NOT_PRESENT; ++state)
			for (size_t i = 0; i < found.size(); ++i)
				if (found[i].state == state)
					cards.push_back(found[i]);
		return cards;
	}
}
