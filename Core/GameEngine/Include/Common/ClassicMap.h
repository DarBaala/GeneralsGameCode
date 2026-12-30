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

// FILE: ClassicMap.h /////////////////////////////////////////////////////////////////////////////
// Contra brings a redesign of the map Twilight Flame under the same name. In Contra the map of Zero Hour is there as well,
// under a name of its own. Its file is not shipped: it is the one in the MapsZH.big of the player, see
// BIGFileSystem::loadMods. When that file is missing or another one, the map does not appear.
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

namespace ClassicMap
{
	/// Without the extension, .map and .tga follow. The folder and the file must have the same name, see GameInfo.
	inline constexpr const char *SOURCE = "Maps\\Twilight Flame\\Twilight Flame";
	inline constexpr const char *ALIAS = "Maps\\Twilight Flame Classic\\Twilight Flame Classic";

	inline constexpr const char *SOURCE_LEAF = "Twilight Flame";
	inline constexpr const char *ALIAS_LEAF = "Twilight Flame Classic";

	/// Size and checksum of the map as in the network game.
	inline constexpr unsigned int SIZE = 400412;
	inline constexpr unsigned int CHECKSUM = 4042777579u;
}
