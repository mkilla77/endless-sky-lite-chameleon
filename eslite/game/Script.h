// ES-lite, Stage 3d: a small script that plays the game for the tests. GPL-3.0-or-later.
//
// One command per line, # begins a comment. Coordinates are ES's: 0 0 is the middle of its 1024 x 768 screen.
//   wait N                 let N steps pass (60 a second)
//   key NAME [N]           press a key for N steps (2) and let it go; names as in ES ("Left", "Return", "a")
//   down NAME / up NAME    press it / let it go
//   text WORDS             type
//   joy PORT BITS [N]      the joystick in that port: 1 up, 2 down, 4 left, 8 right, 16, 32, 64 buttons; for N steps, or until the next "joy"
//   move X Y / click X Y [right] / double X Y / drag X Y X2 Y2 / wheel N
//   until WHAT [N]         wait until that is true, at most N steps (3600), otherwise the test has failed.
//                          WHAT: landed, flying, menu, panel (something lies over the flight screen), dead, system NAME, idle (no enemies near)
//                          pilot: one is loaded
//                          planet: landed, and no conversation or question is open
//                          stick NUMBER FUNCTION, port VALUE: the choices for the joystick; pointer X Y: it is there; thrust: the joystick
//                          holds the thrust; fast: the ship moves
//   talk                   press Return until no conversation or question is open
//   expect WHAT            the same, but now or never
//   if WHAT COMMAND        run the command only if that is true
//   fleet NAME N           N ships of that fleet arrive near the player (for fights); "fleet NAME N ahead": in a row in front
//   nohelp                 all help texts count as read
//   credits N              set the account
//   explore                all star systems count as visited
//   heal [always|never]    the own ship is repaired and full of fuel, now or all the time
//   goto SYSTEM            plan the shortest way there and start the jumps with the key "j"
//   shot NAME              keep the next picture as NAME.bmp
//   print                  one line about the state
//   random N               N steps of random keys and clicks
//   repeat N ... end       (can be nested)
//   quit
#pragma once

#include <string>
#include <vector>

class PlayerInfo;
class UI;

class Script {
public:
	bool Load(const std::string &path, const std::string &shots);
	// Once per step, before the events are handled. Returns false when the script has ended.
	bool Step(PlayerInfo &player, UI &menus, UI &game);
	int Failures() const { return failures; }
	// The place in the script as text: it goes on after the game memory was loaded again.
	std::string State() const;
	void SetState(const std::string &state);

private:
	struct Line { int number; std::string command, rest; };
	bool Play(PlayerInfo &player, UI &menus, UI &game);
	bool Is(const std::string &what, PlayerInfo &player, UI &menus, UI &game) const;
	bool Run(const std::string &command, const std::string &rest, int number, PlayerInfo &player, UI &menus, UI &game);
	void Fail(int number, const std::string &text);

	std::vector<Line> lines;
	std::vector<std::pair<size_t, int>> loops;
	std::string shotFolder;
	size_t at = 0;
	int waiting = 0;
	int randomSteps = 0;
	bool healing = false;
	std::string condition;
	bool talking = false;
	int conditionLine = 0;
	struct Release { int steps; int key; int button; };
	std::vector<Release> releases;
	std::string typing;
	int failures = 0;
	unsigned long step = 0;
	unsigned seed = 1;
};
