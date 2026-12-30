/* game.cpp: ES-lite, the playable game of Stage 3d.
The main program of Endless Sky (source/main.cpp, v0.11.4) for the core: the same panels and the same order of events, without
windows, tests and plugins. On the PC (QEMU, or the native build) a script plays it (game/Script.h); on the core it continues
from a snapshot that was made on the PC in the title menu, and the drivers send the input (port/include/PortInput.h).

Usage: eslite.elf [--script FILE] [--shots DIR] [--steps N] [--snapshot FILE] [--resume FILE] [--seed N] [--hash] [--draw-every N] and the options of the port
(port/src/PortConfig.cpp, port/src/Files.cpp).
This file is part of the ES-lite port and, like Endless Sky, GPL-3.0-or-later.
*/

#include "Script.h"

#include "audio/Audio.h"
#include "Command.h"
#include "Conversation.h"
#include "CustomEvents.h"
#include "DataFile.h"
#include "DataNode.h"
#include "DialogPanel.h"
#include "Engine.h"
#include "Files.h"
#include "GameData.h"
#include "GameLoadingPanel.h"
#include "GameWindow.h"
#include "Logger.h"
#include "MainPanel.h"
#include "MenuPanel.h"
#include "PlayerInfo.h"
#include "PluginManager.h"
#include "PortAlloc.h"
#include "PortCheck.h"
#include "PortConfig.h"
#include "PortCore.h"
#include "PortInput.h"
#include "PortReload.h"
#include "PortRender.h"
#include "PortSnapshot.h"
#include "PortStick.h"
#ifdef ES_HW
#include "hwmap.h"
#endif
#include "Preferences.h"
#include "Random.h"
#include "Screen.h"
#include "shader/SpriteShader.h"
#include "image/SpriteSet.h"
#include "Statistics.h"
#include "TaskQueue.h"
#include "text/Font.h"
#include "text/FontSet.h"
#include "UI.h"

#include <chrono>
#include <cstdio>
#ifndef __riscv
#include <csignal>
#include <execinfo.h>
#endif
#include <cstdlib>
#include <malloc.h>
#include <string>

using namespace std;

#ifdef ES_PGO_GEN
extern "C" void __gcov_dump(void);
#endif
extern "C" {
	extern size_t port_heap_peak;
}

// Marks for the simulation and the instruction counter (tools/insnmark), as in bench.cpp.
#if defined(__riscv)
#define MARK(id) __asm__ volatile("slti x0, x0, %0" : : "i"(id) : "memory")
#else
#define MARK(id) do {} while(false)
#endif

namespace {
	string scriptPath, snapshotPath, shotFolder = ".";
	long maxSteps = 0;
	int drawEvery = 2;
	bool hashes = false;
	bool resume = false;

	double Megabytes(size_t bytes) { return static_cast<double>(bytes) / 1048576.; }

	// Everything is saved when the player lands and when the title menu opens on a planet, not only at take-off: a computer without
	// an end of the program is just switched off. The condition is the one of LoadPanel's constructor.
	void SaveOnPlanet(PlayerInfo &player, UI &gamePanels)
	{
		if(PortCore::Present() && player.GetPlanet() && !player.IsDead() && !gamePanels.IsEmpty()
				&& !gamePanels.IsTop(&*gamePanels.Root()) && gamePanels.CanSave())
			player.Save();
	}

	// main.cpp, ProcessEvents.
	void ProcessEvents(PlayerInfo &player, UI &menuPanels, UI &gamePanels, bool &isFastForward)
	{
		// One key or click for each picture: ES draws after every step, and what a panel does with a key can depend on what it
		// has drawn before (the places of its buttons and lines).
		SDL_Event event;
		for(int presses = 0; (presses += PortInput::NextIsPress()) <= 1 && SDL_PollEvent(&event); )
		{
			UI &activeUI = (menuPanels.IsEmpty() ? gamePanels : menuPanels);
			const SDL_Keycode key = event.type == SDL_KEYDOWN ? event.key.keysym.sym : 0;
			// Escape opens and closes the menu: held down, it must not do that again and again (each time the game is saved).
			if(key && event.key.repeat && Command(key).Has(Command::MENU))
				continue;
			if(event.type == SDL_KEYDOWN && menuPanels.IsEmpty() && Command(key).Has(Command::MENU)
					&& !gamePanels.IsEmpty() && gamePanels.Top()->IsInterruptible())
			{
				SaveOnPlanet(player, gamePanels);
				menuPanels.Push(shared_ptr<Panel>(new MenuPanel(player, gamePanels)));
				UI::PlaySound(UI::UISound::NORMAL);
			}
			else if(event.type == CustomEvents::GetResize())
			{
				menuPanels.AdjustViewport();
				gamePanels.AdjustViewport();
			}
			else if(event.type == CustomEvents::GetAdjustText())
			{
				menuPanels.AdjustTextDisplay();
				gamePanels.AdjustTextDisplay();
			}
			else if(event.type == SDL_KEYDOWN && Command(key).Has(Command::PERFORMANCE_DISPLAY))
				PortCore::showSpeed = !PortCore::showSpeed;
			else if(activeUI.Handle(event))
			{
				// The UI handled the event.
			}
			else if(event.type == SDL_KEYDOWN && !event.key.repeat && Command(key).Has(Command::FASTFORWARD))
				isFastForward = !isFastForward;
		}
	}

	void GameLoop(PlayerInfo &player, TaskQueue &queue)
	{
		UI gamePanels;
		UI menuPanels;
		Conversation conversation;
		Statistics stats(player);
		bool dataFinishedLoading = false;
		menuPanels.Push(new GameLoadingPanel(player, queue, conversation, gamePanels, dataFinishedLoading));

		Script script;
		bool scripted = !scriptPath.empty();
		if(scripted && !script.Load(scriptPath, shotFolder))
			throw runtime_error("no script " + scriptPath);

		bool isFastForward = false;
		bool ready = false;
		long step = 0;
		// Logic steps until the next picture. On the core that is the number of refreshes the last picture took, so the
		// game keeps its speed when drawing is slow; at least two (30 pictures a second).
		int untilDraw = drawEvery;
		bool drawn = false;
		const auto played = chrono::nanoseconds(16666667);
		const Planet *savedOn = nullptr;

		while(!menuPanels.IsDone())
		{
			MARK(10);
			if(PortCore::Present())
				PortCore::Poll();
			PortStick::Step(menuPanels.IsEmpty() && !gamePanels.IsEmpty() && gamePanels.Root() == gamePanels.Top());
			PortInput::Step();
			if(ready && scripted && !script.Step(player, menuPanels, gamePanels))
			{
				if(!PortCore::Present())
					break;
				printf("END of the script after %ld steps: %d failures, %lu events lost\n", step, script.Failures(), PortInput::lost);
				scripted = false;
			}
			if(drawn)
				ProcessEvents(player, menuPanels, gamePanels, isFastForward);
			drawn = false;
			Font::ShowUnderlines(SDL_GetModState() & KMOD_ALT);

			const bool inFlight = (menuPanels.IsEmpty() && gamePanels.Root() == gamePanels.Top());
			const bool allowFastForward = !gamePanels.IsEmpty() && gamePanels.Top()->AllowsFastForward();
			if(!inFlight && isFastForward && !allowFastForward)
				isFastForward = false;

			// ES shows the lists of the step before: build them only in the step before a picture.
			--untilDraw;
			PortRender::buildLists = PortRender::allLists || untilDraw == 1 || drawEvery < 2;
			(menuPanels.IsEmpty() ? gamePanels : menuPanels).StepAll();
			MARK(12);
			if(ready && PortCore::Present())
			{
				// On the ground, with the planet's panel open: the first step there.
				if(!player.GetPlanet())
					savedOn = nullptr;
				else if(savedOn != player.GetPlanet() && menuPanels.IsEmpty() && gamePanels.Root() != gamePanels.Top())
				{
					savedOn = player.GetPlanet();
					SaveOnPlanet(player, gamePanels);
				}
				const bool trouble = !PortReload::trouble.empty();
				if(const char *why = PortReload::Keep())
					(menuPanels.IsEmpty() ? gamePanels : menuPanels).Push(DialogPanel::Info("The card did not take the saved game: "
						+ string(why) + ".\n\n" + (string(why) == "THE CARD HAS CRASHED"
						? "Leave the Chameleon on. Take the card out, wait five seconds and put it in again. The game then saves by itself. "
						"Until then your pilots are in memory only.\n\nIf this happens again, use another card."
						: "Your pilots are in memory only until it works again.")));
				else if(trouble && PortReload::trouble.empty())
					(menuPanels.IsEmpty() ? gamePanels : menuPanels).Push(DialogPanel::Info("The card works again. Your pilots are saved on it."));
			}
			Audio::Step(isFastForward);
			stats.AddPlayTime(played, menuPanels.IsEmpty(), false);

			if(untilDraw <= 0)
			{
				PortCore::StepsDone();
				PortRender::BeginFrame();
				(menuPanels.IsEmpty() ? gamePanels : menuPanels).DrawAll();
				MainPanel *mainPanel = static_cast<MainPanel *>(gamePanels.Root().get());
				if(mainPanel && mainPanel->GetEngine().IsPaused())
					SpriteShader::Draw(SpriteSet::Get("ui/paused"), Screen::TopLeft() + Point(10., 10.));
				else if(isFastForward)
					SpriteShader::Draw(SpriteSet::Get("ui/fast forward"), Screen::TopLeft() + Point(10., 10.));
				// In flight the pointer goes away after ten seconds without the mouse.
				if(PortInput::mouseIdle < 600 || !inFlight)
					PortRender::Cursor(PortInput::mouseX, PortInput::mouseY);
				PortCore::DrawSpeed();
				MARK(13);
				PortRender::EndFrame();
				drawn = true;
				// Fast forward: three times the steps for a picture, as in ES.
				untilDraw = PortCore::StepsForPicture(drawEvery) * (isFastForward && inFlight ? 3 : 1);
				if(hashes)
					printf("P %ld %016llx\n", step, static_cast<unsigned long long>(PortRender::FrameHash()));
			}
			++step;
			if(hashes && !gamePanels.IsEmpty())
				printf("H %ld %016llx\n", step, static_cast<unsigned long long>(static_cast<MainPanel *>(gamePanels.Root().get())->GetEngine().BenchHash()));

			// The title menu is up: from here on the game runs on the core.
			if(!ready && dataFinishedLoading && step >= 180)
			{
				ready = true;
				PortAlloc::Enable();
				printf("READY after %ld steps: %.2f MB in use, %.2f MB at most\n", step, Megabytes(mallinfo().uordblks), Megabytes(port_heap_peak));
				if(!snapshotPath.empty())
				{
					for(int size : {14, 18})
						PortRender::PrepareFont(&FontSet::Get(size));
					PortSnapshot::Save(snapshotPath.c_str());
					// The copy that was continued from the file has the devices of the core, no script and no end.
					if(!PortCore::Present())
						break;
				}
				if(PortCore::Present())
				{
					PortCore::Start();
					// Another game every time, but not in the tests.
					if(!scripted)
						Random::PortFree(chrono::system_clock::now().time_since_epoch().count());
				}
				if(resume || PortCore::Present())
				{
					PortReload::Resume(player, menuPanels, gamePanels);
					script.SetState(PortReload::extra);
				}
				MARK(4);
			}
			if(maxSteps && step >= maxSteps)
				break;
		}
		// If the player quits while landed on a planet, save the game if there are changes.
		if(menuPanels.IsDone() && player.GetPlanet() && gamePanels.CanSave())
			player.Save();
		// There is nothing to quit to on the core: the title menu again. The test script goes on there, too.
		if(PortCore::Present() || (menuPanels.IsDone() && scripted && !PortReload::file.empty()))
			PortReload::Title();
		printf("END after %ld steps: %d failures, %.2f MB in use, %.2f MB at most, %lu events lost\n", step, script.Failures(),
			Megabytes(mallinfo().uordblks), Megabytes(port_heap_peak), PortInput::lost);
		printf("ALLOC %zu from the pool, %zu from malloc; %zu pool pages used\n", PortAlloc::poolBlocks, PortAlloc::mallocBlocks, PortAlloc::PagesUsed());
		PortRender::Report();
		PortCheck::Print();
		PortAlloc::InUse(true);
		fflush(stdout);
#ifdef ES_PGO_GEN
		__gcov_dump();
#endif
		_Exit(script.Failures() ? 1 : 0);
	}
}



#ifndef __riscv
// Where the program was when it crashed: play.sh turns the addresses into lines.
static void Crash(int signal)
{
	void *at[40];
	const int n = backtrace(at, 40);
	fprintf(stderr, "CRASH signal %d\n", signal);
	backtrace_symbols_fd(at, n, 2);
	fflush(stdout);
	_Exit(128 + signal);
}
#endif



#if defined(ES_HW) && !defined(ES_PGO_GEN)
// The chip folds all addresses above 32 MB into the last 64 KB, so the stack that Linux gives would be too small there. The game brings its
// own, at the place where it is on the core (port/include/hwmap.h); the snapshot then holds it as it is.
static int Main(int argc, char *argv[]);
extern "C" __attribute__((used, externally_visible, noreturn)) void gameOnOwnStack(int argc, char **argv)
{
	exit(Main(argc, argv));
}
int main(int argc, char *argv[])
{
	register long a0 __asm__("a0") = HW_STACK;
	register long a1 __asm__("a1") = 0x2000000 - HW_STACK;
	register long a2 __asm__("a2") = 3;     // read, write
	register long a3 __asm__("a3") = 0x32;  // private, fixed, no file
	register long a4 __asm__("a4") = -1;
	register long a5 __asm__("a5") = 0;
	register long a7 __asm__("a7") = 222;   // mmap2
	__asm__ volatile("ecall" : "+r"(a0) : "r"(a1), "r"(a2), "r"(a3), "r"(a4), "r"(a5), "r"(a7) : "memory");
	if(a0 != HW_STACK)
		return 9;
	register int count __asm__("a0") = argc;
	register char **values __asm__("a1") = argv;
	__asm__ volatile("li sp, 0x2000000\n call gameOnOwnStack" : : "r"(count), "r"(values) : "memory");
	__builtin_unreachable();
}
static int Main(int argc, char *argv[])
#else
int main(int argc, char *argv[])
#endif
{
#ifndef __riscv
	signal(SIGSEGV, Crash);
	signal(SIGABRT, Crash);
	signal(SIGFPE, Crash);
#endif
	uint64_t seed = 1;
	for(const char *const *it = argv + 1; *it; ++it)
	{
		string arg = *it;
		if(arg == "--hash")
			hashes = true;
		if(arg == "--check")
			PortCheck::enabled = true;
		if(!*(it + 1))
			break;
		if(arg == "--script")
			scriptPath = *++it;
		else if(arg == "--shots")
			shotFolder = *++it;
		else if(arg == "--steps")
			maxSteps = atol(*++it);
		else if(arg == "--snapshot")
			snapshotPath = *++it;
		else if(arg == "--resume")
		{
			PortReload::file = *++it;
			if(FILE *f = fopen(PortReload::file.c_str(), "rb"))
			{
				resume = true;
				fclose(f);
			}
		}
		else if(arg == "--seed")
			seed = strtoull(*++it, nullptr, 10);
		else if(arg == "--draw-every")
			drawEvery = max(1, atoi(*++it));
	}
	int warnings = 0;
	Logger::SetLogCallback([&warnings](const string &message, Logger::Level level)
	{
		if(level != Logger::Level::INFO)
			++warnings;
		if(warnings < 40 || level == Logger::Level::ERROR)
			fprintf(stderr, "LOG %s\n", message.c_str());
	});
	Random::SetFixedSeed(seed);
	// Random fleets stay away while there are this many ships in the system (--ship-cap 0: no limit, as in Endless Sky).
	PortConfig::shipCap = 24;
	PortConfig::Parse(argv);
	PortRender::record = true;
	PlayerInfo player;
	try {
		Files::Init(argv);
		Preferences::Load();
		PluginManager::LoadSettings();
		TaskQueue queue;
		GameData::BeginLoad(queue, player, false, false, true);
		for(int i = 0; GameData::GetProgress() < 1. && i < 1000000; ++i)
			queue.ProcessSyncTasks();
		queue.ProcessSyncTasks();
		DataFile globalConditions(Files::Config() / "global conditions.txt");
		for(const DataNode &node : globalConditions)
			if(node.Token(0) == "conditions")
				GameData::GlobalConditions().Load(node);
		GameWindow::Init(false);
		GameData::LoadSettings();
		GameData::LoadShaders();
		Audio::Init(GameData::Sources());
		CustomEvents::Init();
		GameLoop(player, queue);
	}
	catch(const exception &error)
	{
		fprintf(stderr, "ERROR %s\n", error.what());
		printf("ERROR %s\n", error.what());
		fflush(stdout);
		_Exit(2);
	}
	return 0;
}
