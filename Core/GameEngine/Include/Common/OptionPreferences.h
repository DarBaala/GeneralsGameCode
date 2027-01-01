/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2025 Electronic Arts Inc.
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

////////////////////////////////////////////////////////////////////////////////
//																																						//
//  (c) 2001-2003 Electronic Arts Inc.																				//
//																																						//
////////////////////////////////////////////////////////////////////////////////

///////////////////////////////////////////////////////////////////////////////////////
// FILE: OptionPreferences.h
// Author: Matthew D. Campbell, April 2002
// Description: Saving/Loading of option preferences
///////////////////////////////////////////////////////////////////////////////////////

#pragma once

#include "WW3D2/ww3d.h"
#include "WW3D2/texturefilter.h"

#include "Common/GameType.h"
#include "Common/UserPreferences.h"

typedef UnsignedInt CursorCaptureMode;
typedef UnsignedInt ScreenEdgeScrollMode;

//-----------------------------------------------------------------------------
// OptionsPreferences options menu class
//-----------------------------------------------------------------------------
class OptionPreferences : public UserPreferences
{
public:
	OptionPreferences();
	virtual ~OptionPreferences() override;

	enum AntiAliasingMode CPP_11(: Int)
	{
		AntiAliasingMode_OFF = 0,
		AntiAliasingMode_MSAA_2X,
		AntiAliasingMode_MSAA_4X,
		AntiAliasingMode_MSAA_8X,
		AntiAliasingMode_Count
	};

	Bool loadFromIniFile();

	WW3D::MultiSampleModeEnum getAntiAliasing() const;
	TextureFilterClass::TextureFilterMode getTextureFilterMode() const;
	TextureFilterClass::AnisotropicFilterMode getTextureAnisotropyLevel() const;
	UnsignedInt getLANIPAddress();
	UnsignedInt getOnlineIPAddress();
	void setLANIPAddress(AsciiString IP);
	void setOnlineIPAddress(AsciiString IP);
	void setLANIPAddress(UnsignedInt IP);
	void setOnlineIPAddress(UnsignedInt IP);
	Bool getArchiveReplaysEnabled() const;
	Bool getAlternateMouseModeEnabled();
	Bool getRightMouseScrollWithAlternateMouseEnabled() const;
	Bool getRetaliationModeEnabled();
	Bool getDoubleClickAttackMoveEnabled();
	Int getJpegQuality() const;
	Real getScrollFactor();
	Bool getDrawScrollAnchor();
	Bool getMoveScrollAnchor();
	Bool getCursorCaptureEnabledInWindowedGame() const;
	Bool getCursorCaptureEnabledInWindowedMenu() const;
	Bool getCursorCaptureEnabledInFullscreenGame() const;
	Bool getCursorCaptureEnabledInFullscreenMenu() const;
	CursorCaptureMode getCursorCaptureMode() const;
	Bool getScreenEdgeScrollEnabledInWindowedApp() const;
	Bool getScreenEdgeScrollEnabledInFullscreenApp() const;
	ScreenEdgeScrollMode getScreenEdgeScrollMode() const;
	Int getFirewallBehavior();
	Short getFirewallPortAllocationDelta();
	UnsignedShort getFirewallPortOverride();
	Bool getFirewallNeedToRefresh();
	Bool usesSystemMapDir();
	AsciiString getPreferred3DProvider();
	AsciiString getSpeakerType();
	Real getSoundVolume();
	Real get3DSoundVolume();
	Real getSpeechVolume();
	Real getMusicVolume();
	Real getMoneyTransactionVolume() const;
	Bool saveCameraInReplays();
	Bool useCameraInReplays();
	Bool getPlayerObserverEnabled() const;
	Int getStaticGameDetail();
	Int getIdealStaticGameDetail();
	Real getGammaValue();

	/// TheSuperHackers @feature Optional keys MaxCameraHeight, CameraPitch and DrawEntireTerrain override the GameData.ini
	/// values of the same names in TheWritableGlobalData. Keys that are absent or not valid change nothing. Client side only:
	/// these values are read by the view and the terrain renderer, never by the game logic.
	void applyCameraOverrides();
	Int getTextureReduction();
	void getResolution(Int *xres, Int *yres);
	Bool get3DShadowsEnabled();
	Bool get2DShadowsEnabled();
	Bool getCloudShadowsEnabled();
	Bool getLightmapEnabled();
	Bool getSmoothWaterEnabled();
	Bool getTreesEnabled();
	Bool getExtraAnimationsDisabled();
	Bool getUseHeatEffects();
	Bool getDynamicLODEnabled();
	Bool getFPSLimitEnabled();
	/// TheSuperHackers @feature Optional key RenderFpsLimit: -1 if absent or not a number, 0 for no limit, else the limit clamped to 30..1000.
	Int getRenderFpsLimit();
	/// TheSuperHackers @feature Optional key CameraWASD: yes to move the camera with W, A, S and D. No if absent.
	Bool getCameraWASD() const;
	/// TheSuperHackers @feature Optional key SceneLight: yes to turn the new light on, off if absent. The key NewLight of earlier
	/// versions does not count: the options menu wrote it on every Apply, so a "yes" there was no choice of the player.
	Bool getNewLight() const;
	/// TheSuperHackers @feature Optional key VerticalSync: yes to turn it on. No if absent.
	Bool getVerticalSync() const;
	/// TheSuperHackers @feature Optional key CameraDrag: yes to drag the view with the held wheel button. No if absent.
	Bool getCameraDrag() const;
	/// TheSuperHackers @feature Optional key CameraZoomOut: how far the player can zoom out, in percent of the original game. 0 if absent.
	Int getCameraZoomOutPercent() const;
	/// TheSuperHackers @feature Optional key ShowFps: yes to show FPS and network delay in the corner. No if absent.
	Bool getShowFps() const;
	/// TheSuperHackers @feature Optional key NewBattlePanel: no for the original control bar in a match. The new one if absent.
	/// FALSE hides the setting, then there is only the original bar.
	static const Bool BATTLE_PANEL_EXISTS = TRUE;
	Bool getNewBattlePanel() const;
	/// TheSuperHackers @feature An optional yes/no key: 1 for yes/true/1, 0 for no/false/0, -1 if absent or anything else.
	Int getOptionalYesNo(const char *key) const;
	/// TheSuperHackers @feature Optional key SnowStyle: Classic or Large, SNOW_STYLE_DEFAULT if absent or unknown.
	SnowStyle getSnowStyle() const;
	Bool getBuildingOcclusionEnabled();
	Int getParticleCap();

	Int getCampaignDifficulty();
	void setCampaignDifficulty(Int diff);

	Int getNetworkLatencyFontSize();
	Int getRenderFpsFontSize();
	Int getSystemTimeFontSize();
	Int getGameTimeFontSize();
	Int getPlayerInfoListFontSize();

	Real getResolutionFontAdjustment();

	Bool getShowMoneyPerMinute() const;

	Real getGameWindowTransitionSpeedMultiplier() const;
};
