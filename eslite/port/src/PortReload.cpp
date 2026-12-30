// ES-lite port, Stage 3d (see PortReload.h). Uses Endless Sky's classes; GPL-3.0-or-later, as Endless Sky.
#include "PortReload.h"

#include "Command.h"
#include "CustomEvents.h"
#include "DataFile.h"
#include "DataNode.h"
#include "DataWriter.h"
#include "Files.h"
#include "GameData.h"
#include "Gamerules.h"
#include "MainPanel.h"
#include "image/MaskManager.h"
#include "PilotProfile.h"
#include "PlayerInfo.h"
#include "PortCore.h"
#include "PortInput.h"
#include "Preferences.h"
#include "StartConditions.h"
#include "StartConditionsPanel.h"
#include "UI.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>

using namespace std;

namespace PortReload {
	string file;
	string extra;
	string saved;
	string trouble;

	namespace {
		// The state of the files that "saved" holds, and the one that is on the card.
		unsigned packed = 0, kept = 0;

		// Somebody has played in this universe.
		bool used = false;
		string wanted;
		const char *const RULES = "new rules.txt";

		[[noreturn]] void Again()
		{
			// Endless Sky writes the settings when the program ends; here is no such moment.
			Preferences::Save();
			string block = Files::PortPack({{"/wanted", wanted}, {"/extra", extra}});
			if(PortCore::Present())
				PortCore::Restart(block);
			ofstream out(file, ios::binary | ios::trunc);
			out << block;
			out.close();
			printf("RELOAD %s: %zu bytes\n", wanted.c_str(), block.size());
			fflush(stdout);
			_Exit(file.empty() ? 4 : 3);
		}
	}



	void BeforeLoad(const string &path)
	{
		if(used)
		{
			wanted = "load " + path;
			Again();
		}
		used = true;
	}



	void BeforeNew(const StartConditions &start, const shared_ptr<PilotProfile> &pilot)
	{
		if(used)
		{
			wanted = "new " + start.GetDisplayName();
			// The rules the player has chosen, written as in a pilot's file.
			{
				const Gamerules &rules = pilot->GetGamerules();
				const Gamerules *preset = GameData::GamerulesPresets().Find(rules.Name());
				DataWriter out(Files::Config() / RULES);
				rules.Save(out, preset ? *preset : GameData::DefaultGamerules());
			}
			Again();
		}
		used = true;
	}



	void Saved()
	{
		if(!PortCore::Present())
			return;
		// The settings go along with every saved game, also those that change outside their pages (zoom, first-time help).
		Preferences::Save();
		if(packed == Files::PortChanges() && !saved.empty())
			return;
		saved = Files::PortPack({{"/wanted", "title"}});
		packed = Files::PortChanges();
	}



	const char *Keep()
	{
		if(!PortCore::Present())
			return nullptr;
		// What the card did not take is tried again every five seconds, until it works.
		static uint32_t tried = 0;
		if(kept == Files::PortChanges() && (trouble.empty() || PortCore::Micros() - tried < 5000000))
			return nullptr;
		Saved();
		kept = packed;
		const bool was = !trouble.empty();
		const char *why = PortCore::ToCard(saved);
		trouble = why ? why : "";
		tried = PortCore::Micros();
		return was || trouble.empty() ? nullptr : trouble.c_str();
	}



	void Title()
	{
		wanted = "title";
		Again();
	}



	void Resume(PlayerInfo &player, UI &menus, UI &game)
	{
		string block = PortCore::Present() ? PortCore::Kept() : string();
		if(!PortCore::Present())
		{
			ifstream in(file, ios::binary);
			block.assign(istreambuf_iterator<char>(in), {});
		}
		map<string, string> own;
		if(!Files::PortUnpack(block, own))
			return;
		extra = own["/extra"];
		printf("RESUME: %s\n", own["/wanted"].c_str());
		istringstream line(own["/wanted"]);
		string what, rest;
		line >> what;
		getline(line >> ws, rest);

		Preferences::Load();
		// The title menu is already there and has asked for the size of its texts before.
		CustomEvents::SendAdjustText();
		GameData::LoadSettings();
		DataFile globalConditions(Files::Config() / "global conditions.txt");
		for(const DataNode &node : globalConditions)
			if(node.Token(0) == "conditions")
				GameData::GlobalConditions().Load(node);
		PilotProfile::LoadProfiles();
		if(what == "load")
		{
			filesystem::path path(rest);
			string name = Files::NameNoExtension(path);
			name = name.substr(0, name.find('~'));
			// As LoadPanel::LoadCallback.
			game.Reset();
			game.CanSave(true);
			player.Load(path, PilotProfile::GetProfile(name));
			GameData::GetMaskManager().ScaleMasks();
			menus.PopThrough(menus.Root().get());
			game.Push(new MainPanel(player));
			game.StepAll();
			game.StepAll();
		}
		else if(what == "new")
		{
			// The panel with the start scenarios does the rest, with the keys that the player pressed before.
			Gamerules rules;
			rules.Replace(GameData::DefaultGamerules());
			DataFile saved(Files::Config() / RULES);
			for(const DataNode &node : saved)
				if(node.Token(0) == "gamerules" && node.Size() >= 2)
				{
					if(const Gamerules *preset = GameData::GamerulesPresets().Find(node.Token(1)))
						rules.Replace(*preset);
					if(node.HasChildren())
						rules.Load(node);
				}
			Files::Delete(Files::Config() / RULES);
			StartConditionsPanel *panel = new StartConditionsPanel(player, game, GameData::StartOptions(), nullptr);
			menus.Push(panel);
			menus.StepAll();
			panel->PortStart(rest, rules);
		}
		else if(player.LoadRecent())
			GameData::GetMaskManager().ScaleMasks();
	}
}
