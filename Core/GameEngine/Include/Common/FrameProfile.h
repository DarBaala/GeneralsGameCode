// -perfLog: main thread time per stage of the frame, written to perf.csv in the user data folder every 300 logic frames.
// With -perfLog the hitch log is on as well: every engine frame over 100 ms goes to hitch.csv (menus, shell map and match),
// with the time of each stage in that frame, the device counters of that frame and the slow loads it did. A summary per
// 600 frames goes to hitch_sum.csv. Lines are kept in memory and written by a separate thread, never in the measured frame.
#pragma once

class FrameProfile
{
public:
	enum Stage
	{
		// perf.csv columns, in this order
		STAGE_LOGIC,          ///< GameLogic::update
		STAGE_CLIENT,         ///< GameClient::update, everything below included
		STAGE_DRAWABLES,      ///< Drawable::updateDrawable of all drawables
		STAGE_PARTICLES,      ///< particle simulation
		STAGE_PARTICLE_DRAW,  ///< particle vertex buffers and shadow textures
		STAGE_VIEWS,          ///< the 3D scene
		STAGE_UI,             ///< in game UI
		STAGE_PRESENT,        ///< submission and present, waiting for the GPU included
		STAGE_PERF_COUNT,
		// hitch.csv only
		STAGE_RADAR = STAGE_PERF_COUNT, ///< TheRadar->UPDATE (GameEngine::update)
		STAGE_AUDIO,          ///< TheAudio->UPDATE
		STAGE_MESSAGES,       ///< TheMessageStream->propagateMessages
		STAGE_NETWORK,        ///< TheNetwork->UPDATE
		STAGE_CRASH_RECORD,   ///< CrashRecord::updateFromGame
		STAGE_WINDOWS_OS,     ///< Win32GameEngine::serviceWindowsOS after the engine update: message dispatch (WndProc)
		STAGE_PACER,          ///< FramePacer::update: frame limiter sleep
		STAGE_INPUT,          ///< GameClient::update up to the window manager: intro, snow, 2D animations, keyboard, Eva, mouse
		STAGE_WINDOW_MANAGER, ///< TheWindowManager->UPDATE
		STAGE_VIDEO,          ///< TheVideoPlayer->UPDATE
		STAGE_TERRAIN_VISUAL, ///< TheTerrainVisual->UPDATE
		STAGE_DISPLAY_UPDATE, ///< TheDisplay->UPDATE
		STAGE_DRAW,           ///< TheDisplay->DRAW, the drawing stages above included
		STAGE_DRAW_WINDOWS,   ///< the window system drawing inside the UI stage (menus, control bar)
		STAGE_BEGIN_RENDER,   ///< WW3D::Begin_Render inside TheDisplay->DRAW: waiting for a free frame slot included
		STAGE_STRINGS,        ///< TheDisplayStringManager->update
		STAGE_SHELL,          ///< TheShell->UPDATE
		STAGE_INGAME_UI_UPDATE, ///< TheInGameUI->UPDATE
		STAGE_COUNT
	};

	/// Device and game counters of one frame, filled in by the display after the frame was presented.
	enum Counter
	{
		COUNTER_PSO_CREATES,
		COUNTER_PSO_MS,
		COUNTER_SHADER_COMPILES,
		COUNTER_SHADER_MS,
		COUNTER_SHADER_CACHE_HITS,
		COUNTER_TEXTURE_LOAD_MS,     ///< TextureLoader on the main thread
		COUNTER_TEXTURE_CREATE_MS,
		COUNTER_TEXTURE_UPLOADS,
		COUNTER_TEXTURE_UPLOAD_KB,
		COUNTER_UPLOAD_EXECUTES,
		COUNTER_UPLOAD_EXECUTE_MS,
		COUNTER_WAIT_SLOT_N,
		COUNTER_WAIT_SLOT_MS,
		COUNTER_WAIT_UPLOADS_N,
		COUNTER_WAIT_UPLOADS_MS,
		COUNTER_WAIT_FLUSH_N,
		COUNTER_WAIT_FLUSH_MS,
		COUNTER_WAIT_OTHER_MS,
		COUNTER_DRAWS,
		COUNTER_SUBMIT_MS,
		COUNTER_PRESENT_MS,
		COUNTER_COUNT
	};

	/// Slow single events of a frame, with a name.
	enum Event
	{
		EVENT_TEXTURE,      ///< synchronous texture load on first use
		EVENT_MODEL,        ///< W3D file loaded on first use
		EVENT_SOUND,        ///< sound file opened and decoded on the main thread
		EVENT_REPLAY_FLUSH, ///< replay file flush
		EVENT_WINDOW_MSG,   ///< one window message that took over 2 ms
		EVENT_COUNT
	};

	class Scope
	{
	public:
		explicit Scope(Stage stage) : m_stage(stage), m_start(s_enabled ? ticks() : 0) {}
		~Scope() { if (m_start != 0) add(m_stage, m_start); }
	private:
		Scope(const Scope &);
		Scope &operator=(const Scope &);
		Stage m_stage;
		__int64 m_start;
	};

	/// Times one event; reports it when it took at least the given time.
	class EventScope
	{
	public:
		EventScope(Event event, const char *name, double minMs = 0.5) : m_event(event), m_name(name), m_minMs(minMs), m_start(s_enabled ? ticks() : 0) {}
		~EventScope() { if (m_start != 0) addEvent(m_event, m_name, m_start, 0, m_minMs); }
		void setName(const char *name) { m_name = name; }
	private:
		EventScope(const EventScope &);
		EventScope &operator=(const EventScope &);
		Event m_event;
		const char *m_name;
		double m_minMs;
		__int64 m_start;
	};

	static void enable() { s_enabled = true; }
	static bool isEnabled() { return s_enabled; }
	static void onFrame(); ///< once per engine update
	static void setCounter(Counter counter, double value);
	/// An event that started at start (QueryPerformanceCounter) and ends now; kept when it took at least minMs.
	static void addEvent(Event event, const char *name, __int64 start, unsigned long long bytes, double minMs);
	static void shutdown(); ///< writes what is left
	/// -hitchTest <script>: made-up menu clicks for freeze measurements (test only, see FrameProfile.cpp).
	static void setTest(const char *script);
	/// -muteOutput (test only): the sound device gets silence after the mix; hitch_sum.csv shows the peak of the mix.
	static void muteOutput() { s_muteOutput = true; }
	static bool isOutputMuted() { return s_muteOutput; }
	static void noteMutedOutput(float peak, unsigned frames); ///< audio thread

	/// A "# note" line in hitch_sum.csv; any thread.
	static void note(const char *text);
	/// Loading of a map (startNewGame): begin, own part done (before waiting for the others), end.
	static void loadBegin();
	static void loadOwnDone();
	static void loadEnd(bool shell);
	/// A replay checksum compared with the recorded one (local player); counted and hashed for the end line.
	static void noteReplayCRC(unsigned ours, unsigned recorded, unsigned frame);
	/// Set by the display: video memory in use and the budget of this process, in bytes.
	static void setVideoMemoryQuery(void (*query)(unsigned long long &usage, unsigned long long &budget));

	static __int64 ticks();
	/// Adds the time from start (ticks()) to now to a stage; what Scope does.
	static void add(Stage stage, __int64 start);

private:
	static bool s_enabled;
	static bool s_muteOutput;
};
