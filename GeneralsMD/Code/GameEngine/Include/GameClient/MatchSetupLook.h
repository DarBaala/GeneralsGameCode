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

// TheSuperHackers @feature DarBaala 28/12/2026 The match setup in the look of MenuStyle. One layout for the skirmish, the LAN
// game and the rooms, and one for the choice of the map. The screens keep their windows, names and handlers; here the windows only
// get their places and their drawing.

#pragma once

#include "Common/UnicodeString.h"
#include "GameClient/Color.h"

class GameInfo;
class GameWindow;
class MapMetaData;
namespace MenuStyle { class Page; }

namespace MatchSetupLook
{
	/// The windows of a setup screen. What a screen does not have stays null.
	struct Setup
	{
		Setup();

		GameInfo *(*getGame)();						///< null while there is no game
		GameWindow *parent;
		GameWindow **playerCombo;					///< MAX_SLOTS each
		GameWindow **colorCombo;
		GameWindow **armyCombo;
		GameWindow **teamCombo;
		GameWindow **readySign;						///< null: nobody has to be ready (skirmish)
		GameWindow **startSpot;
		GameWindow *playerName;						///< skirmish: the own name can be changed in the first line
		GameWindow *map;
		GameWindow *mapName;
		GameWindow *chooseMap;
		GameWindow *cash;
		GameWindow *speedCombo;						///< network match: the host chooses from a few speeds
		GameWindow *limitSuperweapons;
		GameWindow *start;
		GameWindow *back;

		GameWindow *chatList;
		GameWindow *chatEntry;
		GameWindow *chatSend;

		GameWindow *speed;
		UnicodeString (*getSpeedText)(Int position);
		GameWindow *honors;
		GameWindow *resetHonors;
		GameWindow *statistics[4];				///< the numbers: wins, losses, streak, best streak
	};

	/// Gives the screen its look. After its windows are known and before the start spots are placed on the map.
	void open(const Setup &setup);
	/// Each frame while the screen is shown: a place without a player shows only its first field.
	void update();
	/// Before the windows of the screen go.
	void close(GameWindow *parent);
	/// TRUE: the screen has the new look, so the transitions of the old frames are not wanted.
	Bool isOpen();
	/// TRUE: it was the button that copies the code for the friends.
	Bool handleButton(Int controlID);

	/// The windows of the choice of a map, over a setup screen.
	struct MapChoice
	{
		GameWindow *parent;
		GameWindow *list;
		GameWindow *map;
		GameWindow **startSpot;
		GameWindow *gameMaps;
		GameWindow *ownMaps;
		GameWindow *choose;
		GameWindow *back;
		GameWindow *notes;								///< a text of a mod about its maps, may be null
	};
	void openMapChoice(const MapChoice &choice);
	void closeMapChoice();

	/// The pieces of the map for other screens. The window has the data of the map and its picture, as here.
	void paintMapPreview(GameWindow *window, const MenuStyle::Page &page);
	/// player: the number shown in it, 0 for a place where nobody starts, or where it must stay a secret.
	void drawStartSpot(const MenuStyle::Page &page, GameWindow *window, Int player, Color color);
	/// The name without the number of players that ends it in the lists: "Tournament Desert (2)".
	UnicodeString getMapNameWithoutCount(const UnicodeString &name, const MapMetaData *map);
}
