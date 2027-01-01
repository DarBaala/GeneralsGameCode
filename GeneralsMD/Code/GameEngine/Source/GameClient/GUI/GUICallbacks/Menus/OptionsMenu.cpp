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

// FILE: OptionsMenu.cpp //////////////////////////////////////////////////////////////////////////
// Author: Colin Day, October 2001
// Description: options menu window callbacks
///////////////////////////////////////////////////////////////////////////////////////////////////

// INCLUDES ///////////////////////////////////////////////////////////////////////////////////////
#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "gamespy/ghttp/ghttp.h"

#include "Common/AudioAffect.h"
#include "Common/AudioSettings.h"
#include "Common/GameAudio.h"
#include "Common/GameEngine.h"
#include "Common/NmtegVersion.h"
#include "Common/OptionPreferences.h"
#include "Common/GameLOD.h"
#include "Common/Recorder.h"
#include "Common/Registry.h"
#include "Common/version.h"

#include "GameClient/ClientInstance.h"
#include "GameClient/GameClient.h"
#include "GameClient/InGameUI.h"
#include "GameClient/LookAtXlat.h"
#include "GameClient/WindowLayout.h"
#include "GameClient/Gadget.h"
#include "GameClient/GadgetCheckBox.h"
#include "GameClient/GadgetStaticText.h"
#include "GameClient/GadgetTextEntry.h"
#include "GameClient/GadgetComboBox.h"
#include "GameClient/GadgetRadioButton.h"
#include "GameClient/GadgetSlider.h"
#include "GameClient/HeaderTemplate.h"
#include "GameClient/Shell.h"
#include "GameClient/KeyDefs.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/MenuStyle.h"
#include "GameClient/MenuText.h"
#include "GameClient/Mouse.h"
#include "GameClient/GameText.h"
#include "GameClient/Display.h"
#include "GameClient/IMEManager.h"
#include "GameClient/ShellHooks.h"
#include "GameClient/GUICallbacks.h"
#include "GameClient/GlobalLanguage.h"
#include "GameNetwork/FirewallHelper.h"
#include "GameNetwork/AdapterChoice.h"
#include "GameNetwork/IPEnumeration.h"
#include "GameNetwork/GameSpyOverlay.h"
#include "GameNetwork/GameSpy/PeerDefs.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/ScriptEngine.h"
#include "WWDownload/Registry.h"
#include "GameClient/MessageBox.h"
#include "Common/GameLanguage.h"

#include "WW3D2/ww3d.h"
#include "WW3D2/texturefilter.h"

// This is for non-RC builds only!!!
#define VERBOSE_VERSION L"Release"



static NameKeyType		comboBoxOnlineIPID	= NAMEKEY_INVALID;
static GameWindow *		comboBoxOnlineIP		= nullptr;

static NameKeyType		comboBoxLANIPID	= NAMEKEY_INVALID;
static GameWindow *		comboBoxLANIP		= nullptr;
// The position shown when the menu opened. Only a different choice of the player is saved, so that an address
// chosen before stays saved while its adapter is away.
static Int					s_lanIPShownIndex	= -1;

static NameKeyType    comboBoxAntiAliasingID   = NAMEKEY_INVALID;
static GameWindow *   comboBoxAntiAliasing     = nullptr;

static NameKeyType    comboBoxResolutionID      = NAMEKEY_INVALID;
static GameWindow *   comboBoxResolution       = nullptr;

static NameKeyType    comboBoxDetailID      = NAMEKEY_INVALID;
static GameWindow *   comboBoxDetail        = nullptr;

static NameKeyType		checkAlternateMouseID	= NAMEKEY_INVALID;
static GameWindow *		checkAlternateMouse		= nullptr;

static NameKeyType		checkRetaliationID	= NAMEKEY_INVALID;
static GameWindow *		checkRetaliation		= nullptr;

static NameKeyType		checkDoubleClickAttackMoveID	= NAMEKEY_INVALID;
static GameWindow *		checkDoubleClickAttackMove		= nullptr;

static NameKeyType		checkCameraWASDID	= NAMEKEY_INVALID;
static GameWindow *		checkCameraWASD		= nullptr;

static NameKeyType		checkNewLightID	= NAMEKEY_INVALID;
static GameWindow *		checkNewLight		= nullptr;

static GameWindow *		checkVerticalSync	= nullptr;	///< only in the new look, see styleOptions
static GameWindow *		checkShowFps		= nullptr;	///< only in the new look, see styleOptions
static GameWindow *		checkNewPanel		= nullptr;	///< the same, see OptionPreferences::BATTLE_PANEL_EXISTS

static NameKeyType		checkCameraDragID	= NAMEKEY_INVALID;
static GameWindow *		checkCameraDrag		= nullptr;

static GameWindow *		sliderCameraZoomOut	= nullptr;	///< only in the new look
static const Int			CAMERA_ZOOM_OUT_STEP	= 5;				///< percent between two positions of the slider
static Int						s_cameraZoomOutShown	= 0;				///< position when the page was opened or saved

static Int getCameraZoomOutPosition(Real percent)
{
	return REAL_TO_INT(min(percent, (Real)View::UserZoomOutPercentMax) / CAMERA_ZOOM_OUT_STEP + 0.5f);
}

static UnicodeString getCameraZoomOutText(Int position)
{
	UnicodeString text;
	text.format(L"%d %%", position * CAMERA_ZOOM_OUT_STEP);
	return text;
}

static NameKeyType		sliderScrollSpeedID	= NAMEKEY_INVALID;
static GameWindow *		sliderScrollSpeed		= nullptr;

static NameKeyType    checkLanguageFilterID = NAMEKEY_INVALID;
static GameWindow *   checkLanguageFilter   = nullptr;

static NameKeyType		checkUseCameraID		= NAMEKEY_INVALID;
static GameWindow *		checkUseCamera			= nullptr;

static NameKeyType		checkSaveCameraID		= NAMEKEY_INVALID;
static GameWindow *		checkSaveCamera			= nullptr;

static NameKeyType		checkDrawAnchorID		= NAMEKEY_INVALID;
static GameWindow *		checkDrawAnchor			= nullptr;

static NameKeyType		checkMoveAnchorID		= NAMEKEY_INVALID;
static GameWindow *		checkMoveAnchor			= nullptr;

static NameKeyType		buttonFirewallRefreshID	= NAMEKEY_INVALID;
static GameWindow *		buttonFirewallRefresh		= nullptr;
//
//static NameKeyType    checkAudioHardwareID = NAMEKEY_INVALID;
//static GameWindow *   checkAudioHardware   = nullptr;
//
//static NameKeyType    checkAudioSurroundID = NAMEKEY_INVALID;
//static GameWindow *   checkAudioSurround   = nullptr;
////volume controls
//
static NameKeyType    sliderMusicVolumeID = NAMEKEY_INVALID;
static GameWindow *   sliderMusicVolume   = nullptr;

static NameKeyType    sliderSFXVolumeID = NAMEKEY_INVALID;
static GameWindow *   sliderSFXVolume   = nullptr;

static NameKeyType    sliderVoiceVolumeID = NAMEKEY_INVALID;
static GameWindow *   sliderVoiceVolume   = nullptr;

static NameKeyType    sliderGammaID = NAMEKEY_INVALID;
static GameWindow *   sliderGamma = nullptr;

//Advanced Options Screen
static NameKeyType    WinAdvancedDisplayID      = NAMEKEY_INVALID;
static GameWindow *   WinAdvancedDisplay				= nullptr;

static NameKeyType    ButtonAdvancedAcceptID      = NAMEKEY_INVALID;
static GameWindow *   ButtonAdvancedAccept				= nullptr;

static NameKeyType    ButtonAdvancedCancelID      = NAMEKEY_INVALID;
static GameWindow *   ButtonAdvancedCancel				= nullptr;

static NameKeyType    sliderTextureResolutionID = NAMEKEY_INVALID;
static GameWindow *   sliderTextureResolution = nullptr;

static NameKeyType    sliderParticleCapID = NAMEKEY_INVALID;
static GameWindow *   sliderParticleCap = nullptr;

static NameKeyType    check3DShadowsID = NAMEKEY_INVALID;
static GameWindow *   check3DShadows   = nullptr;

static NameKeyType    check2DShadowsID = NAMEKEY_INVALID;
static GameWindow *   check2DShadows   = nullptr;

static NameKeyType    checkCloudShadowsID = NAMEKEY_INVALID;
static GameWindow *   checkCloudShadows   = nullptr;

static NameKeyType    checkGroundLightingID = NAMEKEY_INVALID;
static GameWindow *   checkGroundLighting   = nullptr;

static NameKeyType    checkSmoothWaterID = NAMEKEY_INVALID;
static GameWindow *   checkSmoothWater   = nullptr;

static NameKeyType    checkBuildingOcclusionID = NAMEKEY_INVALID;
static GameWindow *   checkBuildingOcclusion   = nullptr;

static NameKeyType    checkPropsID = NAMEKEY_INVALID;
static GameWindow *   checkProps   = nullptr;

static NameKeyType    checkExtraAnimationsID = NAMEKEY_INVALID;
static GameWindow *   checkExtraAnimations   = nullptr;

static NameKeyType    checkNoDynamicLodID = NAMEKEY_INVALID;
static GameWindow *   checkNoDynamicLod   = nullptr;

static NameKeyType    checkUnlockFpsID = NAMEKEY_INVALID;
static GameWindow *   checkUnlockFps   = nullptr;

static NameKeyType    checkHeatEffectsID = NAMEKEY_INVALID;
static GameWindow *   checkHeatEffects   = nullptr;

/*

static NameKeyType    radioHighID = NAMEKEY_INVALID;
static GameWindow *   radioHigh   = nullptr;
static NameKeyType    radioMediumID = NAMEKEY_INVALID;
static GameWindow *   radioMedium   = nullptr;
static NameKeyType    radioLowID = NAMEKEY_INVALID;
static GameWindow *   radioLow   = nullptr;

*/

DisplaySettings oldDispSettings, newDispSettings;
Bool dispChanged = FALSE;
static Bool dispFailed = FALSE;	// Windows refused the new resolution
extern Int timer;
extern void DoResolutionDialog();
extern void TellResolutionFailed();
static Bool ignoreSelected = FALSE;
WindowLayout *OptionsLayout = nullptr;

static OptionPreferences *pref = nullptr;

/// What the box shows. A box that is not there leaves the setting as it is.
static Bool readCheckBox(GameWindow *box, Bool current)
{
	return box != nullptr ? GadgetCheckBoxIsChecked(box) : current;
}

static void setDefaults()
{
	constexpr const Bool ModifyDisplaySettings = FALSE;

	//-------------------------------------------------------------------------------------------------
	// provider type
//	GadgetCheckBoxSetChecked(checkAudioHardware, FALSE);

	//-------------------------------------------------------------------------------------------------
	// speaker type
//	GadgetCheckBoxSetChecked(checkAudioSurround, FALSE);

	//-------------------------------------------------------------------------------------------------
	// language filter
	GadgetCheckBoxSetChecked( checkLanguageFilter, TRUE );

	if constexpr (ModifyDisplaySettings)
	{
	//-------------------------------------------------------------------------------------------------
	// LOD
	if ((TheGameLogic->isInGame() == FALSE) || (TheGameLogic->isInShellGame() == TRUE))
	{
		GadgetComboBoxSetSelectedPos(comboBoxDetail, (Int)TheGameLODManager->getRecommendedStaticLODLevel());
	}
	}

	//-------------------------------------------------------------------------------------------------
	// Resolution
	// TheSuperHackers @tweak DarBaala 30/12/2026 The default is the size of the monitor and not 800 x 600 any more.
	if ((TheGameLogic->isInGame() == FALSE || TheGameLogic->isInShellGame() == TRUE) && !TheGameSpyInfo) {
		Int numResolutions = TheDisplay->getDisplayModeCount();
		Int defaultResIndex=-1;
		Int desktopXRes,desktopYRes;
		TheDisplay->getDesktopSize(&desktopXRes,&desktopYRes);
		for( Int i = 0; i < numResolutions; ++i )
		{	Int xres,yres,bitDepth;
			TheDisplay->getDisplayModeDescription(i,&xres,&yres,&bitDepth);
			if (xres == desktopXRes && yres == desktopYRes)
			{	defaultResIndex=i;
				break;
			}
		}
		if (defaultResIndex >= 0)	// else the resolution stays as it is
			GadgetComboBoxSetSelectedPos( comboBoxResolution, defaultResIndex );
	}

	//-------------------------------------------------------------------------------------------------
	// Mouse Mode
	GadgetCheckBoxSetChecked(checkAlternateMouse, FALSE);
	GadgetCheckBoxSetChecked(checkRetaliation, TRUE );
	GadgetCheckBoxSetChecked( checkDoubleClickAttackMove, FALSE );
	// The setup program turns this on by default as well.
	if (checkCameraWASD)
		GadgetCheckBoxSetChecked( checkCameraWASD, TRUE );
	if (checkNewLight)
		GadgetCheckBoxSetChecked( checkNewLight, FALSE );
	if (checkCameraDrag)
		GadgetCheckBoxSetChecked( checkCameraDrag, FALSE );
	if (sliderCameraZoomOut)
		GadgetSliderSetPosition( sliderCameraZoomOut, getCameraZoomOutPosition( View::getDefaultUserZoomOutPercent() ) );
	if (checkVerticalSync)
		GadgetCheckBoxSetChecked( checkVerticalSync, FALSE );
	if (checkShowFps)
		GadgetCheckBoxSetChecked( checkShowFps, FALSE );
	if (checkNewPanel)
		GadgetCheckBoxSetChecked( checkNewPanel, TRUE );

	//-------------------------------------------------------------------------------------------------
//	// scroll speed val
	Int scrollPos = (Int)(TheGlobalData->m_keyboardDefaultScrollFactor*100.0f);
	GadgetSliderSetPosition( sliderScrollSpeed, scrollPos );


	Int valMin, valMax;

	//-------------------------------------------------------------------------------------------------
	// slider music volume
	GadgetSliderGetMinMax(sliderMusicVolume,&valMin, &valMax);
	GadgetSliderSetPosition(sliderMusicVolume,REAL_TO_INT(TheAudio->getAudioSettings()->m_defaultMusicVolume * 100.0f));

	//-------------------------------------------------------------------------------------------------
	// slider SFX volume
	GadgetSliderGetMinMax(sliderSFXVolume,&valMin, &valMax);
	Real maxVolume = MAX( TheAudio->getAudioSettings()->m_defaultSoundVolume, TheAudio->getAudioSettings()->m_default3DSoundVolume );
	GadgetSliderSetPosition( sliderSFXVolume, REAL_TO_INT( maxVolume * 100.0f ) );

	//-------------------------------------------------------------------------------------------------
	// slider Voice volume
	GadgetSliderGetMinMax(sliderVoiceVolume,&valMin, &valMax);
	GadgetSliderSetPosition(sliderVoiceVolume, REAL_TO_INT(TheAudio->getAudioSettings()->m_defaultSpeechVolume * 100.0f));

	//-------------------------------------------------------------------------------------------------
 	// slider Gamma
 	GadgetSliderGetMinMax(sliderGamma,&valMin, &valMax);
 	GadgetSliderSetPosition(sliderGamma, ((valMax - valMin) / 2 + valMin));

	if constexpr (ModifyDisplaySettings)
	{
	if ((TheGameLogic->isInGame() == FALSE) || (TheGameLogic->isInShellGame() == TRUE))
	{
		//-------------------------------------------------------------------------------------------------
		// Texture resolution slider
		//
		Int	txtFact=TheGameLODManager->getRecommendedTextureReduction();

		GadgetSliderSetPosition( sliderTextureResolution, 2-txtFact);

		//-------------------------------------------------------------------------------------------------
 		// 3D Shadows checkbox
		//
		GadgetCheckBoxSetChecked( check3DShadows, TheGlobalData->m_useShadowVolumes);

		//-------------------------------------------------------------------------------------------------
 		// 2D Shadows checkbox
		//
		GadgetCheckBoxSetChecked( check2DShadows, TheGlobalData->m_useShadowDecals);

		//-------------------------------------------------------------------------------------------------
 		// Cloud Shadows checkbox
		//
		GadgetCheckBoxSetChecked( checkCloudShadows, TheGlobalData->m_useCloudMap);

		//-------------------------------------------------------------------------------------------------
 		// Ground Lighting (lightmap) checkbox
		//
		GadgetCheckBoxSetChecked( checkGroundLighting, TheGlobalData->m_useLightMap);

		//-------------------------------------------------------------------------------------------------
 		// Smooth Water Border checkbox
		//
		GadgetCheckBoxSetChecked( checkSmoothWater, TheGlobalData->m_showSoftWaterEdge);

		//-------------------------------------------------------------------------------------------------
 		// Extra Animations (tree sway and buildups) checkbox
		//
		GadgetCheckBoxSetChecked( checkExtraAnimations, !TheGlobalData->m_useDrawModuleLOD);

		//-------------------------------------------------------------------------------------------------
 		// DisableDynamicLOD
		//
		GadgetCheckBoxSetChecked( checkNoDynamicLod, !TheGlobalData->m_enableDynamicLOD);

		//-------------------------------------------------------------------------------------------------
 		// Disable FPS Limit
		//
		GadgetCheckBoxSetChecked( checkUnlockFps, !TheGlobalData->m_useFpsLimit);

		//-------------------------------------------------------------------------------------------------
 		// Heat Effects
		//
		GadgetCheckBoxSetChecked( checkHeatEffects, TheGlobalData->m_useHeatEffects);

		//-------------------------------------------------------------------------------------------------
 		// Building Occlusion checkbox
		//
		GadgetCheckBoxSetChecked( checkBuildingOcclusion, TheGlobalData->m_enableBehindBuildingMarkers);

		//-------------------------------------------------------------------------------------------------
 		// Particle Cap slider
		//
		GadgetSliderSetPosition( sliderParticleCap, TheGlobalData->m_maxParticleCount);

		//-------------------------------------------------------------------------------------------------
 		// Trees and Shrubs
		//
		GadgetCheckBoxSetChecked( checkProps, TheGlobalData->m_useTrees);
	}
	}
}

// TheSuperHackers @refactor DarBaala 30/12/2026 Shows a resolution and builds all screens for it. FALSE: Windows refused it, the
// one before is still there and nothing was built. It stores nothing in the options, that is up to the caller.
Bool SwitchResolution(const DisplaySettings &settings)
{
	if (!TheDisplay->setDisplayMode(settings.xRes, settings.yRes, settings.bitDepth, settings.windowed))
		return FALSE;

	TheWritableGlobalData->m_xResolution = settings.xRes;
	TheWritableGlobalData->m_yResolution = settings.yRes;

	TheHeaderTemplateManager->onResolutionChanged();
	TheMouse->onResolutionChanged();

	// TheSuperHackers @bugfix DarBaala 29/12/2026 The control bar comes first, so that the menus lie above it. The control
	// bar of a mod can have a visible window over the whole screen, and that one took all input of the main menu.
	TheInGameUI->recreateControlBar();
	TheInGameUI->refreshCustomUiResources();

	TheShell->recreateWindowLayouts();
	return TRUE;
}

// TheSuperHackers @feature DarBaala 31/12/2026 The language of the texts and the one of the voices, see GameLanguage. Both lists
// show what is in the game folder.
static GameWindow *comboBoxTextLanguage = nullptr;
static GameWindow *comboBoxVoiceLanguage = nullptr;
static std::vector<GameLanguage::TextLanguage> s_textLanguages;
static Int s_textLanguageShown = -1;
static Bool s_textLanguageChanged = FALSE;	///< the player is asked after the settings are closed

static void saveLanguages()
{
	Int index = -1;
	if (comboBoxTextLanguage != nullptr && comboBoxTextLanguage->winGetEnabled())
	{
		GadgetComboBoxGetSelectedPos(comboBoxTextLanguage, &index);
		if (index >= 0 && index < (Int)s_textLanguages.size() && index != s_textLanguageShown)
		{
			(*pref)["TextLanguage"] = s_textLanguages[index].russian ? "Russian" : "English";
			s_textLanguageChanged = TRUE;
		}
	}
	index = -1;
	if (comboBoxVoiceLanguage != nullptr)
		GadgetComboBoxGetSelectedPos(comboBoxVoiceLanguage, &index);
	if (index >= 0 && index < (Int)GameLanguage::getVoiceSets().size() && index != GameLanguage::getVoiceIndex())
	{
		(*pref)["VoiceLanguage"] = GameLanguage::getVoiceSets()[index].id;
		GameLanguage::setVoiceIndex(index);
	}
}

static void saveOptions()
{
	Int index;
	Int val;
	saveLanguages();
	//-------------------------------------------------------------------------------------------------
//	// provider type
//	Bool isChecked = GadgetCheckBoxIsChecked(checkAudioHardware);
//	TheAudio->setHardwareAccelerated(isChecked);
//	(*pref)["3DAudioProvider"] = TheAudio->getProviderName(TheAudio->getSelectedProvider());
//
	//-------------------------------------------------------------------------------------------------
//	// speaker type
	//	isChecked = GadgetCheckBoxIsChecked(checkAudioSurround);
	//	TheAudio->setSpeakerSurround(isChecked);
	//	(*pref)["SpeakerType"] = TheAudio->translateUnsignedIntToSpeakerType(TheAudio->getSpeakerType());
	//
	//-------------------------------------------------------------------------------------------------
	// language filter
	if( readCheckBox( checkLanguageFilter, TheGlobalData->m_languageFilterPref ) )
	{
			//GadgetCheckBoxSetChecked( checkLanguageFilter, true);
			TheWritableGlobalData->m_languageFilterPref = true;
			(*pref)["LanguageFilter"] = "true";
	}
	else
	{
			//GadgetCheckBoxSetChecked( checkLanguageFilter, false);
			TheWritableGlobalData->m_languageFilterPref = false;
			(*pref)["LanguageFilter"] = "false";
	}


	//-------------------------------------------------------------------------------------------------
	// Custom game detail settings.
	index = -1;
	GadgetComboBoxGetSelectedPos( comboBoxDetail, &index );
	if (index == STATIC_GAME_LOD_CUSTOM)
	{
 		//-------------------------------------------------------------------------------------------------
 		// Texture resolution slider
		if (sliderTextureResolution)
		{
		 		val = 2 - GadgetSliderGetPosition(sliderTextureResolution);

				AsciiString prefString;
				prefString.format("%d",val);
				(*pref)["TextureReduction"] = prefString;

				TheWritableGlobalData->m_textureReductionFactor = val;
				TheGameClient->setTextureLOD(val);
		}

		TheWritableGlobalData->m_useShadowVolumes = readCheckBox( check3DShadows, TheGlobalData->m_useShadowVolumes );
		(*pref)["UseShadowVolumes"] = TheWritableGlobalData->m_useShadowVolumes ? "yes" : "no";

		TheWritableGlobalData->m_useShadowDecals = readCheckBox( check2DShadows, TheGlobalData->m_useShadowDecals );
		(*pref)["UseShadowDecals"] = TheWritableGlobalData->m_useShadowDecals ? "yes" : "no";

		TheWritableGlobalData->m_useCloudMap = readCheckBox( checkCloudShadows, TheGlobalData->m_useCloudMap );
		(*pref)["UseCloudMap"] = TheGlobalData->m_useCloudMap ? "yes" : "no";

		TheWritableGlobalData->m_useLightMap = readCheckBox( checkGroundLighting, TheGlobalData->m_useLightMap );
		(*pref)["UseLightMap"] = TheGlobalData->m_useLightMap ? "yes" : "no";

		TheWritableGlobalData->m_showSoftWaterEdge = readCheckBox( checkSmoothWater, TheGlobalData->m_showSoftWaterEdge );
		(*pref)["ShowSoftWaterEdge"] = TheGlobalData->m_showSoftWaterEdge ? "yes" : "no";

		TheWritableGlobalData->m_useDrawModuleLOD = !readCheckBox( checkExtraAnimations, !TheGlobalData->m_useDrawModuleLOD );
		TheWritableGlobalData->m_useTreeSway = !TheWritableGlobalData->m_useDrawModuleLOD;	//borrow same setting.
		(*pref)["ExtraAnimations"] = TheGlobalData->m_useDrawModuleLOD ? "no" : "yes";

		TheWritableGlobalData->m_enableDynamicLOD = !readCheckBox( checkNoDynamicLod, !TheGlobalData->m_enableDynamicLOD );
		(*pref)["DynamicLOD"] = TheGlobalData->m_enableDynamicLOD ? "yes" : "no";

		TheWritableGlobalData->m_useHeatEffects = readCheckBox( checkHeatEffects, TheGlobalData->m_useHeatEffects );
		(*pref)["HeatEffects"] = TheGlobalData->m_useHeatEffects ? "yes" : "no";

		// Never write this out
		//TheWritableGlobalData->m_useFpsLimit = !GadgetCheckBoxIsChecked( checkUnlockFps );
		//(*pref)["FPSLimit"] = TheGlobalData->m_useFpsLimit ? "yes" : "no";

		TheWritableGlobalData->m_enableBehindBuildingMarkers = readCheckBox( checkBuildingOcclusion, TheGlobalData->m_enableBehindBuildingMarkers );
		(*pref)["BuildingOcclusion"] = TheWritableGlobalData->m_enableBehindBuildingMarkers ? "yes" : "no";

		TheWritableGlobalData->m_useTrees = readCheckBox( checkProps, TheGlobalData->m_useTrees );
		(*pref)["ShowTrees"] = TheWritableGlobalData->m_useTrees ? "yes" : "no";

 		//-------------------------------------------------------------------------------------------------
		// Particle Cap slider
		if (sliderParticleCap)
		{
				AsciiString prefString;

		 		val = GadgetSliderGetPosition(sliderParticleCap);

				prefString.format("%d",val);
				(*pref)["MaxParticleCount"] = prefString;

				TheWritableGlobalData->m_maxParticleCount = val;
		}
	}

	//-------------------------------------------------------------------------------------------------
	// LOD
	if (comboBoxDetail && comboBoxDetail->winGetEnabled())
	{
		GadgetComboBoxGetSelectedPos( comboBoxDetail, &index );
		const Bool levelChanged = TheGameLODManager->setStaticLODLevel((StaticGameLODLevel)index);

		if (levelChanged)
			(*pref)["StaticGameLOD"] = TheGameLODManager->getStaticGameLODLevelName(TheGameLODManager->getStaticLODLevel());
	}

	//-------------------------------------------------------------------------------------------------
	// IP address
	if (comboBoxLANIP && comboBoxLANIP->winGetEnabled())
	{
		UnsignedInt ip;
		GadgetComboBoxGetSelectedPos(comboBoxLANIP, &index);
		if (index>=0 && index != s_lanIPShownIndex && TheGlobalData)
		{
			ip = (UnsignedInt)(uintptr_t)GadgetComboBoxGetItemData(comboBoxLANIP, index);
			TheWritableGlobalData->m_defaultIP = ip;
			pref->setLANIPAddress(ip);
		}
	}

	if (comboBoxOnlineIP && comboBoxOnlineIP->winGetEnabled())
	{
		UnsignedInt ip;
		GadgetComboBoxGetSelectedPos(comboBoxOnlineIP, &index);
		if (index>=0)
		{
			ip = (UnsignedInt)(uintptr_t)GadgetComboBoxGetItemData(comboBoxOnlineIP, index);
			pref->setOnlineIPAddress(ip);
		}
	}

	//-------------------------------------------------------------------------------------------------
	// Firewall Port Override
	GameWindow *textEntryFirewallPortOverride = TheWindowManager->winGetWindowFromId(nullptr, NAMEKEY("OptionsMenu.wnd:TextEntryFirewallPortOverride"));
	if (textEntryFirewallPortOverride && textEntryFirewallPortOverride->winGetEnabled())
	{
		UnicodeString uStr = GadgetTextEntryGetText(textEntryFirewallPortOverride);
		AsciiString aStr;
		aStr.translate(uStr);
		Int portOverride = atoi(aStr.str());
		if (portOverride < 0 || portOverride > 65535)
			portOverride = 0;
		if (TheGlobalData->m_firewallPortOverride != portOverride)
		{	TheWritableGlobalData->m_firewallPortOverride = portOverride;
		    aStr.format("%d", portOverride);
			(*pref)["FirewallPortOverride"] = aStr;
		}
	}

	//-------------------------------------------------------------------------------------------------
	// antialiasing
  index = -1;
  GadgetComboBoxGetSelectedPos(comboBoxAntiAliasing, &index);
  if( index >= 0 )
  {
		Int mode = WW3D::MULTISAMPLE_MODE_NONE;

		// TheSuperHackers @info We are converting comboBox entry position to MultiSampleModeEnum values
		index = clamp((int)OptionPreferences::AntiAliasingMode_OFF, index, (int)OptionPreferences::AntiAliasingMode_MSAA_8X);
		mode = (index > 0) ? 1 << index : 0;

		TheWritableGlobalData->m_antiAliasLevel = mode;
    AsciiString prefString;
		prefString.format("%d", mode);
		(*pref)["AntiAliasing"] = prefString;
  }

	//-------------------------------------------------------------------------------------------------
	// texture filter mode
	val = pref->getTextureFilterMode();
	if (val >= 0)
	{
		val = clamp((int)TextureFilterClass::TEXTURE_FILTER_NONE, val, (int)TextureFilterClass::TEXTURE_FILTER_ANISOTROPIC);

		TheWritableGlobalData->m_textureFilteringMode = val;
		AsciiString prefString;
		prefString = TextureFilterClass::TextureFilterModeString[val];
		(*pref)["TextureFilter"] = prefString;
	}

	//-------------------------------------------------------------------------------------------------
	// anisotropy level
	val = pref->getTextureAnisotropyLevel();
	if (val >= 0)
	{
		val = clamp((int)TextureFilterClass::TEXTURE_FILTER_ANISOTROPIC_2X, val, (int)TextureFilterClass::TEXTURE_FILTER_ANISOTROPIC_16X);

		TheWritableGlobalData->m_textureAnisotropyLevel = val;
		AsciiString prefString;
		prefString.format("%d", val);
		(*pref)["AnisotropyLevel"] = prefString;
	}

	//-------------------------------------------------------------------------------------------------
	// mouse mode
	TheWritableGlobalData->m_useAlternateMouse = readCheckBox( checkAlternateMouse, TheGlobalData->m_useAlternateMouse );
	(*pref)["UseAlternateMouse"] = TheWritableGlobalData->m_useAlternateMouse ? "yes" : "no";

	// TheSuperHackers @todo Add check box ?
	{
		Bool useRightMouseScrollWithAlternateMouse = pref->getRightMouseScrollWithAlternateMouseEnabled();
		(*pref)["UseRightMouseScrollWithAlternateMouse"] = useRightMouseScrollWithAlternateMouse ? "yes" : "no";
		TheWritableGlobalData->m_useRightMouseScrollWithAlternateMouse = useRightMouseScrollWithAlternateMouse;
	}

	TheWritableGlobalData->m_clientRetaliationModeEnabled = readCheckBox( checkRetaliation, TheGlobalData->m_clientRetaliationModeEnabled );
	(*pref)["Retaliation"] = TheWritableGlobalData->m_clientRetaliationModeEnabled? "yes" : "no";

	TheWritableGlobalData->m_doubleClickAttackMove = readCheckBox( checkDoubleClickAttackMove, TheGlobalData->m_doubleClickAttackMove );
	(*pref)["UseDoubleClickAttackMove"] = TheWritableGlobalData->m_doubleClickAttackMove ? "yes" : "no";

	if (checkCameraWASD)
	{
		TheWritableGlobalData->m_cameraWASD = GadgetCheckBoxIsChecked( checkCameraWASD );
		(*pref)["CameraWASD"] = TheWritableGlobalData->m_cameraWASD ? "yes" : "no";
	}

	if (checkNewLight)
	{
		TheWritableGlobalData->m_newLight = GadgetCheckBoxIsChecked( checkNewLight );
		(*pref)["SceneLight"] = TheWritableGlobalData->m_newLight ? "yes" : "no";
	}

	if (checkVerticalSync)
	{
		// FramePacer looks at it for every picture, so it works at once
		TheWritableGlobalData->m_verticalSync = GadgetCheckBoxIsChecked( checkVerticalSync );
		(*pref)["VerticalSync"] = TheWritableGlobalData->m_verticalSync ? "yes" : "no";
	}

	if (checkShowFps)
	{
		TheWritableGlobalData->m_showFps = GadgetCheckBoxIsChecked( checkShowFps );
		(*pref)["ShowFps"] = TheWritableGlobalData->m_showFps ? "yes" : "no";
	}

	if (checkNewPanel)
	{
		TheWritableGlobalData->m_newBattlePanel = GadgetCheckBoxIsChecked( checkNewPanel );
		(*pref)["NewBattlePanel"] = TheWritableGlobalData->m_newBattlePanel ? "yes" : "no";
	}

	if (checkCameraDrag)
	{
		TheWritableGlobalData->m_cameraDrag = GadgetCheckBoxIsChecked( checkCameraDrag );
		(*pref)["CameraDrag"] = TheWritableGlobalData->m_cameraDrag ? "yes" : "no";
	}

	//-------------------------------------------------------------------------------------------------
	// Limit of the zoom. The default has no key, so that it stays the one of each game (Zero Hour and Contra share this file).
	if (sliderCameraZoomOut)
	{
		const Int position = GadgetSliderGetPosition( sliderCameraZoomOut );
		if (position != s_cameraZoomOutShown)
		{
			// A MaxCameraHeight written by hand would go on as the start height and leave nothing to choose.
			if (pref->erase( "MaxCameraHeight" ) != 0 && TheGlobalData->m_maxCameraHeight != TheGlobalData->m_iniMaxCameraHeight)
			{
				if (TheGameLogic->isInGame())
					TheTacticalView->scaleMaxHeightAboveGround( TheGlobalData->m_iniMaxCameraHeight / TheGlobalData->m_maxCameraHeight );
				TheWritableGlobalData->m_maxCameraHeight = TheGlobalData->m_iniMaxCameraHeight;
			}
			const Bool isDefault = position == getCameraZoomOutPosition( View::getDefaultUserZoomOutPercent() );
			TheWritableGlobalData->m_cameraZoomOutPercent = isDefault ? 0 : position * CAMERA_ZOOM_OUT_STEP;
			if (isDefault)
				pref->erase( "CameraZoomOut" );
			else
			{
				AsciiString prefString;
				prefString.format( "%d", TheGlobalData->m_cameraZoomOutPercent );
				(*pref)["CameraZoomOut"] = prefString;
			}
			s_cameraZoomOutShown = position;
			if (TheGameLogic->isInGame() && TheTacticalView->getHeightAboveGround() > TheTacticalView->getUserMaxHeightAboveGround())
				TheTacticalView->userZoom( 0.0f );
		}
	}

	// TheSuperHackers @todo Add combo box ?
	{
		CursorCaptureMode mode = pref->getCursorCaptureMode();
		(*pref)["CursorCaptureEnabledInWindowedGame"] = (mode & CursorCaptureMode_EnabledInWindowedGame) ? "yes" : "no";
		(*pref)["CursorCaptureEnabledInWindowedMenu"] = (mode & CursorCaptureMode_EnabledInWindowedMenu) ? "yes" : "no";
		(*pref)["CursorCaptureEnabledInFullscreenGame"] = (mode & CursorCaptureMode_EnabledInFullscreenGame) ? "yes" : "no";
		(*pref)["CursorCaptureEnabledInFullscreenMenu"] = (mode & CursorCaptureMode_EnabledInFullscreenMenu) ? "yes" : "no";
		TheMouse->setCursorCaptureMode(mode);
	}

	// TheSuperHackers @todo Add combo box ?
	{
		ScreenEdgeScrollMode mode = pref->getScreenEdgeScrollMode();
		(*pref)["ScreenEdgeScrollEnabledInWindowedApp"] = (mode & ScreenEdgeScrollMode_EnabledInWindowedApp) ? "yes" : "no";
		(*pref)["ScreenEdgeScrollEnabledInFullscreenApp"] = (mode & ScreenEdgeScrollMode_EnabledInFullscreenApp) ? "yes" : "no";
		TheLookAtTranslator->setScreenEdgeScrollMode(mode);
	}

	// TheSuperHackers @todo Add checkbox ?
	{
		Bool enabled = pref->getPlayerObserverEnabled();
		(*pref)["PlayerObserverEnabled"] = enabled ? "yes" : "no";
		TheWritableGlobalData->m_enablePlayerObserver = enabled;
	}

	// TheSuperHackers @todo Add checkbox ?
	{
		Bool enabled = pref->getArchiveReplaysEnabled();
		(*pref)["ArchiveReplays"] = enabled ? "yes" : "no";
		TheRecorder->setArchiveEnabled(enabled);
	}

	//-------------------------------------------------------------------------------------------------
	// scroll speed val
	val = GadgetSliderGetPosition(sliderScrollSpeed);
	if(val > 0)
	{
		TheWritableGlobalData->m_keyboardScrollFactor = val/100.0f;
		DEBUG_LOG(("Scroll Speed val %d, keyboard scroll factor %f", val, TheGlobalData->m_keyboardScrollFactor));
		AsciiString prefString;
		prefString.format("%d", val);
		(*pref)["ScrollFactor"] = prefString;
	}

	//-------------------------------------------------------------------------------------------------
	// draw scroll anchor
	{
		if( TheInGameUI->getDrawRMBScrollAnchor() )
				(*pref)["DrawScrollAnchor"] = "yes";
		else
				(*pref)["DrawScrollAnchor"] = "no";
	}

	//-------------------------------------------------------------------------------------------------
	// move scroll anchor
	{
		if( TheInGameUI->getMoveRMBScrollAnchor() )
				(*pref)["MoveScrollAnchor"] = "yes";
		else
				(*pref)["MoveScrollAnchor"] = "no";
	}

	//-------------------------------------------------------------------------------------------------
	// slider music volume
	val = GadgetSliderGetPosition(sliderMusicVolume);
	if(val != -1)
	{
    AsciiString prefString;
    prefString.format("%d", val);
    (*pref)["MusicVolume"] = prefString;
    TheAudio->setVolume(val / 100.0f, (AudioAffect) (AudioAffect_Music | AudioAffect_SystemSetting));
	}

	//-------------------------------------------------------------------------------------------------
	// slider SFX volume
	val = GadgetSliderGetPosition(sliderSFXVolume);
	if(val != -1)
	{
		//Both 2D and 3D sound effects are sharing the same slider. However, there is a
		//relative slider that gets applied to one of these values to lower that sound volume.
		Real sound2DVolume = val / 100.0f;
		Real sound3DVolume = val / 100.0f;
		Real relative2DVolume = TheAudio->getAudioSettings()->m_relative2DVolume;
		relative2DVolume = MIN( 1.0f, MAX( -1.0, relative2DVolume ) );
		if( relative2DVolume < 0.0f )
		{
			//Lower the 2D volume
			sound2DVolume *= 1.0f + relative2DVolume;
		}
		else
		{
			//Lower the 3D volume
			sound3DVolume *= 1.0f - relative2DVolume;
		}

		//Apply the sound volumes in the audio system now.
    TheAudio->setVolume( sound2DVolume, (AudioAffect) (AudioAffect_Sound | AudioAffect_SystemSetting) );
		TheAudio->setVolume( sound3DVolume, (AudioAffect) (AudioAffect_Sound3D | AudioAffect_SystemSetting) );

		//Save the settings in the options.ini.
    AsciiString prefString;
    prefString.format("%d", REAL_TO_INT( sound2DVolume * 100.0f ) );
    (*pref)["SFXVolume"] = prefString;
    prefString.format("%d", REAL_TO_INT( sound3DVolume * 100.0f ) );
		(*pref)["SFX3DVolume"] = prefString;
	}

	//-------------------------------------------------------------------------------------------------
	// slider Voice volume
	val = GadgetSliderGetPosition(sliderVoiceVolume);
	if(val != -1)
	{
    AsciiString prefString;
    prefString.format("%d", val);
    (*pref)["VoiceVolume"] = prefString;
    TheAudio->setVolume(val / 100.0f, (AudioAffect) (AudioAffect_Speech | AudioAffect_SystemSetting));
	}

	//-------------------------------------------------------------------------------------------------
	// Money tick volume
	// TheSuperHackers @todo Add options slider ?
	{
		val = pref->getMoneyTransactionVolume();
		AsciiString prefString;
		prefString.format("%d", val);
		(*pref)["MoneyTransactionVolume"] = prefString;
		TheAudio->friend_getAudioSettings()->m_preferredMoneyTransactionVolume = val / 100.0f;
	}

 	//-------------------------------------------------------------------------------------------------
 	// slider Gamma
 	val = GadgetSliderGetPosition(sliderGamma);
 	if(val != -1)
 	{
		Real gammaval=1.0f;
		//generate a value between 0.6 and 2.0.
		if (val < 50)
		{
			//darker gamma
			if (val <= 0)
				gammaval = 0.6f;
			else
				gammaval=1.0f-(0.4f) * (Real)(50-val)/50.0f;
		}
		else
		if (val > 50)
			gammaval=1.0f+(1.0f) * (Real)(val-50)/50.0f;

 		AsciiString prefString;
 		prefString.format("%d", val);
 		(*pref)["Gamma"] = prefString;

		if (TheGlobalData->m_displayGamma != gammaval)
		{	TheWritableGlobalData->m_displayGamma = gammaval;
			TheDisplay->setGamma(TheGlobalData->m_displayGamma,0.0f, 1.0f, FALSE);
		}
 	}

	//-------------------------------------------------------------------------------------------------
	// Set Network Latency Font Size
	val = pref->getNetworkLatencyFontSize();
	if (val >= 0)
	{
		AsciiString prefString;
		prefString.format("%d", val);
		(*pref)["NetworkLatencyFontSize"] = prefString;
		TheInGameUI->refreshNetworkLatencyResources();
	}

	//-------------------------------------------------------------------------------------------------
	// Set Render FPS Font Size
	val = pref->getRenderFpsFontSize();
	if (val >= 0)
	{
		AsciiString prefString;
		prefString.format("%d", val);
		(*pref)["RenderFpsFontSize"] = prefString;
		TheInGameUI->refreshRenderFpsResources();
	}

	//-------------------------------------------------------------------------------------------------
	// Set System Time Font Size
	val = pref->getSystemTimeFontSize(); // TheSuperHackers @todo replace with options input when applicable
	if (val >= 0)
	{
		AsciiString prefString;
		prefString.format("%d", val);
		(*pref)["SystemTimeFontSize"] = prefString;
	}

	//-------------------------------------------------------------------------------------------------
	// Set Game Time Font Size
	val = pref->getGameTimeFontSize(); // TheSuperHackers @todo replace with options input when applicable
	if (val >= 0)
	{
		AsciiString prefString;
		prefString.format("%d", val);
		(*pref)["GameTimeFontSize"] = prefString;
		TheInGameUI->refreshGameTimeResources();
	}

	//-------------------------------------------------------------------------------------------------
	// Set Player Info List Font Size
	val = pref->getPlayerInfoListFontSize();
	if (val >= 0)
	{
		AsciiString prefString;
		prefString.format("%d", val);
		(*pref)["PlayerInfoListFontSize"] = prefString;
		TheInGameUI->refreshPlayerInfoListResources();
	}

	//-------------------------------------------------------------------------------------------------
	// Set User Font Scaling Percentage
	val = pref->getResolutionFontAdjustment() * 100.0f; // TheSuperHackers @todo replace with options input when applicable
	if (val >= 0 || val == -100)
	{
		AsciiString prefString;
		prefString.format("%d", REAL_TO_INT( val ) );
		(*pref)["ResolutionFontAdjustment"] = prefString;
		TheGlobalLanguageData->m_userResolutionFontSizeAdjustment = (Real)val / 100.0f;
	}

	//-------------------------------------------------------------------------------------------------
	// Set Money Per Minute
	{
		Bool show = pref->getShowMoneyPerMinute();
		AsciiString prefString;
		prefString = show ? "yes" : "no";
		(*pref)["ShowMoneyPerMinute"] = prefString;
		TheWritableGlobalData->m_showMoneyPerMinute = show;
	}

	//-------------------------------------------------------------------------------------------------
	// Set Game Window Transition Speed Multiplier
	{
		Real speed = pref->getGameWindowTransitionSpeedMultiplier();
		AsciiString prefString;
		prefString.format("%g", speed);
		(*pref)["GameWindowTransitionSpeedMultiplier"] = prefString;
		TheWritableGlobalData->m_gameWindowTransitionSpeedMultiplier = speed;
	}

	//-------------------------------------------------------------------------------------------------
	// Set JPEG screenshot quality
	{
		Int quality = pref->getJpegQuality();
		AsciiString prefString;
		prefString.format("%d", quality);
		(*pref)["JpegQuality"] = prefString;
		TheWritableGlobalData->m_jpegQuality = quality;
	}

	//-------------------------------------------------------------------------------------------------
	// Resolution
	//
	// TheSuperHackers @bugfix xezon 12/06/2025 Now performs the resolution change at the very end of
	// processing all the options. This is necessary, because recreating the Shell will destroy the
	// Options Menu and therefore prevent any further ui gadget interactions afterwards.

	index = -1;
	GadgetComboBoxGetSelectedPos( comboBoxResolution, &index );
	Int xres, yres, bitDepth;

	oldDispSettings.xRes = TheDisplay->getWidth();
	oldDispSettings.yRes = TheDisplay->getHeight();
	oldDispSettings.bitDepth = TheDisplay->getBitDepth();
	oldDispSettings.windowed = TheDisplay->getWindowed();

	if (comboBoxResolution && comboBoxResolution->winGetEnabled() && index < TheDisplay->getDisplayModeCount() && index >= 0)
	{
		TheDisplay->getDisplayModeDescription(index,&xres,&yres,&bitDepth);
		if (TheGlobalData->m_xResolution != xres || TheGlobalData->m_yResolution != yres)
		{
			//Save new settings for a dialog box confirmation after options are accepted
			newDispSettings.xRes = xres;
			newDispSettings.yRes = yres;
			newDispSettings.bitDepth = bitDepth;
			newDispSettings.windowed = TheDisplay->getWindowed();

			if (SwitchResolution(newDispSettings))
			{
				// Stored only after the answer of the player, see AcceptResolution. The other options are stored now.
				dispChanged = TRUE;
			}
			else
			{
				// The options keep the resolution that they had.
				newDispSettings = oldDispSettings;
				dispFailed = TRUE;
			}
		}
	}

	// MUST NEVER ADD ANOTHER OPTION HERE AT THE END !
}

extern void SetQuitMenuBehindSettings(Bool behind);

static void DestroyOptionsLayout() {

	SignalUIInteraction(SHELL_SCRIPT_HOOK_OPTIONS_CLOSED);

	SetQuitMenuBehindSettings(FALSE);
	TheShell->destroyOptionsLayout();
	OptionsLayout = nullptr;
}

static void hideAdvancedOptions(Bool hide)
{
	if (WinAdvancedDisplay)
		WinAdvancedDisplay->winHide(hide);
}

static void showAdvancedOptions()
{
	hideAdvancedOptions(FALSE);
}

static void acceptAdvancedOptions()
{
	hideAdvancedOptions(TRUE);
}

static void cancelAdvancedOptions()
{
	//restore the detail selection back to initial state
	GadgetComboBoxSetSelectedPos(comboBoxDetail, (Int)TheGameLODManager->getStaticLODLevel());

	hideAdvancedOptions(TRUE);
}

// TheSuperHackers @tweak Now prints additional version information in the version label.
static void initLabelVersion()
{
	NameKeyType versionID = TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:LabelVersion" );
	GameWindow *labelVersion = TheWindowManager->winGetWindowFromId( nullptr, versionID );

	if (labelVersion)
	{
		if (TheVersion && TheGlobalData)
		{
			UnicodeString text = TheVersion->getUnicodeProductVersionHashString();
			GadgetStaticTextSetText( labelVersion, text );
		}
		else
		{
			labelVersion->winHide( TRUE );
		}
	}
}

// The Russian texts replace the English ones under the same language name, so look at the texts themselves.
static Bool isGameTextRussian()
{
	const UnicodeString text = TheGameText->fetch("GUI:Accept");
	for (Int i = 0; i < text.getLength(); ++i)
	{
		const WideChar c = text.getCharAt(i);
		if (c >= 0x0400 && c <= 0x04FF)
			return TRUE;
	}
	return FALSE;
}

// TheSuperHackers @feature Check box for the camera on W, A, S and D. It is made here and not in OptionsMenu.wnd, so
// that no game archive needs to change. It takes the look of its neighbors and the free place right of "Retaliation",
// below "Double Click Attack Move".
static void initCheckCameraWASD()
{
	checkCameraWASDID = TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:CheckCameraWASD" );
	checkCameraWASD   = TheWindowManager->winGetWindowFromId( nullptr, checkCameraWASDID );
	if (checkCameraWASD || !checkRetaliation || !checkDoubleClickAttackMove)
		return;

	GameWindow *parent = checkDoubleClickAttackMove->winGetParent();
	if (checkRetaliation->winGetParent() != parent)
		return;

	Int x, y, width, height, unused;
	checkDoubleClickAttackMove->winGetPosition( &x, &unused );
	checkRetaliation->winGetPosition( &unused, &y );
	checkDoubleClickAttackMove->winGetSize( &width, &height );

	checkCameraWASD = TheWindowManager->gogoGadgetCheckbox( parent, checkDoubleClickAttackMove->winGetStatus(),
		x, y, width, height, checkDoubleClickAttackMove->winGetInstanceData(), checkDoubleClickAttackMove->winGetFont(), FALSE );
	if (!checkCameraWASD)
		return;

	// The instance data is a copy of the neighbor, so give the new box its own name, state and texts.
	WinInstanceData *instData = checkCameraWASD->winGetInstanceData();
	instData->m_id = checkCameraWASDID;
	instData->m_state = 0;
	instData->m_decoratedNameString = "OptionsMenu.wnd:CheckCameraWASD";
	instData->m_textLabelString.clear();
	instData->m_tooltipString.clear();

	const Bool russian = isGameTextRussian();
	GadgetCheckBoxSetText( checkCameraWASD, UnicodeString( russian
		? L"\x041A\x0430\x043C\x0435\x0440\x0430 \x043D\x0430 WASD"
		: L"Camera on WASD" ) );
	checkCameraWASD->winSetTooltip( UnicodeString( russian
		? L"\x0414\x0432\x0438\x0433\x0430\x0442\x044C \x043A\x0430\x043C\x0435\x0440\x0443 \x043A\x043B\x0430\x0432\x0438\x0448\x0430\x043C\x0438 W, A, S, D. \x041F\x0440\x0438\x043A\x0430\x0437\x044B \x043D\x0430 \x044D\x0442\x0438\x0445 \x0431\x0443\x043A\x0432\x0430\x0445 - \x0441 Alt, \x043D\x0430\x043F\x0440\x0438\x043C\x0435\x0440 \x00AB\x0441\x0442\x043E\x043F\x00BB - Alt+S."
		: L"Move the camera with W, A, S and D. Orders on these letters need Alt, for example stop is Alt+S." ) );
}

// TheSuperHackers @feature Check box for the new light, made here for the same reason as the one above. It takes the free
// right half of the line with the word "Brightness".
static void initCheckNewLight()
{
	checkNewLightID = TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:CheckNewLight" );
	checkNewLight   = TheWindowManager->winGetWindowFromId( nullptr, checkNewLightID );
	GameWindow *label = TheWindowManager->winGetWindowFromId( nullptr, TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:GammaLabel" ) );
	if (checkNewLight || !label || !checkDoubleClickAttackMove || !label->winGetParent())
		return;

	Int x, y, width, height, parentWidth, unused;
	label->winGetPosition( &x, &y );
	label->winGetSize( &width, &height );
	label->winGetParent()->winGetSize( &parentWidth, &unused );
	const Int labelWidth = width / 2;
	const Int boxX = x + labelWidth;

	checkNewLight = TheWindowManager->gogoGadgetCheckbox( label->winGetParent(), checkDoubleClickAttackMove->winGetStatus(),
		boxX, y, parentWidth - boxX, height, checkDoubleClickAttackMove->winGetInstanceData(), checkDoubleClickAttackMove->winGetFont(), FALSE );
	if (!checkNewLight)
		return;

	// The word would otherwise lie over the box and take its clicks.
	label->winSetSize( labelWidth, height );

	WinInstanceData *instData = checkNewLight->winGetInstanceData();
	instData->m_id = checkNewLightID;
	instData->m_state = 0;
	instData->m_decoratedNameString = "OptionsMenu.wnd:CheckNewLight";
	instData->m_textLabelString.clear();
	instData->m_tooltipString.clear();

	const Bool russian = isGameTextRussian();
	GadgetCheckBoxSetText( checkNewLight, UnicodeString( russian
		? L"\x041D\x043E\x0432\x044B\x0439 \x0441\x0432\x0435\x0442"
		: L"New light" ) );
	checkNewLight->winSetTooltip( UnicodeString( russian
		? L"\x0411\x043E\x043B\x044C\x0448\x0435 \x0441\x043E\x043B\x043D\x0446\x0430, \x043C\x044F\x0433\x043A\x0438\x0435 \x0442\x0435\x043D\x0438 \x0438 \x0447\x0438\x0441\x0442\x044B\x0435 \x0446\x0432\x0435\x0442\x0430 \x0432 \x0431\x043E\x044E. \x0420\x0430\x0431\x043E\x0442\x0430\x0435\x0442 \x043D\x0430 \x043A\x0430\x0440\x0442\x0435 \x00AB\x0421\x0443\x043C\x0440\x0430\x0447\x043D\x043E\x0435 \x043F\x043B\x0430\x043C\x044F\x00BB."
		: L"More sun, softer shadows and clearer colors in battle. Works on the map Twilight Flame." ) );
}

// TheSuperHackers @feature Check box for dragging the view with the wheel button, made here for the same reason as the
// ones above. It takes the free right part of the line with the words "Scroll Speed".
static void initCheckCameraDrag()
{
	checkCameraDragID = TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:CheckCameraDrag" );
	checkCameraDrag   = TheWindowManager->winGetWindowFromId( nullptr, checkCameraDragID );
	GameWindow *label = TheWindowManager->winGetWindowFromId( nullptr, TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:ScrollSpeedLabel" ) );
	if (checkCameraDrag || !label || !checkDoubleClickAttackMove)
		return;

	GameWindow *parent = checkDoubleClickAttackMove->winGetParent();
	if (!parent || label->winGetParent() != parent)
		return;

	Int x, y, width, height, labelX, labelWidth, labelHeight, unused;
	checkDoubleClickAttackMove->winGetPosition( &x, &unused );
	checkDoubleClickAttackMove->winGetSize( &width, &height );
	label->winGetPosition( &labelX, &y );
	label->winGetSize( &labelWidth, &labelHeight );
	if (x <= labelX)
		return;

	checkCameraDrag = TheWindowManager->gogoGadgetCheckbox( parent, checkDoubleClickAttackMove->winGetStatus(),
		x, y, width, height, checkDoubleClickAttackMove->winGetInstanceData(), checkDoubleClickAttackMove->winGetFont(), FALSE );
	if (!checkCameraDrag)
		return;

	// The words would otherwise lie over the box and take its clicks.
	label->winSetSize( min( labelWidth, x - labelX ), labelHeight );

	WinInstanceData *instData = checkCameraDrag->winGetInstanceData();
	instData->m_id = checkCameraDragID;
	instData->m_state = 0;
	instData->m_decoratedNameString = "OptionsMenu.wnd:CheckCameraDrag";
	instData->m_textLabelString.clear();
	instData->m_tooltipString.clear();

	const Bool russian = isGameTextRussian();
	GadgetCheckBoxSetText( checkCameraDrag, UnicodeString( russian
		? L"\x041A\x0430\x043C\x0435\x0440\x0430 \x043A\x043E\x043B\x0451\x0441\x0438\x043A\x043E\x043C"
		: L"Camera on mouse wheel" ) );
	checkCameraDrag->winSetTooltip( UnicodeString( russian
		? L"\x0417\x0430\x0436\x043C\x0438\x0442\x0435 \x043A\x043E\x043B\x0451\x0441\x0438\x043A\x043E \x0438 \x0432\x0435\x0434\x0438\x0442\x0435 \x043C\x044B\x0448\x044C, \x0447\x0442\x043E\x0431\x044B \x0434\x0432\x0438\x0433\x0430\x0442\x044C \x043A\x0430\x043C\x0435\x0440\x0443. \x0411\x0435\x0437 \x0433\x0430\x043B\x043E\x0447\x043A\x0438 \x0437\x0430\x0436\x0430\x0442\x043E\x0435 \x043A\x043E\x043B\x0451\x0441\x0438\x043A\x043E \x043F\x043E\x0432\x043E\x0440\x0430\x0447\x0438\x0432\x0430\x0435\x0442 \x043A\x0430\x043C\x0435\x0440\x0443."
		: L"Hold the mouse wheel button and move the mouse to move the camera. When off, the held button rotates the camera." ) );
}

//-------------------------------------------------------------------------------------------------
// TheSuperHackers @feature DarBaala 28/12/2026 The settings with the look of MenuStyle: four sections beside each other, the
// names of the sections on the left. The windows of the layout file and what they do stay. The own detail settings are no
// window of their own any more, they stand under "Detail" as long as "Custom" is chosen there.
//-------------------------------------------------------------------------------------------------
enum OptionsSection
{
	SECTION_SCREEN,
	SECTION_SOUND,
	SECTION_CONTROLS,
	SECTION_NETWORK,
	SECTION_LANGUAGE,
	SECTION_COUNT
};

static const Real OPTIONS_PAGE_WIDTH = 1920.0f;
static const Real OPTIONS_LEFT = 560.0f;
static const Real OPTIONS_TOP = 182.0f;
static const Real OPTIONS_WIDTH = 1264.0f;
static const Real OPTIONS_ROW = 78.0f;
static const Real OPTIONS_SCREEN_ROW = 72.0f;	///< the longest section: its own detail settings end above the buttons
static const Real OPTIONS_SMALL_ROW = 44.0f;
static const Real OPTIONS_CONTROL_HEIGHT = 52.0f;

struct OptionsRow
{
	OptionsSection section;
	GameWindow **control;
	MenuStyle::Kind kind;
	MenuText::Id title;
	MenuText::Id hint;	///< COUNT: none
	Real width;					///< of the control. A switch takes the whole line
};

static GameWindow *textEntryFirewallPort = nullptr;
static GameWindow *s_optionsParent = nullptr;	///< null: the old look
static OptionsSection s_section = SECTION_SCREEN;

static OptionsRow s_optionsRows[] =
{
	{ SECTION_SCREEN, &comboBoxResolution, MenuStyle::COMBO, MenuText::RESOLUTION, MenuText::COUNT, 440.0f },
	{ SECTION_SCREEN, &sliderGamma, MenuStyle::SLIDER, MenuText::BRIGHTNESS, MenuText::COUNT, 616.0f },
	{ SECTION_SCREEN, &checkNewLight, MenuStyle::SWITCH, MenuText::NEW_LIGHT, MenuText::NEW_LIGHT_HINT, 0.0f },
	{ SECTION_SCREEN, &checkVerticalSync, MenuStyle::SWITCH, MenuText::VERTICAL_SYNC, MenuText::VERTICAL_SYNC_HINT, 0.0f },
	{ SECTION_SCREEN, &checkShowFps, MenuStyle::SWITCH, MenuText::SHOW_FPS, MenuText::SHOW_FPS_HINT, 0.0f },
	{ SECTION_SCREEN, &comboBoxDetail, MenuStyle::COMBO, MenuText::DETAIL, MenuText::DETAIL_HINT, 380.0f },
	{ SECTION_SOUND, &sliderMusicVolume, MenuStyle::SLIDER, MenuText::MUSIC, MenuText::COUNT, 616.0f },
	{ SECTION_SOUND, &sliderSFXVolume, MenuStyle::SLIDER, MenuText::EFFECTS, MenuText::EFFECTS_HINT, 616.0f },
	{ SECTION_SOUND, &sliderVoiceVolume, MenuStyle::SLIDER, MenuText::VOICE, MenuText::VOICE_HINT, 616.0f },
	{ SECTION_CONTROLS, &sliderScrollSpeed, MenuStyle::SLIDER, MenuText::SCROLL_SPEED, MenuText::SCROLL_SPEED_HINT, 616.0f },
	{ SECTION_CONTROLS, &sliderCameraZoomOut, MenuStyle::SLIDER, MenuText::CAMERA_ZOOM_OUT, MenuText::CAMERA_ZOOM_OUT_HINT, 616.0f },
	{ SECTION_CONTROLS, &checkCameraWASD, MenuStyle::SWITCH, MenuText::CAMERA_WASD, MenuText::CAMERA_WASD_HINT, 0.0f },
	{ SECTION_CONTROLS, &checkCameraDrag, MenuStyle::SWITCH, MenuText::CAMERA_WHEEL, MenuText::CAMERA_WHEEL_HINT, 0.0f },
	{ SECTION_CONTROLS, &checkAlternateMouse, MenuStyle::SWITCH, MenuText::RIGHT_CLICK_ORDERS, MenuText::RIGHT_CLICK_ORDERS_HINT, 0.0f },
	{ SECTION_CONTROLS, &checkDoubleClickAttackMove, MenuStyle::SWITCH, MenuText::GUARD_DOUBLE_CLICK, MenuText::GUARD_DOUBLE_CLICK_HINT, 0.0f },
	{ SECTION_CONTROLS, &checkRetaliation, MenuStyle::SWITCH, MenuText::RETALIATION, MenuText::RETALIATION_HINT, 0.0f },
	{ SECTION_CONTROLS, &checkNewPanel, MenuStyle::SWITCH, MenuText::NEW_PANEL, MenuText::NEW_PANEL_HINT, 0.0f },
	{ SECTION_NETWORK, &comboBoxLANIP, MenuStyle::COMBO, MenuText::LAN_ADDRESS, MenuText::LAN_ADDRESS_HINT, 380.0f },
	{ SECTION_NETWORK, &textEntryFirewallPort, MenuStyle::ENTRY, MenuText::FIREWALL_PORT, MenuText::FIREWALL_PORT_HINT, 380.0f },
	{ SECTION_NETWORK, &buttonFirewallRefresh, MenuStyle::BUTTON, MenuText::NAT, MenuText::NAT_HINT, 200.0f },
	{ SECTION_LANGUAGE, &comboBoxTextLanguage, MenuStyle::COMBO, MenuText::TEXT_LANGUAGE, MenuText::TEXT_LANGUAGE_HINT, 380.0f },
	{ SECTION_LANGUAGE, &comboBoxVoiceLanguage, MenuStyle::COMBO, MenuText::VOICE_LANGUAGE, MenuText::VOICE_LANGUAGE_HINT, 380.0f },
};

/// The own detail settings, line by line from left to right.
static const OptionsRow s_ownDetailRows[] =
{
	{ SECTION_SCREEN, &check3DShadows, MenuStyle::SWITCH_SMALL, MenuText::SHADOWS_3D, MenuText::COUNT, 0.0f },
	{ SECTION_SCREEN, &checkBuildingOcclusion, MenuStyle::SWITCH_SMALL, MenuText::BEHIND_BUILDINGS, MenuText::COUNT, 0.0f },
	{ SECTION_SCREEN, &check2DShadows, MenuStyle::SWITCH_SMALL, MenuText::SHADOWS_2D, MenuText::COUNT, 0.0f },
	{ SECTION_SCREEN, &checkExtraAnimations, MenuStyle::SWITCH_SMALL, MenuText::EXTRA_ANIMATION, MenuText::COUNT, 0.0f },
	{ SECTION_SCREEN, &checkCloudShadows, MenuStyle::SWITCH_SMALL, MenuText::SHADOWS_CLOUD, MenuText::COUNT, 0.0f },
	{ SECTION_SCREEN, &checkProps, MenuStyle::SWITCH_SMALL, MenuText::SMALL_OBJECTS, MenuText::COUNT, 0.0f },
	{ SECTION_SCREEN, &checkGroundLighting, MenuStyle::SWITCH_SMALL, MenuText::GROUND_LIGHT, MenuText::COUNT, 0.0f },
	{ SECTION_SCREEN, &checkHeatEffects, MenuStyle::SWITCH_SMALL, MenuText::HEAT_EFFECTS, MenuText::COUNT, 0.0f },
	{ SECTION_SCREEN, &checkSmoothWater, MenuStyle::SWITCH_SMALL, MenuText::SOFT_WATER, MenuText::COUNT, 0.0f },
	{ SECTION_SCREEN, &checkNoDynamicLod, MenuStyle::SWITCH_SMALL, MenuText::FULL_DETAIL, MenuText::COUNT, 0.0f },
	{ SECTION_SCREEN, &sliderTextureResolution, MenuStyle::SLIDER_SMALL, MenuText::TEXTURE_SIZE, MenuText::COUNT, 324.0f },
	{ SECTION_SCREEN, &sliderParticleCap, MenuStyle::SLIDER_SMALL, MenuText::PARTICLES, MenuText::COUNT, 324.0f },
};

static const char *const s_sectionNames[SECTION_COUNT] =
{
	"OptionsMenu.wnd:ButtonSectionScreenNMTEG",
	"OptionsMenu.wnd:ButtonSectionSoundNMTEG",
	"OptionsMenu.wnd:ButtonSectionControlsNMTEG",
	"OptionsMenu.wnd:ButtonSectionNetworkNMTEG",
	"OptionsMenu.wnd:ButtonSectionLanguageNMTEG",
};

static UnicodeString getOptionsText(MenuText::Id id)
{
	return id == MenuText::COUNT ? UnicodeString::TheEmptyString : UnicodeString(MenuText::get(id));
}

static Real getOptionsFooterTop(const MenuStyle::Page &page)
{
	return page.height() - 118.0f;
}

/// The own detail settings can be changed while "Custom" is chosen, never during a match.
static Bool isOwnDetailShown()
{
	if (comboBoxDetail == nullptr)
		return FALSE;
	Int index = -1;
	GadgetComboBoxGetSelectedPos(comboBoxDetail, &index);
	return s_section == SECTION_SCREEN && index == STATIC_GAME_LOD_CUSTOM && comboBoxDetail->winGetEnabled();
}

static UnicodeString getTextureSizeText(Int position)
{
	return getOptionsText(position <= 0 ? MenuText::TEXTURE_LOW : position == 1 ? MenuText::TEXTURE_MIDDLE : MenuText::TEXTURE_HIGH);
}

static Real getHintWidth(const OptionsRow &row)
{
	return OPTIONS_WIDTH - row.width - 40.0f;
}

static Real getRowHeight(const MenuStyle::Page &page, const OptionsRow &row)
{
	const Real lowest = row.section == SECTION_SCREEN ? OPTIONS_SCREEN_ROW : OPTIONS_ROW;
	if (row.hint == MenuText::COUNT || row.kind == MenuStyle::SWITCH)
		return lowest;
	return max(lowest, 50.0f + page.paragraphHeight(getOptionsText(row.hint), getHintWidth(row), 20.0f, MenuStyle::REGULAR));
}

static void paintOptions(GameWindow *, const MenuStyle::Page &)
{
	const MenuStyle::Page page(OPTIONS_PAGE_WIDTH);
	page.shade(0.955f);
	page.text(getOptionsText(MenuText::SETTINGS), 96.0f, 52.0f, 900.0f, 76.0f, 50.0f, MenuStyle::LIGHT, MenuStyle::WHITE);

	UnicodeString version;
	version.format(L"%ls %hs", MenuText::get(MenuText::VERSION), NMTEG_VERSION);
	page.picture(MenuStyle::PICTURE_LOGO, 96.0f, page.height() - 150.0f, 212.0f, 56.0f);
	page.text(version, 96.0f, page.height() - 80.0f, 400.0f, 28.0f, 19.0f, MenuStyle::REGULAR, MenuStyle::TEXT_DIM);

	Real y = OPTIONS_TOP;
	for (Int i = 0; i < (Int)ARRAY_SIZE(s_optionsRows); ++i)
	{
		const OptionsRow &row = s_optionsRows[i];
		if (row.section != s_section || *row.control == nullptr)
			continue;
		if (y > OPTIONS_TOP)
			page.line(OPTIONS_LEFT, y, OPTIONS_WIDTH, MenuStyle::LINE);
		const Real height = getRowHeight(page, row);
		if (row.kind != MenuStyle::SWITCH)
		{
			const Real opacity = (*row.control)->winGetEnabled() ? 1.0f : 0.4f;
			const UnicodeString hint = getOptionsText(row.hint);
			const Real hintHeight = hint.isEmpty() ? 0.0f : page.paragraphHeight(hint, getHintWidth(row), 20.0f, MenuStyle::REGULAR);
			const Real top = y + (height - 36.0f - hintHeight) * 0.5f;
			page.text(getOptionsText(row.title), OPTIONS_LEFT, top, getHintWidth(row), 36.0f, 27.0f, MenuStyle::REGULAR,
				MenuStyle::fade(MenuStyle::WHITE, opacity));
			page.paragraph(hint, OPTIONS_LEFT, top + 36.0f, getHintWidth(row), 20.0f, MenuStyle::REGULAR, MenuStyle::fade(MenuStyle::TEXT_DIM, opacity));
		}
		y += height;
	}

	if (!isOwnDetailShown())
		return;
	page.line(OPTIONS_LEFT, y, OPTIONS_WIDTH, MenuStyle::LINE);
	page.text(getOptionsText(MenuText::OWN_DETAIL), OPTIONS_LEFT, y + 16.0f, 600.0f, 38.0f, 22.0f, MenuStyle::REGULAR, MenuStyle::ACCENT);
	y += 58.0f;
	for (Int j = 0; j < (Int)ARRAY_SIZE(s_ownDetailRows); ++j)
	{
		const OptionsRow &row = s_ownDetailRows[j];
		if (row.kind == MenuStyle::SLIDER_SMALL && *row.control != nullptr)
			page.text(getOptionsText(row.title), OPTIONS_LEFT + (j % 2) * 664.0f, y + (j / 2) * OPTIONS_SMALL_ROW, 270.0f, OPTIONS_SMALL_ROW, 23.0f,
				MenuStyle::REGULAR, (Color)0xFFE4EBF1);
	}
}

static GameWindow *getOptionsWindow(const char *name)
{
	return TheWindowManager->winGetWindowFromId(nullptr, TheNameKeyGenerator->nameToKey(name));
}

/// Out of the old frames, so that the control stands where the new look wants it.
static void takeOptionsControl(GameWindow *control)
{
	if (control == nullptr || control->winGetParent() == s_optionsParent)
		return;
	control->winSetParent(s_optionsParent);
	control->winSetOwner(s_optionsParent);
}

static void showOptionsControl(const MenuStyle::Page &page, const OptionsRow &row, Real x, Real y, Real width, Real height)
{
	GameWindow *control = *row.control;
	if (row.kind == MenuStyle::SWITCH || row.kind == MenuStyle::SWITCH_SMALL)
		page.place(control, x, y, width, height);
	else
	{
		const Real controlHeight = min(height, OPTIONS_CONTROL_HEIGHT);
		page.place(control, x + width - row.width, y + (height - controlHeight) * 0.5f, row.width, controlHeight);
	}
	MenuStyle::Look &look = MenuStyle::dress(control, row.kind);
	if (row.kind == MenuStyle::BUTTON)
	{
		look.title = getOptionsText(MenuText::REFRESH);
		look.size = 24.0f;
	}
	else if (row.kind == MenuStyle::ENTRY)
		look.hint = getOptionsText(MenuText::NOT_SET);
	else
	{
		look.title = getOptionsText(row.title);
		look.hint = getOptionsText(row.hint);
	}
	if (control == sliderTextureResolution)
		look.value = getTextureSizeText;
	else if (control == sliderCameraZoomOut)
		look.value = getCameraZoomOutText;
	control->winHide(FALSE);
}

static void showOptionsSection(OptionsSection section)
{
	s_section = section;
	const MenuStyle::Page page(OPTIONS_PAGE_WIDTH);
	TheWindowManager->winSetLoneWindow(nullptr);	// closes an open list
	MenuStyle::hideAll(s_optionsParent);

	static const MenuText::Id s_titles[SECTION_COUNT] = { MenuText::SCREEN, MenuText::SOUND, MenuText::CONTROLS, MenuText::NET, MenuText::LANGUAGE };
	Int i = 0;
	for (; i < SECTION_COUNT; ++i)
	{
		GameWindow *button = MenuStyle::createButton(s_optionsParent, s_sectionNames[i]);
		page.place(button, 96.0f, 190.0f + i * 72.0f, 380.0f, 72.0f);
		MenuStyle::Look &look = MenuStyle::dress(button, MenuStyle::MENU_ITEM);
		look.title = getOptionsText(s_titles[i]);
		look.size = 32.0f;
		look.selected = i == section;
		button->winHide(FALSE);
	}

	Real y = OPTIONS_TOP;
	for (i = 0; i < (Int)ARRAY_SIZE(s_optionsRows); ++i)
	{
		const OptionsRow &row = s_optionsRows[i];
		if (row.section != section || *row.control == nullptr)
			continue;
		const Real height = getRowHeight(page, row);
		showOptionsControl(page, row, OPTIONS_LEFT, y, OPTIONS_WIDTH, height);
		y += height;
	}
	if (isOwnDetailShown())
	{
		y += 58.0f;
		for (i = 0; i < (Int)ARRAY_SIZE(s_ownDetailRows); ++i)
		{
			if (*s_ownDetailRows[i].control != nullptr)
				showOptionsControl(page, s_ownDetailRows[i], OPTIONS_LEFT + (i % 2) * 664.0f, y + (i / 2) * OPTIONS_SMALL_ROW, 600.0f, OPTIONS_SMALL_ROW);
		}
	}

	struct FooterButton { const char *name; MenuStyle::Kind kind; MenuText::Id title; Real padding; };
	static const FooterButton s_footer[] =
	{
		{ "OptionsMenu.wnd:ButtonAccept", MenuStyle::PRIMARY, MenuText::APPLY, 52.0f },
		{ "OptionsMenu.wnd:ButtonBack", MenuStyle::BUTTON, MenuText::CANCEL, 38.0f },
		{ "OptionsMenu.wnd:ButtonDefaults", MenuStyle::LINK, MenuText::DEFAULTS, 4.0f },
	};
	Real x = OPTIONS_LEFT;
	for (i = 0; i < (Int)ARRAY_SIZE(s_footer); ++i)
	{
		GameWindow *button = getOptionsWindow(s_footer[i].name);
		if (button == nullptr)
			continue;
		const UnicodeString title = getOptionsText(s_footer[i].title);
		const Real width = page.textWidth(title, 26.0f, s_footer[i].kind == MenuStyle::PRIMARY ? MenuStyle::SEMIBOLD : MenuStyle::REGULAR) + 2.0f * s_footer[i].padding;
		if (s_footer[i].kind == MenuStyle::LINK)
			x = OPTIONS_LEFT + OPTIONS_WIDTH - width;
		page.place(button, x, getOptionsFooterTop(page), width, 66.0f);
		MenuStyle::Look &look = MenuStyle::dress(button, s_footer[i].kind);
		look.title = title;
		look.align = MenuStyle::RIGHT;	// only a link asks it: it ends with the column of the controls
		button->winHide(FALSE);
		x += width + 16.0f;
	}
}

// TheSuperHackers @bugfix DarBaala 02/01/2027 An OptionsMenu.wnd of the original Generals has fewer controls than the one of Zero
// Hour. It wins when a translation or another addition for Generals lies in the game folder, and the settings crashed as soon as
// they were opened. What the new look shows and the file does not have is made here, so that no setting is lost.
static void createMissingControls()
{
	static const struct { GameWindow **control; const char *name; MenuStyle::Kind kind; Int minValue; Int maxValue; } s_controls[] =
	{
		{ &comboBoxResolution, "OptionsMenu.wnd:ComboBoxResolution", MenuStyle::COMBO, 0, 0 },
		{ &sliderGamma, "OptionsMenu.wnd:SliderGamma", MenuStyle::SLIDER, 0, 100 },
		{ &checkNewLight, "OptionsMenu.wnd:CheckNewLight", MenuStyle::SWITCH, 0, 0 },
		{ &comboBoxDetail, "OptionsMenu.wnd:ComboBoxDetail", MenuStyle::COMBO, 0, 0 },
		{ &sliderMusicVolume, "OptionsMenu.wnd:SliderMusicVolume", MenuStyle::SLIDER, 0, 100 },
		{ &sliderSFXVolume, "OptionsMenu.wnd:SliderSFXVolume", MenuStyle::SLIDER, 0, 100 },
		{ &sliderVoiceVolume, "OptionsMenu.wnd:SliderVoiceVolume", MenuStyle::SLIDER, 0, 100 },
		{ &sliderScrollSpeed, "OptionsMenu.wnd:SliderScrollSpeed", MenuStyle::SLIDER, 10, 145 },
		{ &checkCameraWASD, "OptionsMenu.wnd:CheckCameraWASD", MenuStyle::SWITCH, 0, 0 },
		{ &checkCameraDrag, "OptionsMenu.wnd:CheckCameraDrag", MenuStyle::SWITCH, 0, 0 },
		{ &checkAlternateMouse, "OptionsMenu.wnd:CheckAlternateMouse", MenuStyle::SWITCH, 0, 0 },
		{ &checkDoubleClickAttackMove, "OptionsMenu.wnd:CheckDoubleClickAttackMove", MenuStyle::SWITCH, 0, 0 },
		{ &checkRetaliation, "OptionsMenu.wnd:Retaliation", MenuStyle::SWITCH, 0, 0 },
		{ &comboBoxLANIP, "OptionsMenu.wnd:ComboBoxIP", MenuStyle::COMBO, 0, 0 },
		{ &textEntryFirewallPort, "OptionsMenu.wnd:TextEntryFirewallPortOverride", MenuStyle::ENTRY, 0, 0 },
		{ &buttonFirewallRefresh, "OptionsMenu.wnd:ButtonFirewallRefresh", MenuStyle::BUTTON, 0, 0 },
		{ &check3DShadows, "OptionsMenu.wnd:Check3DShadows", MenuStyle::SWITCH, 0, 0 },
		{ &checkBuildingOcclusion, "OptionsMenu.wnd:CheckBehindBuilding", MenuStyle::SWITCH, 0, 0 },
		{ &check2DShadows, "OptionsMenu.wnd:Check2DShadows", MenuStyle::SWITCH, 0, 0 },
		{ &checkExtraAnimations, "OptionsMenu.wnd:CheckExtraAnimations", MenuStyle::SWITCH, 0, 0 },
		{ &checkCloudShadows, "OptionsMenu.wnd:CheckCloudShadows", MenuStyle::SWITCH, 0, 0 },
		{ &checkProps, "OptionsMenu.wnd:CheckShowProps", MenuStyle::SWITCH, 0, 0 },
		{ &checkGroundLighting, "OptionsMenu.wnd:CheckGroundLighting", MenuStyle::SWITCH, 0, 0 },
		{ &checkHeatEffects, "OptionsMenu.wnd:CheckHeatEffects", MenuStyle::SWITCH, 0, 0 },
		{ &checkSmoothWater, "OptionsMenu.wnd:CheckSmoothWater", MenuStyle::SWITCH, 0, 0 },
		{ &checkNoDynamicLod, "OptionsMenu.wnd:CheckNoDynamicLOD", MenuStyle::SWITCH, 0, 0 },
		{ &sliderTextureResolution, "OptionsMenu.wnd:LowResSlider", MenuStyle::SLIDER, 0, 2 },
		{ &sliderParticleCap, "OptionsMenu.wnd:ParticleCapSlider", MenuStyle::SLIDER, 100, 5000 },
	};
	GameWindow *const parent = getOptionsWindow("OptionsMenu.wnd:OptionsMenuParent");
	if (!MenuStyle::isActive() || parent == nullptr)
		return;
	for (Int i = 0; i < (Int)ARRAY_SIZE(s_controls); ++i)
	{
		GameWindow *&control = *s_controls[i].control;
		control = getOptionsWindow(s_controls[i].name);
		if (control != nullptr)
			continue;
		switch (s_controls[i].kind)
		{
			case MenuStyle::SWITCH:
				control = MenuStyle::createCheckBox(parent, s_controls[i].name);
				break;
			case MenuStyle::SLIDER:
				control = MenuStyle::createSlider(parent, s_controls[i].name, s_controls[i].minValue, s_controls[i].maxValue);
				GadgetSliderSetPosition(control, 0);	// as one of the file: a scroll speed out of its range is then not saved
				break;
			case MenuStyle::COMBO:
				control = MenuStyle::createComboBox(parent, s_controls[i].name, 8);	// the list grows by itself
				break;
			case MenuStyle::ENTRY:
				control = MenuStyle::createEntry(parent, s_controls[i].name, 16);
				break;
			default:
				control = MenuStyle::createButton(parent, s_controls[i].name);
				break;
		}
	}
	MenuStyle::createButton(parent, "OptionsMenu.wnd:ButtonAccept");
	MenuStyle::createButton(parent, "OptionsMenu.wnd:ButtonBack");
	MenuStyle::createButton(parent, "OptionsMenu.wnd:ButtonDefaults");
}

static void setOptionsHint(GameWindow **control, MenuText::Id hint)
{
	for (Int i = 0; i < (Int)ARRAY_SIZE(s_optionsRows); ++i)
	{
		if (s_optionsRows[i].control == control)
			s_optionsRows[i].hint = hint;
	}
}

static void initLanguages(GameWindow *parent)
{
	const Color white = GameMakeColor(255, 255, 255, 255);
	s_textLanguages = GameLanguage::getTextLanguages();
	s_textLanguageShown = -1;
	if (!s_textLanguages.empty())
		comboBoxTextLanguage = MenuStyle::createComboBox(parent, "OptionsMenu.wnd:ComboBoxTextLanguageNMTEG", 2);
	if (comboBoxTextLanguage != nullptr)
	{
		// what was chosen, also when the game was not opened again since then
		const AsciiString chosen = pref->find("TextLanguage") != pref->end() ? (*pref)["TextLanguage"] : AsciiString::TheEmptyString;
		const Bool russian = chosen.isEmpty() ? GameLanguage::isRussianText() : chosen.compareNoCase("Russian") == 0;
		GadgetComboBoxReset(comboBoxTextLanguage);
		for (size_t i = 0; i < s_textLanguages.size(); ++i)
		{
			GadgetComboBoxAddEntry(comboBoxTextLanguage, s_textLanguages[i].name, white);
			if (s_textLanguages[i].russian == russian || s_textLanguages.size() == 1)
				s_textLanguageShown = (Int)i;
		}
		GadgetComboBoxSetSelectedPos(comboBoxTextLanguage, s_textLanguageShown);
		// a new start in the middle of a match would end it
		if ((TheGameLogic->isInGame() && TheGameLogic->getGameMode() != GAME_SHELL) || TheGameSpyInfo)
			comboBoxTextLanguage->winEnable(FALSE);
		setOptionsHint(&comboBoxTextLanguage, s_textLanguages.size() > 1 ? MenuText::TEXT_LANGUAGE_HINT : MenuText::TEXT_LANGUAGE_ONLY);
	}

	const std::vector<GameLanguage::VoiceSet> &voices = GameLanguage::getVoiceSets();
	if (!voices.empty())
		comboBoxVoiceLanguage = MenuStyle::createComboBox(parent, "OptionsMenu.wnd:ComboBoxVoiceLanguageNMTEG", (Int)min(voices.size(), (size_t)8));
	if (comboBoxVoiceLanguage != nullptr)
	{
		GadgetComboBoxReset(comboBoxVoiceLanguage);
		for (size_t i = 0; i < voices.size(); ++i)
			GadgetComboBoxAddEntry(comboBoxVoiceLanguage, voices[i].name, white);
		GadgetComboBoxSetSelectedPos(comboBoxVoiceLanguage, GameLanguage::getVoiceIndex());
		setOptionsHint(&comboBoxVoiceLanguage, voices.size() > 1 ? MenuText::VOICE_LANGUAGE_HINT : MenuText::VOICE_LANGUAGE_ONLY);
	}
}

static void styleOptions(GameWindow *parent)
{
	comboBoxTextLanguage = nullptr;
	comboBoxVoiceLanguage = nullptr;
	s_textLanguageChanged = FALSE;
	s_optionsParent = nullptr;
	checkVerticalSync = nullptr;
	checkShowFps = nullptr;
	checkNewPanel = nullptr;
	sliderCameraZoomOut = nullptr;
	if (!MenuStyle::isActive() || parent == nullptr)
		return;
	s_optionsParent = parent;
	initLanguages(parent);
	checkVerticalSync = MenuStyle::createCheckBox(parent, "OptionsMenu.wnd:CheckVerticalSyncNMTEG");
	if (checkVerticalSync != nullptr)
		GadgetCheckBoxSetChecked(checkVerticalSync, TheGlobalData->m_verticalSync);
	checkShowFps = MenuStyle::createCheckBox(parent, "OptionsMenu.wnd:CheckShowFpsNMTEG");
	if (checkShowFps != nullptr)
		GadgetCheckBoxSetChecked(checkShowFps, TheGlobalData->m_showFps);
	if (OptionPreferences::BATTLE_PANEL_EXISTS)
		checkNewPanel = MenuStyle::createCheckBox(parent, "OptionsMenu.wnd:CheckNewPanelNMTEG");
	if (checkNewPanel != nullptr)
		GadgetCheckBoxSetChecked(checkNewPanel, TheGlobalData->m_newBattlePanel);
	// Values below the height at the start of a match would do nothing.
	const Real startPercent = 100.0f * TheGlobalData->m_iniMaxCameraHeight / View::OriginalMaxHeight;
	const Int startPosition = REAL_TO_INT_CEIL(startPercent / CAMERA_ZOOM_OUT_STEP - 0.001f);
	const Int lowestPosition = View::UserZoomOutPercentMin / CAMERA_ZOOM_OUT_STEP;
	const Int highestPosition = View::UserZoomOutPercentMax / CAMERA_ZOOM_OUT_STEP;
	sliderCameraZoomOut = MenuStyle::createSlider(parent, "OptionsMenu.wnd:SliderCameraZoomOutNMTEG",
		clamp(lowestPosition, startPosition, highestPosition - 1), highestPosition);
	if (sliderCameraZoomOut != nullptr)
	{
		GadgetSliderSetPosition(sliderCameraZoomOut, getCameraZoomOutPosition(View::getUserZoomOutPercent()));
		s_cameraZoomOutShown = GadgetSliderGetPosition(sliderCameraZoomOut);
	}
	textEntryFirewallPort = getOptionsWindow("OptionsMenu.wnd:TextEntryFirewallPortOverride");

	// the dark screen behind the old frame has no use any more
	if (parent->winGetParent() != nullptr)
	{
		MenuStyle::Page::placeFullScreen(parent->winGetParent());
		MenuStyle::dress(parent->winGetParent(), MenuStyle::PAGE);
	}
	SetQuitMenuBehindSettings(TRUE);
	MenuStyle::Page::placeFullScreen(parent);
	MenuStyle::dress(parent, MenuStyle::PAGE).paint = paintOptions;
	Int i = 0;
	for (; i < (Int)ARRAY_SIZE(s_optionsRows); ++i)
		takeOptionsControl(*s_optionsRows[i].control);
	for (i = 0; i < (Int)ARRAY_SIZE(s_ownDetailRows); ++i)
		takeOptionsControl(*s_ownDetailRows[i].control);
	takeOptionsControl(getOptionsWindow("OptionsMenu.wnd:ButtonAccept"));
	takeOptionsControl(getOptionsWindow("OptionsMenu.wnd:ButtonBack"));
	takeOptionsControl(getOptionsWindow("OptionsMenu.wnd:ButtonDefaults"));
	showOptionsSection(SECTION_SCREEN);
}

/// TRUE: the button was the name of a section.
static Bool selectOptionsSection(Int controlID)
{
	if (s_optionsParent == nullptr)
		return FALSE;
	for (Int i = 0; i < SECTION_COUNT; ++i)
	{
		if (controlID == (Int)TheNameKeyGenerator->nameToKey(s_sectionNames[i]))
		{
			showOptionsSection((OptionsSection)i);
			return TRUE;
		}
	}
	return FALSE;
}

//-------------------------------------------------------------------------------------------------
/** Initialize the options menu */
//-------------------------------------------------------------------------------------------------
void OptionsMenuInit( WindowLayout *layout, void *userData )
{
	ignoreSelected = TRUE;
	if (TheGameEngine->getQuitting())
		return;
	OptionsLayout = layout;
	if (!pref)
	{
		pref = NEW OptionPreferences;
	}

	SignalUIInteraction(SHELL_SCRIPT_HOOK_OPTIONS_OPENED);

	comboBoxLANIPID				 = TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:ComboBoxIP" );
	comboBoxLANIP					 = TheWindowManager->winGetWindowFromId( nullptr,  comboBoxLANIPID);
	comboBoxOnlineIPID		 = TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:ComboBoxOnlineIP" );
	comboBoxOnlineIP			 = TheWindowManager->winGetWindowFromId( nullptr,  comboBoxOnlineIPID);
	checkAlternateMouseID  = TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:CheckAlternateMouse" );
	checkAlternateMouse	   = TheWindowManager->winGetWindowFromId( nullptr, checkAlternateMouseID);
	checkRetaliationID		 = TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:Retaliation" );
	checkRetaliation	     = TheWindowManager->winGetWindowFromId( nullptr, checkRetaliationID);
	checkDoubleClickAttackMoveID = TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:CheckDoubleClickAttackMove" );
	checkDoubleClickAttackMove   = TheWindowManager->winGetWindowFromId( nullptr, checkDoubleClickAttackMoveID );
	initCheckCameraWASD();
	initCheckNewLight();
	initCheckCameraDrag();
	sliderScrollSpeedID	   = TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:SliderScrollSpeed" );
	sliderScrollSpeed		   = TheWindowManager->winGetWindowFromId( nullptr,  sliderScrollSpeedID);
	comboBoxAntiAliasingID = TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:ComboBoxAntiAliasing" );
	comboBoxAntiAliasing   = TheWindowManager->winGetWindowFromId( nullptr, comboBoxAntiAliasingID );
	comboBoxResolutionID   = TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:ComboBoxResolution" );
	comboBoxResolution     = TheWindowManager->winGetWindowFromId( nullptr, comboBoxResolutionID );
	comboBoxDetailID			 = TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:ComboBoxDetail" );
	comboBoxDetail		   = TheWindowManager->winGetWindowFromId( nullptr, comboBoxDetailID );

	checkLanguageFilterID  = TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:CheckLanguageFilter" );
	checkLanguageFilter    = TheWindowManager->winGetWindowFromId( nullptr, checkLanguageFilterID );
	buttonFirewallRefreshID	= TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:ButtonFirewallRefresh" );
	buttonFirewallRefresh		= TheWindowManager->winGetWindowFromId( nullptr, buttonFirewallRefreshID);

#if ENABLE_GUI_HACKS
	// TheSuperHackers @tweak 26/07/2026 The Send Delay feature was obsoleted because it only worked around
	// a source port remapping bug in early 2000s Netgear firewalls. Hide the obsoleted UI element accordingly.
	GameWindow *checkSendDelay = TheWindowManager->winGetWindowFromId(nullptr, NAMEKEY("OptionsMenu.wnd:CheckSendDelay"));
	if (checkSendDelay)
		checkSendDelay->winHide(TRUE);
#endif

	checkDrawAnchorID       = TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:CheckBoxDrawAnchor" );
	checkDrawAnchor				 = TheWindowManager->winGetWindowFromId( nullptr, checkDrawAnchorID);
	checkMoveAnchorID       = TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:CheckBoxMoveAnchor" );
	checkMoveAnchor				 = TheWindowManager->winGetWindowFromId( nullptr, checkMoveAnchorID);

	// Replay camera
	checkSaveCameraID      = TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:CheckBoxSaveCamera" );
	checkSaveCamera        = TheWindowManager->winGetWindowFromId( nullptr, checkSaveCameraID );
	checkUseCameraID       = TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:CheckBoxUseCamera" );
	checkUseCamera         = TheWindowManager->winGetWindowFromId( nullptr, checkUseCameraID );

//	// Speakers and 3-D Audio
//	checkAudioSurroundID   = TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:CheckAudioSurround" );
//	checkAudioSurround     = TheWindowManager->winGetWindowFromId( nullptr, checkAudioSurroundID );
//	checkAudioHardwareID   = TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:CheckAudioHardware" );
//	checkAudioHardware     = TheWindowManager->winGetWindowFromId( nullptr, checkAudioHardwareID );
//
	// Volume Controls
	sliderMusicVolumeID    = TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:SliderMusicVolume" );
	sliderMusicVolume      = TheWindowManager->winGetWindowFromId( nullptr, sliderMusicVolumeID );
	sliderSFXVolumeID      = TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:SliderSFXVolume" );
	sliderSFXVolume        = TheWindowManager->winGetWindowFromId( nullptr, sliderSFXVolumeID );
	sliderVoiceVolumeID    = TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:SliderVoiceVolume" );
	sliderVoiceVolume      = TheWindowManager->winGetWindowFromId( nullptr, sliderVoiceVolumeID );
 	sliderGammaID    = TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:SliderGamma" );
 	sliderGamma      = TheWindowManager->winGetWindowFromId( nullptr, sliderGammaID );

//	checkBoxLowTextureDetailID = TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:CheckLowTextureDetail" );
//	checkBoxLowTextureDetail      = TheWindowManager->winGetWindowFromId( nullptr, checkBoxLowTextureDetailID );

	WinAdvancedDisplayID		= TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:WinAdvancedDisplayOptions" );
	WinAdvancedDisplay      = TheWindowManager->winGetWindowFromId( nullptr, WinAdvancedDisplayID );

	ButtonAdvancedAcceptID		= TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:ButtonAdvanceAccept" );
	ButtonAdvancedAccept      = TheWindowManager->winGetWindowFromId( nullptr, ButtonAdvancedAcceptID );

	ButtonAdvancedCancelID		= TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:ButtonAdvanceBack" );
	ButtonAdvancedCancel      = TheWindowManager->winGetWindowFromId( nullptr, ButtonAdvancedCancelID );

	sliderTextureResolutionID = TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:LowResSlider" );
	sliderTextureResolution = TheWindowManager->winGetWindowFromId( nullptr, sliderTextureResolutionID );

	check3DShadowsID = TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:Check3DShadows" );
	check3DShadows   = TheWindowManager->winGetWindowFromId( nullptr, check3DShadowsID);

	check2DShadowsID = TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:Check2DShadows" );
	check2DShadows   = TheWindowManager->winGetWindowFromId( nullptr, check2DShadowsID);

	checkCloudShadowsID = TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:CheckCloudShadows" );
	checkCloudShadows   = TheWindowManager->winGetWindowFromId( nullptr, checkCloudShadowsID);

	checkGroundLightingID = TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:CheckGroundLighting" );
	checkGroundLighting   = TheWindowManager->winGetWindowFromId( nullptr, checkGroundLightingID);

	checkSmoothWaterID = TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:CheckSmoothWater" );
	checkSmoothWater   = TheWindowManager->winGetWindowFromId( nullptr, checkSmoothWaterID);

	checkExtraAnimationsID = TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:CheckExtraAnimations" );
	checkExtraAnimations   = TheWindowManager->winGetWindowFromId( nullptr, checkExtraAnimationsID);

	checkNoDynamicLodID = TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:CheckNoDynamicLOD" );
	checkNoDynamicLod   = TheWindowManager->winGetWindowFromId( nullptr, checkNoDynamicLodID);

	checkHeatEffectsID = TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:CheckHeatEffects" );
	checkHeatEffects   = TheWindowManager->winGetWindowFromId( nullptr, checkHeatEffectsID);

	checkUnlockFpsID = TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:CheckUnlockFPS" );
	checkUnlockFps   = TheWindowManager->winGetWindowFromId( nullptr, checkUnlockFpsID);

	checkBuildingOcclusionID = TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:CheckBehindBuilding" );
	checkBuildingOcclusion   = TheWindowManager->winGetWindowFromId( nullptr, checkBuildingOcclusionID);

	checkPropsID = TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:CheckShowProps" );
	checkProps   = TheWindowManager->winGetWindowFromId( nullptr, checkPropsID);

	sliderParticleCapID = TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:ParticleCapSlider" );
  sliderParticleCap = TheWindowManager->winGetWindowFromId( nullptr, sliderParticleCapID );

	createMissingControls();
	hideAdvancedOptions(TRUE);

	Color color =  GameMakeColor(255,255,255,255);

	initLabelVersion();

	// Choose an IP address, then initialize the IP combo box
	UnsignedInt selectedIP = pref->getLANIPAddress();
	// TheSuperHackers @feature Shows the address the LAN lobby uses: the saved one while it is there, else the first of
	// Radmin VPN, Hamachi, home network and the rest.
	if (!rts::ClientInstance::isMultiInstance())
	{
		const UnsignedInt chosenIP = AdapterChoice::chooseForThisComputer(selectedIP);
		if (chosenIP != 0)
			selectedIP = chosenIP;
	}

	UnicodeString str;
	IPEnumeration IPs;
	EnumeratedIP *IPlist = IPs.getAddresses();
	Int index;
	Int selectedIndex = -1;
	Int count = 0;
	GadgetComboBoxReset(comboBoxLANIP);
	while (IPlist)
	{
		count++;
		str.translate(IPlist->getIPstring());
		index = GadgetComboBoxAddEntry(comboBoxLANIP, str, color);
		GadgetComboBoxSetItemData(comboBoxLANIP, index, (void *)(IPlist->getIP()));
		if (selectedIP == IPlist->getIP())
		{
			selectedIndex = index;
		}
		IPlist = IPlist->getNext();
	}
	if (selectedIndex >= 0)
	{
		GadgetComboBoxSetSelectedPos(comboBoxLANIP, selectedIndex);
		s_lanIPShownIndex = selectedIndex;
	}
	else
	{
		GadgetComboBoxSetSelectedPos(comboBoxLANIP, 0);
		s_lanIPShownIndex = 0;
	}

	// And now the GameSpy one
	if (comboBoxOnlineIP)
	{
		UnsignedInt selectedIP = pref->getOnlineIPAddress();
		UnicodeString str;
		IPEnumeration IPs;
		EnumeratedIP *IPlist = IPs.getAddresses();
		Int index;
		Int selectedIndex = -1;
		Int count = 0;
		GadgetComboBoxReset(comboBoxOnlineIP);
		while (IPlist)
		{
			count++;
			str.translate(IPlist->getIPstring());
			index = GadgetComboBoxAddEntry(comboBoxOnlineIP, str, color);
			GadgetComboBoxSetItemData(comboBoxOnlineIP, index, (void *)(IPlist->getIP()));
			if (selectedIP == IPlist->getIP())
			{
				selectedIndex = index;
			}
			IPlist = IPlist->getNext();
		}
		if (selectedIndex >= 0)
		{
			GadgetComboBoxSetSelectedPos(comboBoxOnlineIP, selectedIndex);
		}
		else
		{
			GadgetComboBoxSetSelectedPos(comboBoxOnlineIP, 0);
			if (IPs.getAddresses())
			{
				pref->setOnlineIPAddress(IPs.getAddresses()->getIPstring());
			}
		}
	}

#if ENABLE_GUI_HACKS
	// TheSuperHackers @tweak 26/07/2026 The http proxy feature was obsoleted because it did nothing for the UDP game traffic or match sockets.
	// Hide the relevant obsoleted UI elements accordingly.
	NameKeyType textEntryHTTPProxyID = TheNameKeyGenerator->nameToKey("OptionsMenu.wnd:TextEntryHTTPProxy");
	GameWindow *textEntryHTTPProxy = TheWindowManager->winGetWindowFromId(nullptr, textEntryHTTPProxyID);
	if (textEntryHTTPProxy)
		textEntryHTTPProxy->winHide(TRUE);

	NameKeyType staticTextHTTPProxyID = TheNameKeyGenerator->nameToKey("OptionsMenu.wnd:StaticTextHTTPProxy");
	GameWindow *staticTextHTTPProxy = TheWindowManager->winGetWindowFromId(nullptr, staticTextHTTPProxyID);
	if (staticTextHTTPProxy)
		staticTextHTTPProxy->winHide(TRUE);
#endif

	// Firewall Port Override
	GameWindow *textEntryFirewallPortOverride = TheWindowManager->winGetWindowFromId(nullptr, NAMEKEY("OptionsMenu.wnd:TextEntryFirewallPortOverride"));
	if (textEntryFirewallPortOverride)
	{
			UnicodeString uStr;
			if (TheGlobalData->m_firewallPortOverride != 0)
			{	AsciiString aStr;
				aStr.format("%d",TheGlobalData->m_firewallPortOverride);
				uStr.translate(aStr);
			}
			GadgetTextEntrySetText(textEntryFirewallPortOverride,uStr);
	}

	// populate anti aliasing modes
	AsciiString selectedAliasingMode = (*pref)["AntiAliasing"];
	GadgetComboBoxReset(comboBoxAntiAliasing);
	AsciiString temp;
	Int i=0;
	for (; i < OptionPreferences::AntiAliasingMode_Count; ++i)
	{
		temp.format("GUI:AntiAliasing%d", i);
		str = TheGameText->fetch( temp );
		index = GadgetComboBoxAddEntry(comboBoxAntiAliasing, str, color);
	}
	Int val = atoi(selectedAliasingMode.str());
	Int pos = 0;

	// TheSuperHackers @info We are converting from human readable value to comboBox entry position
	val = highestBit(val);

	if (val == WW3D::MULTISAMPLE_MODE_NONE)
		pos = OptionPreferences::AntiAliasingMode_OFF;
	else if (val == WW3D::MULTISAMPLE_MODE_2X)
		pos = OptionPreferences::AntiAliasingMode_MSAA_2X;
	else if (val == WW3D::MULTISAMPLE_MODE_4X)
		pos = OptionPreferences::AntiAliasingMode_MSAA_4X;
	else if (val == WW3D::MULTISAMPLE_MODE_8X)
		pos = OptionPreferences::AntiAliasingMode_MSAA_8X;

	if (val < 0 || val > WW3D::MULTISAMPLE_MODE_8X)
	{
		TheWritableGlobalData->m_antiAliasLevel = pos = 0;
	}
	GadgetComboBoxSetSelectedPos(comboBoxAntiAliasing, pos);

	Int selectedResIndex=-1;
	Int desktopXRes,desktopYRes;
	TheDisplay->getDesktopSize(&desktopXRes,&desktopYRes);

	// populate resolution modes
	GadgetComboBoxReset(comboBoxResolution);
	Int numResolutions = TheDisplay->getDisplayModeCount();
	UnsignedInt displayWidth = TheDisplay->getWidth();
	UnsignedInt displayHeight = TheDisplay->getHeight();

	for( i = 0; i < numResolutions; ++i )
	{	Int xres,yres,bitDepth;
		TheDisplay->getDisplayModeDescription(i,&xres,&yres,&bitDepth);
		str.format(L"%d x %d",xres,yres);
		if (xres == desktopXRes && yres == desktopYRes)
			str.concat(MenuText::get(MenuText::RESOLUTION_RECOMMENDED));
		GadgetComboBoxAddEntry( comboBoxResolution, str, color);
		// TheSuperHackers @bugfix xezon 12/06/2025 Now makes a selection with the active display resolution
		// instead of the resolution read from the Option Preferences, because the active display resolution
		// is the most relevant to make a selection with and the Option Preferences could be wrong.
		if ( xres == displayWidth && yres == displayHeight )
			selectedResIndex=i;
	}

	if (selectedResIndex == -1)
	{
		// TheSuperHackers @bugfix xezon 08/06/2025 Now adds the current resolution instead of defaulting to 800 x 600.
		// This avoids force changing the resolution when the user has set a custom resolution in the Option Preferences.
		Int xres = displayWidth;
		Int yres = displayHeight;
		str.format(L"%d x %d",xres,yres);
		GadgetComboBoxAddEntry( comboBoxResolution, str, color );
		selectedResIndex = GadgetComboBoxGetLength( comboBoxResolution ) - 1;
	}

	GadgetComboBoxSetSelectedPos( comboBoxResolution, selectedResIndex );

	// set the display detail
	// TheSuperHackers @tweak xezon 24/09/2025 The Detail Combo Box now has the same value order as StaticGameLODLevel for simplicity.
	// TheSuperHackers @feature xezon 24/09/2025 The Detail Combo Box now has a new options for "Very High".
	GadgetComboBoxReset(comboBoxDetail);
#if ENABLE_GUI_HACKS
	// TheSuperHackers @tweak xezon 24/09/2025 Show max 4 rows because with the original layout it cannot possibly show 5.
	GadgetComboBoxSetMaxDisplay(comboBoxDetail, 4);
#endif
	if (MenuStyle::isActive())
	{
		// all levels at once, and the names of our own: the text file of Contra has the wrong word for "Custom"
		GadgetComboBoxSetMaxDisplay(comboBoxDetail, STATIC_GAME_LOD_COUNT);
		static const MenuText::Id s_levels[] = { MenuText::DETAIL_LOW, MenuText::DETAIL_MEDIUM, MenuText::DETAIL_HIGH, MenuText::DETAIL_VERY_HIGH, MenuText::DETAIL_CUSTOM };
		for (Int level = 0; level < (Int)ARRAY_SIZE(s_levels); ++level)
			GadgetComboBoxAddEntry(comboBoxDetail, UnicodeString(MenuText::get(s_levels[level])), color);
	}
	else
	{
		GadgetComboBoxAddEntry(comboBoxDetail, TheGameText->fetch("GUI:Low"), color);
		GadgetComboBoxAddEntry(comboBoxDetail, TheGameText->fetch("GUI:Medium"), color);
		GadgetComboBoxAddEntry(comboBoxDetail, TheGameText->fetch("GUI:High"), color);
		GadgetComboBoxAddEntry(comboBoxDetail, TheGameText->FETCH_OR_SUBSTITUTE("GUI:VeryHigh", L"Very High"), color);
		GadgetComboBoxAddEntry(comboBoxDetail, TheGameText->fetch("GUI:Custom"), color);
	}
	static_assert(STATIC_GAME_LOD_COUNT == 5, "Wrong combo box count");

	//Check if level was never set and default to setting most suitable for system.
	if (TheGameLODManager->getStaticLODLevel() == STATIC_GAME_LOD_UNKNOWN)
	{
		TheGameLODManager->setStaticLODLevel(TheGameLODManager->getRecommendedStaticLODLevel());
	}

	GadgetComboBoxSetSelectedPos(comboBoxDetail, (Int)TheGameLODManager->getStaticLODLevel());

	GadgetSliderSetPosition( sliderTextureResolution, 2-WW3D::Get_Texture_Reduction());

	GadgetCheckBoxSetChecked( check3DShadows, TheGlobalData->m_useShadowVolumes);

	GadgetCheckBoxSetChecked( check2DShadows, TheGlobalData->m_useShadowDecals);

	GadgetCheckBoxSetChecked( checkCloudShadows, TheGlobalData->m_useCloudMap);

	GadgetCheckBoxSetChecked( checkGroundLighting, TheGlobalData->m_useLightMap);

	GadgetCheckBoxSetChecked( checkSmoothWater, TheGlobalData->m_showSoftWaterEdge);

	GadgetCheckBoxSetChecked( checkExtraAnimations, !TheGlobalData->m_useDrawModuleLOD);

	GadgetCheckBoxSetChecked( checkNoDynamicLod, !TheGlobalData->m_enableDynamicLOD);

	GadgetCheckBoxSetChecked( checkHeatEffects, TheGlobalData->m_useHeatEffects);

	GadgetCheckBoxSetChecked( checkUnlockFps, !TheGlobalData->m_useFpsLimit);

	GadgetCheckBoxSetChecked( checkBuildingOcclusion, TheGlobalData->m_enableBehindBuildingMarkers);

	GadgetCheckBoxSetChecked( checkProps, TheGlobalData->m_useTrees);
	//checkProps->winEnable(false);	//gray out the option for now.

	GadgetSliderSetPosition( sliderParticleCap, TheGlobalData->m_maxParticleCount );

	//set language filter
	AsciiString languageFilter = (*pref)["LanguageFilter"];
	if (languageFilter == "true" )
	{
		GadgetCheckBoxSetChecked( checkLanguageFilter, true);
		TheWritableGlobalData->m_languageFilterPref = true;
	}
	else
	{
		GadgetCheckBoxSetChecked( checkLanguageFilter, false);
		TheWritableGlobalData->m_languageFilterPref = false;
	}

	//set replay camera
	if (pref->saveCameraInReplays())
	{
		GadgetCheckBoxSetChecked( checkSaveCamera, true);
		TheWritableGlobalData->m_saveCameraInReplay = true;
	}
	else
	{
		GadgetCheckBoxSetChecked( checkSaveCamera, false);
		TheWritableGlobalData->m_saveCameraInReplay = false;
	}
	if (pref->useCameraInReplays())
	{
		GadgetCheckBoxSetChecked( checkUseCamera, true);
		TheWritableGlobalData->m_useCameraInReplay = true;
	}
	else
	{
		GadgetCheckBoxSetChecked( checkUseCamera, false);
		TheWritableGlobalData->m_useCameraInReplay = false;
	}

	//set scroll options
	AsciiString test = (*pref)["DrawScrollAnchor"];
	DEBUG_LOG(("DrawScrollAnchor == [%s]", test.str()));
	if (test == "yes" || (test.isEmpty() && TheInGameUI->getDrawRMBScrollAnchor()))
	{
		GadgetCheckBoxSetChecked( checkDrawAnchor, true);
		TheInGameUI->setDrawRMBScrollAnchor(true);
	}
	else
	{
		GadgetCheckBoxSetChecked( checkDrawAnchor, false);
		TheInGameUI->setDrawRMBScrollAnchor(false);
	}
	test = (*pref)["MoveScrollAnchor"];
	DEBUG_LOG(("MoveScrollAnchor == [%s]", test.str()));
	if (test == "yes" || (test.isEmpty() && TheInGameUI->getMoveRMBScrollAnchor()))
	{
		GadgetCheckBoxSetChecked( checkMoveAnchor, true);
		TheInGameUI->setMoveRMBScrollAnchor(true);
	}
	else
	{
		GadgetCheckBoxSetChecked( checkMoveAnchor, false);
		TheInGameUI->setMoveRMBScrollAnchor(false);
	}

//	// Audio Init shiznat
//	GadgetCheckBoxSetChecked(checkAudioHardware, TheAudio->getHardwareAccelerated());
//	GadgetCheckBoxSetChecked(checkAudioSurround, TheAudio->getSpeakerSurround());

	// set the mouse mode
	GadgetCheckBoxSetChecked(checkAlternateMouse, TheGlobalData->m_useAlternateMouse);
	GadgetCheckBoxSetChecked(checkRetaliation, TheGlobalData->m_clientRetaliationModeEnabled);
	GadgetCheckBoxSetChecked( checkDoubleClickAttackMove, TheGlobalData->m_doubleClickAttackMove );
	if (checkCameraWASD)
		GadgetCheckBoxSetChecked( checkCameraWASD, TheGlobalData->m_cameraWASD );
	if (checkNewLight)
		GadgetCheckBoxSetChecked( checkNewLight, TheGlobalData->m_newLight );
	if (checkCameraDrag)
		GadgetCheckBoxSetChecked( checkCameraDrag, TheGlobalData->m_cameraDrag );

	// set scroll speed slider
	// TheSuperHackers @tweak xezon 11/07/2025 No longer sets the slider position if the user setting
	// is set beyond the slider limits. This gives the user more freedom to customize the scroll
	// speed. The slider value remains 0.
	Int scrollPos = (Int)(TheGlobalData->m_keyboardScrollFactor*100.0f);
	Int scrollMin, scrollMax;
	GadgetSliderGetMinMax( sliderScrollSpeed, &scrollMin, &scrollMax );
	if (scrollPos >= scrollMin && scrollPos <= scrollMax)
	{
		GadgetSliderSetPosition( sliderScrollSpeed, scrollPos );
	}
	DEBUG_LOG(("Scroll Speed %d", scrollPos));

 	// set volume sliders

	// set music volume slider
	GadgetSliderSetPosition( sliderMusicVolume, REAL_TO_INT(pref->getMusicVolume()) );

	//set SFX volume slider
	Real maxVolume = MAX( pref->getSoundVolume(), pref->get3DSoundVolume() );
	GadgetSliderSetPosition( sliderSFXVolume, REAL_TO_INT( maxVolume ) );

	//set voice volume slider
	GadgetSliderSetPosition( sliderVoiceVolume, REAL_TO_INT(pref->getSpeechVolume()) );

	// set the gamma slider
 	GadgetSliderSetPosition( sliderGamma, REAL_TO_INT(pref->getGammaValue()) );

	// show menu
	layout->hide( FALSE );

	// set keyboard focus to main parent
	NameKeyType parentID = TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:OptionsMenuParent" );
	GameWindow *parent = TheWindowManager->winGetWindowFromId( nullptr, parentID );
	TheWindowManager->winSetFocus( parent );

	if( (TheGameLogic->isInGame() && TheGameLogic->getGameMode() != GAME_SHELL) || TheGameSpyInfo )
	{
		// disable controls that you can't change the options for in game
		if (comboBoxLANIP)
			comboBoxLANIP->winEnable(FALSE);

		if (comboBoxOnlineIP)
			comboBoxOnlineIP->winEnable(FALSE);

		if (buttonFirewallRefresh)
			buttonFirewallRefresh->winEnable(FALSE);

		if (comboBoxDetail)
			comboBoxDetail->winEnable(FALSE);

		if (comboBoxResolution)
			comboBoxResolution->winEnable(FALSE);

		if (textEntryFirewallPortOverride)
			textEntryFirewallPortOverride->winEnable(FALSE);

//		if (checkAudioSurround)
//			checkAudioSurround->winEnable(FALSE);
//
//		if (checkAudioHardware)
//			checkAudioHardware->winEnable(FALSE);
	}


	styleOptions(parent);

	TheWindowManager->winSetModal(parent);
	ignoreSelected = FALSE;
}

//-------------------------------------------------------------------------------------------------
/** options menu shutdown method */
//-------------------------------------------------------------------------------------------------
void OptionsMenuShutdown( WindowLayout *layout, void *userData )
{
/* moved into the back button stuff
	if (pref)
	{
		pref->write();
		delete pref;
		pref = nullptr;
	}

	comboBoxIP = nullptr;

	// hide menu
	layout->hide( TRUE );

	// our shutdown is complete
	TheShell->shutdownComplete( layout );
*/

}

//-------------------------------------------------------------------------------------------------
/** options menu update method */
//-------------------------------------------------------------------------------------------------
void OptionsMenuUpdate( WindowLayout *layout, void *userData )
{

}

//-------------------------------------------------------------------------------------------------
/** Options menu input callback */
//-------------------------------------------------------------------------------------------------
WindowMsgHandledType OptionsMenuInput( GameWindow *window, UnsignedInt msg,
																			 WindowMsgData mData1, WindowMsgData mData2 )
{

	switch( msg )
	{

		// --------------------------------------------------------------------------------------------
		case GWM_CHAR:
		{
			UnsignedByte key = mData1;
			UnsignedByte state = mData2;

			switch( key )
			{

				// ----------------------------------------------------------------------------------------
				case KEY_ESC:
				{

					//
					// send a simulated selected event to the parent window of the
					// back/exit button
					//
					if( BitIsSet( state, KEY_STATE_UP ) )
					{
						NameKeyType buttonID = TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:ButtonBack" );
						GameWindow *button = TheWindowManager->winGetWindowFromId( window, buttonID );

						TheWindowManager->winSendSystemMsg( window, GBM_SELECTED,
																								(WindowMsgData)button, buttonID );

					}

					// don't let key fall through anywhere else
					return MSG_HANDLED;

				}

			}

		}

	}

	return MSG_IGNORED;

}

//-------------------------------------------------------------------------------------------------
/** options menu window system callback */
//-------------------------------------------------------------------------------------------------
WindowMsgHandledType OptionsMenuSystem( GameWindow *window, UnsignedInt msg,
																				WindowMsgData mData1, WindowMsgData mData2 )
{
	static NameKeyType buttonBack = NAMEKEY_INVALID;
	static NameKeyType buttonDefaults = NAMEKEY_INVALID;
	static NameKeyType buttonAccept = NAMEKEY_INVALID;
	static NameKeyType buttonReplayMenu = NAMEKEY_INVALID;
	static NameKeyType buttonKeyboardOptionsMenu = NAMEKEY_INVALID;

	switch( msg )
	{

		// --------------------------------------------------------------------------------------------
		case GWM_CREATE:
		{

			// get ids for our children controls
			buttonBack = TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:ButtonBack" );
			buttonDefaults = TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:ButtonDefaults" );
			buttonAccept = TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:ButtonAccept" );
			buttonKeyboardOptionsMenu = TheNameKeyGenerator->nameToKey( "OptionsMenu.wnd:ButtonKeyboardOptions" );

			break;

		}

		//---------------------------------------------------------------------------------------------
		case GWM_DESTROY:
		{

			break;

		}

		// --------------------------------------------------------------------------------------------
		case GWM_INPUT_FOCUS:
		{

			// if we're givin the opportunity to take the keyboard focus we must say we want it
			if( mData1 == TRUE )
				*(Bool *)mData2 = TRUE;

			return MSG_HANDLED;

		}

		//---------------------------------------------------------------------------------------------
		case GCM_SELECTED:
			{
				if(ignoreSelected)
					break;
				GameWindow *control = (GameWindow *)mData1;
				Int controlID = control->winGetWindowId();

				if (controlID == comboBoxDetailID)
				{
					if (s_optionsParent != nullptr)
					{
						showOptionsSection(s_section);
						break;
					}
					Int index;
					GadgetComboBoxGetSelectedPos( comboBoxDetail, &index );
					if(index != STATIC_GAME_LOD_CUSTOM)
						break;

					showAdvancedOptions();
				}
			break;
		}

		//---------------------------------------------------------------------------------------------
		case GBM_SELECTED:
		{
			if(ignoreSelected)
				break;
			GameWindow *control = (GameWindow *)mData1;
			Int controlID = control->winGetWindowId();

			if( selectOptionsSection( controlID ) )
				break;

			if( controlID == buttonBack )
			{
				// go back one screen
				//TheShell->pop();

				delete pref;
				pref = nullptr;

				comboBoxLANIP = nullptr;
				comboBoxOnlineIP = nullptr;

				if(GameSpyIsOverlayOpen(GSOVERLAY_OPTIONS))
					GameSpyCloseOverlay(GSOVERLAY_OPTIONS);
				else
				{
					DestroyOptionsLayout();
				}

			}
			else if (controlID == buttonAccept )
			{
				saveOptions();

				if (pref)
				{
					pref->write();
					delete pref;
					pref = nullptr;
				}

				comboBoxLANIP = nullptr;
				comboBoxOnlineIP = nullptr;

				if(!TheGameLogic->isInGame() || TheGameLogic->isInShellGame())
					destroyQuitMenu(); // if we're in a game, the change res then enter the same kind of game, we nee the quit menu to be gone.


				if(GameSpyIsOverlayOpen(GSOVERLAY_OPTIONS))
					GameSpyCloseOverlay(GSOVERLAY_OPTIONS);
				else
					DestroyOptionsLayout();

				if (dispChanged)
				{
					DoResolutionDialog();
				}
				else if (dispFailed)
				{
					TellResolutionFailed();
				}
				// Not both questions at once: the next start brings the language anyway.
				else if (s_textLanguageChanged)
				{
					extern void RestartGameForLanguage();
					MessageBoxYesNo(UnicodeString(MenuText::get(MenuText::LANGUAGE)), UnicodeString(MenuText::get(MenuText::LANGUAGE_RESTART)),
						RestartGameForLanguage, nullptr);
				}
				s_textLanguageChanged = FALSE;
				dispFailed = FALSE;

			}
			else if (controlID == buttonDefaults )
			{
				setDefaults();
			}
			else if (controlID == ButtonAdvancedAcceptID )
			{
				acceptAdvancedOptions();

			}
			else if (controlID == ButtonAdvancedCancelID )
			{
				cancelAdvancedOptions();
			}
			else if ( controlID == buttonKeyboardOptionsMenu )
			{
				TheShell->push( "Menus/KeyboardOptionsMenu.wnd" );
			}
			else if(controlID == checkDrawAnchorID )
      {
        if( GadgetCheckBoxIsChecked( control ) )
        {
          	TheInGameUI->setDrawRMBScrollAnchor(true);
          	(*pref)["DrawScrollAnchor"] = "yes";
        }
				else
        {
          	TheInGameUI->setDrawRMBScrollAnchor(false);
          	(*pref)["DrawScrollAnchor"] = "no";
        }
      }
			else if(controlID == checkMoveAnchorID )
      {
        if( GadgetCheckBoxIsChecked( control ) )
        {
          	TheInGameUI->setMoveRMBScrollAnchor(true);
          	(*pref)["MoveScrollAnchor"] = "yes";
        }
				else
        {
          	TheInGameUI->setMoveRMBScrollAnchor(false);
          	(*pref)["MoveScrollAnchor"] = "no";
        }
      }
			else if(controlID == checkSaveCameraID )
      {
        if( GadgetCheckBoxIsChecked( control ) )
        {
          	TheWritableGlobalData->m_saveCameraInReplay = true;
          	(*pref)["SaveCameraInReplays"] = "yes";
        }
				else
        {
          	TheWritableGlobalData->m_saveCameraInReplay = false;
          	(*pref)["SaveCameraInReplays"] = "no";
        }
      }
			else if(controlID == checkUseCameraID )
      {
        if( GadgetCheckBoxIsChecked( control ) )
        {
          	TheWritableGlobalData->m_useCameraInReplay = true;
          	(*pref)["UseCameraInReplays"] = "yes";
        }
				else
        {
          	TheWritableGlobalData->m_useCameraInReplay = false;
          	(*pref)["UseCameraInReplays"] = "no";
        }
      }
			else if (controlID == buttonFirewallRefreshID)
			{
				// setting the behavior to unknown will force the firewall helper to detect the firewall behavior
				// the next time we log into gamespy/WOL/whatever.
				char num[16];
				num[0] = 0;
				TheWritableGlobalData->m_firewallBehavior = FirewallHelperClass::FIREWALL_TYPE_UNKNOWN;
				itoa(TheGlobalData->m_firewallBehavior, num, 10);
				AsciiString numstr;
				numstr = num;
				(*pref)["FirewallBehavior"] = numstr;
			}
			break;

		}

		default:
			return MSG_IGNORED;

	}

	return MSG_HANDLED;

}
