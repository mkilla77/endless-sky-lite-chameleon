// ES-lite port: paths and switches shared by the port files and the benchmark.
#include "PortConfig.h"
#include "PortAlloc.h"
#include "PortArt.h"
#include "PortData.h"
#include "PortRender.h"

#include <algorithm>
#include <malloc.h>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

extern "C" size_t port_heap_peak;

namespace PortConfig {
	size_t shipCap = 0;
	int asteroids = 2;
	size_t ships = 0, mostShips = 0, shots = 0;
	const std::string *place = nullptr;
	std::filesystem::path imageManifest = "/work/eslite/assets/image_manifest.tsv";
	std::filesystem::path rawImageRoot = "/work/eslite/assets/raw";
	size_t manifestHeapBytes = 0;

	void Parse(const char *const *argv)
	{
		for(const char *const *it = argv + 1; *it; ++it)
		{
			std::string arg = *it;
			if(arg == "--manifest" && *(it + 1))
				imageManifest = *++it;
			else if(arg == "--raw" && *(it + 1))
				rawImageRoot = *++it;
			else if(arg == "--no-diet")
				PortData::diet = false;
			else if(arg == "--check-diet")
				PortData::check = true;
			else if(arg == "--sprites" && *(it + 1))
				PortData::spriteTable = *++it;
			else if(arg == "--masks" && *(it + 1))
				PortData::maskFile = *++it;
			else if(arg == "--art" && *(it + 1))
				PortArt::folder = *++it;
			else if(arg == "--ship-cap" && *(it + 1))
				shipCap = strtoul(*++it, nullptr, 10);
			else if(arg == "--record")
				PortRender::record = true;
			else if(arg == "--all-lists")
				PortRender::allLists = true;
			else if(arg == "--no-pool")
				PortAlloc::enabled = false;
			else if(arg == "--hud-every" && *(it + 1))
				PortRender::hudEvery = atoi(*++it);
			else if(arg == "--radar-every" && *(it + 1))
				PortRender::radarEvery = atoi(*++it);
			else if(arg == "--no-cut")
				PortRender::cutHidden = false;
			else if(arg == "--no-text-blocks")
				PortRender::textBlocks = false;
			else if(arg == "--hide" && *(it + 1))
			{
				// Comma-separated parts of the flight screen to leave out (measurements only).
				static const char *const NAMES[] = {"radar", "status", "messages", "hud", "escorts",
					"minimap", "ammo", "labels", "targets"};
				std::string list = *++it;
				for(size_t i = 0; i < sizeof(NAMES) / sizeof(NAMES[0]); ++i)
					if(("," + list + ",").find(std::string(",") + NAMES[i] + ",") != std::string::npos)
						PortRender::hide |= 1u << i;
			}
			else if(arg == "--no-text-cache")
				PortRender::textCache = false;
			else if(arg == "--render" && *(it + 1))
			{
				PortRender::record = true;
				PortRender::outDir = *++it;
			}
			else if(arg == "--render-commands" && *(it + 1))
			{
				PortRender::record = PortRender::commandsOnly = true;
				PortRender::outDir = *++it;
			}
			else if(arg == "--half-art")
				PortRender::halfArt = true;
			else if(arg == "--render-every" && *(it + 1))
				PortRender::writeEvery = atoi(*++it);
		}
	}
}

namespace PortHeap {
	namespace {
		std::map<std::string, std::pair<long long, int>> byKey;
		long long parseTreeMax = 0;
		double parseTreeTotal = 0.;
		// Label, bytes in use, highest heap break so far.
		std::vector<std::tuple<std::string, size_t, size_t>> marks;
	}

	void Note(const std::string &key, long long bytes)
	{
		auto &entry = byKey[key];
		entry.first += bytes;
		++entry.second;
	}

	void Mark(const char *label)
	{
		marks.emplace_back(label, static_cast<size_t>(mallinfo().uordblks), port_heap_peak);
	}

	void NoteParseTree(long long bytes)
	{
		if(bytes < 0)
			return;
		parseTreeMax = std::max(parseTreeMax, bytes);
		parseTreeTotal += bytes;
	}

	void Print()
	{
		std::vector<std::pair<long long, std::string>> sorted;
		long long total = 0;
		for(const auto &it : byKey)
		{
			sorted.emplace_back(it.second.first, it.first);
			total += it.second.first;
		}
		std::sort(sorted.rbegin(), sorted.rend());
		for(const auto &mark : marks)
			std::printf("HEAPMARK %-28s in-use %7.2f MB  peak-break %7.2f MB\n", std::get<0>(mark).c_str(),
				std::get<1>(mark) / 1048576., std::get<2>(mark) / 1048576.);
		std::printf("DATAHEAP total kept by root nodes: %.2f MB; largest parse tree %.2f MB (all files %.1f MB)\n",
			total / 1048576., parseTreeMax / 1048576., parseTreeTotal / 1048576.);
		for(const auto &it : sorted)
			if(it.first >= 65536)
				std::printf("DATAHEAP   %-22s %5d nodes %8.2f MB\n", it.second.c_str(), byKey[it.second].second,
					it.first / 1048576.);
	}
}
