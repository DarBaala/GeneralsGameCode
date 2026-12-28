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

// TheSuperHackers @feature DarBaala 28/12/2026 The new control bar of a match, chosen with the switch "New battle panel" (Options.ini
// NewBattlePanel). The windows of ControlBar.wnd, their names and handlers stay: here they only get other places and another drawing,
// and takeOff() gives them their old ones back. It reads the game and never changes it, so players with different panels can play
// together. Colors, fonts and measures are those of the menus, see MenuStyle.

#pragma once

#include "Lib/BaseType.h"
#include "Common/UnicodeString.h"

class GameWindow;
class Image;
class Player;
namespace MenuStyle { class Page; }

namespace BattlePanel
{
	/// The player has chosen the new panel, and there is a picture.
	Bool isWanted();
	/// The windows of the control bar stand and look the new way now.
	Bool isOn();

	/// When the player wants it. The windows have their old places before.
	void putOn();
	/// Everything as the layout file and the scheme of the side have made it.
	void takeOff();
	/// Once for each picture, after the control bar has decided what it shows.
	void update();

	/// The stage of the control bar has changed: the whole panel or only the line at the lower edge.
	void arrange();
	/// The player has hidden everything with the key. Then a small button brings it back.
	void setPutAway(Bool isPutAway);

	/// The bar of the powers at the right edge has just been created.
	void arrangeShortcuts();
	/// Its windows go.
	void forgetShortcuts();
	/// The description of a button has just been filled. It looks the same with both panels. requirement: the last words of its text,
	/// what the player still needs, can be empty.
	void arrangeDescription(GameWindow *description, const UnicodeString &requirement);
	/// Its right edge over the metal panel, in units of the page.
	Real getOldDescriptionEnd();

	/// The windows of the control bar go.
	void forget();
	/// Before the display goes, and after a match, because a map can bring pictures and buttons of its own.
	void freeResources();

	// For the window of the points, which stands over the panel in the same look, see BattlePoints.

	MenuStyle::Page getPage();
	/// In units of that page: the block of the selected things, and the middle of the circle.
	Real getLeftEdge();
	Real getRightEdge();
	Real getAxis();
	/// Nothing of the panel is higher than this. The bar may be folded: then it is lower, but this stays.
	Real getTopEdge();
	/// takeOff() gives the window its place and its drawing of now back.
	void saveWindow(GameWindow *window);

	Int getRankCount();
	/// The way of the local player to the next rank.
	Int getRankPercent();
	UnicodeString makeAmount(UnsignedInt amount);
	UnicodeString makeCost(Int points);
	UnicodeString withoutKey(const UnicodeString &label);

	/// The middle of the picture, as big as the place.
	void drawPicture(const MenuStyle::Page &page, const Image *image, Real x, Real y, Real width, Real height, Real darkness, Bool gray);
	void drawEmblem(const MenuStyle::Page &page, Real x, Real y, Real size, const Player *player);
	/// Yellow with points. Negative: nothing to say.
	void drawPointsField(const MenuStyle::Page &page, Real x, Real y, Real width, Real height, Int points, Bool hilited);
}
