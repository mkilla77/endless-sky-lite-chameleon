/* check.cpp: the updater's own reader of an Endless Sky release (native, runs in the Docker image gamecore-stage1).
It loads the whole game data with the code of our program (eslite/src, eslite/port) and writes down what that code thinks of it:
  --write-sprites FILE   the sprite table (names, sizes, frames), as eslite/bench/bench.cpp does
  --write-masks FILE     the collision outlines, traced from the real pixels given with --raw
  --log FILE             EVERY warning and error, each followed by the byte 0x1E. The game itself stops after 40, and with its short
                         missions it does not even look at most of a mission's text; with --no-diet this program reads all of it.
Other options: port/src/PortConfig.cpp and port/src/Files.cpp.
Based on source/main.cpp of Endless Sky v0.11.4; like Endless Sky, GPL-3.0-or-later. */

#include "audio/Audio.h"
#include "CustomEvents.h"
#include "Files.h"
#include "Fleet.h"
#include "GameData.h"
#include "GameWindow.h"
#include "Logger.h"
#include "Outfit.h"
#include "Planet.h"
#include "PlayerInfo.h"
#include "PluginManager.h"
#include "PortConfig.h"
#include "PortData.h"
#include "Preferences.h"
#include "Random.h"
#include "Ship.h"
#include "System.h"
#include "TaskQueue.h"

#include <cstdio>
#include <cstdlib>
#include <string>

using namespace std;

int main(int argc, char *argv[])
{
	string sprites, masks, logPath;
	for(const char *const *it = argv + 1; *it && *(it + 1); ++it)
	{
		const string arg = *it;
		if(arg == "--write-sprites")
			sprites = *++it;
		else if(arg == "--write-masks")
			masks = *++it;
		else if(arg == "--log")
			logPath = *++it;
	}
	FILE *log = logPath.empty() ? nullptr : fopen(logPath.c_str(), "wb");
	int warnings = 0, errors = 0;
	Logger::SetLogCallback([&](const string &message, Logger::Level level)
	{
		if(level == Logger::Level::INFO)
			return;
		++(level == Logger::Level::ERROR ? errors : warnings);
		if(log)
			fprintf(log, "%s\x1e", message.c_str());
	});
	Random::SetFixedSeed(1);
	PortConfig::Parse(argv);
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
		GameData::FinishLoading();
		CustomEvents::Init();
		GameWindow::Init(true);
		GameData::LoadSettings();
		GameData::LoadShaders();
		Audio::Init(GameData::Sources());
	}
	catch(const exception &error)
	{
		printf("ERROR %s\n", error.what());
		fflush(stdout);
		_Exit(2);
	}
	if(!sprites.empty())
		PortData::WriteSprites(sprites);
	if(!masks.empty())
		PortData::WriteMasks(masks);
	if(log)
		fclose(log);
	printf("CHECK %d warnings, %d errors, %d systems, %d ships, %d outfits, %d fleets, %d planets\n", warnings, errors,
		static_cast<int>(GameData::Systems().size()), static_cast<int>(GameData::Ships().size()), static_cast<int>(GameData::Outfits().size()),
		static_cast<int>(GameData::Fleets().size()), static_cast<int>(GameData::Planets().size()));
	fflush(stdout);
	_Exit(0);
}
