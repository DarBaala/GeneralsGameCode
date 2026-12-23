#include "PreRTS.h"
#include "Common/FrameProfile.h"
#include "Common/GlobalData.h"
#include "GameClient/GameClient.h"
#include "GameClient/ParticleSys.h"
#include "GameLogic/GameLogic.h"
#include <algorithm>
#include <vector>

bool FrameProfile::s_enabled = false;

namespace
{
	enum { LOGIC_FRAMES_PER_LINE = 300 };
	__int64 s_ticks[FrameProfile::STAGE_COUNT];
	int s_calls[FrameProfile::STAGE_COUNT];
	std::vector<float> s_frameMs;
	__int64 s_lastFrame = 0;
	UnsignedInt s_lineStart = 0;
	FILE *s_file = nullptr;
}

__int64 FrameProfile::ticks()
{
	LARGE_INTEGER t;
	QueryPerformanceCounter(&t);
	return t.QuadPart;
}

void FrameProfile::add(Stage stage, __int64 start)
{
	s_ticks[stage] += ticks() - start;
	++s_calls[stage];
}

void FrameProfile::onFrame()
{
	if (!s_enabled || TheGameLogic == nullptr || TheGlobalData == nullptr)
		return;

	static LARGE_INTEGER freq = { 0 };
	if (freq.QuadPart == 0)
		QueryPerformanceFrequency(&freq);
	const double toMs = 1000.0 / freq.QuadPart;

	const __int64 now = ticks();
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

	if (s_file == nullptr)
	{
		AsciiString path = TheGlobalData->getPath_UserData();
		path.concat("perf.csv");
		s_file = fopen(path.str(), "w");
		if (s_file == nullptr)
		{
			s_enabled = false;
			return;
		}
		fprintf(s_file, "frame,renders,frame_ms,p99_ms,max_ms,logic_ms,client_ms,drawables_ms,particles_ms,particledraw_ms,views_ms,ui_ms,present_ms,objects,particles\n");
	}

	double sum = 0.0;
	for (size_t i = 0; i < s_frameMs.size(); ++i)
		sum += s_frameMs[i];
	std::sort(s_frameMs.begin(), s_frameMs.end());
	const size_t count = s_frameMs.size();
	fprintf(s_file, "%u,%u,%.3f,%.3f,%.3f", frame, (unsigned)count, sum / count, s_frameMs[(count - 1) * 99 / 100], s_frameMs[count - 1]);
	for (int i = 0; i < STAGE_COUNT; ++i)
	{
		// The logic runs less often than the frame is drawn, so it is given per logic frame and the rest per drawn frame.
		const int calls = i == STAGE_LOGIC ? s_calls[i] : (int)count;
		fprintf(s_file, ",%.3f", calls > 0 ? s_ticks[i] * toMs / calls : 0.0);
	}
	fprintf(s_file, ",%u,%u\n", TheGameLogic->getObjectCount(), TheParticleSystemManager ? TheParticleSystemManager->getParticleCount() : 0u);
	fflush(s_file);

	memset(s_ticks, 0, sizeof(s_ticks));
	memset(s_calls, 0, sizeof(s_calls));
	s_frameMs.clear();
	s_lineStart = frame;
	s_lastFrame = ticks();
}
