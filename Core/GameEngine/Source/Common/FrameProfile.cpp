#include "PreRTS.h"
#include "Common/FrameProfile.h"
#include "Common/GlobalData.h"
#include "Common/GameEngine.h"
#include "Common/NameKeyGenerator.h"
#include "GameClient/Display.h"
#include "GameClient/Gadget.h"
#include "GameClient/GadgetComboBox.h"
#include "GameClient/GameClient.h"
#include "GameClient/GameWindow.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/ParticleSys.h"
#include "GameClient/Shell.h"
#include "GameClient/WindowLayout.h"
#include "GameLogic/GameLogic.h"
#include <psapi.h>
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

bool FrameProfile::s_enabled = false;
bool FrameProfile::s_muteOutput = false;

namespace
{
	enum { LOGIC_FRAMES_PER_LINE = 300 };
	__int64 s_ticks[FrameProfile::STAGE_PERF_COUNT];
	int s_calls[FrameProfile::STAGE_PERF_COUNT];
	std::vector<float> s_frameMs;
	__int64 s_lastFrame = 0;
	UnsignedInt s_lineStart = 0;
	bool s_perfStarted = false;	///< perf.csv has its header in the queue

	// ---- hitch log: one engine frame ----
	enum { HITCH_MIN_MS = 100, SUMMARY_FRAMES = 600, MAX_EVENTS = 24, EVENT_NAME = 80 };
	const char *const s_stageNames[FrameProfile::STAGE_COUNT] =
	{
		"logic", "client", "drawables", "particles", "particle_draw", "views", "ui", "present",
		"radar", "audio", "messages", "network", "crash_record", "windows_os", "pacer",
		"input", "window_manager", "video", "terrain_visual", "display_update", "draw", "draw_windows", "begin_render",
		"strings", "shell", "ingame_ui_update"
	};
	const char *const s_counterNames[FrameProfile::COUNTER_COUNT] =
	{
		"pso_creates", "pso_ms", "shader_compiles", "shader_ms", "shader_cache_hits",
		"tex_load_ms", "tex_create_ms", "tex_uploads", "tex_upload_kb", "upload_execs", "upload_exec_ms",
		"wait_slot_n", "wait_slot_ms", "wait_uploads_n", "wait_uploads_ms", "wait_flush_n", "wait_flush_ms", "wait_other_ms",
		"draws", "submit_ms", "present_call_ms"
	};
	const char *const s_eventNames[FrameProfile::EVENT_COUNT] = { "tex", "model", "sound", "replay_flush", "winmsg" };

	struct HitchEvent
	{
		int kind;
		float ms;
		unsigned long long bytes;
		char name[EVENT_NAME];
	};

	__int64 s_frameTicks[FrameProfile::STAGE_COUNT];
	double s_counters[FrameProfile::COUNTER_COUNT];
	HitchEvent s_events[MAX_EVENTS];
	int s_eventCount = 0;
	int s_eventsDropped = 0;
	double s_eventMs[FrameProfile::EVENT_COUNT];
	int s_eventN[FrameProfile::EVENT_COUNT];
	__int64 s_frameStart = 0;
	unsigned s_renderCount = 0;
	DWORD s_mainThread = 0;
	double s_toMs = 0.0;

	// -muteOutput: what the mix held before it was replaced by silence (written by the audio thread)
	std::atomic<unsigned> s_mutedPeakMilli(0);
	std::atomic<unsigned long long> s_mutedFrames(0);

	// memory, loading and replay checksums
	void (*s_videoMemoryQuery)(unsigned long long &usage, unsigned long long &budget) = nullptr;
	std::atomic<unsigned long long> s_peakVideoMemory(0);	///< also raised by the writer thread
	__int64 s_loadStart = 0;
	double s_loadOwnMs = 0.0;
	unsigned s_crcChecks = 0;
	unsigned s_crcMismatches = 0;
	unsigned s_crcHash = 2166136261u;

	struct MemoryNow
	{
		unsigned privateMb, workingSetMb, peakPrivateMb, peakWorkingSetMb, videoMb, videoBudgetMb;
	};

	MemoryNow memoryNow()
	{
		MemoryNow m = {};
		PROCESS_MEMORY_COUNTERS_EX pmc = {};
		pmc.cb = sizeof(pmc);
		if (K32GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&pmc, sizeof(pmc)))
		{
			m.privateMb = (unsigned)(pmc.PrivateUsage >> 20);
			m.workingSetMb = (unsigned)(pmc.WorkingSetSize >> 20);
			m.peakPrivateMb = (unsigned)(pmc.PeakPagefileUsage >> 20);
			m.peakWorkingSetMb = (unsigned)(pmc.PeakWorkingSetSize >> 20);
		}
		if (s_videoMemoryQuery != nullptr)
		{
			unsigned long long usage = 0, budget = 0;
			s_videoMemoryQuery(usage, budget);
			unsigned long long peak = s_peakVideoMemory.load();
			while (usage > peak && !s_peakVideoMemory.compare_exchange_weak(peak, usage))
			{
			}
			m.videoMb = (unsigned)(usage >> 20);
			m.videoBudgetMb = (unsigned)(budget >> 20);
		}
		return m;
	}

	// summary
	std::vector<float> s_sumFrames;
	std::string s_sumMode;
	std::string s_sumLayout;

	// ---- writer thread: the main thread only queues text ----
	std::mutex s_queueMutex;
	std::condition_variable s_queueWake;
	std::deque<std::string> s_hitchQueue;
	std::deque<std::string> s_sumQueue;
	std::deque<std::string> s_perfQueue;	///< a line without a line end still gets the memory columns from the writer
	bool s_writerQuit = false;
	std::thread s_writer;
	std::string s_hitchPath;
	std::string s_sumPath;
	std::string s_perfPath;

	void writerMain()
	{
		FILE *hitch = fopen(s_hitchPath.c_str(), "w");
		FILE *sum = fopen(s_sumPath.c_str(), "w");
		FILE *perf = nullptr;
		bool perfFailed = false;
		for (;;)
		{
			std::deque<std::string> hitchLines, sumLines, perfLines;
			bool quit;
			{
				std::unique_lock<std::mutex> lock(s_queueMutex);
				s_queueWake.wait_for(lock, std::chrono::seconds(2), [] { return s_writerQuit || !s_hitchQueue.empty() || !s_sumQueue.empty() || !s_perfQueue.empty(); });
				hitchLines.swap(s_hitchQueue);
				sumLines.swap(s_sumQueue);
				perfLines.swap(s_perfQueue);
				quit = s_writerQuit;
			}
			if (hitch != nullptr && !hitchLines.empty())
			{
				for (size_t i = 0; i < hitchLines.size(); ++i)
					fputs(hitchLines[i].c_str(), hitch);
				fflush(hitch);
			}
			if (sum != nullptr && !sumLines.empty())
			{
				for (size_t i = 0; i < sumLines.size(); ++i)
					fputs(sumLines[i].c_str(), sum);
				fflush(sum);
			}
			if (!perfLines.empty() && perf == nullptr && !perfFailed)
			{
				perf = fopen(s_perfPath.c_str(), "w");
				perfFailed = perf == nullptr;
			}
			if (perf != nullptr && !perfLines.empty())
			{
				for (size_t i = 0; i < perfLines.size(); ++i)
				{
					const std::string &line = perfLines[i];
					fputs(line.c_str(), perf);
					if (line.empty() || line[line.size() - 1] != '\n')
					{
						// the memory query runs here, so it does not hold up the game thread
						const MemoryNow mem = memoryNow();
						fprintf(perf, ",%u,%u,%u\n", mem.privateMb, mem.workingSetMb, mem.videoMb);
					}
				}
				fflush(perf);
			}
			if (quit)
				break;
		}
		if (hitch != nullptr)
			fclose(hitch);
		if (sum != nullptr)
			fclose(sum);
		if (perf != nullptr)
			fclose(perf);
	}

	void stopWriter()
	{
		if (!s_writer.joinable())
			return;
		{
			std::lock_guard<std::mutex> lock(s_queueMutex);
			s_writerQuit = true;
		}
		s_queueWake.notify_one();
		s_writer.join();
	}

	void queueLine(bool summary, const std::string &line)
	{
		{
			std::lock_guard<std::mutex> lock(s_queueMutex);
			(summary ? s_sumQueue : s_hitchQueue).push_back(line);
		}
		s_queueWake.notify_one();
	}

	void queuePerfLine(const std::string &line)
	{
		{
			std::lock_guard<std::mutex> lock(s_queueMutex);
			s_perfQueue.push_back(line);
		}
		s_queueWake.notify_one();
	}

	bool startWriter()
	{
		if (s_writer.joinable())
			return true;
		if (TheGlobalData == nullptr)
			return false;
		AsciiString dir = TheGlobalData->getPath_UserData();
		s_hitchPath = std::string(dir.str()) + "hitch.csv";
		s_sumPath = std::string(dir.str()) + "hitch_sum.csv";
		s_perfPath = std::string(dir.str()) + "perf.csv";

		LARGE_INTEGER freq;
		QueryPerformanceFrequency(&freq);
		std::string header = "# qpc_freq=" + std::to_string((long long)freq.QuadPart) + " min_ms=" + std::to_string((int)HITCH_MIN_MS) + "\n";
		header += "time,qpc_start,qpc_end,render,logic_frame,mode,layout,frame_ms,rest_ms";
		for (int i = 0; i < FrameProfile::STAGE_COUNT; ++i)
			header += std::string(",") + s_stageNames[i] + "_ms";
		for (int i = 0; i < FrameProfile::COUNTER_COUNT; ++i)
			header += std::string(",") + s_counterNames[i];
		for (int i = 0; i < FrameProfile::EVENT_COUNT; ++i)
			header += std::string(",") + s_eventNames[i] + "_n," + s_eventNames[i] + "_ms";
		header += ",objects,particles,events\n";
		s_hitchQueue.push_back(header);
		s_sumQueue.push_back("time,mode,layout,frames,avg_ms,p99_ms,max_ms,over100,over200,over500,over1000,muted_mix_peak,muted_frames\n");

		s_writer = std::thread(writerMain);
		atexit(stopWriter);
		return true;
	}

	void timeText(char *text, size_t size)
	{
		SYSTEMTIME t;
		GetLocalTime(&t);
		snprintf(text, size, "%02u:%02u:%02u.%03u", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
	}

	const char *currentMode()
	{
		if (TheGameLogic == nullptr)
			return "start";
		if (TheGameLogic->isInShellGame())
			return "shell";
		if (TheGameLogic->isInGame())
			return "match";
		return "menu";
	}

	std::string currentLayout()
	{
		if (TheShell == nullptr || !TheShell->isShellActive())
			return std::string();
		WindowLayout *top = TheShell->top();
		if (top == nullptr)
			return std::string();
		std::string name = top->getFilename().str();
		const size_t slash = name.find_last_of("\\/");
		if (slash != std::string::npos)
			name = name.substr(slash + 1);
		return name;
	}

	void flushSummary(const char *timeNow)
	{
		if (s_sumFrames.empty())
			return;
		double total = 0.0;
		int over[4] = { 0, 0, 0, 0 };
		for (size_t i = 0; i < s_sumFrames.size(); ++i)
		{
			const float ms = s_sumFrames[i];
			total += ms;
			over[0] += ms > 100.0f;
			over[1] += ms > 200.0f;
			over[2] += ms > 500.0f;
			over[3] += ms > 1000.0f;
		}
		std::sort(s_sumFrames.begin(), s_sumFrames.end());
		const size_t count = s_sumFrames.size();
		char line[512];
		snprintf(line, sizeof(line), "%s,%s,%s,%u,%.3f,%.3f,%.3f,%d,%d,%d,%d,%.3f,%llu\n", timeNow, s_sumMode.c_str(), s_sumLayout.c_str(), (unsigned)count,
			total / count, s_sumFrames[(count - 1) * 99 / 100], s_sumFrames[count - 1], over[0], over[1], over[2], over[3],
			s_mutedPeakMilli.exchange(0) / 1000.0, (unsigned long long)s_mutedFrames.exchange(0));
		queueLine(true, line);
		s_sumFrames.clear();
	}

	// ---- -hitchTest: made-up menu clicks through the real window messages ----
	// menu        main menu for 180 s, then quit
	// lan<N>      main menu 20 s, LAN lobby, host a game, then 6 rounds: slots 1..N (N = 1..7) get another computer player
	//             level the way a player does it (open the drop-down list, 0.7 s later choose), 1.5 s apart; then a picture
	//             lan_slots.png in the user data folder, 10 s and quit. Every action goes to hitch_sum.csv as a "# action" line.
	// texts       main menu 20 s, options menu: picture texts_options.png, keyboard menu (selection commands): picture
	//             texts_keys.png, both in the user data folder; then quit. For checking menu texts on the real screen.
	std::string s_test;
	int s_testStep = -1;
	double s_testNextMs = 0.0;
	__int64 s_testStart = 0;

	void testAction(const char *what, bool ok)
	{
		char timeNow[32];
		timeText(timeNow, sizeof(timeNow));
		char line[256];
		snprintf(line, sizeof(line), "# action %s qpc=%lld %s%s\n", timeNow, (long long)FrameProfile::ticks(), what, ok ? "" : " (FAILED)");
		queueLine(true, line);
	}

	GameWindow *findWindow(const char *name)
	{
		if (TheWindowManager == nullptr || TheNameKeyGenerator == nullptr)
			return nullptr;
		return TheWindowManager->winGetWindowFromId(nullptr, TheNameKeyGenerator->nameToKey(name));
	}

	bool clickButton(const char *name)
	{
		GameWindow *button = findWindow(name);
		bool ok = button != nullptr && button->winGetOwner() != nullptr;
		if (ok)
			TheWindowManager->winSendSystemMsg(button->winGetOwner(), GBM_SELECTED, (WindowMsgData)button, 0);
		std::string what = std::string("click ") + name;
		testAction(what.c_str(), ok);
		return ok;
	}

	bool selectCombo(const char *name, int pos)
	{
		GameWindow *combo = findWindow(name);
		bool ok = combo != nullptr;
		if (ok)
			GadgetComboBoxSetSelectedPos(combo, pos);
		char what[160];
		snprintf(what, sizeof(what), "select %s = %d", name, pos);
		testAction(what, ok);
		return ok;
	}

	void quitTest()
	{
		testAction("quit", true);
		if (TheGameEngine != nullptr)
			TheGameEngine->setQuitting(TRUE);
	}

	void runTest(__int64 now)
	{
		if (s_test.empty() || s_testStep == -2)
			return;
		const std::string layout = currentLayout();
		if (s_test == "replay")
		{
			// quits when the replay (-loadreplay) has ended: after the match the score screen or a menu comes up
			static bool sawMatch = false;
			if (strcmp(currentMode(), "match") == 0)
			{
				if (!sawMatch)
					testAction("replay started", true);
				sawMatch = true;
			}
			else if (sawMatch)
			{
				testAction(("replay ended, layout " + layout).c_str(), true);
				quitTest();
				s_testStep = -2;
			}
			return;
		}
		if (s_testStep == -1)
		{
			// starts once the main menu is up
			if (layout != "MainMenu.wnd")
				return;
			s_testStep = 0;
			s_testStart = now;
			s_testNextMs = s_test == "menu" ? 180000.0 : 20000.0;
			testAction(("start " + s_test).c_str(), true);
			return;
		}
		const double ms = (now - s_testStart) * s_toMs;
		if (ms < s_testNextMs)
			return;
		if (s_test == "menu")
		{
			quitTest();
			s_testStep = -2;
			return;
		}
		if (s_test == "texts")
		{
			const int step = s_testStep++;
			if (step == 0)
			{
				clickButton("MainMenu.wnd:ButtonOptions");
				s_testNextMs = ms + 5000.0;
			}
			else if (step == 1 || step == 4)
			{
				std::string path = std::string(TheGlobalData->getPath_UserData().str()) + (step == 1 ? "texts_options.png" : "texts_keys.png");
				if (TheDisplay != nullptr)
					TheDisplay->takeScreenShotToFile(SCREENSHOT_PNG, path.c_str());
				testAction(("picture " + path).c_str(), TheDisplay != nullptr);
				s_testNextMs = ms + 3000.0;
			}
			else if (step == 2)
			{
				clickButton("OptionsMenu.wnd:ButtonKeyboardOptions");
				s_testNextMs = ms + 5000.0;
			}
			else if (step == 3)
			{
				selectCombo("KeyboardOptionsMenu.wnd:ComboBoxCategoryList", 3);	// CATEGORY_SELECTION
				s_testNextMs = ms + 3000.0;
			}
			else
			{
				quitTest();
				s_testStep = -2;
			}
			return;
		}
		if (s_test.compare(0, 3, "lan") != 0)
		{
			testAction(("unknown test " + s_test).c_str(), false);
			s_testStep = -2;
			return;
		}
		int slots = atoi(s_test.c_str() + 3);
		slots = slots < 1 ? 1 : (slots > 7 ? 7 : slots);
		const int rounds = 6;
		const int step = s_testStep++;
		if (step == 0)
		{
			// the lobby of a test copy (-multiInstance) uses this address: loopback only, so no firewall rule and no traffic on the network
			TheWritableGlobalData->m_defaultIP = 0x7F000001;
			clickButton("MainMenu.wnd:ButtonNetwork");
			s_testNextMs = ms + 10000.0;
		}
		else if (step == 1)
		{
			clickButton("LanLobbyMenu.wnd:ButtonHost");
			s_testNextMs = ms + 10000.0;
		}
		else if (step - 2 < rounds * slots * 2)
		{
			const int choice = (step - 2) / 2;
			const int round = choice / slots;
			const int slot = 1 + choice % slots;
			char name[64];
			snprintf(name, sizeof(name), "LanGameOptionsMenu.wnd:ComboBoxPlayer%d", slot);
			if ((step - 2) % 2 == 0)
			{
				// open the drop-down list like a click on its button
				GameWindow *combo = findWindow(name);
				GameWindow *button = combo != nullptr ? GadgetComboBoxGetDropDownButton(combo) : nullptr;
				if (button != nullptr)
					TheWindowManager->winSendSystemMsg(combo, GBM_SELECTED, (WindowMsgData)button, 0);
				testAction((std::string("open ") + name).c_str(), button != nullptr);
				s_testNextMs = ms + 700.0;
			}
			else
			{
				// SLOT_EASY_AI = 2, SLOT_MED_AI = 3, SLOT_BRUTAL_AI = 4: a different level every round
				selectCombo(name, 2 + (round + slot) % 3);
				s_testNextMs = ms + 1500.0;
			}
		}
		else if (step - 2 == rounds * slots * 2)
		{
			std::string path = std::string(TheGlobalData->getPath_UserData().str()) + "lan_slots.png";
			if (TheDisplay != nullptr)
				TheDisplay->takeScreenShotToFile(SCREENSHOT_PNG, path.c_str());
			testAction(("picture " + path).c_str(), TheDisplay != nullptr);
			s_testNextMs = ms + 10000.0;
		}
		else
		{
			quitTest();
			s_testStep = -2;
		}
	}

	void resetFrame()
	{
		memset(s_frameTicks, 0, sizeof(s_frameTicks));
		for (int i = 0; i < FrameProfile::COUNTER_COUNT; ++i)
			s_counters[i] = 0.0;
		memset(s_eventMs, 0, sizeof(s_eventMs));
		memset(s_eventN, 0, sizeof(s_eventN));
		s_eventCount = 0;
		s_eventsDropped = 0;
	}

	// Closes the engine frame that ends now: a line for hitch.csv when it was long, and the summary.
	void endHitchFrame(__int64 now)
	{
		if (s_frameStart == 0 || !startWriter())
			return;
		const double frameMs = (now - s_frameStart) * s_toMs;
		const char *mode = currentMode();
		const std::string layout = currentLayout();
		char timeNow[32];
		timeText(timeNow, sizeof(timeNow));

		if (frameMs >= HITCH_MIN_MS)
		{
			// the stages that do not overlap, so that rest = time no stage covers
			static const FrameProfile::Stage topLevel[] =
			{
				FrameProfile::STAGE_LOGIC, FrameProfile::STAGE_CLIENT, FrameProfile::STAGE_RADAR, FrameProfile::STAGE_AUDIO,
				FrameProfile::STAGE_MESSAGES, FrameProfile::STAGE_NETWORK, FrameProfile::STAGE_CRASH_RECORD,
				FrameProfile::STAGE_WINDOWS_OS, FrameProfile::STAGE_PACER
			};
			double covered = 0.0;
			for (size_t i = 0; i < ARRAY_SIZE(topLevel); ++i)
				covered += s_frameTicks[topLevel[i]] * s_toMs;

			std::string line;
			line.reserve(1024);
			char cell[160];
			snprintf(cell, sizeof(cell), "%s,%lld,%lld,%u,%u,%s,%s,%.3f,%.3f", timeNow, (long long)s_frameStart, (long long)now, s_renderCount,
				TheGameLogic != nullptr ? TheGameLogic->getFrame() : 0u, mode, layout.c_str(), frameMs, frameMs - covered);
			line += cell;
			for (int i = 0; i < FrameProfile::STAGE_COUNT; ++i)
			{
				snprintf(cell, sizeof(cell), ",%.3f", s_frameTicks[i] * s_toMs);
				line += cell;
			}
			for (int i = 0; i < FrameProfile::COUNTER_COUNT; ++i)
			{
				snprintf(cell, sizeof(cell), ",%.3f", s_counters[i]);
				line += cell;
			}
			for (int i = 0; i < FrameProfile::EVENT_COUNT; ++i)
			{
				snprintf(cell, sizeof(cell), ",%d,%.3f", s_eventN[i], s_eventMs[i]);
				line += cell;
			}
			snprintf(cell, sizeof(cell), ",%u,%u,", TheGameLogic != nullptr ? TheGameLogic->getObjectCount() : 0u,
				TheParticleSystemManager != nullptr ? TheParticleSystemManager->getParticleCount() : 0u);
			line += cell;
			for (int i = 0; i < s_eventCount; ++i)
			{
				snprintf(cell, sizeof(cell), "%s%s:%s:%.1fms:%lluB", i > 0 ? "|" : "", s_eventNames[s_events[i].kind], s_events[i].name,
					s_events[i].ms, s_events[i].bytes);
				line += cell;
			}
			if (s_eventsDropped > 0)
			{
				snprintf(cell, sizeof(cell), "|+%d more", s_eventsDropped);
				line += cell;
			}
			line += "\n";
			queueLine(false, line);
		}

		if (!s_sumFrames.empty() && (s_sumMode != mode || s_sumLayout != layout))
			flushSummary(timeNow);
		s_sumMode = mode;
		s_sumLayout = layout;
		s_sumFrames.push_back((float)frameMs);
		if (s_sumFrames.size() >= SUMMARY_FRAMES)
			flushSummary(timeNow);
	}
}

__int64 FrameProfile::ticks()
{
	LARGE_INTEGER t;
	QueryPerformanceCounter(&t);
	return t.QuadPart;
}

void FrameProfile::add(Stage stage, __int64 start)
{
	const __int64 spent = ticks() - start;
	s_frameTicks[stage] += spent;
	if (stage < STAGE_PERF_COUNT)
	{
		s_ticks[stage] += spent;
		++s_calls[stage];
	}
}

void FrameProfile::setCounter(Counter counter, double value)
{
	if (s_enabled)
		s_counters[counter] += value;
}

void FrameProfile::addEvent(Event event, const char *name, __int64 start, unsigned long long bytes, double minMs)
{
	if (!s_enabled || GetCurrentThreadId() != s_mainThread)
		return;
	const double ms = (ticks() - start) * s_toMs;
	s_eventMs[event] += ms;
	++s_eventN[event];
	if (ms < minMs)
		return;
	if (s_eventCount >= MAX_EVENTS)
	{
		++s_eventsDropped;
		return;
	}
	HitchEvent &e = s_events[s_eventCount++];
	e.kind = event;
	e.ms = (float)ms;
	e.bytes = bytes;
	const char *src = name != nullptr ? name : "";
	// the last part of a long path is the useful one
	const size_t len = strlen(src);
	if (len >= EVENT_NAME)
		src += len - (EVENT_NAME - 1);
	size_t i = 0;
	for (; src[i] != '\0' && i < EVENT_NAME - 1; ++i)
		e.name[i] = (src[i] == ',' || src[i] == '|' || src[i] == '\n' || src[i] == '\r') ? ';' : src[i];
	e.name[i] = '\0';
}

void FrameProfile::shutdown()
{
	if (s_enabled)
	{
		const MemoryNow mem = memoryNow();
		char text[320];
		snprintf(text, sizeof(text), "end peak_private_mb=%u peak_working_set_mb=%u peak_vram_mb=%u vram_budget_mb=%u replay_crc_checks=%u replay_crc_mismatches=%u replay_crc_hash=%08X",
			mem.peakPrivateMb, mem.peakWorkingSetMb, (unsigned)(s_peakVideoMemory.load() >> 20), mem.videoBudgetMb, s_crcChecks, s_crcMismatches, s_crcHash);
		note(text);
	}
	stopWriter();
}

void FrameProfile::note(const char *text)
{
	if (!s_enabled)
		return;
	char timeNow[32];
	timeText(timeNow, sizeof(timeNow));
	std::string line = std::string("# note ") + timeNow + " qpc=" + std::to_string((long long)ticks()) + " " + (text != nullptr ? text : "") + "\n";
	queueLine(true, line);
}

void FrameProfile::loadBegin()
{
	if (!s_enabled)
		return;
	s_loadStart = ticks();
	s_loadOwnMs = 0.0;
}

void FrameProfile::loadOwnDone()
{
	if (!s_enabled || s_loadStart == 0)
		return;
	LARGE_INTEGER freq;
	QueryPerformanceFrequency(&freq);
	s_loadOwnMs = (ticks() - s_loadStart) * 1000.0 / freq.QuadPart;
}

void FrameProfile::loadEnd(bool shell)
{
	if (!s_enabled || s_loadStart == 0)
		return;
	LARGE_INTEGER freq;
	QueryPerformanceFrequency(&freq);
	const double ms = (ticks() - s_loadStart) * 1000.0 / freq.QuadPart;
	s_loadStart = 0;
	const MemoryNow mem = memoryNow();
	char text[256];
	snprintf(text, sizeof(text), "load %s ms=%.0f own_ms=%.0f private_mb=%u working_set_mb=%u vram_mb=%u",
		shell ? "shell" : "match", ms, s_loadOwnMs, mem.privateMb, mem.workingSetMb, mem.videoMb);
	note(text);
}

void FrameProfile::noteReplayCRC(unsigned ours, unsigned recorded, unsigned frame)
{
	if (!s_enabled)
		return;
	++s_crcChecks;
	s_crcHash = (s_crcHash ^ ours) * 16777619u;
	if (ours != recorded && s_crcMismatches++ == 0)
	{
		char text[128];
		snprintf(text, sizeof(text), "replay CRC mismatch frame=%u ours=%08X recorded=%08X", frame, ours, recorded);
		note(text);
	}
}

void FrameProfile::setVideoMemoryQuery(void (*query)(unsigned long long &usage, unsigned long long &budget))
{
	s_videoMemoryQuery = query;
}

void FrameProfile::noteMutedOutput(float peak, unsigned frames)
{
	const unsigned milli = (unsigned)(peak * 1000.0f);
	unsigned old = s_mutedPeakMilli.load();
	while (milli > old && !s_mutedPeakMilli.compare_exchange_weak(old, milli))
	{
	}
	s_mutedFrames += frames;
}

void FrameProfile::setTest(const char *script)
{
	s_test = script != nullptr ? script : "";
}

void FrameProfile::onFrame()
{
	if (!s_enabled)
		return;

	static LARGE_INTEGER freq = { 0 };
	if (freq.QuadPart == 0)
	{
		QueryPerformanceFrequency(&freq);
		s_toMs = 1000.0 / freq.QuadPart;
		s_mainThread = GetCurrentThreadId();
	}
	const double toMs = s_toMs;

	const __int64 now = ticks();
	endHitchFrame(now);
	resetFrame();
	s_frameStart = now;
	++s_renderCount;
	runTest(now);

	if (TheGameLogic == nullptr || TheGlobalData == nullptr)
		return;

	const UnsignedInt frame = TheGameLogic->getFrame();
	if (!TheGameLogic->isInGame() || TheGameLogic->isInShellGame() || frame < s_lineStart)
	{
		memset(s_ticks, 0, sizeof(s_ticks));
		memset(s_calls, 0, sizeof(s_calls));
		s_frameMs.clear();
		s_lineStart = 0;
		s_lastFrame = now;
		return;
	}

	s_frameMs.push_back((float)((now - s_lastFrame) * toMs));
	s_lastFrame = now;
	if (frame < s_lineStart + LOGIC_FRAMES_PER_LINE)
		return;

	// TheSuperHackers @performance The row only goes into the queue; the writer thread adds the memory columns and does the disk work.
	if (!s_perfStarted)
	{
		if (!startWriter())
		{
			s_lineStart = frame;
			return;
		}
		s_perfStarted = true;
		queuePerfLine("frame,renders,frame_ms,p99_ms,max_ms,logic_ms,client_ms,drawables_ms,particles_ms,particledraw_ms,views_ms,ui_ms,present_ms,objects,particles,private_mb,working_set_mb,vram_mb\n");
	}

	double sum = 0.0;
	for (size_t i = 0; i < s_frameMs.size(); ++i)
		sum += s_frameMs[i];
	std::sort(s_frameMs.begin(), s_frameMs.end());
	const size_t count = s_frameMs.size();
	char part[128];
	snprintf(part, sizeof(part), "%u,%u,%.3f,%.3f,%.3f", frame, (unsigned)count, sum / count, s_frameMs[(count - 1) * 99 / 100], s_frameMs[count - 1]);
	std::string row = part;
	for (int i = 0; i < STAGE_PERF_COUNT; ++i)
	{
		// The logic runs less often than the frame is drawn, so it is given per logic frame and the rest per drawn frame.
		const int calls = i == STAGE_LOGIC ? s_calls[i] : (int)count;
		snprintf(part, sizeof(part), ",%.3f", calls > 0 ? s_ticks[i] * toMs / calls : 0.0);
		row += part;
	}
	snprintf(part, sizeof(part), ",%u,%u", TheGameLogic->getObjectCount(), TheParticleSystemManager ? TheParticleSystemManager->getParticleCount() : 0u);
	row += part;
	queuePerfLine(row);	// no line end: the writer adds private_mb, working_set_mb and vram_mb

	memset(s_ticks, 0, sizeof(s_ticks));
	memset(s_calls, 0, sizeof(s_calls));
	s_frameMs.clear();
	s_lineStart = frame;
	s_lastFrame = ticks();
}
