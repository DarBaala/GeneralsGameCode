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

// TheSuperHackers @feature DarBaala 28/12/2026 The own texts of the menus, Russian and English, all in one table (MenuText.cpp).
// The names of the friends rooms stand there too, so another name is a change of one line. The other texts of the game come
// from its string files as before.

#pragma once

#include "Lib/BaseType.h"

namespace MenuText
{
	enum Id
	{
		FRIENDS,
		FRIENDS_HINT,
		FRIENDS_CODE,
		SINGLE,
		NETWORK,
		LAN,
		LAN_HINT,
		ONLINE,
		ONLINE_HINT,
		REPLAYS,
		LOAD_GAME,
		LOAD_GAME_HINT,
		LOAD_REPLAY,
		LOAD_REPLAY_HINT,
		SETTINGS,
		EDITOR,
		EXIT,
		CREDITS,
		VERSION,
		RETURN,
		RETURN_LEFT,
		CAMPAIGN_USA,
		CAMPAIGN_GLA,
		CAMPAIGN_CHINA,
		CHALLENGE,
		CHALLENGE_HINT,
		SKIRMISH,
		SKIRMISH_HINT,
		CUSTOM_MISSION,
		CHOOSE_DIFFICULTY,
		EASY,
		MEDIUM,
		HARD,
		START_MONEY,
		ENEMY_FIRE,
		OWN_HEALTH,
		MONEY_HIGH,
		MONEY_NORMAL,
		MONEY_LOW,
		LEVEL_HIGH,
		LEVEL_NORMAL,
		LEVEL_LOW,
		BACK,
		SCREEN,
		SOUND,
		CONTROLS,
		NET,
		APPLY,
		CANCEL,
		DEFAULTS,
		ON,
		OFF,
		RESOLUTION,
		BRIGHTNESS,
		NEW_LIGHT,
		NEW_LIGHT_HINT,
		SHOW_FPS,
		SHOW_FPS_HINT,
		FPS_FORMAT,
		DELAY_FORMAT,
		DETAIL,
		DETAIL_HINT,
		OWN_DETAIL,
		SHADOWS_3D,
		SHADOWS_2D,
		SHADOWS_CLOUD,
		GROUND_LIGHT,
		SOFT_WATER,
		BEHIND_BUILDINGS,
		EXTRA_ANIMATION,
		SMALL_OBJECTS,
		HEAT_EFFECTS,
		FULL_DETAIL,
		TEXTURE_SIZE,
		PARTICLES,
		TEXTURE_LOW,
		TEXTURE_MIDDLE,
		TEXTURE_HIGH,
		MUSIC,
		EFFECTS,
		EFFECTS_HINT,
		VOICE,
		VOICE_HINT,
		SCROLL_SPEED,
		SCROLL_SPEED_HINT,
		CAMERA_WASD,
		CAMERA_WASD_HINT,
		CAMERA_WHEEL,
		CAMERA_WHEEL_HINT,
		RIGHT_CLICK_ORDERS,
		RIGHT_CLICK_ORDERS_HINT,
		GUARD_DOUBLE_CLICK,
		GUARD_DOUBLE_CLICK_HINT,
		RETALIATION,
		RETALIATION_HINT,
		LAN_ADDRESS,
		LAN_ADDRESS_HINT,
		ONLINE_ADDRESS,
		ONLINE_ADDRESS_HINT,
		FIREWALL_PORT,
		FIREWALL_PORT_HINT,
		NOT_SET,
		NAT,
		NAT_HINT,
		REFRESH,
		LIMIT_SUPERWEAPONS,
		LIMIT_SUPERWEAPONS_HINT,
		NEW_PANEL,
		NEW_PANEL_HINT,
		HUD_TIME,
		HUD_READY,
		HUD_MORE,
		HUD_BUILT,
		HUD_UPGRADED,
		HUD_RALLY,
		OK,
		YES,
		NO,
		RESOLUTION_ASK,
		DETAIL_LOW,
		DETAIL_MEDIUM,
		DETAIL_HIGH,
		DETAIL_VERY_HIGH,
		DETAIL_CUSTOM,
		COUNT
	};

	/// The texts of the game are Russian. The Russian texts replace the English ones under the same language name, so the
	/// answer comes from the texts themselves.
	Bool isRussian();
	const WideChar *get(Id id);
}
