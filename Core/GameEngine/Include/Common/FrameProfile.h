// -perfLog: main thread time per stage of the frame, written to perf.csv in the user data folder every 300 logic frames.
#pragma once

class FrameProfile
{
public:
	enum Stage
	{
		STAGE_LOGIC,          ///< GameLogic::update
		STAGE_CLIENT,         ///< GameClient::update, everything below included
		STAGE_DRAWABLES,      ///< Drawable::updateDrawable of all drawables
		STAGE_PARTICLES,      ///< particle simulation
		STAGE_PARTICLE_DRAW,  ///< particle vertex buffers and shadow textures
		STAGE_VIEWS,          ///< the 3D scene
		STAGE_UI,             ///< in game UI
		STAGE_PRESENT,        ///< submission and present, waiting for the GPU included
		STAGE_COUNT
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

	static void enable() { s_enabled = true; }
	static void onFrame(); ///< once per engine update

private:
	static __int64 ticks();
	static void add(Stage stage, __int64 start);
	static bool s_enabled;
};
