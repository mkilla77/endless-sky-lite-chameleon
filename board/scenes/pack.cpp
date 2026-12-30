// Makes the raw parts of the board's test data (pack.py puts them together):
//   pack scene <snapshot at the end of the scene> <symbols> <reference folder> <first picture> <pictures> <out>   -> <out>.art (memory from 1F64C00 to
//        1FF0000: palettes and textures at the places the game gave them) and <out>.sums (checksums of the reference's pictures)
//   pack frames <folder render_x> <out>  -> <out>.blk (address, length, data ...) and <out>.lst (picture, address of its list, checksum): the stored
//        pictures for the real blitter, art at half size, as gfx/sim/tb.cpp half=1 does it
// CC0.
#include "../../gfx/sim/translate.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
using namespace std;
static vector<uint8_t> file(const string &p) { ifstream f(p, ios::binary); return vector<uint8_t>(istreambuf_iterator<char>(f), {}); }
static vector<uint8_t> mem(1 << 25);
static uint32_t &W(uint32_t a) { return *reinterpret_cast<uint32_t *>(&mem[a & 0x1FFFFFC]); }
static uint32_t checksum(const vector<uint16_t> &fb) { uint32_t h = 0x811C9DC5; for(size_t i = 0; i < fb.size(); i += 2) h = (h ^ ((fb[i] | uint32_t(fb[i + 1]) << 16) & 0x7FFF7FFF)) * 0x01000193; return h; }
static BlitRef::Tables tables; static vector<uint32_t> stars;
static void reference(const string &dir) {
	if(!BlitRef::LoadTables(dir, tables, stars)) { printf("no reference in %s\n", dir.c_str()); exit(1); }
}
static vector<uint32_t> list(const string &dir, int n) { char name[32]; snprintf(name, sizeof(name), "/frame_%05d.cmd", n); vector<uint8_t> c = file(dir + name); vector<uint32_t> cmd(c.size() / 4); memcpy(cmd.data(), c.data(), cmd.size() * 4); return cmd; }
static uint32_t draw(const vector<uint32_t> &cmd) { vector<uint16_t> fb(480000); BlitRef::Blitter b(tables); BlitRef::Stats st; b.Run(cmd.data(), cmd.size(), fb.data(), st); return checksum(fb); }

static int scene(char **a) {
	FILE *f = fopen(a[0], "rb"); uint32_t h[6]; if(!f || fread(h, 4, 6, f) != 6 || h[0] != 0x50414E53) return printf("no snapshot\n"), 1;
	for(uint32_t i = 0; i < h[5]; ++i) { uint32_t r[2]; if(fread(r, 4, 2, f) != 2 || fread(&mem[r[0] & 0x1FFFFFF], 1, r[1], f) != r[1]) return printf("short snapshot\n"), 1; }
	uint32_t textures = 0, textureCount = 0, palettes = 0, paletteCount = 0, overflow = 0; { ifstream s(a[1]); string x, t, n; while(s >> x >> t >> n) { uint32_t v = stoul(x, nullptr, 16); if(n == "hwTextures") textures = v; if(n == "hwTextureCount") textureCount = v; if(n == "hwPalettes") palettes = v; if(n == "hwPaletteCount") paletteCount = v; if(n == "hwOverflow") overflow = v; } }
	const uint32_t nt = W(textureCount), np = W(paletteCount); if(W(overflow)) return printf("the art does not fit\n"), 1;
	reference(a[2]); vector<uint32_t> table(4 * nt), pal(np); memcpy(table.data(), &W(textures), 16 * nt); memcpy(pal.data(), &W(palettes), 4 * np); fill(mem.begin() + 0x1F64C00, mem.begin() + 0x1FF0000, 0); uint32_t top = 0;
	for(uint32_t k = 0; k < nt; ++k) { // the same as loadArt in chip/sim/tb.cpp
		const uint32_t *t = &table[4 * k]; uint32_t index = t[3] & 0xFFFF; bool cov = t[3] >> 16; if(index >= tables.textures.size()) return printf("texture without a reference\n"), 1;
		const BlitRef::Texture &x = tables.textures[index]; if((t[1] & 0xFFFF) != x.w || t[1] >> 16 != x.h) return printf("texture %s has another size\n", x.name.c_str()), 1;
		uint32_t base = (t[0] & 0xFFFFF) * 32, across = t[0] >> 20; top = max(top, base + t[2] * 32 * x.frames); if(base < 0x1F74C00 || top > 0x1FF0000) return printf("texture outside the memory for art\n"), 1;
		for(int fr = 0; fr < x.frames; ++fr) for(int y = 0; y < x.h; ++y) for(int u = 0; u < x.w; ++u) { uint8_t v = x.data.empty() ? BlitRef::Synth(x, fr, u, y) : x.data[(size_t(fr) * x.h + y) * x.w + u]; if(cov) v = BlitRef::Cover(x, v); mem[base + (fr * t[2] + (y / 4) * across + u / 8) * 32 + (y & 3) * 8 + (u & 7)] = v; }
	}
	for(uint32_t k = 0; k < np; ++k) { uint32_t s = pal[k] >> 16; for(int i = 0; i < 256; ++i) W(0x1F64C00 + 1024 * k + 4 * i) = BlitRef::Palette(tables.textures[pal[k] & 0xFFFF], s ? &tables.swizzles[s - 1] : nullptr, i); }
	ofstream(string(a[5]) + ".art", ios::binary).write(reinterpret_cast<char *>(&mem[0x1F64C00]), 0x1FF0000 - 0x1F64C00);
	ofstream o(string(a[5]) + ".sums"); int first = atoi(a[3]), n = atoi(a[4]); for(int i = 0; i < n; ++i) { auto c = list(a[2], first + i); if(c.empty()) return printf("picture %d is missing\n", first + i), 1; o << draw(c) << "\n"; }
	printf("%u textures up to %07x, %u palettes, %d pictures\n", nt, top, np, n); return 0;
}
static int frames(char **a) {
	const string dir = a[0]; reference(dir); const uint32_t LISTS = 0x900000, STARS = 0xA00000, PAL = 0xB00000, TEX = 0xC00000, TOP = 0x1D70000; // the map alone has 16.7 MB
	 uint32_t at = LISTS; map<uint32_t, int> halved; tables.textures.reserve(4096);
	for(size_t i = 0; i < stars.size(); ++i) W(STARS + 4 * i) = stars[i];
	Translate tr{tables, [&](uint32_t p, uint8_t v) { mem[p] = v; }, [&](uint32_t p, uint32_t v) { W(p) = v; }, PAL, TEX, TEX, TOP, STARS}; ofstream o(string(a[1]) + ".lst");
	for(int n = 0;; ++n) {
		vector<uint32_t> cmd = list(dir, n); if(cmd.empty()) break;
		for(size_t e = 0; e < cmd.size(); e += cmd[e] >> 16) if((cmd[e] & 0xFFFF) == 2) {
			uint32_t *c = &cmd[e]; double k = int32_t(c[8]) / 65536., l = int32_t(c[9]) / 65536., p = int32_t(c[10]) / 65536., q = int32_t(c[11]) / 65536.; if(fabs(k * q - l * p) < 3.9) continue;
			int &h = halved[c[1]]; if(!h) { BlitRef::Texture t = tables.textures[c[1]]; if(!t.data.empty()) continue; t.w = (t.w + 1) / 2; t.h = (t.h + 1) / 2; tables.textures.push_back(t); h = int(tables.textures.size()) - 1; }
			c[1] = h; for(int i = 6; i < 12; ++i) c[i] = uint32_t(int32_t(c[i]) >> 1); for(int i = 12; i < 16; ++i) c[i] = uint32_t(int32_t(c[i]) / 2);
		}
		tr.run(cmd.data(), cmd.size()); if(at + 4 * tr.out.size() > STARS) return printf("lists too long\n"), 1; for(size_t i = 0; i < tr.out.size(); ++i) W(at + 4 * i) = tr.out[i];
		o << n << " " << at << " " << draw(cmd) << "\n"; at = (at + 4 * tr.out.size() + 63) & ~63u;
	}
	ofstream b(string(a[1]) + ".blk", ios::binary); auto block = [&](uint32_t from, uint32_t to) { uint32_t h[2] = {from, (to - from + 3) & ~3u}; if(!h[1]) return; b.write(reinterpret_cast<char *>(h), 8); b.write(reinterpret_cast<char *>(&mem[from]), h[1]); };
	block(LISTS, at); block(STARS, STARS + 4 * uint32_t(stars.size())); block(PAL, tr.palNext); block(TEX, tr.texNext); printf("%s: lists %u, palettes %u, textures %u bytes\n", dir.c_str(), at - LISTS, tr.palNext - PAL, tr.texNext - TEX); return 0;
}
int main(int argc, char **argv) { if(argc == 8 && !strcmp(argv[1], "scene")) return scene(argv + 2); if(argc == 4 && !strcmp(argv[1], "frames")) return frames(argv + 2); printf("wrong options\n"); return 1; }
