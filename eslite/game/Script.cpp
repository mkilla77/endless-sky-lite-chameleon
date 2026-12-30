// ES-lite, Stage 3d: the test script (see Script.h). Uses Endless Sky's classes; GPL-3.0-or-later, as Endless Sky.
#include "Script.h"

#include "DistanceMap.h"
#include "Engine.h"
#include "Fleet.h"
#include "GameData.h"
#include "Government.h"
#include "MainPanel.h"
#include "Planet.h"
#include "PlayerInfo.h"
#include "PortCore.h"
#include "PortAlloc.h"
#include "PortInput.h"
#include "PortReload.h"
#include "PortRender.h"
#include "PortConfig.h"
#include "PortStick.h"
#include "Port.h"
#include "Preferences.h"
#include "Ship.h"
#include "System.h"
#include "UI.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <list>
#include <memory>
#include <sstream>

using namespace std;

namespace {
	// The first word of a line, and what follows it.
	string Word(string &rest)
	{
		size_t from = rest.find_first_not_of(" \t");
		if(from == string::npos)
		{
			rest.clear();
			return {};
		}
		size_t to = rest.find_first_of(" \t", from);
		string word = rest.substr(from, to == string::npos ? to : to - from);
		rest = to == string::npos ? string() : rest.substr(min(rest.size(), rest.find_first_not_of(" \t", to)));
		return word;
	}

	// A number at the end of the line, taken off it.
	int Last(string &rest, int otherwise)
	{
		size_t space = rest.find_last_of(" \t");
		size_t from = space == string::npos ? 0 : space + 1;
		if(from >= rest.size() || rest.find_first_not_of("-0123456789", from) != string::npos)
			return otherwise;
		int n = atoi(rest.c_str() + from);
		rest.resize(space == string::npos ? 0 : space);
		return n;
	}

	MainPanel *Flight(UI &game)
	{
		return static_cast<MainPanel *>(game.Root().get());
	}
}



bool Script::Load(const string &path, const string &shots)
{
	shotFolder = shots;
	ifstream in(path);
	if(!in)
		return false;
	int number = 0;
	for(string line; getline(in, line); )
	{
		++number;
		while(!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t'))
			line.pop_back();
		string rest = line;
		string command = Word(rest);
		if(!command.empty() && command[0] != '#')
			lines.push_back({number, command, rest});
	}
	return true;
}



void Script::Fail(int number, const string &text)
{
	++failures;
	printf("SCRIPT FAILED at step %lu, line %d: %s\n", step, number, text.c_str());
}



string Script::State() const
{
	ostringstream out;
	out << at << ' ' << step << ' ' << seed << ' ' << failures << ' ' << randomSteps << ' ' << healing << ' ' << loops.size();
	for(const auto &[from, times] : loops)
		out << ' ' << from << ' ' << times;
	return out.str();
}



void Script::SetState(const string &state)
{
	istringstream in(state);
	size_t n = 0;
	in >> at >> step >> seed >> failures >> randomSteps >> healing >> n;
	for(pair<size_t, int> loop; n-- && in >> loop.first >> loop.second; )
		loops.push_back(loop);
	waiting = 10;
}



bool Script::Is(const string &what, PlayerInfo &player, UI &menus, UI &game) const
{
	string rest = what;
	string word = Word(rest);
	if(word == "not")
		return !Is(rest, player, menus, game);
	const bool flight = menus.IsEmpty() && !game.IsEmpty() && game.Root() == game.Top();
	if(word == "menu")
		return !menus.IsEmpty();
	if(word == "landed")
		return player.GetPlanet() && menus.IsEmpty();
	if(word == "planet")
	{
		const shared_ptr<Panel> top = game.IsEmpty() ? nullptr : game.Top();
		return player.GetPlanet() && menus.IsEmpty() && game.PortSize() > 1 && top && !top->PortIsTalk();
	}
	if(word == "flying")
		return flight && !player.GetPlanet() && !player.IsDead();
	if(word == "panel")
		return menus.IsEmpty() && !flight;
	if(word == "dead")
		return player.IsDead();
	if(word == "pilot")
		return player.IsLoaded();
	if(word == "system")
		return player.GetSystem() && player.GetSystem()->TrueName() == rest && (!player.Flagship() || !player.Flagship()->IsHyperspacing());
	if(word == "stick")
	{
		// stick NUMBER FUNCTION: what this input of the joystick does.
		const int input = atoi(Word(rest).c_str());
		return PortStick::Function(input) ? PortStick::Function(input).Description() == rest : rest == "nothing";
	}
	if(word == "thrust")
		return PortStick::Held().Has(Command::FORWARD);
	if(word == "limit")
		return static_cast<int>(PortConfig::shipCap) == atoi(rest.c_str());
	if(word == "asteroids")
		return PortConfig::asteroids == atoi(rest.c_str());
	if(word == "rocks" || word == "mines")
	{
		// rocks none, mines some: whether there are asteroids that cannot be mined, or some that can.
		if(game.IsEmpty())
			return false;
		const Engine &engine = Flight(game)->GetEngine();
		return (word == "rocks" ? engine.BenchPlainAsteroids() : engine.BenchMinables()) ? rest == "some" : rest == "none";
	}
	if(word == "does")
	{
		// does FUNCTION: an input of the joystick holds it at the moment.
		for(int i = 0; i < PortStick::INPUTS; ++i)
			if(PortStick::Function(i) && PortStick::Function(i).Description() == rest)
				return PortStick::Held().Has(PortStick::Function(i));
		return false;
	}
	if(word == "port" || word == "hold")
		return rest == PortStick::OptionValue(word == "port" ? PortStick::PORT : PortStick::HOLD);
	if(word == "pointer")
	{
		// pointer X Y: it is near that point.
		const int x = atoi(Word(rest).c_str()), y = atoi(Word(rest).c_str());
		return abs(PortInput::mouseX - 512 - x) < 9 && abs(PortInput::mouseY - 384 - y) < 9;
	}
	if(word == "fast")
		return player.Flagship() && player.Flagship()->Velocity().Length() > 1.;
	if(word == "disabled")
		return player.Flagship() && player.Flagship()->IsDisabled();
	printf("SCRIPT unknown condition: %s\n", what.c_str());
	return false;
}



bool Script::Run(const string &command, const string &arguments, int number, PlayerInfo &player, UI &menus, UI &game)
{
	string rest = arguments;
	auto place = [&]() { int x = atoi(Word(rest).c_str()); int y = atoi(Word(rest).c_str()); PortInput::MouseTo(512 + x, 384 + y); };
	if(command == "wait")
		waiting = atoi(rest.c_str());
	else if(command == "key" || command == "down" || command == "up")
	{
		int steps = command == "key" ? Last(rest, 0) : 2;
		// "key 5" is the digit, not a time.
		if(rest.empty())
		{
			rest = to_string(steps);
			steps = 2;
		}
		SDL_Keycode key = PortInput::Named(rest.c_str());
		if(!key)
			Fail(number, "no key " + rest);
		PortInput::Key(key, command != "up");
		if(command == "key")
		{
			releases.push_back({max(2, steps), key, 0});
			waiting = max(2, steps) + 2;
		}
	}
	else if(command == "text")
		typing = rest;
	else if(command == "joy")
	{
		// joy PORT BITS [STEPS]: held until the next "joy", or for that time.
		const int port = atoi(Word(rest).c_str()), bits = atoi(Word(rest).c_str()), steps = atoi(rest.c_str());
		PortStick::scripted = static_cast<unsigned>(bits) << 8 * (port - 1);
		if(steps)
		{
			releases.push_back({steps, 0, 0});
			waiting = steps + 2;
		}
	}
	else if(command == "move")
		place();
	else if(command == "click" || command == "double")
	{
		place();
		int button = rest == "right" ? SDL_BUTTON_RIGHT : SDL_BUTTON_LEFT;
		PortInput::Button(button, true);
		if(command == "double")
		{
			PortInput::Button(button, false);
			PortInput::Button(button, true);
		}
		releases.push_back({2, 0, button});
		waiting = 6;
	}
	else if(command == "drag")
	{
		place();
		PortInput::Button(SDL_BUTTON_LEFT, true);
		place();
		releases.push_back({4, 0, SDL_BUTTON_LEFT});
		waiting = 8;
	}
	else if(command == "wheel")
		PortInput::Wheel(atoi(rest.c_str()));
	else if(command == "until")
	{
		waiting = Last(rest, 3600);
		condition = rest;
		conditionLine = number;
	}
	else if(command == "talk")
	{
		condition = "planet";
		conditionLine = number;
		waiting = 1200;
		talking = true;
	}
	else if(command == "expect")
	{
		if(!Is(rest, player, menus, game))
			Fail(number, "not true: " + rest);
	}
	else if(command == "nohelp")
		for(const auto &it : GameData::HelpTemplates())
			Preferences::Set("help: " + it.first);
	else if(command == "heal")
	{
		if(!rest.empty())
			healing = (rest == "always");
		if(player.Flagship())
		{
			player.Flagship()->Restore();
			player.Flagship()->Recharge(Port::RechargeType::All, false);
		}
	}
	else if(command == "explore")
	{
		for(const auto &it : GameData::Systems())
			if(it.second.IsValid())
				player.Visit(it.second);
	}
	else if(command == "credits")
		player.Accounts().SetCredits(atoll(rest.c_str()));
	else if(command == "fleet")
	{
		bool ahead = rest.ends_with(" ahead");
		if(ahead)
			rest.resize(rest.size() - 6);
		int n = Last(rest, 1);
		const Fleet *fleet = GameData::Fleets().Find(rest);
		if(!fleet || !player.Flagship() || game.IsEmpty())
		{
			Fail(number, "no fleet " + rest);
			return true;
		}
		list<shared_ptr<Ship>> ships;
		for(int tries = 0; static_cast<int>(ships.size()) < n && tries < 100; ++tries)
			fleet->Place(*player.GetSystem(), ships, true, false);
		while(static_cast<int>(ships.size()) > n)
			ships.pop_back();
		const Point direction = player.Flagship()->Facing().Unit();
		const Point across(-direction.Y(), direction.X());
		int i = 0;
		for(const shared_ptr<Ship> &ship : ships)
		{
			ship->Place(player.Flagship()->Position() + direction * (ahead ? 700. : 1200.) + across * ((i % 5) * 120. - 240.)
				+ direction * ((i / 5) * 140.), Point(), Angle(direction * -1.), false);
			Flight(game)->GetEngine().BenchNewShips().push_back(ship);
			++i;
		}
	}
	else if(command == "clear")
	{
		// All ships but the player's leave: for a battle with a known number of ships.
		if(!game.IsEmpty())
			Flight(game)->GetEngine().BenchClear();
	}
	else if(command == "limit")
		PortConfig::shipCap = atoi(rest.c_str());
	else if(command == "asteroids")
		PortConfig::asteroids = atoi(rest.c_str());
	else if(command == "enter")
	{
		// enter SYSTEM: the flagship is there at once, also without a way.
		const System *to = GameData::Systems().Find(rest);
		if(!to || !player.Flagship() || game.IsEmpty())
			Fail(number, "no system " + rest);
		else
			player.Flagship()->SetSystem(to);
	}
	else if(command == "goto")
	{
		const System *to = GameData::Systems().Find(rest);
		if(!to || !player.GetSystem())
			Fail(number, "no system " + rest);
		else
		{
			vector<const System *> &plan = player.TravelPlan();
			DistanceMap distance(player);
			if(!distance.HasRoute(*to))
				Fail(number, "no way to " + rest);
			else
				plan = distance.Plan(*to);
		}
	}
	else if(command == "shot")
		{
		// On the core there is nowhere to write it: the emulator (board/emu) takes the picture when it sees this line.
		if(PortCore::Present())
			printf("SHOT %s\n", rest.c_str());
		else
			PortRender::shot = shotFolder + "/" + rest + ".bmp";
		waiting = PortCore::Present() ? 10 : 4;
	}
	else if(command == "print")
	{
		const Ship *ship = player.Flagship();
		printf("STATE step %lu: %s, system %s, %s, %lld credits, %s hull %.0f shields %.0f fuel %.0f at %.0f %.0f; %zu ships, %zu shots; %zu KB in use of %zu\n", step,
			menus.IsEmpty() ? "game" : "menu", player.GetSystem() ? player.GetSystem()->TrueName().c_str() : "-",
			player.IsDead() ? "dead" : player.GetPlanet() ? ("on " + player.GetPlanet()->TrueName()).c_str() : "in space",
			static_cast<long long>(player.Accounts().Credits()), ship ? ship->TrueModelName().c_str() : "no ship",
			ship ? static_cast<double>(ship->PortLevels().hull) : 0., ship ? static_cast<double>(ship->PortLevels().shields) : 0., ship ? static_cast<double>(ship->PortLevels().fuel) : 0.,
			ship ? static_cast<double>(ship->Position().X()) : 0., ship ? static_cast<double>(ship->Position().Y()) : 0.,
			game.IsEmpty() ? 0 : Flight(game)->GetEngine().BenchShipCount(), game.IsEmpty() ? 0 : Flight(game)->GetEngine().BenchProjectileCount(), PortAlloc::InUse() >> 10, PortAlloc::Taken() >> 10);
	}
	else if(command == "random")
	{
		// random STEPS [SEED]
		istringstream in(rest);
		in >> randomSteps >> seed;
	}
	else if(command == "quit")
		return false;
	else
		Fail(number, "unknown command " + command);
	return true;
}



bool Script::Step(PlayerInfo &player, UI &menus, UI &game)
{
	const bool more = Play(player, menus, game);
	PortReload::extra = State();
	return more;
}



bool Script::Play(PlayerInfo &player, UI &menus, UI &game)
{
	++step;
	// Often: twenty large ships need less than a third of a second for a small one.
	if(healing && step % 3 == 0)
		Run("heal", "", 0, player, menus, game);
	for(size_t i = 0; i < releases.size(); )
	{
		Release &r = releases[i];
		if(--r.steps > 0)
		{
			++i;
			continue;
		}
		if(r.key)
			PortInput::Key(r.key, false);
		if(r.button)
			PortInput::Button(r.button, false);
		if(!r.key && !r.button)
			PortStick::scripted = 0;
		releases.erase(releases.begin() + static_cast<long>(i));
	}
	if(!typing.empty())
	{
		// One character every second step.
		if(step & 1)
			return true;
		const char c = typing[0];
		typing.erase(0, 1);
		const bool upper = c >= 'A' && c <= 'Z';
		const SDL_Keycode shift = PortInput::Named("Left Shift"), key = upper ? c - 'A' + 'a' : c;
		if(upper)
			PortInput::Key(shift, true);
		PortInput::Key(key, true);
		PortInput::Key(key, false);
		if(upper)
			PortInput::Key(shift, false);
		return true;
	}
	PortCore::mayLeave = randomSteps <= 0;
	if(randomSteps > 0)
	{
		--randomSteps;
		auto random = [this](unsigned n) { seed = seed * 1103515245u + 12345u; return (seed >> 16) % n; };
		static const char *const KEYS[] = {"Up", "Left", "Right", "Down", "Tab", "l", "j", "m", "i", "n", "r", "b", "t", "s", "q", "w", "a",
			"Escape", "Return", "Return", "Escape", "d", "p", "o", "h", "v", "e", "f", "g", "y", "u", "z", "c", "k", "x", "-", "=", "1", "Space", "Delete"};
		if(!random(6))
		{
			SDL_Keycode key = PortInput::Named(KEYS[random(sizeof(KEYS) / sizeof(KEYS[0]))]);
			// Mostly back into the game from the menu, not out of the program.
			if(!menus.IsEmpty() && (key == 'q' || random(2)))
				key = random(20) ? 'e' : 'q';
			PortInput::Key(key, true);
			releases.push_back({static_cast<int>(2 + random(20)), key, 0});
		}
		if(!random(20))
		{
			PortInput::MouseTo(static_cast<int>(random(1024)), static_cast<int>(random(768)));
			const int button = random(5) ? SDL_BUTTON_LEFT : SDL_BUTTON_RIGHT;
			PortInput::Button(button, true);
			releases.push_back({static_cast<int>(1 + random(4)), 0, button});
		}
		if(!random(90))
			PortInput::Wheel(static_cast<int>(random(3)) - 1);
		// A joystick in port 2, 3 or 4: any mixture of its seven lines.
		if(!random(40))
		{
			PortStick::scripted = (random(128) & random(128)) << 8 * (1 + random(3));
			releases.push_back({static_cast<int>(2 + random(60)), 0, 0});
		}
		return true;
	}
	if(waiting > 0)
	{
		--waiting;
		if(condition.empty())
			return true;
		if(talking && waiting % 12 == 0 && !Is(condition, player, menus, game))
		{
			PortInput::Key(PortInput::Named("Return"), true);
			releases.push_back({3, PortInput::Named("Return"), 0});
			return true;
		}
		if(Is(condition, player, menus, game))
		{
			talking = false;
			condition.clear();
			waiting = 0;
		}
		else if(!waiting)
		{
			Fail(conditionLine, "did not happen: " + condition);
			condition.clear();
			talking = false;
		}
		else
			return true;
	}
	// Run commands until one of them takes time.
	for(int guard = 0; guard < 1000 && at < lines.size(); ++guard)
	{
		const Line &line = lines[at++];
		string command = line.command, rest = line.rest;
		if(command == "if")
		{
			// The condition is one word, "not" and one word, or "system" and a name in quotes.
			string word = Word(rest);
			if(word == "not")
				word += " " + Word(rest);
			if(!Is(word, player, menus, game))
				continue;
			command = Word(rest);
		}
		if(command == "repeat")
		{
			loops.emplace_back(at, atoi(rest.c_str()));
			continue;
		}
		if(command == "end")
		{
			if(!loops.empty() && --loops.back().second > 0)
				at = loops.back().first;
			else if(!loops.empty())
				loops.pop_back();
			continue;
		}
		if(!Run(command, rest, line.number, player, menus, game))
			return false;
		if(waiting > 0 || randomSteps > 0 || !typing.empty())
			return true;
	}
	return at < lines.size() || waiting > 0;
}
