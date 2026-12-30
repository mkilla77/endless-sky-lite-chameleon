// ES-lite port: paths and switches shared by the port files and the benchmark.
#pragma once

#include <cstddef>
#include <filesystem>
#include <string>

namespace PortConfig {
	// Image size manifest (tools/image_manifest.py) and raw pixel files (tools/png_to_raw.py).
	extern std::filesystem::path imageManifest;
	extern std::filesystem::path rawImageRoot;
	// Heap bytes taken by the port's own image manifest (to subtract from ES's heap).
	extern size_t manifestHeapBytes;

	// The most ships in the player's system for new fleets to appear (--ship-cap N; 0: no cap).
	extern size_t shipCap;
	// The setting "Asteroid fields": 2: all, 1: only those that can be mined, 0: none.
	extern int asteroids;
	// For the log on the core: ships and shots in the last step, the most ships since the last line, and the system's name.
	extern size_t ships, mostShips, shots;
	extern const std::string *place;

	// Reads --manifest <file> and --raw <dir> from the command line.
	void Parse(const char *const *argv);
}

// Heap growth while loading game data, by root node type (UniverseObjects::LoadFile).
namespace PortHeap {
	void Note(const std::string &key, long long bytes);
	void NoteParseTree(long long bytes);
	// Heap in use at a named point (printed by Print).
	void Mark(const char *label);
	void Print();
}
