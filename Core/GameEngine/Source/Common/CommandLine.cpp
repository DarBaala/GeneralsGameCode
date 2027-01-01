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


#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "Common/ArchiveFileSystem.h"
#include "Common/CommandLine.h"
#include "GameLogic/AIPathfind.h"
#include "GameLogic/Pathfinder/PathfindCellList.h"
#include "Common/CRCDebug.h"
#include "Common/GameChoice.h"
#include "Common/FrameRateLimit.h"
#include "Common/FrameProfile.h"
#include "Common/FrameShots.h"
#include "Common/LocalFileSystem.h"
#include "Common/version.h"
#include "Common/WorkingDirectory.h"
#include "GameNetwork/AdapterChoice.h"
#include "GameNetwork/NetworkSimulation.h"
#include "GameNetwork/RoomLink.h"
#include "Common/MatchLog.h"
#include "GameClient/ClientInstance.h"
#include "GameClient/TerrainVisual.h" // for TERRAIN_LOD_MIN definition
#include "GameClient/GameText.h"
#include "GameNetwork/NetworkDefs.h"




Bool TheDebugIgnoreSyncErrors = FALSE;
extern bool DX12Device_DebugLayer;
extern bool DX12Device_NoShaderCache;
extern bool DX12Device_Stats;
extern void DX12Device_Set_Debug_Log_Directory(const char * directory);

#ifdef DEBUG_CRC
Int TheCRCFirstFrameToLog = -1;
UnsignedInt TheCRCLastFrameToLog = 0xffffffff;
Bool g_keepCRCSaves = FALSE;
Bool g_saveDebugCRCPerFrame = FALSE;
AsciiString g_saveDebugCRCPerFrameDir;
Bool g_crcModuleDataFromLogic = FALSE;
Bool g_crcModuleDataFromClient = FALSE;
Bool g_verifyClientCRC = FALSE; // verify that GameLogic CRC doesn't change from client
Bool g_clientDeepCRC = FALSE;
Bool g_logObjectCRCs = FALSE;
#endif

#if defined(RTS_DEBUG)
extern Bool g_useStringFile;
#endif

// Retval is number of cmd-line args eaten
typedef Int (*FuncPtr)( char *args[], int num );

static const UnsignedByte F_NOCASE = 1; // Case-insensitive

struct CommandLineParam
{
	const char *name;
	FuncPtr func;
};

static void ConvertShortMapPathToLongMapPath(AsciiString &mapName)
{
	AsciiString path = mapName;
	AsciiString token;
	AsciiString actualpath;

	if (getFirstPathSeparator(path.str()) == nullptr)
	{
		DEBUG_CRASH(("Invalid map name %s", mapName.str()));
		return;
	}
	path.nextToken(&token, "\\/");
	while (!token.endsWithNoCase(".map") && (!token.isEmpty()))
	{
		actualpath.concat(token);
		actualpath.concat('\\');
		path.nextToken(&token, "\\/");
	}

	if (!token.endsWithNoCase(".map"))
	{
		DEBUG_CRASH(("Invalid map name %s", mapName.str()));
		return;
	}
	// remove the .map from the end.
	token.truncateBy(4);

	// TheSuperHackers @bugfix The long form <dir>\<name>\<name>.map is already complete. Expanding it again would
	// give <dir>\<name>\<name>\<name>.map, a map that does not exist.
	if (actualpath.isNotEmpty())
	{
		AsciiString lastDir = actualpath;
		lastDir.removeLastChar(); // the trailing separator
		const char *lastSeparator = lastDir.reverseFind('\\');
		const char *lastComponent = lastSeparator ? lastSeparator + 1 : lastDir.str();
		if (stricmp(lastComponent, token.str()) == 0)
		{
			actualpath.concat(token);
			actualpath.concat(".map");
			mapName = actualpath;
			return;
		}
	}

	actualpath.concat(token);
	actualpath.concat('\\');
	actualpath.concat(token);
	actualpath.concat(".map");

	mapName = actualpath;
}

//=============================================================================
//=============================================================================
Int parseNoLogOrCrash(char *args[], int)
{
	DEBUG_CRASH(("-NoLogOrCrash not supported in this build"));
	return 1;
}

//=============================================================================
//=============================================================================
Int parseWin(char *args[], int)
{
	TheWritableGlobalData->m_windowed = true;

	return 1;
}

//=============================================================================
//=============================================================================
// TheSuperHackers @feature The game renders with Direct3D 12. -dx12 is accepted and changes nothing.
Int parseDX12(char *args[], int)
{
	return 1;
}

// TheSuperHackers @info The Direct3D 8 renderer is being removed: its terrain and tree textures are gone, so -dx8 would
// start a broken renderer. It ends the game with a message (exit code 5) instead. Unattended runs (-shotFrames) get no
// dialog, only the exit code and the debug output.
Int parseDX8(char *args[], int)
{
	const char *message = "The Direct3D 8 renderer has been removed from this build.\nStart the game without -dx8.";
	OutputDebugStringA(message);
	Bool unattended = FALSE;
	for (int i = 1; i < __argc; ++i)
	{
		if (stricmp(__argv[i], "-shotFrames") == 0)
			unattended = TRUE;
	}
	if (!unattended)
		MessageBoxA(nullptr, message, "Command & Conquer", MB_OK | MB_ICONERROR);
	::ExitProcess(5);
	return 1;
}

//=============================================================================
//=============================================================================
// TheSuperHackers @feature -userDataDir <path>: use <path> as the user data folder (Options.ini, Replays,
// Save, Maps, MapCache, CrashDumps, Screenshots, FrameShots, dx12debug.log) instead of
// Documents\<UserDataLeafName>, for tests that must not touch the real settings. A relative path is
// resolved against the current directory at startup. The folder is created if missing.
static char s_userDataDirOverride[_MAX_PATH] = "";

const char * CommandLine::getUserDataDirOverride()
{
	return s_userDataDirOverride[0] != '\0' ? s_userDataDirOverride : nullptr;
}

static void createDirectoryPath(const char *path)
{
	char buffer[_MAX_PATH];
	strlcpy(buffer, path, ARRAY_SIZE(buffer));
	for (char *p = buffer; *p != '\0'; ++p)
	{
		if ((*p == '\\' || *p == '/') && p != buffer && *(p - 1) != ':' && *(p - 1) != '\\')
		{
			const char c = *p;
			*p = '\0';
			CreateDirectory(buffer, nullptr);
			*p = c;
		}
	}
	CreateDirectory(buffer, nullptr);
}

static bool setUserDataDirOverride(const char *path)
{
	char full[_MAX_PATH];
	const DWORD length = GetFullPathName(path, ARRAY_SIZE(full), full, nullptr);
	if (length == 0 || length >= ARRAY_SIZE(full) - 1)
	{
		return false;
	}
	if (full[length - 1] != '\\' && full[length - 1] != '/')
	{
		strlcat(full, "\\", ARRAY_SIZE(full));
	}
	createDirectoryPath(full);
	strlcpy(s_userDataDirOverride, full, ARRAY_SIZE(s_userDataDirOverride));
	return true;
}

// TheSuperHackers @bugfix The GlobalData constructor creates the user data folder, so the override has to be known
// before it runs, or a -userDataDir run would still create (and with Controlled Folder Access, touch) the default
// Documents folder. This looks for the option in the raw command line, in the order it is parsed later.
static void presetUserDataDirOverride()
{
	for (int arg = 1; arg + 1 < __argc; ++arg)
	{
		if (stricmp(__argv[arg], "-userDataDir") == 0)
		{
			setUserDataDirOverride(__argv[arg + 1]);
			++arg;
		}
	}
}

// TheSuperHackers @feature Archive list and registry switch of the self-contained folder (Generals Collection).
static char s_archiveListFile[_MAX_PATH] = "";
static bool s_archiveListChecked = false;

const char * CommandLine::getArchiveListFile()
{
	if (!s_archiveListChecked)
	{
		s_archiveListChecked = true;
#if RTS_GENERALS
		static const char listName[] = "Archives_Generals.txt";
#else
		static const char listName[] = "Archives_ZeroHour.txt";
#endif
		char exePath[_MAX_PATH];
		const DWORD len = GetModuleFileName(nullptr, exePath, ARRAY_SIZE(exePath));
		if (len > 0 && len < ARRAY_SIZE(exePath))
		{
			char *lastSeparator = strrchr(exePath, '\\');
			if (lastSeparator != nullptr)
			{
				lastSeparator[1] = '\0';
				strlcat(exePath, listName, ARRAY_SIZE(exePath));
				if (GetFileAttributes(exePath) != INVALID_FILE_ATTRIBUTES)
				{
					strlcpy(s_archiveListFile, exePath, ARRAY_SIZE(s_archiveListFile));
				}
			}
		}
	}
	return s_archiveListFile[0] != '\0' ? s_archiveListFile : nullptr;
}

bool CommandLine::isRegistryDisabled()
{
	static int s_state = -1;
	if (s_state < 0)
	{
		s_state = (getArchiveListFile() != nullptr) ? 1 : 0;
		for (int arg = 1; arg < __argc && s_state == 0; ++arg)
		{
			if (stricmp(__argv[arg], "-noRegistry") == 0)
			{
				s_state = 1;
			}
		}
	}
	return s_state == 1;
}

// TheSuperHackers @feature -noRegistry: no registry key of the game is read or written. The state is taken from the raw
// command line by CommandLine::isRegistryDisabled(), so it already holds when GlobalData is created.
Int parseNoRegistry(char *[], int)
{
	return 1;
}

bool CommandLine::isAudioLogEnabled()
{
	static int s_state = -1;
	if (s_state < 0)
	{
		s_state = 0;
		for (int arg = 1; arg < __argc && s_state == 0; ++arg)
		{
			if (stricmp(__argv[arg], "-audioLog") == 0)
			{
				s_state = 1;
			}
		}
	}
	return s_state == 1;
}

bool CommandLine::isAudioLenDumpEnabled()
{
	static int s_state = -1;
	if (s_state < 0)
	{
		s_state = 0;
		for (int arg = 1; arg < __argc && s_state == 0; ++arg)
		{
			if (stricmp(__argv[arg], "-audioLenDump") == 0)
			{
				s_state = 1;
			}
		}
	}
	return s_state == 1;
}

Int parseAudioLenDump(char *[], int)
{
	return 1;
}

const char * CommandLine::getAudioDevice()
{
	static int s_state = -1;
	static const char *s_device = nullptr;
	if (s_state < 0)
	{
		s_state = 0;
		for (int arg = 1; arg + 1 < __argc; ++arg)
		{
			if (stricmp(__argv[arg], "-audio") == 0)
			{
				s_device = __argv[arg + 1];
				s_state = 1;
				break;
			}
		}
	}
	return s_device;
}

// TheSuperHackers @feature -audio <device>: see CommandLine::getAudioDevice(). Parsed from the raw command line; this
// entry only makes the option and its value known.
Int parseAudioDevice(char *[], int num)
{
	return num > 1 ? 2 : 1;
}

bool CommandLine::getAudioTestDeviceLoss(Real *lossAfterSeconds, Real *backAfterSeconds)
{
	for (int arg = 1; arg + 1 < __argc; ++arg)
	{
		if (stricmp(__argv[arg], "-audioTestDeviceLoss") == 0)
		{
			float a = 0.0f, b = -1.0f;
			const int n = sscanf(__argv[arg + 1], "%f,%f", &a, &b);
			if (n >= 1 && a > 0.0f)
			{
				*lossAfterSeconds = a;
				*backAfterSeconds = n >= 2 && b >= 0.0f ? b : -1.0f;
				return true;
			}
			return false;
		}
	}
	return false;
}

// TheSuperHackers @feature -audioTestDeviceLoss A[,B]: see CommandLine::getAudioTestDeviceLoss(). Parsed from the raw
// command line; this entry only makes the option and its value known.
Int parseAudioTestDeviceLoss(char *[], int num)
{
	return num > 1 ? 2 : 1;
}

#if RTS_NETWORK_SIMULATION
bool CommandLine::getAudioTestFault(Real *afterSeconds, Int *count, Real *everySeconds, Int *kind)
{
	for (int arg = 1; arg + 1 < __argc; ++arg)
	{
		if (stricmp(__argv[arg], "-audioTestFault") == 0)
			return sscanf(__argv[arg + 1], "%f,%d,%f,%d", afterSeconds, count, everySeconds, kind) == 4;
	}
	return false;
}

// Parsed from the raw command line; this entry only makes the option and its value known.
Int parseAudioTestFault(char *[], int num)
{
	return num > 1 ? 2 : 1;
}
#endif

// TheSuperHackers @feature -audioLog: see CommandLine::isAudioLogEnabled(). Parsed from the raw command line; this entry only
// makes the option known.
Int parseAudioLog(char *[], int)
{
	return 1;
}

// TheSuperHackers @feature -stateTrace and -stateTraceCalls A-B: see StateTrace.h. Read from the raw command line when the
// program starts; these entries only make the options (and the range) known.
Int parseStateTrace(char *[], int)
{
	return 1;
}

Int parseStateTraceCalls(char *[], int num)
{
	return num > 1 ? 2 : 1;
}

// TheSuperHackers @feature -game contra|original: start that game without the choice window.
Int parseGame(char *args[], int num)
{
	return (num > 1 && GameChoice::setFromCommandLine(args[1])) ? 2 : 1;
}

// TheSuperHackers @feature -switchFrom <process id>: given by the other game when the player changes the game in the main menu.
Int parseSwitchFrom(char *args[], int num)
{
	if (num <= 1)
		return 1;
	GameChoice::setSwitchFrom(args[1]);
	return 2;
}

Int parseUserDataDir(char *args[], int num)
{
	if (num > 1)
	{
		if (!setUserDataDirOverride(args[1]))
		{
			return 2;
		}

		// GlobalData was created before this, with the override already preset from the raw command line.
		TheWritableGlobalData->setPath_UserData(s_userDataDirOverride);
		// -dx12debug may have been parsed before this option.
		if (DX12Device_DebugLayer)
		{
			DX12Device_Set_Debug_Log_Directory(s_userDataDirOverride);
		}
		return 2;
	}
	return 1;
}

// TheSuperHackers @feature Compile every Direct3D 12 shader instead of using the shader cache.
Int parseNoShaderCache(char *args[], int)
{
	DX12Device_NoShaderCache = true;

	return 1;
}

// Write the time of the frame stages to perf.csv, see FrameProfile.
Int parsePerfLog(char *[], int)
{
	FrameProfile::enable();

	return 1;
}

// TheSuperHackers @feature -warmFileCache 0|1: read the archives once in the background (see FileCacheWarmer). Wins over Options.ini.
Int parseWarmFileCache(char *args[], int num)
{
	if (num > 1)
	{
		TheWritableGlobalData->m_warmFileCacheCommandLine = atoi(args[1]) != 0 ? 1 : 0;
		TheWritableGlobalData->m_warmFileCache = TheWritableGlobalData->m_warmFileCacheCommandLine == 1;
	}
	return 2;
}

// TheSuperHackers @feature -preloadAssets 0|1: load the models and textures of the map's factions on the loading screen. Wins over Options.ini.
Int parsePreloadAssets(char *args[], int num)
{
	if (num > 1)
	{
		TheWritableGlobalData->m_preloadAssetsCommandLine = atoi(args[1]) != 0 ? 1 : 0;
		TheWritableGlobalData->m_preloadAssets = TheWritableGlobalData->m_preloadAssetsCommandLine == 1;
	}
	return 2;
}

// Test only: made-up menu clicks for freeze measurements, see FrameProfile::setTest. Turns -perfLog on.
Int parseHitchTest(char *args[], int num)
{
	if (num > 1)
	{
		FrameProfile::enable();
		FrameProfile::setTest(args[1]);
	}
	return 2;
}

// Test only: the sound is decoded and mixed as usual, then silence goes to the device, see FrameProfile::muteOutput.
Int parseMuteOutput(char *[], int)
{
	FrameProfile::muteOutput();
	return 1;
}

// Allow this copy to run next to another one, for tests on one computer.
Int parseMultiInstance(char *[], int)
{
	rts::ClientInstance::setMultiInstance(TRUE);

	return 1;
}

// TheSuperHackers @feature Write the Direct3D 12 performance counters to dx12stats.log in the user data
// folder, without the debug layer.
Int parseDX12Stats(char *args[], int)
{
	DX12Device_Stats = true;

	return 1;
}

Int parseDX12Debug(char *args[], int)
{
	DX12Device_DebugLayer = true;
	DX12Device_Set_Debug_Log_Directory(TheGlobalData->getPath_UserData().str());

	return 1;
}

//=============================================================================
//=============================================================================
Int parseNoMusic(char *args[], int)
{
	TheWritableGlobalData->m_musicOn = false;

	return 1;
}


//=============================================================================
//=============================================================================
Int parseNoVideo(char *args[], int)
{
	TheWritableGlobalData->m_videoOn = false;

	return 1;
}

//=============================================================================
//=============================================================================
// The FPU preserve flag only applied to Direct3D 8 device creation; the option is accepted and does nothing.
Int parseFPUPreserve(char *args[], int argc)
{
	return 2;
}

//=============================================================================
//=============================================================================
Int parseUseWaveEditor(char *args[], int num)
{
	TheWritableGlobalData->m_usingWaterTrackEditor = TRUE;

	return 1;
}

//=============================================================================
//=============================================================================
Int parseFullViewport(char *args[], int num)
{
	TheWritableGlobalData->m_viewportHeightScale = 1.0f;

	return 1;
}

#if defined(RTS_DEBUG)

//=============================================================================
//=============================================================================
Int parseUseCSF(char *args[], int)
{
	g_useStringFile = FALSE;
	return 1;
}

//=============================================================================
//=============================================================================
Int parseNoInputDisable(char *args[], int)
{
	TheWritableGlobalData->m_disableScriptedInputDisabling = true;

	return 1;
}

//=============================================================================
//=============================================================================
Int parseNoFade(char *args[], int)
{
	TheWritableGlobalData->m_disableCameraFade = true;

	return 1;
}

//=============================================================================
//=============================================================================
Int parseNoMilCap(char *args[], int)
{
	TheWritableGlobalData->m_disableMilitaryCaption = true;

	return 1;
}
#endif // RTS_DEBUG

//=============================================================================
//=============================================================================
Int parseDebugCRCFromFrame(char *args[], int argc)
{
#ifdef DEBUG_CRC
	if (argc > 1)
	{
		TheCRCFirstFrameToLog = atoi(args[1]);
	}
#endif
	return 2;
}

//=============================================================================
//=============================================================================
Int parseDebugCRCUntilFrame(char *args[], int argc)
{
#ifdef DEBUG_CRC
	if (argc > 1)
	{
		TheCRCLastFrameToLog = atoi(args[1]);
	}
#endif
	return 2;
}

//=============================================================================
//=============================================================================
Int parseKeepCRCSave(char *args[], int argc)
{
#ifdef DEBUG_CRC
	g_keepCRCSaves = TRUE;
#endif
	return 1;
}

//=============================================================================
//=============================================================================
Int parseSaveDebugCRCPerFrame(char* args[], int argc)
{
#ifdef DEBUG_CRC
	if (argc > 1)
	{
		g_saveDebugCRCPerFrame = TRUE;
		g_saveDebugCRCPerFrameDir = args[1];
		if (TheCRCFirstFrameToLog == -1)
			TheCRCFirstFrameToLog = 0;
	}
#endif
	return 2;
}

//=============================================================================
//=============================================================================
Int parseCRCLogicModuleData(char *args[], int argc)
{
#ifdef DEBUG_CRC
	g_crcModuleDataFromLogic = TRUE;
#endif
	return 1;
}

//=============================================================================
//=============================================================================
Int parseCRCClientModuleData(char *args[], int argc)
{
#ifdef DEBUG_CRC
	g_crcModuleDataFromClient = TRUE;
#endif
	return 1;
}

//=============================================================================
//=============================================================================
Int parseClientDeepCRC(char *args[], int argc)
{
#ifdef DEBUG_CRC
	g_clientDeepCRC = TRUE;
#endif
	return 1;
}

//=============================================================================
//=============================================================================
Int parseVerifyClientCRC(char *args[], int argc)
{
#ifdef DEBUG_CRC
	g_verifyClientCRC = TRUE;
#endif
	return 1;
}

//=============================================================================
//=============================================================================
Int parseLogObjectCRCs(char *args[], int argc)
{
#ifdef DEBUG_CRC
	g_logObjectCRCs = TRUE;
#endif
	return 1;
}

//=============================================================================
//=============================================================================
Int parseNetCRCInterval(char *args[], int argc)
{
#if defined(DEBUG_CRC) && !RETAIL_COMPATIBLE_NETWORKING
	if (argc > 1)
	{
		NET_CRC_INTERVAL = atoi(args[1]);
	}
#endif
	return 2;
}

//=============================================================================
//=============================================================================
Int parseReplayCRCInterval(char *args[], int argc)
{
#ifdef DEBUG_CRC
	if (argc > 1)
	{
		REPLAY_CRC_INTERVAL = atoi(args[1]);
	}
#endif
	return 2;
}

//=============================================================================
//=============================================================================
Int parseNoDraw(char *args[], int argc)
{
#ifdef DEBUG_CRC
	TheWritableGlobalData->m_noDraw = TRUE;
#endif
	return 1;
}

#if defined(RTS_DEBUG)

//=============================================================================
//=============================================================================
Int parseLogToConsole(char *args[], int)
{
#ifdef ALLOW_DEBUG_UTILS
	DebugSetFlags(DebugGetFlags() | DEBUG_FLAG_LOG_TO_CONSOLE);
#endif
	return 1;
}

#endif // RTS_DEBUG

//=============================================================================
//=============================================================================
Int parseNoAudio(char *args[], int)
{
	TheWritableGlobalData->m_audioOn = false;
	TheWritableGlobalData->m_speechOn = false;
	TheWritableGlobalData->m_soundsOn = false;
	TheWritableGlobalData->m_musicOn = false;
	// TheSuperHackers @bugfix DarBaala 26/12/2026 The flags above only stop new sounds of the categories at AudioManager::addAudioEvent;
	// the miniaudio device stays open, and sound was heard from test copies with -noaudio. The device gets silence as with -muteOutput.
	FrameProfile::muteOutput();

	return 1;
}

//=============================================================================
//=============================================================================
Int parseNoWin(char *args[], int)
{
	TheWritableGlobalData->m_windowed = false;

	return 1;
}

Int parseFullVersion(char *args[], int num)
{
	if (TheVersion && num > 1)
	{
		TheVersion->setShowFullVersion(atoi(args[1]) != 0);
	}
	return 1;
}

Int parseNoShadows(char *args[], int)
{
	TheWritableGlobalData->m_useShadowVolumes = false;
	TheWritableGlobalData->m_useShadowDecals = false;

	return 1;
}

Int parseMapName(char *args[], int num)
{
	if (num == 2)
	{
		TheWritableGlobalData->m_mapName.set( args[ 1 ] );
		ConvertShortMapPathToLongMapPath(TheWritableGlobalData->m_mapName);
	}
	return 1;
}

Int parseHeadless(char *args[], int num)
{
	TheWritableGlobalData->m_headless = TRUE;
	TheWritableGlobalData->m_playIntro = FALSE;
	TheWritableGlobalData->m_playSizzle = FALSE;

	// TheSuperHackers @fix bobtista 03/02/2026 Set DX8Wrapper_IsWindowed to false in headless
	// mode so that ignoringAsserts() works correctly throughout the entire process lifetime,
	// including during shutdown after TheGlobalData has been destroyed.
	extern bool DX8Wrapper_IsWindowed;
	DX8Wrapper_IsWindowed = false;

	// TheSuperHackers @fix A headless copy never takes the primary instance, so the player can always start the game beside tests.
	rts::ClientInstance::setMultiInstance(TRUE);
	rts::ClientInstance::skipPrimaryInstance();

	return 1;
}

Int parseReplay(char *args[], int num)
{
	if (num > 1)
	{
		TheWritableGlobalData->m_simulateReplays.push_back(args[1]);

		TheWritableGlobalData->m_playIntro = FALSE;
		TheWritableGlobalData->m_playSizzle = FALSE;
		TheWritableGlobalData->m_shellMapOn = FALSE;

		// Make replay playback possible while other clients (possible retail) are running
		rts::ClientInstance::setMultiInstance(TRUE);
		rts::ClientInstance::skipPrimaryInstance();

		return 2;
	}
	return 1;
}

Int parseJobs(char *args[], int num)
{
	if (num > 1)
	{
		TheWritableGlobalData->m_simulateReplayJobs = atoi(args[1]);
		if (TheGlobalData->m_simulateReplayJobs < SIMULATE_REPLAYS_SEQUENTIAL || TheGlobalData->m_simulateReplayJobs == 0)
		{
			printf("Invalid number of jobs: %d\n", TheGlobalData->m_simulateReplayJobs);
			exit(1);
		}
		return 2;
	}
	return 1;
}

Int parseUseCwd(char *[], int)
{
	// -useCwd restores the startup working directory.
	rts::WorkingDirectory::setStartupWorkingDirectory();
	return 1;
}

Int parseSetCwd(char *args[], int num)
{
	// -setCwd <path> overrides the working directory.
	if (num > 1)
	{
		rts::WorkingDirectory::setCustomWorkingDirectory(args[1]);
		return 2;
	}
	return 1;
}

Int parseXRes(char *args[], int num)
{
	if (num > 1)
	{
		TheWritableGlobalData->m_xResolution = atoi(args[1]);
		return 2;
	}
	return 1;
}

Int parseYRes(char *args[], int num)
{
	if (num > 1)
	{
		TheWritableGlobalData->m_yResolution = atoi(args[1]);
		return 2;
	}
	return 1;
}

#if defined(RTS_DEBUG)
//=============================================================================
//=============================================================================
Int parseLatencyAverage(char *args[], int num)
{
	if (num > 1)
	{
		TheWritableGlobalData->m_latencyAverage = atoi(args[1]);
	}
	return 2;
}

//=============================================================================
//=============================================================================
Int parseLatencyAmplitude(char *args[], int num)
{
	if (num > 1)
	{
		TheWritableGlobalData->m_latencyAmplitude = atoi(args[1]);
	}
	return 2;
}

//=============================================================================
//=============================================================================
Int parseLatencyPeriod(char *args[], int num)
{
	if (num > 1)
	{
		TheWritableGlobalData->m_latencyPeriod = atoi(args[1]);
	}
	return 2;
}

//=============================================================================
//=============================================================================
Int parseLatencyNoise(char *args[], int num)
{
	if (num > 1)
	{
		TheWritableGlobalData->m_latencyNoise = atoi(args[1]);
	}
	return 2;
}

//=============================================================================
//=============================================================================
Int parsePacketLoss(char *args[], int num)
{
	if (num > 1)
	{
		TheWritableGlobalData->m_packetLoss = atoi(args[1]);
	}
	return 2;
}

//=============================================================================
//=============================================================================
Int parseLowDetail(char *args[], int num)
{
	TheWritableGlobalData->m_terrainLOD = TERRAIN_LOD_MIN;

	return 1;
}

//=============================================================================
//=============================================================================
Int parseNoDynamicLOD(char *args[], int num)
{
	TheWritableGlobalData->m_enableDynamicLOD = FALSE;

	return 1;
}

//=============================================================================
//=============================================================================
Int parseNoStaticLOD(char *args[], int num)
{
	TheWritableGlobalData->m_enableStaticLOD = FALSE;

	return 1;
}

//=============================================================================
Int parseNoViewLimit(char *args[], int)
{
	TheWritableGlobalData->m_useCameraConstraints = FALSE;

	return 1;
}

Int parseWireframe(char *args[], int)
{
	TheWritableGlobalData->m_wireframe = TRUE;

	return 1;
}

Int parseShowCollision(char *args[], int)
{
	TheWritableGlobalData->m_showCollisionExtents = TRUE;

	return 1;
}

Int parseNoShowClientPhysics(char *args[], int)
{
	TheWritableGlobalData->m_showClientPhysics = FALSE;

	return 1;
}

Int parseShowTerrainNormals(char *args[], int)
{
	TheWritableGlobalData->m_showTerrainNormals = TRUE;

	return 1;
}

Int parseStateMachineDebug(char *args[], int)
{
	TheWritableGlobalData->m_stateMachineDebug = TRUE;

	return 1;
}

Int parseJabber(char *args[], int)
{
	TheWritableGlobalData->m_jabberOn = TRUE;

	return 1;
}

Int parseMunkee(char *args[], int)
{
	TheWritableGlobalData->m_munkeeOn = TRUE;

	return 1;
}
#endif // defined(RTS_DEBUG)

Int parseScriptDebug(char *args[], int)
{
	TheWritableGlobalData->m_scriptDebug = TRUE;
	TheWritableGlobalData->m_winCursors = TRUE;

	return 1;
}

Int parseParticleEdit(char *args[], int)
{
	TheWritableGlobalData->m_particleEdit = TRUE;
	TheWritableGlobalData->m_winCursors = TRUE;
	TheWritableGlobalData->m_windowed = TRUE;

	return 1;
}


Int parseBuildMapCache(char *args[], int)
{
	TheWritableGlobalData->m_buildMapCache = true;

	return 1;
}


#if defined(RTS_DEBUG) || defined(_ALLOW_DEBUG_CHEATS_IN_RELEASE)
Int parsePreload( char *args[], int num )
{
	TheWritableGlobalData->m_preloadAssets = TRUE;

	return 1;
}
#endif


#if defined(RTS_DEBUG)
Int parseDisplayDebug(char *args[], int)
{
	TheWritableGlobalData->m_displayDebug = TRUE;

	return 1;
}


Int parsePreloadEverything( char *args[], int num )
{
	TheWritableGlobalData->m_preloadAssets = TRUE;
	TheWritableGlobalData->m_preloadEverything = TRUE;

	return 1;
}

Int parseLogAssets( char *args[], int num )
{
	FILE *logfile=fopen("PreloadedAssets.txt","w");
	if (logfile)	//clear the file
		fclose(logfile);
	TheWritableGlobalData->m_preloadReport = TRUE;

	return 1;
}

/// begin stuff for VTUNE
Int parseVTune ( char *args[], int num )
{
	TheWritableGlobalData->m_vTune = TRUE;

	return 1;
}
/// end stuff for VTUNE

#endif // defined(RTS_DEBUG)

Int parseLoadSave(char *args[], int num)
{
	if (num > 1)
	{
		TheWritableGlobalData->m_loadSaveGame = args[1];
		TheWritableGlobalData->m_shellMapOn = FALSE;
		TheWritableGlobalData->m_playIntro = FALSE;
		TheWritableGlobalData->m_playSizzle = FALSE;

		return 2;
	}
	return 1;
}

// TheSuperHackers @feature Available in Release too. Sets the render FPS limit only (0 is no limit, otherwise
// 30..1000, same as Options.ini RenderFpsLimit, which it overrides). It must not write m_framesPerSecondLimit:
// that is the GameData.ini nominal game rate, and network games use it as the upper clamp of the logic frame rate
// (ConnectionManager::updateRunAhead), so changing it per client would break equal timing in LAN games.
// Network games disable the render limit themselves.
Int parseFPSLimit(char *args[], int num)
{
	if (num > 1)
	{
		const Int limit = RenderFpsPreset::parseUserLimit(args[1]);
		if (limit >= 0)
		{
			TheWritableGlobalData->m_renderFpsLimit = limit;
		}
	}
	return 2;
}

// TheSuperHackers @feature Available in Release too. Starts the given map as a single player game and quits
// when it ends, for unattended test runs.
Int parseFile(char *args[], int num)
{
	if (num > 1)
	{
		TheWritableGlobalData->m_initialFile = args[1];
		ConvertShortMapPathToLongMapPath(TheWritableGlobalData->m_initialFile);
	}
	return 2;
}

// TheSuperHackers @feature Available in Release too. Starts a skirmish on the given map with no menus: computer players
// fight, the local player watches as an observer, and the game quits when the match ends. The map takes the same short or
// long form as -file. See StartCommandLineSkirmish.
Int parseSkirmish(char *args[], int num)
{
	if (num > 1)
	{
		TheWritableGlobalData->m_initialFile = args[1];
		ConvertShortMapPathToLongMapPath(TheWritableGlobalData->m_initialFile);
		TheWritableGlobalData->m_initialFileIsSkirmish = TRUE;
		return 2;
	}
	return 1;
}

// TheSuperHackers @feature Number of computer players for -skirmish, 1 to 7 (default 2), limited by the map's start positions.
Int parseSkirmishAI(char *args[], int num)
{
	if (num > 1)
	{
		TheWritableGlobalData->m_skirmishAICount = clamp(1, atoi(args[1]), MAX_SLOTS - 1);
		return 2;
	}
	return 1;
}

// TheSuperHackers @feature Computer player level for -skirmish: easy, medium or hard (default hard).
Int parseSkirmishLevel(char *args[], int num)
{
	if (num > 1)
	{
		if (stricmp(args[1], "easy") == 0)
			TheWritableGlobalData->m_skirmishAILevel = 0;
		else if (stricmp(args[1], "medium") == 0)
			TheWritableGlobalData->m_skirmishAILevel = 1;
		else if (stricmp(args[1], "hard") == 0)
			TheWritableGlobalData->m_skirmishAILevel = 2;
		return 2;
	}
	return 1;
}

// TheSuperHackers @feature Save the rendered image at the given logic frames, see FrameShots.
Int parseShotFrames(char *args[], int num)
{
	if (num > 1)
	{
		FrameShots::setFrames(args[1]);
		return 2;
	}
	return 1;
}

// TheSuperHackers @feature Write a test save game at the given logic frames, see FrameShots::setSaveFrames.
Int parseSaveFrames(char *args[], int num)
{
	if (num > 1)
	{
		FrameShots::setSaveFrames(args[1]);
		return 2;
	}
	return 1;
}

Int parseReloadFrame(char *args[], int num)
{
	if (num > 1)
	{
		FrameShots::setReloadFrame((UnsignedInt)atoi(args[1]));
		return 2;
	}
	return 1;
}

Int parseLanTest(char *args[], int num)
{
	if (num > 1)
	{
		FrameShots::setLanTest(args[1]);
		return 2;
	}
	return 1;
}

Int parseDesyncFrames(char *args[], int num)
{
	if (num > 1)
	{
		FrameShots::setDesyncFrames(args[1]);
		return 2;
	}
	return 1;
}

Int parseDesyncKind(char *args[], int num)
{
	if (num > 1)
	{
		FrameShots::setDesyncKinds(args[1]);
		return 2;
	}
	return 1;
}

Int parseSpotSetup(char *args[], int num)
{
	if (num > 1)
	{
		FrameShots::setSpotSetupFrame((UnsignedInt)atoi(args[1]));
		return 2;
	}
	return 1;
}

// TheSuperHackers @performance -openListIndex 0 turns the cost index of the pathfinder's open list off (for comparisons).
// The results are the same either way.
Int parseOpenListIndex(char *args[], int num)
{
	if (num > 1)
	{
#if !RETAIL_COMPATIBLE_PATHFINDING
		PathfindCellList::setCostIndexAllowed(atoi(args[1]) != 0);
#endif
		return 2;
	}
	return 1;
}

// TheSuperHackers @performance -movementMemo 0 turns off keeping the movement checks of a pathfinder search (for comparisons).
// The results are the same either way.
Int parseMovementMemo(char *args[], int num)
{
	if (num > 1)
	{
		Pathfinder::setMovementMemoAllowed(atoi(args[1]) != 0);
		return 2;
	}
	return 1;
}

Int parseLanTestAI(char *args[], int num)
{
	FrameShots::setLanTestAI();
	return 1;
}

Int parseSoak(char *args[], int num)
{
	if (num > 1)
	{
		FrameShots::setSoak(args[1]);
		return 2;
	}
	return 1;
}

Int parseSkirmishSides(char *args[], int num)
{
	if (num > 1)
	{
		FrameShots::setSkirmishSides(args[1]);
		return 2;
	}
	return 1;
}

Int parseCrashTest(char *args[], int num)
{
	if (num > 1)
	{
		FrameShots::setCrashTest(args[1]);
		return 2;
	}
	return 1;
}

Int parseStartTest(char *args[], int num)
{
	if (num > 1)
	{
		FrameShots::setStartTest(args[1]);
		return 2;
	}
	return 1;
}

Int parseRecoilTest(char *args[], int num)
{
	if (num > 1)
	{
		FrameShots::setRecoilTestFrame((UnsignedInt)atoi(args[1]));
		return 2;
	}
	return 1;
}

Int parseSpotTest(char *args[], int num)
{
	if (num > 1)
	{
		FrameShots::setSpotTestFrames(args[1]);
		return 2;
	}
	return 1;
}

Int parseSpotTestAfter(char *args[], int num)
{
	if (num > 1)
	{
		FrameShots::setSpotTestAfter(args[1]);
		return 2;
	}
	return 1;
}

// Tests the choice of the LAN address with made-up adapter lists, prints the cases and ends with 0 when all are right.
Int parseAdapterSelfTest(char *args[], int num)
{
	exit(AdapterChoice::runSelfTest() ? 0 : 1);
	return 1;
}

#if RTS_NETWORK_SIMULATION
// Test builds only: a bad network for this copy, see NetworkSimulation.h.
Int parseNetSim(char *args[], int num)
{
	if (num > 1)
	{
		NetworkSimulation::setOptions(args[1]);
		return 2;
	}
	return 1;
}
#endif

Int parseSpotSelfTest(char *args[], int num)
{
	FrameShots::setSpotSelfTest(TRUE);
	return 1;
}

Int parseSpotTestStop(char *args[], int num)
{
	if (num > 1)
	{
		FrameShots::setSpotTestStop(args[1]);
		return 2;
	}
	return 1;
}

Int parseLanLoss(char *args[], int num)
{
	if (num > 1)
	{
		FrameShots::setTestPacketLoss(atoi(args[1]));
		return 2;
	}
	return 1;
}

// TheSuperHackers @feature Test only: the writer of the match log waits this long before each disk write (a slow disk).
Int parseLogDelay(char *args[], int num)
{
	if (num > 1)
	{
		MatchLog::setTestDelay(atoi(args[1]));
		return 2;
	}
	return 1;
}

// TheSuperHackers @feature Test only: at logic frame F the main thread stops for S seconds, for the watchdog (-testHang F:S).
// With F:S:D it stops D seconds after frame F was reached, also when the frame stands (a long frame in the middle of a stall).
UnsignedInt TheTestHangFrame = 0;
Int TheTestHangSeconds = 0;
Int TheTestHangDelay = 0;
Int parseTestHang(char *args[], int num)
{
	if (num > 1)
	{
		unsigned f = 0;
		int s = 0;
		int d = 0;
		if (sscanf(args[1], "%u:%d:%d", &f, &s, &d) >= 2)
		{
			TheTestHangFrame = f;
			TheTestHangSeconds = s;
			TheTestHangDelay = d;
		}
		return 2;
	}
	return 1;
}

// TheSuperHackers @test -rejoin: with -lanTest, the copy starts from its return file instead of a new match (see MatchReturn).
Bool TheTestRejoin = FALSE;
Int parseTestRejoin(char *args[], int num)
{
	TheTestRejoin = TRUE;
	return 1;
}

// TheSuperHackers @feature DarBaala 26/12/2026 -roomHelper <command line>: the helper program of the rooms instead of
// NMTEGRooms.exe next to the game (tests: the fake helper). -roomConfig <path>: given to the helper as --config.
Int parseRoomHelper(char *args[], int num)
{
	if (num > 1)
	{
		RoomLink::setHelperCommand(args[1]);
		return 2;
	}
	return 1;
}

Int parseRoomConfig(char *args[], int num)
{
	if (num > 1)
	{
		RoomLink::setHelperConfig(args[1]);
		return 2;
	}
	return 1;
}

// TheSuperHackers @test -roomTest: with -lanTest, the copies meet in a room of the helper first (slot 0 creates it, the others
// join with the code that the helper gives for tests) and the match runs through the helper. The slots follow the numbers.
Bool TheTestRoom = FALSE;
AsciiString TheTestRoomCode;
Int parseTestRoom(char *args[], int num)
{
	TheTestRoom = TRUE;
	if (num > 1 && args[1][0] != '-')
	{
		TheTestRoomCode = args[1];
		return 2;
	}
	return 1;
}

// TheSuperHackers @test -roomCodeField <code>: the rooms screen starts with this code in its field (pictures of the screen).
AsciiString TheTestRoomCodeField;
Int parseTestRoomCodeField(char *args[], int num)
{
	if (num > 1)
	{
		TheTestRoomCodeField = args[1];
		return 2;
	}
	return 1;
}

// TheSuperHackers @test -lanLobby: with -lanTest, the copy opens the LAN lobby with its test address instead of a match.
Bool TheTestLanLobby = FALSE;
Int parseTestLanLobby(char *args[], int num)
{
	TheTestLanLobby = TRUE;
	return 1;
}

#if RTS_NETWORK_SIMULATION
// TheSuperHackers @test -lanTestNoMap <players>:<files>:<ms>: with -lanTest, these players (bits) do not have the map and get it from the
// host before the match. <files> is what the host has beside the map (its map contents mask), <ms> the time one pass of the loop takes.
Int TheTestNoMapPlayers = 0;
Int TheTestNoMapFiles = 0;
Int parseTestNoMap(char *args[], int num)
{
	extern Int TheTestMapDrawTime;
	if (num > 1)
	{
		sscanf(args[1], "%d:%d:%d", &TheTestNoMapPlayers, &TheTestNoMapFiles, &TheTestMapDrawTime);
		return 2;
	}
	return 1;
}
#endif

// TheSuperHackers @test -lanRandomStart: with -lanTest, start position, faction and color of all players are left to chance, as in a room.
Bool TheTestLanRandomStart = FALSE;
Int parseTestLanRandomStart(char *args[], int num)
{
	TheTestLanRandomStart = TRUE;
	return 1;
}

// TheSuperHackers @test -lanTestRoomFile <file>: with -lanTest, the host writes what the room says about the map into the file, the guest
// decides with it whether it has the map, as in a room, and answers in <file>.answer.
AsciiString TheTestRoomFile;
Int parseTestRoomFile(char *args[], int num)
{
	if (num > 1)
	{
		TheTestRoomFile = args[1];
		return 2;
	}
	return 1;
}

// TheSuperHackers @test -lanTestLoseHasMap <1|2>: the message of a guest in the room whether it has the map gets lost, with 2 the repeated ones as well.
Int TheTestLoseHasMap = 0;
Int parseTestLoseHasMap(char *args[], int num)
{
	if (num > 1)
	{
		TheTestLoseHasMap = atoi(args[1]);
		return 2;
	}
	return 1;
}

// TheSuperHackers @test -mapBefore <map>: with -lanTest, the settings of this map are read and taken back before the match, as after a
// match on that map in the same run of the game.
AsciiString TheTestMapBefore;
Int parseTestMapBefore(char *args[], int num)
{
	if (num > 1)
	{
		TheTestMapBefore = args[1];
		return 2;
	}
	return 1;
}

// TheSuperHackers @test -mapTestScience <science> -mapTestUpgrade <upgrade>: with -lanTest, player 1 buys them in frame 200 with the same
// message that the button sends.
AsciiString TheTestMapScience;
AsciiString TheTestMapUpgrade;
Int parseTestMapScience(char *args[], int num)
{
	if (num > 1)
	{
		TheTestMapScience = args[1];
		return 2;
	}
	return 1;
}
Int parseTestMapUpgrade(char *args[], int num)
{
	if (num > 1)
	{
		TheTestMapUpgrade = args[1];
		return 2;
	}
	return 1;
}

// TheSuperHackers @test -lanSpeed <frames per second>: the game speed of the match of -lanTest, as the host chooses it.
Int TheTestLanSpeed = 0;
Int parseTestLanSpeed(char *args[], int num)
{
	if (num > 1)
	{
		TheTestLanSpeed = atoi(args[1]);
		return 2;
	}
	return 1;
}

// TheSuperHackers @test -lanCrcInterval <frames>: how often the checksums of the match of -lanTest are compared, normally every 100.
Int TheTestLanCrcInterval = 0;
Int parseTestLanCrcInterval(char *args[], int num)
{
	if (num > 1)
	{
		TheTestLanCrcInterval = atoi(args[1]);
		return 2;
	}
	return 1;
}

// TheSuperHackers @test -lanLoopFps <n>: the main loop of a headless copy in a network match makes only n rounds a second, like a
// computer that is too slow.
Int TheTestLoopFps = 0;
Int parseTestLoopFps(char *args[], int num)
{
	if (num > 1)
	{
		TheTestLoopFps = atoi(args[1]);
		return 2;
	}
	return 1;
}

// TheSuperHackers @test -returnAsk: the main menu asks about a running match also in a test copy (they never ask without it).
Bool TheTestReturnAsk = FALSE;
Int parseTestReturnAsk(char *args[], int num)
{
	TheTestReturnAsk = TRUE;
	return 1;
}

Int parseTestLogicFps(char *args[], int num)
{
	if (num > 1)
	{
		FrameShots::setTestLogicFps(atoi(args[1]));
		return 2;
	}
	return 1;
}

Int parseShotNoImage(char *args[], int num)
{
	FrameShots::setNoImage(TRUE);
	return 1;
}

// TheSuperHackers @feature Inject raw input while the logic frame is in a range, to measure camera speed without a person,
// for example -testInput "key:right@300-600;rmb:200,0@700-900". See FrameShots::setTestInput.
Int parseTestInput(char *args[], int num)
{
	if (num > 1)
	{
		FrameShots::setTestInput(args[1]);
		return 2;
	}
	return 1;
}

// TheSuperHackers @feature Game speed in logic frames per second that -skirmish starts with (default 30). 1000 is the value of
// the top game speed slider position: normal speed, render fps limit off for the match.
Int parseSkirmishSpeed(char *args[], int num)
{
	if (num > 1)
	{
		TheWritableGlobalData->m_skirmishSpeed = atoi(args[1]);
		return 2;
	}
	return 1;
}

Int parseShotDir(char *args[], int num)
{
	if (num > 1)
	{
		FrameShots::setDirectory(args[1]);
		return 2;
	}
	return 1;
}

Int parseShotExit(char *args[], int num)
{
	FrameShots::setExitWhenDone(TRUE);
	return 1;
}

Int parseLoadReplay(char *args[], int num)
{
	if (num > 1)
	{
		TheWritableGlobalData->m_loadReplayGame = args[1];
		TheWritableGlobalData->m_shellMapOn = FALSE;
		TheWritableGlobalData->m_playIntro = FALSE;
		TheWritableGlobalData->m_playSizzle = FALSE;

		return 2;
	}
	return 1;
}

//=============================================================================
//=============================================================================

Int parseNoFX(char *args[], int)
{
	TheWritableGlobalData->m_useFX = FALSE;

	return 1;
}

#if defined(RTS_DEBUG) && ENABLE_CONFIGURABLE_SHROUD
Int parseNoShroud(char *args[], int)
{
	TheWritableGlobalData->m_shroudOn = FALSE;

	return 1;
}
#endif

Int parseForceBenchmark(char *args[], int)
{
	TheWritableGlobalData->m_forceBenchmark = TRUE;

	return 1;
}

Int parseNoMoveCamera(char *args[], int)
{
	TheWritableGlobalData->m_disableCameraMovement = true;

	return 1;
}

#if defined(RTS_DEBUG)
Int parseNoCinematic(char *args[], int)
{
	TheWritableGlobalData->m_disableCameraMovement = true;
	TheWritableGlobalData->m_disableMilitaryCaption = true;
	TheWritableGlobalData->m_disableCameraFade = true;
	TheWritableGlobalData->m_disableScriptedInputDisabling = true;

	return 1;
}
#endif

Int parseSync(char *args[], int)
{
	TheDebugIgnoreSyncErrors = true;

	return 1;
}

Int parseNoShellMap(char *args[], int)
{
	TheWritableGlobalData->m_shellMapOn = FALSE;

	return 1;
}

Int parseNoShaders(char *args[], int)
{
	TheWritableGlobalData->m_chipSetType = 1;	//force to a voodoo card which uses least amount of features.

	return 1;
}

Int parseNoLogo(char *args[], int)
{
	TheWritableGlobalData->m_playIntro = FALSE;
	TheWritableGlobalData->m_playSizzle = FALSE;

	return 1;
}

Int parseShellMap(char *args[], int num)
{
	if (num > 1)
	{
		TheWritableGlobalData->m_shellMapName = args[1];
	}
	return 2;
}

Int parseNoWindowAnimation(char *args[], int num)
{
	TheWritableGlobalData->m_animateWindows = FALSE;

	return 1;
}

Int parseWinCursors(char *args[], int num)
{
	TheWritableGlobalData->m_winCursors = TRUE;

	return 1;
}

Int parseQuickStart( char *args[], int num )
{
	parseNoLogo( args, num );
	parseNoShellMap( args, num );
	parseNoWindowAnimation( args, num );
	return 1;
}

Int parseConstantDebug( char *args[], int num )
{
	TheWritableGlobalData->m_constantDebugUpdate = TRUE;

	return 1;
}

#if defined(RTS_DEBUG)
Int parseExtraLogging( char *args[], int num )
{
	TheWritableGlobalData->m_extraLogging = TRUE;

	return 1;
}
#endif

//-allAdvice feature
/*
Int parseAllAdvice( char *args[], int num )
{
	TheWritableGlobalData->m_allAdvice = TRUE;

	return 1;
}
*/

Int parseShowTeamDot( char *args[], int num )
{
	TheWritableGlobalData->m_showTeamDot = TRUE;

	return 1;
}


#if defined(RTS_DEBUG)
Int parseSelectAll( char *args[], int num )
{
	TheWritableGlobalData->m_allowUnselectableSelection = TRUE;

	return 1;
}
#endif


Int parseSeed(char *args[], int num)
{
	if (num > 1)
	{
		TheWritableGlobalData->m_fixedSeed = atoi(args[1]);
	}
	return 2;
}

Int parseIncrAGPBuf(char *args[], int num)
{
	TheWritableGlobalData->m_incrementalAGPBuf = TRUE;

	return 1;
}

Int parseNetMinPlayers(char *args[], int num)
{
	if (num > 1)
	{
		TheWritableGlobalData->m_netMinPlayers = atoi(args[1]);
	}
	return 2;
}

Int parsePlayStats(char *args[], int num)
{
	if (num > 1)
	{
		TheWritableGlobalData->m_playStats  = atoi(args[1]);
	}
	return 2;
}

Int parseDemoLoadScreen(char *args[], int num)
{
	TheWritableGlobalData->m_loadScreenDemo = TRUE;

	return 1;
}

#if defined(RTS_DEBUG)
Int parseSaveStats(char *args[], int num)
{
	if (num > 1)
	{
		TheWritableGlobalData->m_saveStats = TRUE;
		TheWritableGlobalData->m_baseStatsDir = args[1];
	}
	return 2;
}
#endif

#if defined(RTS_DEBUG)
Int parseSaveAllStats(char *args[], int num)
{
	if (num > 1)
	{
		TheWritableGlobalData->m_saveStats = TRUE;
		TheWritableGlobalData->m_baseStatsDir = args[1];
		TheWritableGlobalData->m_saveAllStats = TRUE;
	}
	return 2;
}
#endif

#if defined(RTS_DEBUG)
Int parseLocalMOTD(char *args[], int num)
{
	if (num > 1)
	{
		TheWritableGlobalData->m_useLocalMOTD = TRUE;
		TheWritableGlobalData->m_MOTDPath = args[1];
	}
	return 2;
}
#endif

#if defined(RTS_DEBUG)
Int parseCameraDebug(char *args[], int num)
{
	TheWritableGlobalData->m_debugCamera = TRUE;

	return 1;
}
#endif

#if defined(RTS_DEBUG)
Int parseBenchmark(char *args[], int num)
{
	if (num > 1)
	{
		TheWritableGlobalData->m_benchmarkTimer = atoi(args[1]);
		TheWritableGlobalData->m_playStats  = atoi(args[1]);
	}
	return 2;
}
#endif

#if defined(RTS_DEBUG)
#ifdef DUMP_PERF_STATS
Int parseStats(char *args[], int num)
{
	if (num > 1)
	{
		TheWritableGlobalData->m_dumpStatsAtInterval = TRUE;
		TheWritableGlobalData->m_statsInterval  = atoi(args[1]);
	}
	return 2;
}
#endif
#endif

#ifdef DEBUG_CRASHING
Int parseIgnoreAsserts(char *args[], int num)
{
	if (num > 0)
	{
		TheWritableGlobalData->m_debugIgnoreAsserts = true;
	}
	return 1;
}
#endif

#ifdef DEBUG_STACKTRACE
Int parseIgnoreStackTrace(char *args[], int num)
{
	if (num > 0)
	{
		TheWritableGlobalData->m_debugIgnoreStackTrace = true;
	}
	return 1;
}
#endif

Int parseNoFPSLimit(char *args[], int num)
{
	TheWritableGlobalData->m_useFpsLimit = false;
	TheWritableGlobalData->m_framesPerSecondLimit = 30000;
	TheWritableGlobalData->m_renderFpsLimit = -1; // wins over Options.ini RenderFpsLimit

	return 1;
}

Int parseDumpAssetUsage(char *args[], int num)
{
	TheWritableGlobalData->m_dumpAssetUsage = true;

	return 1;
}

Int parseJumpToFrame(char *args[], int num)
{
	if (num > 1)
	{
		parseNoFPSLimit(args, num);
		TheWritableGlobalData->m_noDraw = atoi(args[1]);
		return 2;
	}
	return 1;
}

Int parseUpdateImages(char *args[], int num)
{
	TheWritableGlobalData->m_shouldUpdateTGAToDDS = TRUE;

	return 1;
}

Int parseMod(char *args[], Int num)
{
	if (num > 1)
	{
		AsciiString modPath = args[1];
		if (strchr(modPath.str(), ':') || modPath.startsWith("/") || modPath.startsWith("\\"))
		{
			// full path passed in.  Don't append base path.
		}
		else
		{
			modPath.format("%s%s", TheGlobalData->getPath_UserData().str(), args[1]);
		}
		DEBUG_LOG(("Looking for mod '%s'", modPath.str()));

		if (!TheLocalFileSystem->doesFileExist(modPath.str()))
		{
			DEBUG_LOG(("Mod does not exist."));
			return 2; // no such file/dir.
		}

		// now check for dir-ness
		struct _stat statBuf;
		if (_stat(modPath.str(), &statBuf) != 0)
		{
			DEBUG_LOG(("Could not _stat() mod."));
			return 2; // could not stat the file/dir.
		}

		if (statBuf.st_mode & _S_IFDIR)
		{
			if (!modPath.endsWith("\\") && !modPath.endsWith("/"))
				modPath.concat('\\');
			DEBUG_LOG(("Mod dir is '%s'.", modPath.str()));
			TheWritableGlobalData->m_modDir = modPath;
		}
		else
		{
			DEBUG_LOG(("Mod file is '%s'.", modPath.str()));
			TheWritableGlobalData->m_modBIG = modPath;
		}

		return 2;
	}
	return 1;
}

#ifdef DEBUG_LOGGING
Int parseSetDebugLevel(char *args[], int num)
{
	if (num > 1)
	{
		AsciiString val = args[1];
		for (Int i=0; i<DEBUG_LEVEL_MAX; ++i)
		{
			if (val == TheDebugLevels[i])
			{
				DebugLevelMask |= 1<<i;
				break;
			}
		}
	}
	return 2;
}

Int parseClearDebugLevel(char *args[], int num)
{
	if (num > 1)
	{
		AsciiString val = args[1];
		for (Int i=0; i<DEBUG_LEVEL_MAX; ++i)
		{
			if (val == TheDebugLevels[i])
			{
				DebugLevelMask &= ~(1<<i);
				break;
			}
		}
	}
	return 2;
}
#endif

// Initial Params are parsed before Windows Creation.
// Note that except for TheGlobalData, no other global objects exist yet when these are parsed.
static CommandLineParam paramsForStartup[] =
{
	{ "-win", parseWin },
	{ "-fullscreen", parseNoWin },

	// TheSuperHackers @feature 2026 Direct3D 12 is the renderer. -dx12 changes nothing; -dx8 ends with a message,
	// because the Direct3D 8 renderer is being removed.
	{ "-dx12", parseDX12 },
	{ "-dx8", parseDX8 },

	// TheSuperHackers @feature 2026 Enable the Direct3D 12 debug layer and log its messages to dx12debug.log.
	{ "-dx12debug", parseDX12Debug },

	// TheSuperHackers @feature 2026 Write the Direct3D 12 performance counters to dx12stats.log.
	{ "-dx12stats", parseDX12Stats },
	{ "-perfLog", parsePerfLog },
	{ "-hitchTest", parseHitchTest },
	{ "-muteOutput", parseMuteOutput },
	{ "-multiInstance", parseMultiInstance },
	{ "-game", parseGame },
	{ "-switchFrom", parseSwitchFrom },

	// TheSuperHackers @feature 2026 Use another user data folder (settings, replays, saves, logs).
	{ "-userDataDir", parseUserDataDir },

	// TheSuperHackers @feature 2026 Do not read or write the registry keys of the game.
	{ "-noRegistry", parseNoRegistry },
	{ "-audioLog", parseAudioLog },
	{ "-stateTrace", parseStateTrace },
	{ "-stateTraceCalls", parseStateTraceCalls },
	{ "-audioLenDump", parseAudioLenDump },
	{ "-audio", parseAudioDevice },
	{ "-audioTestDeviceLoss", parseAudioTestDeviceLoss },
#if RTS_NETWORK_SIMULATION
	{ "-audioTestFault", parseAudioTestFault },
#endif

	// TheSuperHackers @feature 2026 Do not read or write the Direct3D 12 shader cache.
	{ "-noShaderCache", parseNoShaderCache },

	// TheSuperHackers @feature helmutbuhler 11/04/2025
	// This runs the game without a window, graphics, input and audio. You can combine this with -replay
	{ "-headless", parseHeadless },

	// TheSuperHackers @feature helmutbuhler 13/04/2025
	// Play back a replay. Pass the filename including .rep afterwards.
	// You can pass this multiple times to play back multiple replays.
	// You can also include wildcards. The file must be in the replay folder or in a subfolder.
	{ "-replay", parseReplay },

	// TheSuperHackers @feature helmutbuhler 23/05/2025
	// Simulate each replay in a separate process and use 1..N processes at the same time.
	// (If you have 4 cores, call it with -jobs 4)
	// If you do not call this, all replays will be simulated in sequence in the same process.
	{ "-jobs", parseJobs },

	// TheSuperHackers @feature CryoTheRenegade 14/08/2026
	// Use the current working directory as provided by the OS, or an explicit path.
	// The last successful selection wins; otherwise use the executable directory.
	{ "-setCwd", parseSetCwd },
	{ "-useCwd", parseUseCwd },
};

// These Params are parsed during Engine Init before INI data is loaded
static CommandLineParam paramsForEngineInit[] =
{
	{ "-warmFileCache", parseWarmFileCache },
	{ "-preloadAssets", parsePreloadAssets },
	{ "-nologo", parseNoLogo }, // TheSuperHackers @tweak Is now available in Release builds.
	{ "-noshellmap", parseNoShellMap },
	{ "-noShellAnim", parseNoWindowAnimation }, // TheSuperHackers @tweak Is now available in Release builds.
	{ "-xres", parseXRes },
	{ "-yres", parseYRes },
	{ "-fullVersion", parseFullVersion },
	{ "-particleEdit", parseParticleEdit },
	{ "-scriptDebug", parseScriptDebug },
	{ "-playStats", parsePlayStats },
	{ "-mod", parseMod },
	{ "-noshaders", parseNoShaders },
	{ "-quickstart", parseQuickStart },
	{ "-useWaveEditor", parseUseWaveEditor },

	// TheSuperHackers @feature bobtista 22/07/2026 Load a save game file from the command line.
	{ "-loadsave", parseLoadSave },

	// TheSuperHackers @feature bobtista 08/08/2026 Play a replay file from the command line.
	{ "-loadreplay", parseLoadReplay },
	{ "-shotFrames", parseShotFrames },
	{ "-saveFrames", parseSaveFrames },
	{ "-reloadFrame", parseReloadFrame },
	{ "-lanTest", parseLanTest },
	{ "-lanTestAI", parseLanTestAI },
	{ "-roomHelper", parseRoomHelper },
	{ "-roomConfig", parseRoomConfig },
	{ "-roomTest", parseTestRoom },
	{ "-roomCodeField", parseTestRoomCodeField },
	{ "-openListIndex", parseOpenListIndex },
	{ "-movementMemo", parseMovementMemo },
	{ "-desyncFrames", parseDesyncFrames },
	{ "-lanLoss", parseLanLoss },
	{ "-spotTestStop", parseSpotTestStop },
	{ "-desyncKind", parseDesyncKind },
	{ "-spotSetup", parseSpotSetup },
	{ "-recoilTest", parseRecoilTest },
	{ "-crashTest", parseCrashTest },
	{ "-startTest", parseStartTest },
	{ "-soak", parseSoak },
	{ "-skirmishSides", parseSkirmishSides },
	{ "-spotTest", parseSpotTest },
	{ "-spotSelfTest", parseSpotSelfTest },
#if RTS_NETWORK_SIMULATION
	{ "-netSim", parseNetSim },
#endif
	{ "-adapterSelfTest", parseAdapterSelfTest },
	{ "-spotTestAfter", parseSpotTestAfter },
	{ "-shotDir", parseShotDir },
	{ "-shotExit", parseShotExit },
	{ "-fps", parseFPSLimit },
	{ "-file", parseFile },
	{ "-skirmish", parseSkirmish },
	{ "-skirmishAI", parseSkirmishAI },
	{ "-skirmishLevel", parseSkirmishLevel },
	{ "-skirmishSpeed", parseSkirmishSpeed },
	{ "-shotNoImage", parseShotNoImage },
	{ "-testInput", parseTestInput },
	{ "-testLogicFps", parseTestLogicFps },
	{ "-logDelay", parseLogDelay },
	{ "-testHang", parseTestHang },
	{ "-rejoin", parseTestRejoin },
	{ "-lanLobby", parseTestLanLobby },
#if RTS_NETWORK_SIMULATION
	{ "-lanTestNoMap", parseTestNoMap },
#endif
	{ "-returnAsk", parseTestReturnAsk },
	{ "-lanRandomStart", parseTestLanRandomStart },
	{ "-lanTestRoomFile", parseTestRoomFile },
	{ "-lanTestLoseHasMap", parseTestLoseHasMap },
	{ "-mapBefore", parseTestMapBefore },
	{ "-mapTestScience", parseTestMapScience },
	{ "-mapTestUpgrade", parseTestMapUpgrade },
	{ "-lanSpeed", parseTestLanSpeed },
	{ "-lanCrcInterval", parseTestLanCrcInterval },
	{ "-lanLoopFps", parseTestLoopFps },

	// TheSuperHackers @feature xezon 03/08/2025 Force full viewport for 'Control Bar Pro' Addons like GenTool did it.
	{ "-forcefullviewport", parseFullViewport },

#if defined(RTS_DEBUG)
	{ "-noaudio", parseNoAudio },
	{ "-map", parseMapName },
	{ "-nomusic", parseNoMusic },
	{ "-novideo", parseNoVideo },
	{ "-noLogOrCrash", parseNoLogOrCrash },
	{ "-FPUPreserve", parseFPUPreserve },
	{ "-benchmark", parseBenchmark },
#ifdef DUMP_PERF_STATS
	{ "-stats", parseStats },
#endif
	{ "-saveStats", parseSaveStats },
	{ "-localMOTD", parseLocalMOTD },
	{ "-UseCSF", parseUseCSF },
	{ "-NoInputDisable", parseNoInputDisable },
#endif
#ifdef DEBUG_CRC
	// TheSuperHackers @info helmutbuhler 04/09/2025
	// The following arguments are useful for CRC debugging.
	// Note that you need to have a debug or internal configuration build in order to use this.
	// Release configuration also works if RELEASE_DEBUG_LOGGING is defined in Debug.h
	// Also note that all players need to play in the same configuration, otherwise mismatch will
	// occur almost immediately.
	// Try this if you want to play the game and have useful debug information in case mismatch occurs:
	// -ignoreAsserts -DebugCRCFromFrame 0 -VerifyClientCRC -LogObjectCRCs -NetCRCInterval 1
	// After mismatch occurs, you can examine the logfile and also reproduce the crc from the replay with this (and diff that with the log):
	// -ignoreAsserts -DebugCRCFromFrame xxx -LogObjectCRCs -SaveDebugCRCPerFrame crc

	// After which frame to log crc logging. Call with 0 to log all frames and with -1 to log none (default).
	{ "-DebugCRCFromFrame", parseDebugCRCFromFrame },

	// Last frame to log
	{ "-DebugCRCUntilFrame", parseDebugCRCUntilFrame },

	// Save data involving CRC calculation to a binary file. (This isn't that useful.)
	{ "-KeepCRCSaves", parseKeepCRCSave },

	// TheSuperHackers @feature helmutbuhler 04/09/2025
	// Store CRC Debug Logging into a separate file for each frame.
	// Pass the foldername after this where those files are to be stored.
	// This is useful for replay analysis.
	// Note that the passed folder is deleted if it already exists for every started game.
	{ "-SaveDebugCRCPerFrame", parseSaveDebugCRCPerFrame },

	{ "-CRCLogicModuleData", parseCRCLogicModuleData },
	{ "-CRCClientModuleData", parseCRCClientModuleData },

	// Verify that Game Logic CRC doesn't change during client update.
	// Client update is only for visuals and not supposed to change the crc.
	// (This is implemented using CRCVerification class in GameEngine::update)
	{ "-VerifyClientCRC", parseVerifyClientCRC },

	// Write out binary crc data pre and post client update to "clientPre.crc" and "clientPost.crc"
	{ "-ClientDeepCRC", parseClientDeepCRC },

	// Log CRC of Objects and Weapons (See Object::crc and Weapon::crc)
	{ "-LogObjectCRCs", parseLogObjectCRCs },

	// Number of frames between each CRC check between all players in multiplayer games
	// (if not all crcs are equal, mismatch occurs).
	{ "-NetCRCInterval", parseNetCRCInterval },

	// Number of frames between each CRC that is written to replay files in singleplayer games.
	{ "-ReplayCRCInterval", parseReplayCRCInterval },
#endif
#if defined(RTS_DEBUG)
	{ "-saveAllStats", parseSaveAllStats },
	{ "-noDraw", parseNoDraw },
	{ "-nomilcap", parseNoMilCap },
	{ "-nofade", parseNoFade },
	{ "-nomovecamera", parseNoMoveCamera },
	{ "-nocinematic", parseNoCinematic },
	{ "-packetloss", parsePacketLoss },
	{ "-latAvg", parseLatencyAverage },
	{ "-latAmp", parseLatencyAmplitude },
	{ "-latPeriod", parseLatencyPeriod },
	{ "-latNoise", parseLatencyNoise },
	{ "-noViewLimit", parseNoViewLimit },
	{ "-lowDetail", parseLowDetail },
	{ "-noDynamicLOD", parseNoDynamicLOD },
	{ "-noStaticLOD", parseNoStaticLOD },
	{ "-wireframe", parseWireframe },
	{ "-showCollision", parseShowCollision },
	{ "-noShowClientPhysics", parseNoShowClientPhysics },
	{ "-showTerrainNormals", parseShowTerrainNormals },
	{ "-stateMachineDebug", parseStateMachineDebug },
	{ "-jabber", parseJabber },
	{ "-munkee", parseMunkee },
	{ "-displayDebug", parseDisplayDebug },

//	{ "-preload", parsePreload },

	{ "-preloadEverything", parsePreloadEverything },
	{ "-logAssets", parseLogAssets },
	{ "-netMinPlayers", parseNetMinPlayers },
	{ "-DemoLoadScreen", parseDemoLoadScreen },
	{ "-cameraDebug", parseCameraDebug },
	{ "-logToCon", parseLogToConsole },
	{ "-vTune", parseVTune },
	{ "-selectTheUnselectable", parseSelectAll },
#if ENABLE_CONFIGURABLE_SHROUD
	{ "-noshroud", parseNoShroud },
#endif
	{ "-forceBenchmark", parseForceBenchmark },
	{ "-buildmapcache", parseBuildMapCache },
	{ "-noshadowvolumes", parseNoShadows },
	{ "-nofx", parseNoFX },
	{ "-ignoresync", parseSync },
	{ "-shellmap", parseShellMap },
	{ "-winCursors", parseWinCursors },
	{ "-constantDebug", parseConstantDebug },
	{ "-noagpfix", parseIncrAGPBuf },
	{ "-noFPSLimit", parseNoFPSLimit },
	{ "-dumpAssetUsage", parseDumpAssetUsage },
	{ "-jumpToFrame", parseJumpToFrame },
	{ "-updateImages", parseUpdateImages },
	{ "-showTeamDot", parseShowTeamDot },
	{ "-extraLogging", parseExtraLogging },
#endif

	// TheSuperHackers @tweak -seed N also in Release builds: a queued save game load is seeded with N (GameState::loadQueuedSaveGame),
	// so that two loads of one save can be compared.
	{ "-seed", parseSeed },

#ifdef DEBUG_LOGGING
	{ "-setDebugLevel", parseSetDebugLevel },
	{ "-clearDebugLevel", parseClearDebugLevel },
#endif

#ifdef DEBUG_CRASHING
	{ "-ignoreAsserts", parseIgnoreAsserts },
#endif

#ifdef DEBUG_STACKTRACE
	{ "-ignoreStackTrace", parseIgnoreStackTrace },
#endif

	//-allAdvice feature
	//{ "-allAdvice", parseAllAdvice },

#if defined(RTS_DEBUG) || defined(_ALLOW_DEBUG_CHEATS_IN_RELEASE)
	{ "-preload", parsePreload },
#endif


};

static void parseCommandLine(const CommandLineParam* params, int numParams, BoolVector &parsedArguments)
{
	// Startup parsing can run from static constructors, before WinMain.
	int argc = __argc;
	char **argv = __argv;
	if (argc > 0)
	{
		// Skip the first argument which is the executable file name.
		argc -= 1;
		argv += 1;
	}
	// Preserve arguments recorded by the earlier parsing phase.
	parsedArguments.resize(argc, FALSE);

#ifdef DEBUG_LOGGING
	DEBUG_LOG(("Command-line args:"));
	int debugFlags = DebugGetFlags();
	DebugSetFlags(debugFlags & ~DEBUG_FLAG_PREPEND_TIME); // turn off timestamps
	for (int debugArg = 0; debugArg < argc; ++debugArg)
	{
		DEBUG_LOG((" %s", argv[debugArg]));
	}
	DEBUG_LOG_RAW(("\n"));
	DebugSetFlags(debugFlags); // turn timestamps back on iff they were on before
#endif // DEBUG_LOGGING

	// Match complete option names without case sensitivity. Each handler returns
	// the number of arguments consumed, including the option itself.
	for (int parsedArgCount, arg = 0; arg < argc; arg += parsedArgCount)
	{
		parsedArgCount = 1;
		// Skip when already parsed by another pass.
		if (parsedArguments[arg])
			continue;

		for (int param = 0; param < numParams; ++param)
		{
			if (stricmp(argv[arg], params[param].name) != 0)
				continue;

			parsedArgCount = params[param].func(argv + arg, argc - arg);
			for (int i = 0; i < parsedArgCount && arg + i < argc; ++i)
				parsedArguments[arg + i] = TRUE;
			break;
		}
	}
}

bool CommandLine::wasCommandLineArgumentParsed(int argIndex)
{
	if (TheGlobalData == nullptr)
		return false;

	const BoolVector &parsedArguments = TheGlobalData->m_commandLineData.m_parsedArguments;
	return argIndex >= 0 && argIndex < static_cast<int>(parsedArguments.size()) && parsedArguments[argIndex];
}

void createGlobalData()
{
	if (TheGlobalData == nullptr)
	{
		presetUserDataDirOverride();
		TheWritableGlobalData = NEW GlobalData;
	}
}

void CommandLine::parseCommandLineForStartup()
{
	// We need the GlobalData initialized before parsing the command line.
	// Note that this function is potentially called multiple times and only initializes the first time.
	createGlobalData();

	if (TheGlobalData->m_commandLineData.m_hasParsedCommandLineForStartup)
		return;
	TheWritableGlobalData->m_commandLineData.m_hasParsedCommandLineForStartup = true;

	parseCommandLine(paramsForStartup, ARRAY_SIZE(paramsForStartup),
		TheWritableGlobalData->m_commandLineData.m_parsedArguments);

	if (!rts::WorkingDirectory::hasSetWorkingDirectory())
		rts::WorkingDirectory::setExecutableWorkingDirectory();
	rts::WorkingDirectory::useGameDirectoryAboveExecutable();
}

void CommandLine::parseCommandLineForEngineInit()
{
	createGlobalData();

	DEBUG_ASSERTCRASH(TheGlobalData->m_commandLineData.m_hasParsedCommandLineForStartup,
		("parseCommandLineForStartup is expected to be called before parseCommandLineForEngineInit\n"));
	DEBUG_ASSERTCRASH(!TheGlobalData->m_commandLineData.m_hasParsedCommandLineForEngineInit,
		("parseCommandLineForEngineInit is expected to be called once only\n"));
	TheWritableGlobalData->m_commandLineData.m_hasParsedCommandLineForEngineInit = true;

	parseCommandLine(paramsForEngineInit, ARRAY_SIZE(paramsForEngineInit),
		TheWritableGlobalData->m_commandLineData.m_parsedArguments);
}
