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

#include "GameClient/MenuText.h"

#include "GameClient/GameText.h"

namespace
{
	struct Entry
	{
		const WideChar *russian;
		const WideChar *english;
	};

	// In the order of MenuText::Id.
	const Entry s_texts[] =
	{
		{ L"\u0418\u0433\u0440\u0430 \u0441 \u0434\u0440\u0443\u0437\u044c\u044f\u043c\u0438",
			L"Play with friends" }, // FRIENDS
		{ L"\u041f\u043e \u043a\u043e\u0434\u0443, \u0431\u0435\u0437 \u0434\u0440\u0443\u0433\u0438\u0445 \u043f\u0440\u043e\u0433\u0440\u0430\u043c\u043c",
			L"By code, no other program needed" }, // FRIENDS_HINT
		{ L"\u041a\u043e\u0434 \u0434\u043b\u044f \u0434\u0440\u0443\u0437\u0435\u0439",
			L"Code for friends" }, // FRIENDS_CODE
		{ L"\u041e\u0434\u0438\u043d\u043e\u0447\u043d\u0430\u044f \u0438\u0433\u0440\u0430",
			L"Single player" }, // SINGLE
		{ L"\u0418\u0433\u0440\u0430 \u043f\u043e \u0441\u0435\u0442\u0438",
			L"Multiplayer" }, // NETWORK
		{ L"\u041b\u043e\u043a\u0430\u043b\u044c\u043d\u0430\u044f \u0441\u0435\u0442\u044c",
			L"Local network" }, // LAN
		{ L"\u0414\u043e\u043c\u0430, \u0447\u0435\u0440\u0435\u0437 Radmin \u0438\u043b\u0438 Hamachi",
			L"At home, or over Radmin or Hamachi" }, // LAN_HINT
		{ L"\u0418\u043d\u0442\u0435\u0440\u043d\u0435\u0442",
			L"Internet" }, // ONLINE
		{ L"\u041e\u0431\u044b\u0447\u043d\u044b\u0439 \u0441\u0435\u0442\u0435\u0432\u043e\u0439 \u0440\u0435\u0436\u0438\u043c \u0438\u0433\u0440\u044b",
			L"The usual online mode of the game" }, // ONLINE_HINT
		{ L"\u041f\u043e\u0432\u0442\u043e\u0440\u044b \u0438 \u0441\u043e\u0445\u0440\u0430\u043d\u0435\u043d\u0438\u044f",
			L"Replays and saved games" }, // REPLAYS
		{ L"\u0417\u0430\u0433\u0440\u0443\u0437\u0438\u0442\u044c \u0438\u0433\u0440\u0443",
			L"Load a game" }, // LOAD_GAME
		{ L"\u0421\u043e\u0445\u0440\u0430\u043d\u0435\u043d\u0438\u044f \u043e\u0434\u0438\u043d\u043e\u0447\u043d\u043e\u0439 \u0438\u0433\u0440\u044b",
			L"Saves of the single player game" }, // LOAD_GAME_HINT
		{ L"\u041f\u043e\u0441\u043c\u043e\u0442\u0440\u0435\u0442\u044c \u043f\u043e\u0432\u0442\u043e\u0440",
			L"Watch a replay" }, // LOAD_REPLAY
		{ L"\u0417\u0430\u043f\u0438\u0441\u0438 \u043f\u0440\u043e\u0448\u043b\u044b\u0445 \u0431\u043e\u0451\u0432",
			L"Recordings of past matches" }, // LOAD_REPLAY_HINT
		{ L"\u041d\u0430\u0441\u0442\u0440\u043e\u0439\u043a\u0438",
			L"Settings" }, // SETTINGS
		{ L"\u0420\u0435\u0434\u0430\u043a\u0442\u043e\u0440 \u043a\u0430\u0440\u0442",
			L"Map editor" }, // EDITOR
		{ L"\u0412\u044b\u0445\u043e\u0434",
			L"Exit" }, // EXIT
		{ L"\u0410\u0432\u0442\u043e\u0440\u044b",
			L"Credits" }, // CREDITS
		{ L"\u0432\u0435\u0440\u0441\u0438\u044f",
			L"version" }, // VERSION
		{ L"\u0412\u0435\u0440\u043d\u0443\u0442\u044c\u0441\u044f \u0432 \u043c\u0430\u0442\u0447",
			L"Return to the match" }, // RETURN
		{ L"\u0435\u0449\u0451 %d:%02d",
			L"%d:%02d left" }, // RETURN_LEFT
		{ L"\u041a\u0430\u043c\u043f\u0430\u043d\u0438\u044f \u0421\u0428\u0410",
			L"USA campaign" }, // CAMPAIGN_USA
		{ L"\u041a\u0430\u043c\u043f\u0430\u043d\u0438\u044f \u0413\u041b\u0410",
			L"GLA campaign" }, // CAMPAIGN_GLA
		{ L"\u041a\u0430\u043c\u043f\u0430\u043d\u0438\u044f \u041a\u0438\u0442\u0430\u044f",
			L"China campaign" }, // CAMPAIGN_CHINA
		{ L"\u041f\u043e\u0435\u0434\u0438\u043d\u043e\u043a \u0433\u0435\u043d\u0435\u0440\u0430\u043b\u043e\u0432",
			L"Generals challenge" }, // CHALLENGE
		{ L"\u0411\u043e\u0439 \u0437\u0430 \u0431\u043e\u0435\u043c \u043f\u0440\u043e\u0442\u0438\u0432 \u0434\u0440\u0443\u0433\u0438\u0445 \u0433\u0435\u043d\u0435\u0440\u0430\u043b\u043e\u0432",
			L"One match after another against the other generals" }, // CHALLENGE_HINT
		{ L"\u0421\u0445\u0432\u0430\u0442\u043a\u0430",
			L"Skirmish" }, // SKIRMISH
		{ L"\u0421\u0432\u043e\u0431\u043e\u0434\u043d\u044b\u0439 \u0431\u043e\u0439 \u0441 \u043a\u043e\u043c\u043f\u044c\u044e\u0442\u0435\u0440\u043e\u043c",
			L"A free match against the computer" }, // SKIRMISH_HINT
		{ L"\u041e\u0442\u0434\u0435\u043b\u044c\u043d\u044b\u0435 \u043c\u0438\u0441\u0441\u0438\u0438",
			L"Custom missions" }, // CUSTOM_MISSION
		{ L"\u0421\u043b\u043e\u0436\u043d\u043e\u0441\u0442\u044c",
			L"Difficulty" }, // CHOOSE_DIFFICULTY
		{ L"\u041b\u0451\u0433\u043a\u0430\u044f",
			L"Easy" }, // EASY
		{ L"\u0421\u0440\u0435\u0434\u043d\u044f\u044f",
			L"Medium" }, // MEDIUM
		{ L"\u0412\u044b\u0441\u043e\u043a\u0430\u044f",
			L"Hard" }, // HARD
		{ L"\u0414\u0435\u043d\u044c\u0433\u0438 \u0432 \u043d\u0430\u0447\u0430\u043b\u0435",
			L"Starting money" }, // START_MONEY
		{ L"\u0421\u043a\u043e\u0440\u043e\u0441\u0442\u0440\u0435\u043b\u044c\u043d\u043e\u0441\u0442\u044c \u0432\u0440\u0430\u0433\u0430",
			L"Enemy rate of fire" }, // ENEMY_FIRE
		{ L"\u041f\u0440\u043e\u0447\u043d\u043e\u0441\u0442\u044c \u0432\u0430\u0448\u0438\u0445 \u0432\u043e\u0439\u0441\u043a \u0438 \u0437\u0434\u0430\u043d\u0438\u0439",
			L"Strength of your units and buildings" }, // OWN_HEALTH
		{ L"\u041c\u043d\u043e\u0433\u043e",
			L"High" }, // MONEY_HIGH
		{ L"\u041e\u0431\u044b\u0447\u043d\u043e",
			L"Normal" }, // MONEY_NORMAL
		{ L"\u041c\u0430\u043b\u043e",
			L"Low" }, // MONEY_LOW
		{ L"\u0412\u044b\u0441\u043e\u043a\u0430\u044f",
			L"High" }, // LEVEL_HIGH
		{ L"\u041e\u0431\u044b\u0447\u043d\u0430\u044f",
			L"Normal" }, // LEVEL_NORMAL
		{ L"\u041d\u0438\u0437\u043a\u0430\u044f",
			L"Low" }, // LEVEL_LOW
		{ L"\u041d\u0430\u0437\u0430\u0434",
			L"Back" }, // BACK
		{ L"\u042d\u043a\u0440\u0430\u043d",
			L"Screen" }, // SCREEN
		{ L"\u0417\u0432\u0443\u043a",
			L"Sound" }, // SOUND
		{ L"\u0423\u043f\u0440\u0430\u0432\u043b\u0435\u043d\u0438\u0435",
			L"Controls" }, // CONTROLS
		{ L"\u0421\u0435\u0442\u044c",
			L"Network" }, // NET
		{ L"\u041f\u0440\u0438\u043c\u0435\u043d\u0438\u0442\u044c",
			L"Apply" }, // APPLY
		{ L"\u041e\u0442\u043c\u0435\u043d\u0430",
			L"Cancel" }, // CANCEL
		{ L"\u041f\u043e \u0443\u043c\u043e\u043b\u0447\u0430\u043d\u0438\u044e",
			L"Defaults" }, // DEFAULTS
		{ L"\u0412\u043a\u043b.",
			L"On" }, // ON
		{ L"\u0412\u044b\u043a\u043b.",
			L"Off" }, // OFF
		{ L"\u0420\u0430\u0437\u0440\u0435\u0448\u0435\u043d\u0438\u0435",
			L"Resolution" }, // RESOLUTION
		{ L"\u042f\u0440\u043a\u043e\u0441\u0442\u044c",
			L"Brightness" }, // BRIGHTNESS
		{ L"\u041d\u043e\u0432\u044b\u0439 \u0441\u0432\u0435\u0442",
			L"New light" }, // NEW_LIGHT
		{ L"\u0411\u043e\u043b\u044c\u0448\u0435 \u0441\u043e\u043b\u043d\u0446\u0430 \u0438 \u043c\u044f\u0433\u043a\u0438\u0435 \u0442\u0435\u043d\u0438 \u043d\u0430 \u043a\u0430\u0440\u0442\u0435 \u00ab\u0421\u0443\u043c\u0440\u0430\u0447\u043d\u043e\u0435 \u043f\u043b\u0430\u043c\u044f\u00bb",
			L"More sun and softer shadows on the map Twilight Flame" }, // NEW_LIGHT_HINT
		{ L"\u041f\u043e\u043a\u0430\u0437\u044b\u0432\u0430\u0442\u044c FPS \u0438 \u0437\u0430\u0434\u0435\u0440\u0436\u043a\u0443",
			L"Show FPS and delay" }, // SHOW_FPS
		{ L"\u0414\u043b\u044f \u043f\u043e\u0438\u0441\u043a\u0430 \u0444\u0440\u0438\u0437\u043e\u0432 \u0438 \u043f\u0440\u043e\u0431\u043b\u0435\u043c \u0441\u043e \u0441\u0432\u044f\u0437\u044c\u044e",
			L"To find freezes and connection problems" }, // SHOW_FPS_HINT
		{ L"FPS %u, \u043c\u0438\u043d. %u",
			L"FPS %u, min. %u" }, // FPS_FORMAT
		{ L"\u0417\u0430\u0434\u0435\u0440\u0436\u043a\u0430 %u,%02u \u0441",
			L"Delay %u.%02u s" }, // DELAY_FORMAT
		{ L"\u0414\u0435\u0442\u0430\u043b\u0438\u0437\u0430\u0446\u0438\u044f",
			L"Detail" }, // DETAIL
		{ L"\u041d\u0438\u0437\u043a\u0430\u044f, \u0441\u0440\u0435\u0434\u043d\u044f\u044f, \u0432\u044b\u0441\u043e\u043a\u0430\u044f, \u043e\u0447\u0435\u043d\u044c \u0432\u044b\u0441\u043e\u043a\u0430\u044f \u0438\u043b\u0438 \u0441\u0432\u043e\u044f",
			L"Low, medium, high, very high or your own" }, // DETAIL_HINT
		{ L"\u0421\u0432\u043e\u044f \u0434\u0435\u0442\u0430\u043b\u0438\u0437\u0430\u0446\u0438\u044f",
			L"Your own detail" }, // OWN_DETAIL
		{ L"\u0422\u0440\u0451\u0445\u043c\u0435\u0440\u043d\u044b\u0435 \u0442\u0435\u043d\u0438",
			L"3D shadows" }, // SHADOWS_3D
		{ L"\u0414\u0432\u0443\u0445\u043c\u0435\u0440\u043d\u044b\u0435 \u0442\u0435\u043d\u0438",
			L"2D shadows" }, // SHADOWS_2D
		{ L"\u0422\u0435\u043d\u0438 \u043e\u0431\u043b\u0430\u043a\u043e\u0432",
			L"Cloud shadows" }, // SHADOWS_CLOUD
		{ L"\u0414\u043e\u043f. \u043e\u0441\u0432\u0435\u0449\u0435\u043d\u0438\u0435 \u0437\u0435\u043c\u043b\u0438",
			L"Extra light on the ground" }, // GROUND_LIGHT
		{ L"\u041c\u044f\u0433\u043a\u0438\u0435 \u043a\u0440\u0430\u044f \u0432\u043e\u0434\u044b",
			L"Soft water edges" }, // SOFT_WATER
		{ L"\u0412\u043e\u0439\u0441\u043a\u0430 \u0437\u0430 \u0437\u0434\u0430\u043d\u0438\u044f\u043c\u0438",
			L"Troops behind buildings" }, // BEHIND_BUILDINGS
		{ L"\u0414\u043e\u043f\u043e\u043b\u043d\u0438\u0442\u0435\u043b\u044c\u043d\u0430\u044f \u0430\u043d\u0438\u043c\u0430\u0446\u0438\u044f",
			L"Extra animation" }, // EXTRA_ANIMATION
		{ L"\u041c\u0435\u043b\u043a\u0438\u0435 \u043f\u0440\u0435\u0434\u043c\u0435\u0442\u044b \u043d\u0430 \u043a\u0430\u0440\u0442\u0435",
			L"Small objects on the map" }, // SMALL_OBJECTS
		{ L"\u041e\u043f\u0442\u0438\u0447\u0435\u0441\u043a\u0438\u0435 \u044d\u0444\u0444\u0435\u043a\u0442\u044b",
			L"Heat effects" }, // HEAT_EFFECTS
		{ L"\u0412\u0441\u0435\u0433\u0434\u0430 \u043f\u043e\u043b\u043d\u0430\u044f \u0434\u0435\u0442\u0430\u043b\u0438\u0437\u0430\u0446\u0438\u044f",
			L"Always full detail" }, // FULL_DETAIL
		{ L"\u0420\u0430\u0437\u043c\u0435\u0440 \u0442\u0435\u043a\u0441\u0442\u0443\u0440",
			L"Texture size" }, // TEXTURE_SIZE
		{ L"\u0427\u0430\u0441\u0442\u0438\u0446\u044b",
			L"Particles" }, // PARTICLES
		{ L"\u041c\u0438\u043d.",
			L"Low" }, // TEXTURE_LOW
		{ L"\u0421\u0440\u0435\u0434.",
			L"Mid" }, // TEXTURE_MIDDLE
		{ L"\u041c\u0430\u043a\u0441.",
			L"Max" }, // TEXTURE_HIGH
		{ L"\u041c\u0443\u0437\u044b\u043a\u0430",
			L"Music" }, // MUSIC
		{ L"\u042d\u0444\u0444\u0435\u043a\u0442\u044b",
			L"Effects" }, // EFFECTS
		{ L"\u0412\u044b\u0441\u0442\u0440\u0435\u043b\u044b, \u0432\u0437\u0440\u044b\u0432\u044b \u0438 \u0442\u0435\u0445\u043d\u0438\u043a\u0430",
			L"Shots, explosions and vehicles" }, // EFFECTS_HINT
		{ L"\u0413\u043e\u043b\u043e\u0441",
			L"Voice" }, // VOICE
		{ L"\u041e\u0442\u0432\u0435\u0442\u044b \u0432\u043e\u0439\u0441\u043a \u0438 \u0441\u043e\u043e\u0431\u0449\u0435\u043d\u0438\u044f \u043e \u0431\u043e\u0435",
			L"Answers of the troops and battle messages" }, // VOICE_HINT
		{ L"\u0421\u043a\u043e\u0440\u043e\u0441\u0442\u044c \u043f\u0440\u043e\u043a\u0440\u0443\u0442\u043a\u0438",
			L"Scroll speed" }, // SCROLL_SPEED
		{ L"\u041a\u0430\u043a \u0431\u044b\u0441\u0442\u0440\u043e \u0435\u0434\u0435\u0442 \u043a\u0430\u0440\u0442\u0430 \u0443 \u043a\u0440\u0430\u044f \u044d\u043a\u0440\u0430\u043d\u0430 \u0438 \u043e\u0442 \u043a\u043b\u0430\u0432\u0438\u0448",
			L"How fast the map moves at the screen edge and with the keys" }, // SCROLL_SPEED_HINT
		{ L"\u041a\u0430\u043c\u0435\u0440\u0430 \u043d\u0430 WASD",
			L"Camera on WASD" }, // CAMERA_WASD
		{ L"\u041f\u0440\u0438\u043a\u0430\u0437\u044b \u043d\u0430 \u044d\u0442\u0438\u0445 \u0431\u0443\u043a\u0432\u0430\u0445 \u043e\u0442\u0434\u0430\u044e\u0442\u0441\u044f \u0441 Alt, \u043d\u0430\u043f\u0440\u0438\u043c\u0435\u0440 \u00ab\u0441\u0442\u043e\u043f\u00bb: Alt+S",
			L"Orders on these letters need Alt, for example stop: Alt+S" }, // CAMERA_WASD_HINT
		{ L"\u041a\u0430\u043c\u0435\u0440\u0430 \u043a\u043e\u043b\u0451\u0441\u0438\u043a\u043e\u043c",
			L"Camera on the mouse wheel" }, // CAMERA_WHEEL
		{ L"\u0417\u0430\u0436\u043c\u0438\u0442\u0435 \u043a\u043e\u043b\u0451\u0441\u0438\u043a\u043e \u0438 \u0432\u0435\u0434\u0438\u0442\u0435 \u043c\u044b\u0448\u044c. \u0415\u0441\u043b\u0438 \u0432\u044b\u043a\u043b\u044e\u0447\u0435\u043d\u043e, \u043e\u043d\u043e \u043f\u043e\u0432\u043e\u0440\u0430\u0447\u0438\u0432\u0430\u0435\u0442 \u043a\u0430\u043c\u0435\u0440\u0443",
			L"Hold the wheel and move the mouse. When off, it turns the camera" }, // CAMERA_WHEEL_HINT
		{ L"\u041f\u0440\u0438\u043a\u0430\u0437\u044b \u043f\u0440\u0430\u0432\u043e\u0439 \u043a\u043d\u043e\u043f\u043a\u043e\u0439",
			L"Orders with the right button" }, // RIGHT_CLICK_ORDERS
		{ L"\u041f\u0440\u0430\u0432\u0430\u044f \u043a\u043d\u043e\u043f\u043a\u0430 \u043c\u044b\u0448\u0438 \u043e\u0442\u043f\u0440\u0430\u0432\u043b\u044f\u0435\u0442 \u0432\u043e\u0439\u0441\u043a\u0430 \u0438 \u0430\u0442\u0430\u043a\u0443\u0435\u0442",
			L"The right mouse button moves the troops and attacks" }, // RIGHT_CLICK_ORDERS_HINT
		{ L"\u041e\u0445\u0440\u0430\u043d\u0430 \u043f\u043e \u0434\u0432\u043e\u0439\u043d\u043e\u043c\u0443 \u0449\u0435\u043b\u0447\u043a\u0443",
			L"Guard on double click" }, // GUARD_DOUBLE_CLICK
		{ L"\u0412\u043e\u0439\u0441\u043a\u0430 \u0435\u0434\u0443\u0442 \u0432 \u0443\u043a\u0430\u0437\u0430\u043d\u043d\u043e\u0435 \u043c\u0435\u0441\u0442\u043e \u0438 \u043e\u0445\u0440\u0430\u043d\u044f\u044e\u0442 \u0435\u0433\u043e",
			L"The troops move to the place and guard it" }, // GUARD_DOUBLE_CLICK_HINT
		{ L"\u041e\u0442\u0432\u0435\u0442\u043d\u044b\u0439 \u043e\u0433\u043e\u043d\u044c",
			L"Return fire" }, // RETALIATION
		{ L"\u0412\u043e\u0439\u0441\u043a\u0430 \u0441\u0430\u043c\u0438 \u043e\u0442\u0432\u0435\u0447\u0430\u044e\u0442 \u043d\u0430 \u0430\u0442\u0430\u043a\u0438 \u0432\u0440\u0430\u0433\u0430",
			L"The troops answer attacks by themselves" }, // RETALIATION_HINT
		{ L"\u0410\u0434\u0440\u0435\u0441 \u0434\u043b\u044f \u043b\u043e\u043a\u0430\u043b\u044c\u043d\u043e\u0439 \u0441\u0435\u0442\u0438",
			L"Address for the local network" }, // LAN_ADDRESS
		{ L"\u0427\u0435\u0440\u0435\u0437 \u043d\u0435\u0433\u043e \u0438\u0434\u0451\u0442 \u0438\u0433\u0440\u0430 \u043f\u043e Radmin \u0438 Hamachi. \u0414\u043b\u044f \u0438\u0433\u0440\u044b \u0441 \u0434\u0440\u0443\u0437\u044c\u044f\u043c\u0438 \u043f\u043e \u043a\u043e\u0434\u0443 \u043e\u043d \u043d\u0435 \u043d\u0443\u0436\u0435\u043d",
			L"Used for matches over Radmin and Hamachi. Playing with friends by code does not need it" }, // LAN_ADDRESS_HINT
		{ L"\u0410\u0434\u0440\u0435\u0441 \u0434\u043b\u044f \u0438\u043d\u0442\u0435\u0440\u043d\u0435\u0442\u0430",
			L"Address for the internet" }, // ONLINE_ADDRESS
		{ L"\u0422\u043e\u043b\u044c\u043a\u043e \u0434\u043b\u044f \u043f\u0443\u043d\u043a\u0442\u0430 \u00ab\u0418\u043d\u0442\u0435\u0440\u043d\u0435\u0442\u00bb",
			L"Only for the menu item Internet" }, // ONLINE_ADDRESS_HINT
		{ L"\u041f\u043e\u0440\u0442 \u0441\u0435\u0442\u0435\u0432\u043e\u0433\u043e \u044d\u043a\u0440\u0430\u043d\u0430",
			L"Firewall port" }, // FIREWALL_PORT
		{ L"\u041e\u0441\u0442\u0430\u0432\u044c\u0442\u0435 \u043f\u0443\u0441\u0442\u044b\u043c, \u0435\u0441\u043b\u0438 \u043d\u0435 \u0437\u043d\u0430\u0435\u0442\u0435, \u0447\u0442\u043e \u044d\u0442\u043e",
			L"Leave it empty if you do not know what it is" }, // FIREWALL_PORT_HINT
		{ L"\u041d\u0435 \u0437\u0430\u0434\u0430\u043d",
			L"Not set" }, // NOT_SET
		{ L"\u041f\u0440\u043e\u0432\u0435\u0440\u043a\u0430 NAT",
			L"NAT check" }, // NAT
		{ L"\u041d\u0430\u0436\u043c\u0438\u0442\u0435, \u0435\u0441\u043b\u0438 \u043c\u0435\u043d\u044f\u043b\u0438 \u0440\u043e\u0443\u0442\u0435\u0440 \u0438\u043b\u0438 \u0441\u0435\u0442\u0435\u0432\u043e\u0439 \u044d\u043a\u0440\u0430\u043d",
			L"Press it after a change of the router or the firewall" }, // NAT_HINT
		{ L"\u041e\u0431\u043d\u043e\u0432\u0438\u0442\u044c",
			L"Refresh" }, // REFRESH
		{ L"\u041f\u0440\u0435\u0434\u0435\u043b \u0441\u0443\u043f\u0435\u0440\u043e\u0440\u0443\u0436\u0438\u044f",
			L"Limit superweapons" }, // LIMIT_SUPERWEAPONS
		{ L"\u0414\u0435\u0439\u0441\u0442\u0432\u0443\u0435\u0442 \u0438 \u043d\u0430 \u0441\u0443\u043f\u0435\u0440\u0442\u0435\u0445\u043d\u0438\u043a\u0443",
			L"Also limits the super vehicles" }, // LIMIT_SUPERWEAPONS_HINT
		{ L"\u041d\u043e\u0432\u0430\u044f \u043f\u0430\u043d\u0435\u043b\u044c \u0431\u043e\u044f",
			L"New battle panel" }, // NEW_PANEL
		{ L"\u041a\u043e\u043c\u043f\u0430\u043a\u0442\u043d\u0430\u044f \u043f\u0430\u043d\u0435\u043b\u044c, \u0432\u0438\u0434\u043d\u043e \u0431\u043e\u043b\u044c\u0448\u0435 \u043f\u043e\u043b\u044f \u0431\u043e\u044f",
			L"A compact panel, more of the battlefield stays visible" }, // NEW_PANEL_HINT
		{ L"\u0412\u0440\u0435\u043c\u044f \u0431\u043e\u044f",
			L"Match time" }, // HUD_TIME
		{ L"\u0413\u043e\u0442\u043e\u0432\u043e",
			L"Ready" }, // HUD_READY
		{ L"\u0438 \u0435\u0449\u0451 %d",
			L"and %d more" }, // HUD_MORE
		{ L"\u0421\u0442\u0440\u043e\u0438\u0442\u0435\u043b\u044c\u0441\u0442\u0432\u043e \u0437\u0430\u0432\u0435\u0440\u0448\u0435\u043d\u043e: %s",
			L"Construction complete: %s" }, // HUD_BUILT
		{ L"\u0423\u043b\u0443\u0447\u0448\u0435\u043d\u0438\u0435 \u0437\u0430\u0432\u0435\u0440\u0448\u0435\u043d\u043e: %s",
			L"Upgrade complete: %s" }, // HUD_UPGRADED
		{ L"\u0422\u043e\u0447\u043a\u0430 \u0441\u0431\u043e\u0440\u0430 \u0443\u0441\u0442\u0430\u043d\u043e\u0432\u043b\u0435\u043d\u0430: %s",
			L"Rally point set: %s" }, // HUD_RALLY
		{ L"\u041e\u041a",
			L"OK" }, // OK
		{ L"\u0414\u0430",
			L"Yes" }, // YES
		{ L"\u041d\u0435\u0442",
			L"No" }, // NO
		{ L"\u041e\u0441\u0442\u0430\u0432\u0438\u0442\u044c \u0440\u0430\u0437\u0440\u0435\u0448\u0435\u043d\u0438\u0435 %d x %d?",
			L"Keep the resolution %d x %d?" }, // RESOLUTION_ASK
		{ L"\u041d\u0438\u0437\u043a\u0430\u044f",
			L"Low" }, // DETAIL_LOW
		{ L"\u0421\u0440\u0435\u0434\u043d\u044f\u044f",
			L"Medium" }, // DETAIL_MEDIUM
		{ L"\u0412\u044b\u0441\u043e\u043a\u0430\u044f",
			L"High" }, // DETAIL_HIGH
		{ L"\u041e\u0447\u0435\u043d\u044c \u0432\u044b\u0441\u043e\u043a\u0430\u044f",
			L"Very high" }, // DETAIL_VERY_HIGH
		{ L"\u0421\u0432\u043e\u044f",
			L"Custom" }, // DETAIL_CUSTOM
		{ L"\u041f\u043e\u0434\u0433\u043e\u0442\u043e\u0432\u043a\u0430 \u043a \u0431\u043e\u044e",
			L"Match setup" }, // MATCH_SETUP
		{ L"\u0421\u043a\u043e\u043f\u0438\u0440\u043e\u0432\u0430\u0442\u044c",
			L"Copy" }, // COPY
		{ L"\u0421\u043a\u043e\u043f\u0438\u0440\u043e\u0432\u0430\u043d\u043e",
			L"Copied" }, // COPIED
		{ L"\u0418\u0433\u0440\u043e\u043a",
			L"Player" }, // PLAYER
		{ L"\u0426\u0432\u0435\u0442",
			L"Color" }, // COLOR
		{ L"\u0410\u0440\u043c\u0438\u044f",
			L"Army" }, // ARMY
		{ L"\u041a\u043e\u043c\u0430\u043d\u0434\u0430",
			L"Team" }, // TEAM
		{ L"\u0413\u043e\u0442\u043e\u0432",
			L"Ready" }, // READY
		{ L"\u0421\u043b\u0443\u0447\u0430\u0439\u043d\u043e",
			L"Random" }, // RANDOM
		{ L"\u0414\u0435\u043d\u044c\u0433\u0438 \u043d\u0430 \u0441\u0442\u0430\u0440\u0442\u0435",
			L"Starting money" }, // START_CASH
		{ L"\u0414\u043e %d \u0438\u0433\u0440\u043e\u043a\u043e\u0432",
			L"Up to %d players" }, // UP_TO_PLAYERS
		{ L"\u0412\u044b\u0431\u0440\u0430\u0442\u044c \u043a\u0430\u0440\u0442\u0443",
			L"Choose map" }, // CHOOSE_MAP
		{ L"\u0412\u044b\u0431\u043e\u0440 \u043a\u0430\u0440\u0442\u044b",
			L"Choose a map" }, // MAP_CHOICE
		{ L"\u0412\u044b\u0431\u0440\u0430\u0442\u044c",
			L"Choose" }, // CHOOSE
		{ L"\u041a\u0430\u0440\u0442\u044b \u0438\u0433\u0440\u044b",
			L"Game maps" }, // GAME_MAPS
		{ L"\u0421\u0432\u043e\u0438 \u043a\u0430\u0440\u0442\u044b",
			L"Custom maps" }, // OWN_MAPS
		{ L"\u041d\u0430\u0447\u0430\u0442\u044c \u0431\u043e\u0439",
			L"Start match" }, // START_MATCH
		{ L"\u0421\u043e\u043e\u0431\u0449\u0435\u043d\u0438\u0435",
			L"Message" }, // MESSAGE
		{ L"\u0416\u0434\u0451\u043c \u0433\u043e\u0442\u043e\u0432\u043d\u043e\u0441\u0442\u0438: %ls",
			L"Waiting for: %ls" }, // WAIT_FOR
		{ L"\u0412\u0441\u0435 \u0433\u043e\u0442\u043e\u0432\u044b",
			L"Everyone is ready" }, // ALL_READY
		{ L"\u0421\u043a\u043e\u0440\u043e\u0441\u0442\u044c \u0438\u0433\u0440\u044b",
			L"Game speed" }, // GAME_SPEED
		{ L"\u041f\u043e\u0431\u0435\u0434\u044b",
			L"Wins" }, // WINS
		{ L"\u041f\u043e\u0440\u0430\u0436\u0435\u043d\u0438\u044f",
			L"Losses" }, // LOSSES
		{ L"\u041f\u043e\u0431\u0435\u0434 \u043f\u043e\u0434\u0440\u044f\u0434",
			L"Win streak" }, // WIN_STREAK
		{ L"\u041b\u0443\u0447\u0448\u0430\u044f \u0441\u0435\u0440\u0438\u044f",
			L"Best streak" }, // BEST_STREAK
		{ L"\u041d\u0430\u0433\u0440\u0430\u0434\u044b",
			L"Honors" }, // HONORS
		{ L"\u041e\u0431\u043d\u0443\u043b\u0438\u0442\u044c \u0441\u0442\u0430\u0442\u0438\u0441\u0442\u0438\u043a\u0443",
			L"Reset statistics" }, // RESET_HONORS
		{ L"\u0412 \u044d\u0442\u043e\u0439 \u043c\u0438\u0441\u0441\u0438\u0438 \u0441\u0442\u043e\u0440\u043e\u043d\u044b \u0438 \u0430\u0440\u043c\u0438\u0438 \u0437\u0430\u0434\u0430\u043d\u044b \u043a\u0430\u0440\u0442\u043e\u0439",
			L"The sides and armies of this mission are set by the map" }, // MISSION_MAP
		{ L"\u041a\u043e\u0434 \u0434\u043b\u044f \u0434\u0440\u0443\u0437\u0435\u0439: %ls (\u0441\u043a\u043e\u043f\u0438\u0440\u043e\u0432\u0430\u043d, \u043e\u0442\u043f\u0440\u0430\u0432\u044c\u0442\u0435 \u0435\u0433\u043e \u0434\u0440\u0443\u0437\u044c\u044f\u043c)",
			L"Code for friends: %ls (copied, send it to your friends)" }, // CODE_IN_CHAT
		{ L"\u041a\u043e\u0434 \u0434\u043b\u044f \u0434\u0440\u0443\u0437\u0435\u0439: %ls (\u043e\u0442\u043f\u0440\u0430\u0432\u044c\u0442\u0435 \u0435\u0433\u043e \u0434\u0440\u0443\u0437\u044c\u044f\u043c)",
			L"Code for friends: %ls (send it to your friends)" }, // CODE_IN_CHAT_NOT_COPIED
	};
	static_assert(ARRAY_SIZE(s_texts) == MenuText::COUNT, "Incorrect array size");
}

static Bool hasRussianLetters(const UnicodeString &text)
{
	for (Int i = 0; i < text.getLength(); ++i)
	{
		const WideChar c = text.getCharAt(i);
		if (c >= 0x0400 && c <= 0x04FF)
			return TRUE;
	}
	return FALSE;
}

Bool MenuText::isRussian()
{
	static const Bool s_russian = hasRussianLetters(TheGameText->fetch("GUI:Accept"));	// the language stays for the whole run
	return s_russian;
}

const WideChar *MenuText::get(Id id)
{
	const Entry &entry = s_texts[id];
	return isRussian() ? entry.russian : entry.english;
}
