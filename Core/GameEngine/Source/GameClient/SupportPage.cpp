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

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameClient/SupportPage.h"

#include "Common/FocusGuard.h"
#include "Common/MatchLog.h"
#include "GameClient/MenuText.h"
#include "GameClient/MessageBox.h"

namespace
{
	struct PageInfo
	{
		const WideChar *address;	///< starts with https://
		const WideChar *mark;		///< tells the statistics of the page that the visitor comes from the game; never shown
		MenuText::Id title;
		MenuText::Id question;
	};
	const PageInfo PAGES[] =
	{
		{ L"https://boosty.to/nmteg", L"?utm_source=game&utm_medium=menu", MenuText::SUPPORT, MenuText::SUPPORT_QUESTION },
		{ L"https://t.me/generals_nmteg", L"", MenuText::CHANNEL, MenuText::CHANNEL_QUESTION },
	};
	static_assert(ARRAY_SIZE(PAGES) == SupportPage::PAGE_COUNT, "Incorrect array size");

	const PageInfo *s_asked = &PAGES[0];	///< the page of the open question
	const UnsignedInt BROWSER_START_MS = 30000;	///< so long the browser may need to come to the front

	/// 0 or the error of Windows.
	DWORD openBrowser(const WideChar *address)
	{
#if RTS_NETWORK_SIMULATION
		// A test build never opens the browser of the user.
		(void)address;
		WideChar error[16];
		return GetEnvironmentVariableW(L"NMTEG_SUPPORT_ERROR", error, ARRAY_SIZE(error)) != 0 ? (DWORD)_wtoi(error) : 0;
#else
		SHELLEXECUTEINFOW run;
		memset(&run, 0, sizeof(run));
		run.cbSize = sizeof(run);
		run.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
		run.lpVerb = L"open";
		run.lpFile = address;
		run.nShow = SW_SHOWNORMAL;
		if (ShellExecuteExW(&run))
			return 0;
		const DWORD error = GetLastError();
		return error != 0 ? error : ERROR_GEN_FAILURE;
#endif
	}

	void open()
	{
		// The fullscreen game goes to the task bar when the browser comes, and does not take the front back.
		FocusGuard::expectProgram(TRUE, BROWSER_START_MS);
		UnicodeString full(s_asked->address);
		full.concat(s_asked->mark);
		const DWORD error = openBrowser(full.str());
		if (error == 0)
		{
			MatchLog::event("support: the page is opened, %ls", s_asked->address);
			return;
		}
		FocusGuard::expectProgram(FALSE);
		MatchLog::event("support: the browser did not start, error %u", error);
		UnicodeString body;
		body.format(MenuText::get(MenuText::PAGE_NOT_OPENED), s_asked->address + wcslen(L"https://"));
		MessageBoxOk(UnicodeString(MenuText::get(s_asked->title)), body, nullptr);
	}
}

void SupportPage::ask(Page page)
{
	s_asked = &PAGES[page];
	MatchLog::event("support: the player is asked about %ls", s_asked->address);
	MessageBoxYesNo(UnicodeString(MenuText::get(s_asked->title)), UnicodeString(MenuText::get(s_asked->question)), open, nullptr);
}
