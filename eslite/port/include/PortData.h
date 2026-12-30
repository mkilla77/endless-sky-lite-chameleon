// ES-lite port: the data diet (Stage 1b). Keeps less of ES's game data in RAM
// without changing what the game does:
// - data files are parsed one root node at a time, not as one tree per file;
// - mission templates keep only what Mission::CanOffer reads; the whole mission
//   is read back from its data file when it is instantiated (offered);
// - GameData keeps no second copy of the universe to revert to: loading a
//   second pilot in one session needs a fresh load of the game data.
// --no-diet turns all of it off, for baseline runs with the same binary.
#pragma once

#include <cstdint>
#include <filesystem>
#include <set>
#include <string>

class ConditionsStore;
class Planet;
class System;

namespace PortData {
	extern bool diet;
	// --check-diet: keep full mission copies too and compare (see Mission.cpp).
	extern bool check;

	// Where a root node's text is in a data file.
	struct SourceRef {
		uint16_t file = 0;
		uint32_t offset = 0;
		uint32_t length = 0;
	};

	// Splits a data file into root nodes. With the diet off, the whole file is one chunk.
	class ChunkReader {
	public:
		explicit ChunkReader(const std::filesystem::path &path);
		// The text of the next root node (with the comments and blank lines after it),
		// or false at the end of the file. A mission template comes back slimmed.
		bool Next(std::string &chunk);
		const SourceRef &Source() const { return source; }
		bool IsSlimMission() const { return slimMission; }
		// The chunk before slimming (kept only with --check-diet).
		const std::string &FullText() const { return fullText; }

	private:
		std::string text;
		size_t pos = 0;
		SourceRef source;
		bool slimMission = false;
		std::string fullText;
	};

	// A mission node without the parts Mission::CanOffer does not read.
	std::string SlimMission(const std::string &text);

	// The player's conditions and visited sets, as UniverseObjects::LoadFile got them.
	struct LoadContext {
		const ConditionsStore *conditions = nullptr;
		const std::set<const System *> *systems = nullptr;
		const std::set<const Planet *> *planets = nullptr;
	};
	extern LoadContext context;

	// The sprite table: one line per sprite with what loading its image files sets
	// (written by the benchmark with --write-sprites from a run without the diet).
	extern std::filesystem::path spriteTable;
	// Fills SpriteSet from the table; false if there is no table.
	bool LoadSprites();
	// Collision outlines traced by ES's own code from the real images (--masks FILE), written by a run
	// without the diet and with raw pixels (--write-masks FILE). Sprites that are not in the file keep their ellipse.
	extern std::filesystem::path maskFile;
	// LoadSprites gives every sprite the outline of its first frame. This adds the outlines of the other frames for the sprites
	// that the loaded data use (those of all moving ships and asteroids would take 1 MB). Call it when all data are loaded.
	void LoadMasks();
	void WriteMasks(const std::filesystem::path &path);
	void WriteSprites(const std::filesystem::path &path);

	// Reads a node's text back from its data file (on the Chameleon: from the SD card).
	std::string Read(const SourceRef &ref);
	// Counters for the benchmark report.
	extern unsigned long missionReads;
	extern unsigned long long missionReadBytes;
}
