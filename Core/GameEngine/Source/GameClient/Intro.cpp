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
#include "GameClient/Intro.h"

#include "Common/FramePacer.h"
#include "Common/GameChoice.h"
#include "Common/GameLOD.h"

#include "GameClient/Display.h"
#include "GameClient/MenuStyle.h"
#include "GameClient/MenuText.h"
#include "GameClient/Shell.h"

Intro::Intro()
	: m_currentState(IntroState_Start)
	, m_allowedStateFlags(0)
	, m_waitUntilMs(0)
	, m_fadeValue(0.0f)
{
	if (TheGlobalData->m_playIntro)
	{
		// Please be kind and do not remove the EA logo movie. This game was built by EA. It lasts just 3 seconds.
		m_allowedStateFlags |= 1u << IntroState_EALogoMovie;
		// Please be kind and do not remove the custom logo screen when building on top of the work of The Super Hackers.
		m_allowedStateFlags |= 1u << IntroState_TheSuperHackersWait;
		m_allowedStateFlags |= 1u << IntroState_TheSuperHackers;
	}

	if (TheGlobalData->m_playSizzle)
	{
		if (TheGlobalData->m_playIntro)
			m_allowedStateFlags |= 1u << IntroState_SizzleMovieWait;

		m_allowedStateFlags |= 1u << IntroState_SizzleMovie;
	}
}

void Intro::enterNextState()
{
	Int currentState = m_currentState;
	while (currentState < IntroState_Done)
	{
		++currentState;
		if (m_allowedStateFlags & (1u << currentState))
			break;
	}

	m_currentState = static_cast<IntroState>(currentState);
}

void Intro::update()
{
	if (!TheDisplay->isMoviePlaying() && m_waitUntilMs < timeGetTime())
	{
		enterNextState();

		switch (m_currentState)
		{
		case IntroState_EALogoMovie: doEALogoMovie(); break;
		case IntroState_TheSuperHackersWait: doAsyncWait(800); break;
		case IntroState_TheSuperHackers: doTheSuperHackers(); break;
		case IntroState_SizzleMovieWait: doAsyncWait(1000); break;
		case IntroState_SizzleMovie: doSizzleMovie(); break;
		case IntroState_Done: doPostIntro(); break;
		}
	}
}

void Intro::draw()
{
	switch (m_currentState)
	{
		case IntroState_TheSuperHackersWait: drawBackground(1.0f - clamp(0.0f, (Real)(Int)(m_waitUntilMs - timeGetTime()) / 800.0f, 1.0f)); break;
		case IntroState_TheSuperHackers: drawNames(); break;
		case IntroState_SizzleMovieWait: drawBackground(clamp(0.0f, (Real)(Int)(m_waitUntilMs - timeGetTime()) / 1000.0f, 1.0f)); break;
	}
}

Bool Intro::skipCurrentIntroStage()
{
	// Aborts waits, stops movies and skips waiting states

	Bool isSkipping = !isDone();

	m_waitUntilMs = 0;

	switch (m_currentState)
	{
	case IntroState_EALogoMovie:
	case IntroState_SizzleMovie:
		TheDisplay->stopMovie();
		enterNextState();
		break;

	case IntroState_TheSuperHackers:
		enterNextState();
		break;
	}

	return isSkipping;
}

void Intro::doEALogoMovie()
{
	if (TheGameLODManager && TheGameLODManager->didMemPass())
		TheDisplay->playMovie("EALogoMovie");
	else
		TheDisplay->playMovie("EALogoMovie640");
}

void Intro::doTheSuperHackers()
{
	doAsyncWait(3000);
	m_fadeValue = 0.0f;
}

void Intro::doSizzleMovie()
{
	if (TheGameLODManager && TheGameLODManager->didMemPass())
		TheDisplay->playMovie("Sizzle");
	else
		TheDisplay->playMovie("Sizzle640");
}

void Intro::doPostIntro()
{
	// TheSuperHackers @bugfix The flag stops all rendering until the first shell screen clears it in its init. A start that
	// opens a shell screen before the intro ends (-skirmish with -lanTest) would never clear it again and the picture froze.
	if (TheShell == nullptr || TheShell->getScreenCount() == 0)
		TheWritableGlobalData->m_breakTheMovie = TRUE;
}

void Intro::doAsyncWait(UnsignedInt milliseconds)
{
	m_waitUntilMs = timeGetTime() + milliseconds;
}

// TheSuperHackers @feature DarBaala 28/12/2026 The look of the menus. The light behind the names stays in the pauses around them.
void Intro::drawBackground(Real opacity) const
{
	const MenuStyle::Page page;
	page.fill(0.0f, 0.0f, page.width(), page.height(), MenuStyle::SHADE);
	page.glow(page.width() - 170.0f, page.height() * 0.5f, 2600.0f, 2000.0f,
		MenuStyle::fade(GameChoice::isContra() ? (Color)0xFF4A2C08 : (Color)0xFF13307A, opacity));
}

void Intro::drawNames()
{
	const MenuStyle::Page page;
	const Real opacity = clamp(0.0f, m_fadeValue, 1.0f);
	const Color color = MenuStyle::fade(MenuStyle::TEXT, opacity);
	const Real top = (page.height() - 424.0f) * 0.5f;
	drawBackground(1.0f);
	page.text(UnicodeString(MenuText::get(MenuText::START_IMPROVED)), 96.0f, top, 900.0f, 44.0f, 34.0f, MenuStyle::LIGHT, color);
	page.picture(MenuStyle::PICTURE_LOGO, 96.0f, top + 74.0f, 900.0f, 238.0f, opacity);
	page.text(UnicodeString(L"t.me/generals_nmteg"), 96.0f, top + 356.0f, 900.0f, 40.0f, 30.0f, MenuStyle::REGULAR, color);
	// Origin: this is a modified version of the work of other authors, so they stay named here.
	page.text(UnicodeString(L"Based on GeneralsGameCode by The Super Hackers and GeneralsCollectionX64"), 96.0f, page.height() - 82.0f,
		page.width() - 192.0f, 32.0f, 22.0f, MenuStyle::REGULAR, MenuStyle::fade((Color)0xFFA9B8C6, opacity));

	constexpr const Real fadeInMs = 500.f;
	constexpr const Real fadeOutMs = 125.f;

	if (timeGetTime() + fadeOutMs > m_waitUntilMs)
	{
		if (m_fadeValue > 0.0f)
		{
			// Fade out
			m_fadeValue -= TheFramePacer->getUpdateTime() * (1000.f / fadeOutMs);
			if (m_fadeValue < 0.0f)
				m_fadeValue = 0.0f;
		}
	}
	else if (m_fadeValue < 1.0f)
	{
		// Fade in
		m_fadeValue += TheFramePacer->getUpdateTime() * (1000.f / fadeInMs);
		if (m_fadeValue > 1.0f)
			m_fadeValue = 1.0f;
	}
}
