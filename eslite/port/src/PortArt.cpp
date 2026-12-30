// ES-lite port, Stage 3d: the converted images (see PortArt.h).
#include "PortArt.h"

#include "BlitRef.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

using namespace std;

namespace PortArt {
	string folder;

	namespace {
		// Sorted by the hash of the name: 16 bytes for each of about 3700 images, part of the finished game memory.
		vector<Entry> entries;

		uint32_t Hash(const char *s, size_t n)
		{
			uint32_t h = 2166136261u;
			while(n--)
				h = (h ^ static_cast<uint8_t>(*s++)) * 16777619u;
			return h;
		}

		void ReadTable()
		{
			FILE *in = fopen((folder + "/art.tsv").c_str(), "r");
			if(!in)
			{
				fprintf(stderr, "ERROR no art table in %s\n", folder.c_str());
				exit(1);
			}
			char line[512];
			while(fgets(line, sizeof(line), in))
			{
				char *tab = strchr(line, '\t');
				if(line[0] == '#' || !tab)
					continue;
				unsigned w, h, frames, sector, bytes;
				if(sscanf(tab, "%u %u %u %u %u", &w, &h, &frames, &sector, &bytes) != 5)
					continue;
				Entry e;
				e.hash = Hash(line, tab - line);
				e.w = static_cast<uint16_t>(w);
				e.h = static_cast<uint16_t>(h);
				e.frames = static_cast<uint16_t>(frames);
				e.sector = sector;
				if(e.Bytes() != bytes)
				{
					fprintf(stderr, "ERROR art.tsv: wrong size of %.*s\n", static_cast<int>(tab - line), line);
					exit(1);
				}
				entries.push_back(e);
			}
			fclose(in);
			sort(entries.begin(), entries.end(), [](const Entry &a, const Entry &b) { return a.hash < b.hash; });
			entries.shrink_to_fit();
		}
	}



	const Entry *Find(const string &name)
	{
		if(folder.empty())
			return nullptr;
		if(entries.empty())
			ReadTable();
		const uint32_t hash = Hash(name.data(), name.size());
		auto it = lower_bound(entries.begin(), entries.end(), hash, [](const Entry &e, uint32_t h) { return e.hash < h; });
		return it == entries.end() || it->hash != hash ? nullptr : &*it;
	}



	const Entry *First() { return entries.data(); }
	size_t Count() { return entries.size(); }



	bool Load(const Entry &e, BlitRef::Texture &t)
	{
		FILE *in = fopen((folder + "/ART.PAK").c_str(), "rb");
		if(!in)
			return false;
		vector<uint8_t> raw(PIXELS + e.Bytes());
		bool ok = !fseek(in, static_cast<long>(e.sector) * 512, SEEK_SET) && fread(raw.data(), 1, raw.size(), in) == raw.size();
		fclose(in);
		uint32_t head[2] = {};
		memcpy(head, raw.data(), 8);
		if(!ok || head[0] != MAGIC || head[1] != e.hash)
			return false;
		const uint32_t across = (e.w + 7u) / 8, down = (e.h + 3u) / 4;
		t.art = true;
		t.palette.resize(256);
		memcpy(t.palette.data(), raw.data() + PALETTE, 1024);
		memcpy(t.paint.data(), raw.data() + PAINT, 32);
		t.data.resize(static_cast<size_t>(e.w) * e.h * e.frames);
		uint8_t *out = t.data.data();
		for(uint32_t f = 0; f < e.frames; ++f)
			for(uint32_t y = 0; y < e.h; ++y)
				for(uint32_t x = 0; x < e.w; ++x)
					*out++ = raw[PIXELS + ((f * down + y / 4) * across + x / 8) * 32 + (y & 3) * 8 + (x & 7)];
		return true;
	}
}
