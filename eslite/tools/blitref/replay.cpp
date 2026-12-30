// CC0. Replays the reference blitter's command files on a PC and compares the result
// with the frames written in the game run: proves that a frame's .cmd file plus the
// tables (textures.tsv, texture_N.a8, swizzles.tsv, stars.bin) are a complete test
// vector for the Stage 2 gateware.
// Build (in the gamecore-stage1 container, from eslite/):
//   g++ -O2 -std=c++17 -Iport/include tools/blitref/replay.cpp port/src/BlitRef.cpp -o build/blitref-replay
// Usage: build/blitref-replay <render dir>   (checks every frame_NNNNN.cmd there)
#include "BlitRef.h"

#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace std;

static vector<uint8_t> ReadFile(const string &path)
{
	ifstream in(path, ios::binary);
	return vector<uint8_t>((istreambuf_iterator<char>(in)), istreambuf_iterator<char>());
}

int main(int argc, char **argv)
{
	if(argc < 2)
	{
		fprintf(stderr, "usage: %s <render dir>\n", argv[0]);
		return 2;
	}
	string dir = argv[1];
	BlitRef::Tables tables;
	vector<uint32_t> stars;
	if(!BlitRef::LoadTables(dir, tables, stars))
	{
		fprintf(stderr, "no tables in %s\n", dir.c_str());
		return 2;
	}
	tables.stars = stars.empty() ? nullptr : stars.data();
	tables.starCount = stars.size();

	int checked = 0, failed = 0;
	for(int frame = 0; ; ++frame)
	{
		char name[64];
		snprintf(name, sizeof(name), "/frame_%05d", frame);
		vector<uint8_t> cmdBytes = ReadFile(dir + name + ".cmd");
		if(cmdBytes.empty())
			break;
		vector<uint32_t> cmd(cmdBytes.size() / 4);
		for(size_t i = 0; i < cmd.size(); ++i)
			cmd[i] = cmdBytes[4 * i] | cmdBytes[4 * i + 1] << 8 | cmdBytes[4 * i + 2] << 16
				| static_cast<uint32_t>(cmdBytes[4 * i + 3]) << 24;
		vector<uint16_t> fb(BlitRef::WIDTH * BlitRef::HEIGHT, 0);
		BlitRef::Blitter blitter(tables);
		BlitRef::Stats stats;
		blitter.Run(cmd.data(), cmd.size(), fb.data(), stats);
		string out = string("/tmp/replay") + name + ".bmp";
		BlitRef::WriteBmp(out, fb.data());
		vector<uint8_t> a = ReadFile(out), b = ReadFile(dir + name + ".bmp");
		bool same = !a.empty() && a == b;
		size_t differ = 0;
		if(!same && a.size() == b.size())
			for(size_t i = 54; i < a.size(); i += 2)
				differ += (a[i] != b[i] || a[i + 1] != b[i + 1]);
		printf("frame %d: %zu words, %s", frame, cmd.size(), same ? "identical" : "DIFFERENT");
		if(!same)
			printf(" (%zu pixels)", differ);
		printf("\n");
		++checked;
		failed += !same;
	}
	printf("replay: %d frames checked, %d different\n", checked, failed);
	return failed ? 1 : 0;
}
