// ES-lite port: joysticks (see PortStick.h). Uses Endless Sky's classes; GPL-3.0-or-later, as Endless Sky.
#include "PortStick.h"

#include "DataNode.h"
#include "DataWriter.h"
#include "PortInput.h"

#include <algorithm>
#include <cstring>

using namespace std;

namespace {
	using namespace PortStick;

	// All four ports in this step.
	unsigned ports = 0;

	// The first dock (without MIDI sockets) has only one line for button 3 of port 2 and button 2 of port 4, and one for
	// button 3 of port 1 and button 2 of port 3 (chameleon_docking_station.vhd), and the core cannot tell which it was.
	// If nothing else ever came from the other port, no joystick is there. A press keeps its meaning until it ends.
	unsigned Shared(unsigned all, bool one, bool onlyTwo)
	{
		static bool used[4] = {}, held[2] = {}, third[2] = {};
		for(int port = 0; port < 4; ++port)
			if(all >> 8 * port & (port < 2 ? 127 : 127 & ~32))
				used[port] = true;
		const bool now[2] = {one && used[0] && !used[2], used[1] && (!used[3] || onlyTwo)};
		for(int port = 0; port < 2; ++port)
		{
			const unsigned line = 32u << 8 * (port + 2);
			if(!(all & line))
				held[port] = false;
			else if(!held[port])
			{
				held[port] = true;
				third[port] = now[port];
			}
			if(held[port] && third[port])
				all = (all & ~line) | 64u << 8 * port;
		}
		return all;
	}

	// Pushed over quickly, a stick can close opposite contacts at the same time: the later one counts.
	unsigned OneWay(unsigned j)
	{
		static unsigned was = 0, winner[2] = {};
		const unsigned fresh = j & ~was;
		was = j;
		for(int pair = 0; pair < 2; ++pair)
		{
			const unsigned both = 3u << 2 * pair;
			if((j & both) != both)
				winner[pair] = j & both;
			else
			{
				if((fresh & both) && (fresh & both) != both)
					winner[pair] = fresh & both;
				j = (j & ~both) | winner[pair];
			}
		}
		return j;
	}

	const char *const NAMES[INPUTS] = {"Up", "Down", "Left", "Right", "Button 1", "Button 2", "Button 3",
		"Held + up", "Held + down", "Held + left", "Held + right"};

	struct Choice {
		const char *name;
		const char *values[6];
		int count, value;
	};
	Choice choices[OPTIONS] = {
		{"Port", {"2, 3 or 4", "2", "3", "4", "1", "off"}, 6, 0},
		{"In menus it moves", {"the pointer", "the selection"}, 2, 0},
		{"Pointer speed", {"slow", "normal", "fast"}, 3, 1},
		// Many pads have only two buttons here (a Mega Drive pad: B and C), so it begins with button 2.
		{"Button to hold", {"button 2", "button 3"}, 2, 0}
	};
	// Port 1 shares its lines with the C64's keyboard, so it counts only if the player wants it.
	const unsigned PORTS[6] = {14, 2, 4, 8, 1, 0};

	Command &Slot(int input)
	{
		static Command functions[INPUTS] = {Command::FORWARD, Command::BACK, Command::LEFT, Command::RIGHT,
			Command::PRIMARY, Command::SECONDARY, Command::STOP, Command::JUMP, Command::LAND, Command::NEAREST, Command::MAP};
		return functions[input];
	}

	// What the joystick can hold down: the inputs in flight, and these for the menus.
	enum {ARROWS = INPUTS, RETURN = ARROWS + 4, ESCAPE, CLICK, OUTPUTS};
	constexpr int FIRST_KEY = 240;
	SDL_Keycode KeyFor(int output)
	{
		static const SDL_Keycode MENU_KEYS[] = {SDLK_UP, SDLK_DOWN, SDLK_LEFT, SDLK_RIGHT, SDLK_RETURN, SDLK_ESCAPE};
		return output < INPUTS ? SDL_SCANCODE_TO_KEYCODE(FIRST_KEY + output) : MENU_KEYS[output - ARROWS];
	}

	unsigned held = 0;
	// Inputs that were already held when flight and menus changed places.
	unsigned dead = 127;
	bool flight = false;
	// For each direction: 1 it was pressed alone, 2 while the button for the second functions was held.
	int way[4] = {};
	// That button: 1 it is held and may still become a tap, 2 it was used together with a direction, 3 it is held for its
	// own function. Then how long it is held, and the steps for which a tap still holds its function.
	int second = 0, since = 0, tap = 0;
	constexpr int LONG = 45;

	// Steering and guns begin at once, even on that button. Missiles are few and a landing takes long, so they wait
	// until it is clear that no direction follows.
	bool AtOnce(const Command &command)
	{
		return command.Has(Command::FORWARD | Command::BACK | Command::LEFT | Command::RIGHT
			| Command::AFTERBURNER | Command::PRIMARY);
	}
	// The pointer: steps since the stick is moved, and what is left of its way, in 1/64.
	int moving = 0, restX = 0, restY = 0;

	unsigned Flight(unsigned j)
	{
		const int button = BUTTON2 + choices[HOLD].value;
		const bool pressed = j >> button & 1;
		const Command &own = Slot(button);
		unsigned is = j & 0x70 & ~(1u << button);
		if(pressed && !second)
		{
			second = 1;
			since = 0;
		}
		for(int d = 0; d < 4; ++d)
		{
			if(!(j >> d & 1))
				way[d] = 0;
			else if(!way[d])
				way[d] = pressed && second < 3 && Slot(SECOND_UP + d) ? 2 : 1;
			if(way[d])
				is |= 1u << (way[d] == 2 ? SECOND_UP + d : d);
			if(way[d] == 2)
				second = 2;
		}
		if(AtOnce(own))
			is |= j & 1u << button;
		else
		{
			// Its own function comes when it is let go without a direction. Held for long, a weapon goes on firing.
			if(!pressed && second == 1)
				tap = 4;
			else if(second == 1 && own.Has(Command::SECONDARY) && ++since > LONG)
				second = 3;
			if(tap || second == 3)
				is |= 1u << button;
			if(tap)
				--tap;
		}
		if(!pressed)
		{
			if(second == 3)
				is &= ~(1u << button);
			second = 0;
		}
		return is;
	}

	void MovePointer(unsigned j)
	{
		const int x = static_cast<int>(j >> 3 & 1) - static_cast<int>(j >> 2 & 1);
		const int y = static_cast<int>(j >> 1 & 1) - static_cast<int>(j & 1);
		if(!x && !y)
		{
			moving = restX = restY = 0;
			return;
		}
		// A touch moves it by a point or two, after half a second it is fast.
		static const int PERCENT[3] = {60, 100, 160};
		int speed = min(64 + 16 * moving++, 768) * PERCENT[choices[SPEED].value] / 100;
		if(x && y)
			speed = speed * 45 / 64;
		restX += x * speed;
		restY += y * speed;
		const int dx = restX / 64, dy = restY / 64;
		restX -= dx * 64;
		restY -= dy * 64;
		PortInput::MouseMove(dx, dy);
	}
}



namespace PortStick {
	unsigned lines = 0, scripted = 0;
	int everyPort = 0;



	string Name(int input)
	{
		return input < SECOND_UP ? NAMES[input] : string(choices[HOLD].value ? "Button 3" : "Button 2") + (NAMES[input] + 4);
	}



	const Command &Function(int input) { return Slot(input); }
	void SetFunction(int input, const Command &command) { Slot(input) = command; }



	const char *OptionName(int option) { return choices[option].name; }
	const char *OptionValue(int option) { return choices[option].values[choices[option].value]; }



	void Change(int option, int by)
	{
		Choice &c = choices[option];
		c.value = (c.value + by + c.count) % c.count;
	}



	string Pressed()
	{
		string text;
		for(int port = 0; port < 4; ++port)
		{
			const unsigned j = ports >> 8 * port & 127;
			if(!j)
				continue;
			text += (text.empty() ? "port " : "; port ") + to_string(port + 1) + ":";
			for(int i = 0; i < SECOND_UP; ++i)
				if(j >> i & 1)
					text += string(" ") + NAMES[i];
		}
		return text.empty() ? "nothing" : text;
	}



	void Settle()
	{
		dead = 127;
	}



	void Step(bool inFlight)
	{
		unsigned chosen = PORTS[choices[PORT].value], j = 0;
		ports = Shared(lines | scripted, chosen == 1, chosen == 2);
		if(everyPort > 0)
		{
			--everyPort;
			chosen |= PORTS[0];
		}
		for(int port = 0; port < 4; ++port)
			if(chosen >> port & 1)
				j |= ports >> 8 * port & 127;
		j = OneWay(j);

		// A window that opens while the player fires must not be answered by the same press.
		if(inFlight != flight)
		{
			flight = inFlight;
			dead = j;
		}
		dead &= j;
		j &= ~dead;

		unsigned is = 0;
		if(flight)
			is = Flight(j);
		else
		{
			fill(begin(way), end(way), 0);
			second = tap = 0;
			if(choices[MENUS].value)
				is = (j & 15) << ARROWS | (j >> BUTTON1 & 1) << RETURN | (j >> BUTTON2 & 1) << ESCAPE;
			else
			{
				MovePointer(j);
				is = (j >> BUTTON1 & 1) << CLICK | (j >> BUTTON2 & 1) << ESCAPE | (j >> BUTTON3 & 1) << RETURN;
			}
		}
		const unsigned changed = is ^ held;
		held = is;
		for(int i = 0; i < OUTPUTS; ++i)
			if(changed >> i & 1)
			{
				if(i == CLICK)
					PortInput::Button(SDL_BUTTON_LEFT, is >> i & 1);
				else
					PortInput::Key(KeyFor(i), is >> i & 1);
			}
	}



	bool IsKey(SDL_Keycode key)
	{
		return key >= KeyFor(0) && key <= KeyFor(INPUTS - 1);
	}



	const Command &FunctionOf(SDL_Keycode key)
	{
		return Slot(key - KeyFor(0));
	}



	Command Held()
	{
		Command all;
		for(int i = 0; i < INPUTS; ++i)
			if(held >> i & 1)
				all |= Slot(i);
		return all;
	}



	bool Load(const DataNode &node, const map<string, Command> &commands)
	{
		static const string PREFIX = "joystick: ";
		const string &token = node.Token(0);
		if(!token.starts_with(PREFIX))
			return false;
		if(node.Size() < 2)
			return true;
		const char *name = token.c_str() + PREFIX.size();
		for(Choice &c : choices)
			if(!strcmp(name, c.name))
				for(int i = 0; i < c.count; ++i)
					if(node.Token(1) == c.values[i])
						c.value = i;
		for(int i = 0; i < INPUTS; ++i)
			if(!strcmp(name, NAMES[i]))
			{
				auto it = commands.find(node.Token(1));
				Slot(i) = it == commands.end() ? Command() : it->second;
			}
		return true;
	}



	void Save(DataWriter &out)
	{
		for(const Choice &c : choices)
			out.Write(string("joystick: ") + c.name, c.values[c.value]);
		for(int i = 0; i < INPUTS; ++i)
			out.Write(string("joystick: ") + NAMES[i], Slot(i) ? Slot(i).Description() : "none");
	}
}
