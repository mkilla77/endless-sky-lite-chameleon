/* bench.cpp: ES-lite Stage 1 benchmark driver.
Loads all of Endless Sky v0.11.4's game data, starts a new pilot, takes off and
runs the game engine with no player input for a number of 60 Hz steps, drawing
every second step (30 fps). Optionally adds two hostile fleets that meet in
front of the player. Marker instructions (see tools/insnmark) split the run
into phases; this program prints what it was doing at each step, the plugin
prints the instruction and cache counts.

Usage: eslite.elf [--scenario idle|fight|map|missions] [--dump FILE] [--no-diet] [--ships N] [--system NAME] [--steps N]
                  [--warmup N] [--draw-every N] [--seed N]
                  [-r RESOURCES] [--index FILE] [--manifest FILE] [--raw DIR]
This file is part of the ES-lite port and, like Endless Sky, GPL-3.0-or-later.
*/

#include "audio/Audio.h"
#include "CustomEvents.h"
#include "Engine.h"
#include "Files.h"
#include "Fleet.h"
#include "GameData.h"
#include "GameWindow.h"
#include "Government.h"
#include "image/Sprite.h"
#include "Logger.h"
#include "MapDetailPanel.h"
#include "DataWriter.h"
#include "Planet.h"
#include "PortData.h"
#include "PilotProfile.h"
#include "Planet.h"
#include "PlayerInfo.h"
#include "PluginManager.h"
#include "PortConfig.h"
#include "PortAlloc.h"
#include "PortCheck.h"
#include "PortRender.h"
#include "PortSnapshot.h"
#include "Preferences.h"
#include "Random.h"
#include "Ship.h"
#include "ShipEvent.h"
#include "StartConditions.h"
#include "StellarObject.h"
#include "System.h"
#include "TaskQueue.h"
#include "UI.h"

#include <GL/glew.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <malloc.h>
#include <map>
#include <string>
#include <unordered_set>
#include <vector>

using namespace std;

#ifdef ES_PGO_GEN
extern "C" void __gcov_dump(void);
#endif

// A marker the insnmark plugin reports: "slti x0, x0, id", a RISC-V hint (no effect).
#if defined(__riscv)
#define MARK(id) __asm__ volatile("slti x0, x0, %0" : : "i"(id) : "memory")
#else
#define MARK(id) do {} while(false)
#endif

enum Marker {
	LOAD_BEGIN = 1, DATA_LOADED = 2, READY = 3, SCENARIO_READY = 4, END = 9,
	STEP_BEGIN = 10, STEP_MAIN = 11, STEP_CALC = 12, STEP_DRAW = 13
};

extern "C" {
	extern size_t port_heap_peak;
}

namespace PortAudio {
	extern unsigned long plays;
}

namespace PortSpriteUse {
	extern bool recording;
	extern unordered_set<const Sprite *> used;
}

namespace {
	size_t HeapInUse()
	{
		return mallinfo().uordblks;
	}

	void Report(const char *phase)
	{
		printf("HEAP %-16s in-use %8.2f MB  peak-break %8.2f MB\n", phase, HeapInUse() / 1048576.,
			port_heap_peak / 1048576.);
	}

	// Art classes by how the game draws them: things in space are drawn at 50% of
	// their image size (Drawable::Width), the interface at 100%.
	bool IsSpaceArt(const string &name)
	{
		for(const char *prefix : {"ship/", "planet/", "star/", "effect/", "projectile/", "asteroid/", "hardpoint/"})
			if(name.starts_with(prefix))
				return true;
		return false;
	}

	void ReportArt()
	{
		map<string, pair<int, double>> byFolder;
		double spacePx = 0., uiPx = 0.;
		for(const Sprite *sprite : PortSpriteUse::used)
		{
			double px = static_cast<double>(sprite->Width()) * sprite->Height() * max(1, sprite->Frames());
			string folder = sprite->Name().substr(0, sprite->Name().find('/'));
			++byFolder[folder].first;
			byFolder[folder].second += px;
			(IsSpaceArt(sprite->Name()) ? spacePx : uiPx) += px;
		}
		printf("ART sprites drawn: %zu, %.2f Mpx at image size (space %.2f, interface %.2f)\n",
			PortSpriteUse::used.size(), (spacePx + uiPx) / 1e6, spacePx / 1e6, uiPx / 1e6);
		for(const auto &it : byFolder)
			printf("ART   %-12s %4d sprites %8.3f Mpx\n", it.first.c_str(), it.second.first, it.second.second / 1e6);
		// 8-bit indexed: 1 byte per pixel (+ a 1 KB palette per sprite).
		double paletteBytes = 1024. * PortSpriteUse::used.size();
		printf("ART 8-bit at image size: %.2f MB; space art at 50%% (as drawn at 1024x768): %.2f MB;"
			" at 39%% (800x600): %.2f MB\n", (spacePx + uiPx + paletteBytes) / 1048576.,
			(spacePx * .25 + uiPx + paletteBytes) / 1048576.,
			(spacePx * .39 * .39 + uiPx * .78 * .78 + paletteBytes) / 1048576.);
	}

	const Planet *LandablePlanet(const System &system)
	{
		for(const StellarObject &object : system.Objects())
			if(object.HasValidPlanet() && object.GetPlanet()->IsInhabited() && object.GetPlanet()->CanLand())
				return object.GetPlanet();
		for(const StellarObject &object : system.Objects())
			if(object.HasValidPlanet())
				return object.GetPlanet();
		return nullptr;
	}

	// Add fleets of one government until it has the given number of ships, then
	// line them up in rows around the given point, facing the given direction.
	// The ships of each fight side, and the step each was destroyed (-1: not yet).
	struct Fighter { int side; shared_ptr<Ship> ship; int destroyed = -1; int disabled = -1; };
	vector<Fighter> fighters;

	int AddSide(Engine &engine, const System &system, const string &fleetName, int count, Point center,
		Point facing, int sideIndex)
	{
		const Fleet *fleet = GameData::Fleets().Find(fleetName);
		if(!fleet)
		{
			printf("no fleet \"%s\"\n", fleetName.c_str());
			return 0;
		}
		list<shared_ptr<Ship>> ships;
		for(int tries = 0; static_cast<int>(ships.size()) < count && tries < 100; ++tries)
			fleet->Place(system, ships, true, false);
		while(static_cast<int>(ships.size()) > count)
			ships.pop_back();
		int i = 0;
		Angle angle(facing);
		Point side(-facing.Y(), facing.X());
		for(const shared_ptr<Ship> &ship : ships)
		{
			Point offset = side * ((i % 5) * 120. - 240.) - facing * ((i / 5) * 140.);
			ship->Place(center + offset, Point(), angle, false);
			engine.BenchNewShips().push_back(ship);
			fighters.push_back({sideIndex, ship});
			++i;
		}
		return i;
	}
}



int main(int argc, char *argv[])
{
	string scenario = "idle";
	string systemName;
	string flagshipModel = "Sparrow";
	string dumpPath;
	string spritesPath;
	string snapshotPath;
	string masksPath;
	int shipCount = 10;
	int steps = 600;
	int warmup = 120;
	int drawEvery = 2;
	bool hash = false;
	uint64_t seed = 1;
	for(const char *const *it = argv + 1; *it; ++it)
	{
		string arg = *it;
		// Print a hash of the game state and of the drawing commands after every step.
		if(arg == "--hash")
			hash = true;
		// Run the original code next to every shortcut (PortCheck.h).
		if(arg == "--check")
			PortCheck::enabled = true;
		if(!*(it + 1))
			break;
		if(arg == "--scenario")
			scenario = *++it;
		else if(arg == "--ships")
			shipCount = atoi(*++it);
		else if(arg == "--system")
			systemName = *++it;
		else if(arg == "--flagship")
			flagshipModel = *++it;
		else if(arg == "--steps")
			steps = atoi(*++it);
		else if(arg == "--warmup")
			warmup = atoi(*++it);
		else if(arg == "--draw-every")
			drawEvery = atoi(*++it);
		else if(arg == "--dump")
			dumpPath = *++it;
		else if(arg == "--write-sprites")
			spritesPath = *++it;
		else if(arg == "--write-masks")
			masksPath = *++it;
		else if(arg == "--snapshot")
			snapshotPath = *++it;
		else if(arg == "--seed")
			seed = strtoull(*++it, nullptr, 10);
	}

	int warnings = 0;
	Logger::SetLogCallback([&warnings](const string &message, Logger::Level level)
	{
		if(level != Logger::Level::INFO)
			++warnings;
		if(warnings < 20 || level == Logger::Level::ERROR)
			fprintf(stderr, "LOG %s\n", message.c_str());
	});

	Random::SetFixedSeed(seed);
	PortConfig::Parse(argv);
	Report("start");
	MARK(LOAD_BEGIN);
	PlayerInfo player;
	try {
		Files::Init(argv);
		PortHeap::Mark("file index built");
		Preferences::Load();
		PluginManager::LoadSettings();
		TaskQueue queue;
		GameData::BeginLoad(queue, player, false, false, true);
		for(int i = 0; GameData::GetProgress() < 1. && i < 1000000; ++i)
			queue.ProcessSyncTasks();
		queue.ProcessSyncTasks();
		MARK(DATA_LOADED);
		Report("data loaded");
		GameData::FinishLoading();
		Report("finish loading");
		CustomEvents::Init();
		GameWindow::Init(true);
		GameData::LoadSettings();
		Report("settings");
		GameData::LoadShaders();
		Report("shaders+fonts");
		Audio::Init(GameData::Sources());
		MARK(READY);
		Report("ready");
		PortHeap::Print();
		if(!spritesPath.empty())
			PortData::WriteSprites(spritesPath);
		if(!masksPath.empty())
		{
			PortData::WriteMasks(masksPath);
			fflush(stdout);
			_Exit(0);
		}
		printf("LOAD warnings: %d, systems %d, ships %d, outfits %d, fleets %d, image manifest %.2f MB of heap\n",
			warnings, GameData::Systems().size(), GameData::Ships().size(), GameData::Outfits().size(),
			GameData::Fleets().size(), PortConfig::manifestHeapBytes / 1048576.);

		// New pilot with the first start, optionally moved to another system, then take off.
		const auto &starts = GameData::StartOptions();
		if(starts.empty())
			throw runtime_error("no start conditions");
		player.New(starts.front(), PilotProfile::NewProfile());
		if(!systemName.empty())
		{
			const System *system = GameData::Systems().Find(systemName);
			const Planet *planet = system ? LandablePlanet(*system) : nullptr;
			if(!planet)
				throw runtime_error("no landable planet in system " + systemName);
			player.SetSystem(*system);
			player.SetPlanet(planet);
			for(const shared_ptr<Ship> &ship : player.Ships())
			{
				ship->SetSystem(system);
				ship->SetPlanet(planet);
			}
		}
		// A new pilot has no ship yet: buy a starter, as the game's own tests do in the shipyard.
		const Ship *model = GameData::Ships().Find(flagshipModel);
		if(!model || !player.BuyShip(model, "Bench"))
			throw runtime_error("could not buy a " + flagshipModel);
		if(scenario == "missions")
		{
			// Offer the missions of every planet, as landing there does, and write
			// each offered mission and job in ES's own save format: a run with the
			// diet and one without (--no-diet) must write the same file.
			FILE *dump = dumpPath.empty() ? nullptr : fopen(dumpPath.c_str(), "w");
			size_t planets = 0, missions = 0, jobs = 0;
			MARK(SCENARIO_READY);
			// Pass 1: the new pilot. Pass 2: a rich pilot who has been everywhere.
			for(int pass = 1; pass <= 2; ++pass)
			{
			if(pass == 2)
			{
				player.Accounts().SetCredits(1000000000);
				for(const auto &[systemName, system] : GameData::Systems())
					if(system.IsValid())
						player.Visit(system);
				for(const auto &[planetName, planet] : GameData::Planets())
					if(planet.IsValid() && planet.GetSystem())
						player.Visit(planet);
			}
			for(const auto &[name, planet] : GameData::Planets())
			{
				if(!planet.IsValid() || !planet.GetSystem())
					continue;
				++planets;
				player.SetSystem(*planet.GetSystem());
				player.SetPlanet(&planet);
				for(const shared_ptr<Ship> &ship : player.Ships())
				{
					ship->SetSystem(planet.GetSystem());
					ship->SetPlanet(&planet);
				}
				MARK(STEP_BEGIN);
				player.BenchCreateMissions();
				MARK(STEP_MAIN);
				for(const list<Mission> *offered : {&player.BenchAvailableMissions(), &player.AvailableJobs()})
					for(const Mission &mission : *offered)
					{
						(offered == &player.AvailableJobs() ? jobs : missions) += 1;
						if(dump)
						{
							DataWriter out;
							out.Write("pass", pass, "planet", name);
							mission.Save(out, "mission");
							fputs(out.SaveToString().c_str(), dump);
						}
					}
				MARK(STEP_CALC);
			}
			}
			MARK(END);
			if(dump)
				fclose(dump);
			Report("end");
			printf("MISSIONS planets %zu, missions offered %zu, jobs offered %zu; diet %s, mission texts read %lu (%.2f MB)\n",
				planets, missions, jobs, PortData::diet ? "on" : "off", PortData::missionReads,
				PortData::missionReadBytes / 1048576.);
			if(PortData::check)
				Mission::PortCheckReport();
			fflush(stdout);
			_Exit(0);
		}
		UI ui;
		if(!player.TakeOff(ui, false))
			throw runtime_error("take-off failed");
		const System &system = *player.GetSystem();
		printf("PLAYER in %s, flagship %s\n", system.TrueName().c_str(),
			player.Flagship() ? player.Flagship()->TrueModelName().c_str() : "none");

		Engine engine(player);
		engine.Place();
		engine.Go();
		engine.Wait();
		engine.Step(true);
		engine.Go();

		if(scenario == "fight")
		{
			// Two sides that are hostile to each other but not to the player.
			const Government *navy = GameData::Governments().Find("Republic");
			const Government *pirates = GameData::Governments().Find("Pirate");
			if(navy)
				navy->SetReputation(10.);
			if(pirates)
				pirates->SetReputation(10.);
			Point center = player.Flagship()->Position() + Point(0., -300.);
			int a = AddSide(engine, system, "Large Republic", shipCount / 2, center + Point(0., -450.), Point(0., 1.), 0);
			int b = AddSide(engine, system, "Large Southern Pirates", shipCount - shipCount / 2,
				center + Point(0., 450.), Point(0., -1.), 1);
			printf("FIGHT %d Republic ships vs %d pirate ships\n", a, b);
		}

		// The map panel, as opened in flight; the engine is paused while it is up.
		UI mapUi;
		if(scenario == "map")
			mapUi.Push(new MapDetailPanel(player));

		list<ShipEvent> events;
		auto runStep = [&](int step, bool measured)
		{
			if(measured)
				MARK(STEP_BEGIN);
			if(scenario == "map")
			{
				mapUi.StepAll();
				if(measured)
				{
					MARK(STEP_MAIN);
					MARK(STEP_CALC);
				}
				if(drawEvery > 0 && step % drawEvery == 0)
				{
					PortRender::BeginFrame();
					mapUi.DrawAll();
					if(measured)
						MARK(STEP_DRAW);
					PortRender::EndFrame();
				}
				return;
			}
			engine.Wait();
			engine.Step(true);
			events.splice(events.end(), engine.Events());
			for(const ShipEvent &event : events)
				player.HandleEvent(event, ui);
			events.clear();
			if(measured)
				MARK(STEP_MAIN);
			// Build the draw lists only in the step before a drawn frame (Engine::Draw shows
			// the lists from the previous step's calculation).
			// The step count restarts at 0 after the warm-up.
			int next = (!measured && step == warmup - 1) ? 0 : step + 1;
			PortRender::buildLists = PortRender::allLists || (drawEvery > 0 && next % drawEvery == 0);
			engine.Go();
			if(measured)
				MARK(STEP_CALC);
			if(drawEvery > 0 && step % drawEvery == 0)
			{
				PortRender::BeginFrame();
				engine.Draw();
				if(measured)
					MARK(STEP_DRAW);
				// Rasterizing (--render) is the blitter's work: after the mark.
				PortRender::EndFrame();
			}
		};
		// Loading is done: small objects come from the pool from here on (--no-pool: not).
		PortAlloc::Enable();
		for(int step = 0; step < warmup; ++step)
			runStep(step, false);
		if(!snapshotPath.empty())
			PortSnapshot::Save(snapshotPath.c_str());
		MARK(SCENARIO_READY);
		Report("scenario ready");

		PortSpriteUse::recording = true;
		PortGLStats glBefore = portGLStats;
		unsigned long playsBefore = PortAudio::plays;
		size_t maxShips = 0, maxProjectiles = 0, maxVisuals = 0;
		for(int step = 0; step < steps; ++step)
		{
			runStep(step, true);
			size_t ships = engine.BenchShipCount();
			size_t projectiles = engine.BenchProjectileCount();
			size_t visuals = engine.BenchVisualCount();
			maxShips = max(maxShips, ships);
			maxProjectiles = max(maxProjectiles, projectiles);
			maxVisuals = max(maxVisuals, visuals);
			printf("S %d %zu %zu %zu %zu\n", step, ships, projectiles, visuals, engine.BenchFlotsamCount());
			if(hash)
				printf("H %d %016llx %016llx\n", step, static_cast<unsigned long long>(engine.BenchHash()),
					static_cast<unsigned long long>(PortRender::FrameHash()));
			for(Fighter &f : fighters)
			{
				if(f.destroyed < 0 && f.ship->IsDestroyed())
					f.destroyed = step;
				if(f.disabled < 0 && f.ship->IsDisabled())
					f.disabled = step;
			}
		}
		PortSpriteUse::recording = false;
		MARK(END);
		Report("end");

		int frames = drawEvery > 0 ? (steps + drawEvery - 1) / drawEvery : 0;
		printf("RUN %s: %d steps, %d frames drawn; max ships %zu, projectiles %zu, visuals %zu; player %s\n",
			scenario.c_str(), steps, frames, maxShips, maxProjectiles, maxVisuals,
			player.IsDead() ? "dead" : "alive");
		if(frames)
			printf("GL per frame: %.1f draw calls, %.0f vertices, %.1f uniform sets, %.1f texture binds,"
				" %.1f buffer uploads (%.0f bytes); sounds started per step %.2f\n",
				double(portGLStats.drawCalls - glBefore.drawCalls) / frames,
				double(portGLStats.vertices - glBefore.vertices) / frames,
				double(portGLStats.uniformCalls - glBefore.uniformCalls) / frames,
				double(portGLStats.textureBinds - glBefore.textureBinds) / frames,
				double(portGLStats.bufferUploads - glBefore.bufferUploads) / frames,
				double(portGLStats.bufferBytes - glBefore.bufferBytes) / frames,
				double(PortAudio::plays - playsBefore) / max(1, steps));
		ReportArt();
		// The fight's result: per side, ships left (neither destroyed nor disabled) and their health.
		if(!fighters.empty())
		{
			for(int side = 0; side < 2; ++side)
			{
				int count = 0, left = 0;
				double health = 0.;
				for(const Fighter &f : fighters)
					if(f.side == side)
					{
						++count;
						if(f.destroyed < 0 && f.disabled < 0)
						{
							++left;
							health += f.ship->HealthFraction();
						}
					}
				printf("OUTCOME side %d: %d of %d left, health %.2f\n", side, left, count, health);
			}
			for(const Fighter &f : fighters)
				printf("FIGHTER %d %s disabled %d destroyed %d health %.3f\n", f.side, f.ship->TrueModelName().c_str(),
					f.disabled, f.destroyed, f.ship->HealthFraction());
		}
		PortRender::Report();
		PortCheck::Print();
		printf("ALLOC operator new after enabling the pool: %zu from the pool, %zu from malloc; %zu of %d pool pages used\n",
			PortAlloc::poolBlocks, PortAlloc::mallocBlocks, PortAlloc::PagesUsed(), 256);
	}
	catch(const exception &error)
	{
		fprintf(stderr, "ERROR %s\n", error.what());
		return 1;
	}
	fflush(stdout);
#ifdef ES_PGO_GEN
	// Profile-guided build, training run: write the profile (_Exit skips atexit).
	__gcov_dump();
#endif
	// Skip global destructors: nothing more to measure.
	_Exit(0);
}
