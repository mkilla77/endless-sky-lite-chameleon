// ES-lite port, Stage 3d: a second pilot in one session. The game data are used up by the first one (there is no copy to go back to), so the
// finished game memory is loaded again. What must live on - saved games, pilots, settings, and what the player wants - goes along in one block of bytes.
#pragma once

#include <filesystem>
#include <memory>
#include <string>

class Gamerules;
class PilotProfile;
class PlayerInfo;
class StartConditions;
class UI;

namespace PortReload {
	// On the PC the block goes through this file, and the program ends with code 3 (--resume FILE). The core keeps it in memory.
	extern std::string file;

	// Called by PlayerInfo::Load and PlayerInfo::New. They do not come back if somebody has already played in this universe.
	void BeforeLoad(const std::string &path);
	void BeforeNew(const StartConditions &start, const std::shared_ptr<PilotProfile> &pilot);
	// The player goes back to the title from the game over screen or ends the program: only the files live on.
	[[noreturn]] void Title();

	// In the fresh copy, with the title menu on the screen: take the files back and do what was wanted.
	void Resume(PlayerInfo &player, UI &menus, UI &game);

	// More text that lives on, for the test script.
	extern std::string extra;

	// On the core: all files as one block, made again whenever a pilot was saved. If the game stops with a fault, it starts again with these.
	extern std::string saved;
	void Saved();

	// On the core, once per step: if a saved game or a setting was written, changed or deleted, all of it goes to the card (soft/save.h), into the
	// one file that was prepared for it. Returns why that was not possible, but only the first time.
	const char *Keep();
	// Why saved games are in memory only; empty if they are on the card.
	extern std::string trouble;
}
