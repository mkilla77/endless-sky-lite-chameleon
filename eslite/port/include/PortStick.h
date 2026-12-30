// ES-lite port: the joysticks, and the player's choices for them ("Preferences", "Controls", third page). Kept in keys.txt with the keys.
#pragma once

#include "Command.h"

#include <SDL2/SDL.h>

#include <map>
#include <string>

class DataNode;
class DataWriter;

namespace PortStick {
	// The seven lines of a joystick, and its directions once more for the time while button 2 (or 3, option HOLD) is held.
	enum Input {UP, DOWN, LEFT, RIGHT, BUTTON1, BUTTON2, BUTTON3, SECOND_UP, SECOND_DOWN, SECOND_LEFT, SECOND_RIGHT, INPUTS};
	std::string Name(int input);
	const Command &Function(int input);
	void SetFunction(int input, const Command &command);

	enum Option {PORT, MENUS, SPEED, HOLD, OPTIONS};
	const char *OptionName(int option);
	const char *OptionValue(int option);
	// The next (1) or the previous (-1) value.
	void Change(int option, int by);

	// All four ports, a byte each, 1 = pressed: up, down, left, right, button 1, 2, 3. From the core, and from a test script.
	extern unsigned lines, scripted;
	// Steps for which every port may move the pointer: the page with the choices is open, and a wrong port must not lock the player out.
	extern int everyPort;
	// What is pressed on which port, in words.
	std::string Pressed();
	// What is held now counts only after it was let go.
	void Settle();
	// Once per logic step. In flight the inputs do what the player has chosen, elsewhere the stick moves the pointer or the selection.
	void Step(bool inFlight);

	// In flight each input is a key of its own that no keyboard has. These two are for class Command.
	bool IsKey(SDL_Keycode key);
	const Command &FunctionOf(SDL_Keycode key);
	Command Held();

	// Lines of keys.txt. Load: false if it is not about joysticks. "commands" gives the command for its description.
	bool Load(const DataNode &node, const std::map<std::string, Command> &commands);
	void Save(DataWriter &out);
}
