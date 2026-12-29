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
	const WideChar *const ADDRESS = L"https://boosty.to/nmteg";
	const UnsignedInt BROWSER_START_MS = 30000;	///< so long the browser may need to come to the front

	/// 0 or the error of Windows.
	DWORD openBrowser()
	{
#if RTS_NETWORK_SIMULATION
		// A test build never opens the browser of the user.
		WideChar error[16];
		return GetEnvironmentVariableW(L"NMTEG_SUPPORT_ERROR", error, ARRAY_SIZE(error)) != 0 ? (DWORD)_wtoi(error) : 0;
#else
		SHELLEXECUTEINFOW run;
		memset(&run, 0, sizeof(run));
		run.cbSize = sizeof(run);
		run.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
		run.lpVerb = L"open";
		run.lpFile = ADDRESS;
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
		const DWORD error = openBrowser();
		if (error == 0)
		{
			MatchLog::event("support: the page is opened, %ls", ADDRESS);
			return;
		}
		FocusGuard::expectProgram(FALSE);
		MatchLog::event("support: the browser did not start, error %u", error);
		MessageBoxOk(UnicodeString(MenuText::get(MenuText::SUPPORT)), UnicodeString(MenuText::get(MenuText::SUPPORT_NOT_OPENED)), nullptr);
	}
}

void SupportPage::ask()
{
	MatchLog::event("support: the player is asked about the page");
	MessageBoxYesNo(UnicodeString(MenuText::get(MenuText::SUPPORT)), UnicodeString(MenuText::get(MenuText::SUPPORT_QUESTION)), open, nullptr);
}
