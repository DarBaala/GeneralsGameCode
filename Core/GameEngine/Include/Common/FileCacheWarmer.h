// TheSuperHackers @feature Warm file cache (Options.ini WarmFileCache, command line -warmFileCache 0|1).
// A background thread reads the archives that the game reads during a match (models, textures, sounds, speech) once
// from start to end, so that a later first use is served from the Windows file cache and not from the drive. Some SSDs
// stop answering single reads for one to two seconds; inside a match such a read stopped the whole game.
// The thread uses its own file handles, touches no game data, runs at the lowest CPU and I/O priority, skips archives
// when free memory is low and ends at once when the game exits. Any error just ends the thread.
#pragma once

#include <string>
#include <vector>

class FileCacheWarmer
{
public:
	/// Starts the thread for these archive paths (full paths); does nothing when it already runs.
	static void start(const std::vector<std::string> &archivePaths);
	/// Asks the thread to stop, cancels a read in progress and waits up to 500 ms for it.
	static void stop();
};
