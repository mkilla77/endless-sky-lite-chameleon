// mkart: turns Endless Sky's PNG images into the art file of the ES-lite core. CC0.
//
//   mkart <images folder[,second folder...]> <sprites.tsv> <out folder> [threads=8] [raw=FOLDER] [sheet=FOLDER] [prefix=ship/,asteroid/]
//
// Files are grouped into sprites by the rules of ES's ImageFileData and ImageSet, alpha is multiplied in as ES's ImageBuffer does it.
// Things in space are stored at half size, everything else at 25/32, which is its size on the 800 x 600 screen; very large pictures smaller (stored()).
// A moving picture keeps this size and gets as many of its frames, evenly spread, as fit into 256 KB; the game shows each of them for longer (PortRender.cpp).
// Each sprite gets one palette of 256 colours (entry 0: transparent).
//
// out/ART.PAK   every sprite from a multiple of 512 bytes on: a head of 512 bytes ("ART1", hash of the name, width | height << 16, frames, bytes of the pixels,
//               0 0 0, then 32 bytes with one bit per colour: it takes a ship's paint, which is where ES's @sw image is dark), the palette (256 words ARGB, alpha
//               multiplied in), then the frames in the blitter's order: tiles of 8 x 4 pixels, 32 bytes each. Filled up to a multiple of 512.
//               Ships and asteroids have a second entry "cover:NAME" for outlines: 255 where the picture is solid, 0 elsewhere (its palette is empty).
// out/art.tsv   name, width, height, frames, offset / 512 in ART.PAK, bytes, painted part (0: all of it, 1: by the bits), quality
// raw=          also the unchanged pixels, for ES's own outline code (format: tools/png_to_raw.py)
// sheet=        also pictures for the eye: left the image at half size, right what the core will show
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>
#include <zlib.h>
using namespace std;
namespace fs = std::filesystem;

struct Image { int w = 0, h = 0; vector<uint8_t> p; };                  // R, G, B, A
struct File { fs::path path; char blend = '-'; fs::path root; };
struct Sprite { string name; map<int, File> frames, mask; int w = 0, h = 0, n = 0, maskN = 0; };
struct Result { bool ok = false; string error; int w = 0, h = 0, n = 0; vector<uint32_t> palette; array<uint8_t, 32> paint{}; bool painted = false; vector<uint8_t> index; double psnr = 0, worst = 0; int colours = 0; };

[[noreturn]] static void die(const string &s) { fprintf(stderr, "mkart: %s\n", s.c_str()); exit(1); }
static uint32_t be32(const uint8_t *p) { return uint32_t(p[0]) << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

static string decode(const fs::path &path, Image &out) {                // returns an error text
	ifstream f(path, ios::binary); vector<uint8_t> d(istreambuf_iterator<char>(f), {}); static const uint8_t sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
	if(d.size() < 33 || memcmp(d.data(), sig, 8)) return "not a PNG file";
	int w = 0, h = 0, depth = 0, type = 0, inter = 0; vector<uint8_t> z, pal, trns;
	for(size_t i = 8; i + 12 <= d.size(); ) {
		size_t n = be32(&d[i]); if(n > d.size() - i - 12) return "cut off";
		const uint8_t *b = &d[i + 8]; string k(reinterpret_cast<char *>(&d[i + 4]), 4);
		if(k == "IHDR") { if(n != 13) return "bad header"; w = int(be32(b)); h = int(be32(b + 4)); depth = b[8]; type = b[9]; inter = b[12]; }
		else if(k == "PLTE") pal.assign(b, b + n); else if(k == "tRNS") trns.assign(b, b + n); else if(k == "IDAT") z.insert(z.end(), b, b + n); else if(k == "IEND") break;
		i += 12 + n;
	}
	if(w < 1 || h < 1 || w > 8192 || h > 8192) return "impossible size"; if(inter > 1) return "unknown order of pixels";
	if(!(depth == 8 || depth == 16 || (type == 3 && (depth == 1 || depth == 2 || depth == 4))) || type > 6 || type == 1 || type == 5) return "unknown kind of PNG";
	const int channels[] = {1, 0, 3, 1, 2, 0, 4}, ch = channels[type], bits = ch * depth, bpp = max(1, bits / 8);
	struct Pass { int x, y, dx, dy; }; static const Pass plain[] = {{0, 0, 1, 1}}, seven[] = {{0, 0, 8, 8}, {4, 0, 8, 8}, {0, 4, 4, 8}, {2, 0, 4, 4}, {0, 2, 2, 4}, {1, 0, 2, 2}, {0, 1, 1, 2}}; // interlaced files hold seven pictures
	const Pass *pass = inter ? seven : plain; const int passes = inter ? 7 : 1; size_t total = 0;
	for(int i = 0; i < passes; ++i) { size_t pw = size_t((w - pass[i].x + pass[i].dx - 1) / pass[i].dx), ph = size_t((h - pass[i].y + pass[i].dy - 1) / pass[i].dy); if(pw && ph) total += ((pw * bits + 7) / 8 + 1) * ph; }
	vector<uint8_t> r(total); uLongf got = r.size(); if(uncompress(r.data(), &got, z.data(), z.size()) != Z_OK || got != r.size()) return "damaged pixels";
	out.w = w; out.h = h; out.p.assign(size_t(w) * h * 4, 255); size_t at = 0;
	for(int i = 0; i < passes; ++i) {
	const Pass &q = pass[i]; const int pw = (w - q.x + q.dx - 1) / q.dx, ph = (h - q.y + q.dy - 1) / q.dy; if(pw < 1 || ph < 1) continue;
	const size_t line = (size_t(pw) * bits + 7) / 8; vector<uint8_t> prev(line, 0);
	for(int y = 0; y < ph; ++y, at += line + 1) {
		uint8_t *l = &r[at + 1]; const int filter = l[-1]; if(filter > 4) return "unknown filter";
		for(size_t x = 0; x < line; ++x) {
			int a = x >= size_t(bpp) ? l[x - bpp] : 0, b = prev[x], c = x >= size_t(bpp) ? prev[x - bpp] : 0, add = 0;
			if(filter == 1) add = a; else if(filter == 2) add = b; else if(filter == 3) add = (a + b) / 2;
			else if(filter == 4) { int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c); add = pa <= pb && pa <= pc ? a : pb <= pc ? b : c; }
			l[x] = uint8_t(l[x] + add);
		}
		memcpy(prev.data(), l, line); uint8_t *o = &out.p[(size_t(q.y + y * q.dy) * w + q.x) * 4];
		for(int x = 0; x < pw; ++x, o += 4 * q.dx) {
			auto v = [&](int c) { return l[(size_t(x) * ch + c) * (depth / 8)]; };                       // 16 bits: the upper byte, as libpng's strip does
			if(type == 3) { unsigned i = depth == 8 ? l[x] : (l[size_t(x) * depth / 8] >> (8 - depth - x * depth % 8)) & ((1u << depth) - 1); if(i * 3 + 2 >= pal.size()) return "colour outside the palette"; memcpy(o, &pal[i * 3], 3); o[3] = i < trns.size() ? trns[i] : 255; }
			else if(type == 0 || type == 4) { o[0] = o[1] = o[2] = v(0); if(type == 4) o[3] = v(1); }
			else { o[0] = v(0); o[1] = v(1); o[2] = v(2); if(type == 6) o[3] = v(3); }
		}
	}
	}
	return "";
}

static void multiply(Image &im, char blend) {                           // port/src/ImageBuffer.cpp, Premultiply: rounding down on the packed word
	for(size_t i = 0; i < im.p.size(); i += 4) {
		uint8_t *p = &im.p[i]; unsigned a = p[3]; if(blend == '=') continue;
		for(int c = 0; c < 3; ++c) p[c] = uint8_t(p[c] * a / 255);
		p[3] = blend == '+' ? 0 : blend == '^' || blend == '~' ? uint8_t(a >> 2) : uint8_t(a);
	}
}

typedef array<float, 5> Col;                                            // R, G, B, A, paint
static vector<Col> shrink(const Image &im, const Image *mask, int w, int h) { // the mean over each stored pixel's area
	vector<Col> out(size_t(w) * h); const double sx = double(im.w) / w, sy = double(im.h) / h;
	for(int y = 0; y < h; ++y) for(int x = 0; x < w; ++x) {
		double x0 = x * sx, x1 = (x + 1) * sx, y0 = y * sy, y1 = (y + 1) * sy, sum[5] = {}, area = 0, paint = 0;
		for(int v = int(y0); v < min(im.h, int(ceil(y1 - 1e-9))); ++v) for(int u = int(x0); u < min(im.w, int(ceil(x1 - 1e-9))); ++u) {
			double part = (min(x1, u + 1.) - max(x0, double(u))) * (min(y1, v + 1.) - max(y0, double(v))); const uint8_t *p = &im.p[(size_t(v) * im.w + u) * 4];
			for(int c = 0; c < 4; ++c) sum[c] += part * p[c]; area += part; if(mask) { double a = part * (p[0] + p[1] + p[2] + p[3] + 1e-3); sum[4] += a * mask->p[(size_t(v) * im.w + u) * 4]; paint += a; }
		}
		Col &o = out[size_t(y) * w + x]; for(int c = 0; c < 4; ++c) o[c] = float(sum[c] / area); o[4] = mask ? float(sum[4] / paint) : 0.f;
	}
	return out;
}

// ---- colours: split the box with the largest error at its mean until there are enough, then a few rounds of k-means
struct Point { Col c; float n; };
static const float WEIGHT[5] = {.9f, 1.2f, .7f, 1.f, .5f};              // how much a difference in R, G, B, A, paint counts
static float dist(const Col &a, const Col &b) { float d = 0; for(int i = 0; i < 5; ++i) { float e = (a[i] - b[i]) * WEIGHT[i]; d += e * e; } return d; }
static vector<Col> choose(vector<Point> &pt, int count) {
	struct Box { size_t from, to; double error; int axis; float mean; };
	auto measure = [&](size_t from, size_t to) {
		Box b{from, to, 0, 0, 0}; double n = 0, s[5] = {}, q[5] = {}; for(size_t i = from; i < to; ++i) { n += pt[i].n; for(int c = 0; c < 5; ++c) { double v = pt[i].c[c]; s[c] += v * pt[i].n; q[c] += v * v * pt[i].n; } }
		double best = -1; for(int c = 0; c < 5; ++c) { double e = max(0., q[c] - s[c] * s[c] / n) * WEIGHT[c] * WEIGHT[c]; b.error += e; if(e > best) { best = e; b.axis = c; b.mean = float(s[c] / n); } }
		return b;
	};
	vector<Box> box{measure(0, pt.size())};
	while(int(box.size()) < count) {
		size_t k = 0; for(size_t i = 1; i < box.size(); ++i) if(box[i].error > box[k].error) k = i;
		if(box[k].error < 1e-3) break; Box b = box[k];
		size_t mid = size_t(partition(pt.begin() + long(b.from), pt.begin() + long(b.to), [&](const Point &p) { return p.c[b.axis] <= b.mean; }) - pt.begin());
		if(mid == b.from || mid == b.to) { box[k].error = 0; continue; }
		box[k] = measure(b.from, mid); box.push_back(measure(mid, b.to));
	}
	vector<Col> pal(box.size()); for(size_t i = 0; i < box.size(); ++i) { double n = 0, s[5] = {}; for(size_t j = box[i].from; j < box[i].to; ++j) { n += pt[j].n; for(int c = 0; c < 5; ++c) s[c] += pt[j].c[c] * pt[j].n; } for(int c = 0; c < 5; ++c) pal[i][c] = float(s[c] / n); }
	for(int round = 0; round < 12; ++round) {
		vector<array<double, 6>> sum(pal.size()); 
		for(const Point &p : pt) { size_t k = 0; float d = 1e30f; for(size_t i = 0; i < pal.size(); ++i) { float e = dist(p.c, pal[i]); if(e < d) d = e, k = i; } for(int c = 0; c < 5; ++c) sum[k][c] += p.c[c] * p.n; sum[k][5] += p.n; }
		for(size_t i = 0; i < pal.size(); ++i) if(sum[i][5] > 0) for(int c = 0; c < 5; ++c) pal[i][c] = float(sum[i][c] / sum[i][5]);
	}
	return pal;
}

static void png(const string &path, int w, int h, const vector<uint8_t> &rgb) {
	vector<uint8_t> raw; for(int y = 0; y < h; ++y) { raw.push_back(0); raw.insert(raw.end(), rgb.begin() + long(y) * w * 3, rgb.begin() + long(y + 1) * w * 3); }
	uLongf n = compressBound(raw.size()); vector<uint8_t> z(n); compress(z.data(), &n, raw.data(), raw.size()); z.resize(n); FILE *f = fopen(path.c_str(), "wb"); if(!f) die("cannot write " + path);
	auto chunk = [&](const char *k, const vector<uint8_t> &b) { vector<uint8_t> c(k, k + 4); c.insert(c.end(), b.begin(), b.end()); uint32_t s = uint32_t(b.size()), r = uint32_t(crc32(0, c.data(), uInt(c.size()))); uint8_t a[4] = {uint8_t(s >> 24), uint8_t(s >> 16), uint8_t(s >> 8), uint8_t(s)}, e[4] = {uint8_t(r >> 24), uint8_t(r >> 16), uint8_t(r >> 8), uint8_t(r)}; fwrite(a, 1, 4, f); fwrite(c.data(), 1, c.size(), f); fwrite(e, 1, 4, f); };
	fwrite("\x89PNG\r\n\x1a\n", 1, 8, f); chunk("IHDR", {uint8_t(w >> 24), uint8_t(w >> 16), uint8_t(w >> 8), uint8_t(w), uint8_t(h >> 24), uint8_t(h >> 16), uint8_t(h >> 8), uint8_t(h), 8, 2, 0, 0, 0}); chunk("IDAT", z); chunk("IEND", {}); fclose(f);
}

static bool half(const string &n) { for(const char *p : {"ship/", "planet/", "star/", "effect/", "projectile/", "asteroid/", "hardpoint/"}) if(!n.compare(0, strlen(p), p)) return true; return false; }

static void stored(const string &n, int w, int h, int frames, int &sw, int &sh, int &count) { // the size and the number of frames in the file
	if(half(n)) sw = (w + 1) / 2, sh = (h + 1) / 2; else sw = max(1, (w * 25 + 16) / 32), sh = max(1, (h * 25 + 16) / 32);
	const double most = 1 << 20, size = double(sw) * sh; if(size > most) { double f = sqrt(most / size); sw = max(1, int(sw * f)); sh = max(1, int(sh * f)); } // 1 MB is a third of a second from the card
	count = 1; if(frames < 2 || !n.compare(0, 5, "star/") || !n.compare(0, 10, "_menu/haze")) return; // stars and clouds are large and change slowly: they stand still
	const int room = 256 << 10; auto bytes = [&] { return (sw + 7) / 8 * ((sh + 3) / 4) * 32; }; count = clamp(room / bytes(), 1, frames);
	if(!n.compare(0, 7, "planet/") && count < frames) count = 1; // a planet that turns in a few steps looks worse than one that stands still
	if(const int least = min(frames, 4); !n.compare(0, 7, "effect/") && count < least) { // an explosion must move, even if it gets less sharp
		count = least; const int w0 = sw, h0 = sh; for(double f = min(1., sqrt(double(room) / count / bytes()) * 1.05); bytes() * count > room; f *= .999) sw = max(1, int(w0 * f)), sh = max(1, int(h0 * f));
	}
}
// Which frame of the animation is stored as number "k" of "count": the one in the middle of those it stands for (the game shows number f * count / frames for frame f).
static int source(int k, int count, int frames) { if(count == 1) return 0; const int first = (k * frames + count - 1) / count, last = ((k + 1) * frames + count - 1) / count - 1; return (first + last) / 2; }
static uint32_t hashOf(const string &s) { uint32_t h = 2166136261u; for(char c : s) h = (h ^ uint8_t(c)) * 16777619u; return h; }

static Result convert(const Sprite &s, const string &raw, const string &sheet) {
	Result r; auto bad = [&](const string &e) { r.error = s.name + ": " + e; return r; };
	if(int(s.frames.size()) < s.n) return bad("needs " + to_string(s.n) + " frames, found " + to_string(s.frames.size()));
	stored(s.name, s.w, s.h, s.n, r.w, r.h, r.n); const size_t size = size_t(r.w) * r.h; vector<Col> px; px.reserve(size * r.n); Image mask; r.painted = !s.mask.empty();
	int number = 0, have = 0; for(const auto &[k, file] : s.frames) {
		if(number == s.n) break; if(k != number) return bad("frame " + to_string(number) + " is missing");
		const bool take = have < r.n && source(have, r.n, s.n) == number; if(!take && raw.empty() && !s.mask.count(number)) { ++number; continue; }
		Image im; string e = decode(file.path, im); if(!e.empty()) return bad(file.path.string() + ": " + e); if(im.w != s.w || im.h != s.h) return bad(file.path.string() + " is " + to_string(im.w) + " x " + to_string(im.h) + ", expected " + to_string(s.w) + " x " + to_string(s.h));
		if(!raw.empty()) { fs::path o = fs::path(raw) / "images" / (fs::relative(file.path, file.root).string() + ".raw"); fs::create_directories(o.parent_path()); ofstream f(o, ios::binary); uint32_t wh[2] = {uint32_t(im.w), uint32_t(im.h)}; f.write(reinterpret_cast<char *>(wh), 8); f.write(reinterpret_cast<char *>(im.p.data()), long(im.p.size())); if(!f) return bad("cannot write " + o.string()); }
		multiply(im, file.blend); if(auto m = s.mask.find(number); m != s.mask.end()) { mask = Image(); e = decode(m->second.path, mask); if(!e.empty() || mask.w != im.w || mask.h != im.h) return bad("mask: " + e); }
		if(take) { vector<Col> f = shrink(im, r.painted ? &mask : nullptr, r.w, r.h); px.insert(px.end(), f.begin(), f.end()); ++have; } ++number;
	}
	if(have != r.n) return bad("only " + to_string(have) + " of " + to_string(r.n) + " frames stored");
	// the different colours, in steps of half a unit
	unordered_map<uint64_t, Point> seen; auto clear = [](const Col &c) { return c[0] + c[1] + c[2] + c[3] < 2.f; };
	for(const Col &c : px) if(!clear(c)) { uint64_t k = 0; for(float v : c) k = k << 9 | uint64_t(lround(v * 2)); auto [it, first] = seen.try_emplace(k, Point{c, 0}); it->second.n += 1; }
	if(seen.size() > 24000) { // photographs: near colours together, otherwise the choice takes too long
		map<uint64_t, array<double, 6>> cell; for(auto &[k, p] : seen) { uint64_t q = 0; for(float v : p.c) q = q << 9 | uint64_t(lround(v / 5)); auto &c = cell[q]; for(int i = 0; i < 5; ++i) c[i] += p.c[i] * p.n; c[5] += p.n; }
		seen.clear(); for(auto &[k, c] : cell) { Point p; for(int i = 0; i < 5; ++i) p.c[i] = float(c[i] / c[5]); p.n = float(c[5]); seen[k] = p; }
	}
	vector<Point> pt; for(auto &[k, p] : seen) pt.push_back(p); sort(pt.begin(), pt.end(), [](const Point &a, const Point &b) { return a.c < b.c; }); // the same result on every run
	r.colours = int(pt.size()); vector<Col> pal; if(!pt.empty()) pal = choose(pt, 255);
	r.palette.assign(256, 0); vector<Col> real(pal.size()); for(size_t i = 0; i < pal.size(); ++i) {
		int c[4]; for(int j = 0; j < 4; ++j) c[j] = int(lround(pal[i][j])); if(c[3] >= 252) c[3] = 255; // solid stays solid: no see-through ships, and no reading of the background
		r.palette[i + 1] = uint32_t(c[3]) << 24 | c[0] << 16 | c[1] << 8 | c[2]; for(int j = 0; j < 4; ++j) real[i][j] = float(c[j]); real[i][4] = pal[i][4]; if(s.mask.empty() || pal[i][4] < 127.5f) r.paint[(i + 1) / 8] |= uint8_t(1 << (i + 1) % 8);
	}
	unordered_map<uint64_t, uint8_t> found; r.index.resize(px.size()); double err = 0, used = 0;
	for(size_t j = 0; j < px.size(); ++j) if(!clear(px[j])) {
		const Col &c = px[j]; uint64_t k = 0; for(float v : c) k = k << 9 | uint64_t(lround(v * 2)); auto it = found.find(k);
		if(it == found.end()) { size_t b = 0; float d = 1e30f; for(size_t i = 0; i < real.size(); ++i) { float e = dist(c, real[i]); if(e < d) d = e, b = i; } it = found.emplace(k, uint8_t(b + 1)).first; }
		r.index[j] = it->second; const Col &q = real[it->second - 1]; double e = 0; for(int i = 0; i < 3; ++i) e += (c[i] - q[i]) * (c[i] - q[i]); err += e / 3; used += 1; r.worst = max(r.worst, sqrt(e / 3));
	}
	r.psnr = used && err > 0 ? 10 * log10(65025. / (err / used)) : 99; r.ok = true;
	if(!sheet.empty()) { // frame 0 on dark grey: left before, right as the screen shows it (5 bits a colour with the blitter's pattern)
		vector<uint8_t> o(size_t(r.w) * 2 * r.h * 3); static const int bayer[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
		for(int y = 0; y < r.h; ++y) for(int x = 0; x < r.w; ++x) { const Col &c = px[size_t(y) * r.w + x]; uint32_t q = r.palette[r.index[size_t(y) * r.w + x]]; for(int j = 0; j < 3; ++j) {
			o[(size_t(y) * 2 * r.w + x) * 3 + j] = uint8_t(min(255.f, c[j] + 24 * (255 - c[3]) / 255)); int v = min(255, int(q >> (16 - 8 * j) & 255) + 24 * (255 - int(q >> 24)) / 255); v = min(31, (v + bayer[(y & 3) * 4 + (x & 3)] / 2) >> 3); o[(size_t(y) * 2 * r.w + r.w + x) * 3 + j] = uint8_t(v << 3 | v >> 2); } }
		string n = s.name; for(char &c : n) if(c == '/') c = '_'; png(sheet + "/" + n + ".png", 2 * r.w, r.h, o);
	}
	return r;
}

int main(int argc, char **argv) {
	if(argc < 4) die("usage: mkart <images folder> <sprites.tsv> <out folder> [threads=8] [raw=] [sheet=] [prefix=ship/,asteroid/]");
	map<string, string> opt{{"threads", "8"}, {"raw", ""}, {"sheet", ""}, {"prefix", ""}}; for(int i = 4; i < argc; ++i) { string a = argv[i]; size_t e = a.find('='); if(e == string::npos || !opt.count(a.substr(0, e))) die("unknown option " + a); opt[a.substr(0, e)] = a.substr(e + 1); }
	const fs::path out = argv[3]; fs::create_directories(out); if(!opt["sheet"].empty()) fs::create_directories(opt["sheet"]);
	map<string, Sprite> files; const string marks = "-^+=~";
	stringstream rs(argv[1]); for(string root; getline(rs, root, ','); ) for(const auto &e : fs::recursive_directory_iterator(root)) if(e.is_regular_file() && e.path().extension() == ".png") { // ImageFileData.cpp
		fs::path rel = fs::relative(e.path(), root); string n = (rel.parent_path() / rel.stem()).generic_string(); bool paint = false; if(n.ends_with("@2x")) continue; if(n.ends_with("@1x")) n.resize(n.size() - 3); if(n.ends_with("@sw")) paint = true, n.resize(n.size() - 3);
		File f{e.path(), '-', root}; int number = 0; size_t i = n.size(); while(i > 0 && n[--i] >= '0' && n[i] <= '9') {} if(i > 0 && marks.find(n[i]) != string::npos) { number = atoi(n.c_str() + i + 1); f.blend = n[i]; n.resize(i); }
		Sprite &s = files[n]; s.name = n; if(!(paint ? s.mask : s.frames).emplace(number, f).second) fprintf(stderr, "mkart: two files for %s frame %d\n", n.c_str(), number);
	}
	vector<Sprite> todo; ifstream table(argv[2]); int missing = 0; for(string l; getline(table, l); ) { if(l.empty() || l[0] == '#') continue; size_t t = l.find('\t'); string n = l.substr(0, t); bool want = opt["prefix"].empty(); stringstream ps(opt["prefix"]); for(string p; getline(ps, p, ','); ) want |= !n.compare(0, p.size(), p); if(!want) continue;
		auto it = files.find(n); if(it == files.end()) { ++missing; fprintf(stderr, "mkart: no files for %s\n", n.c_str()); continue; } Sprite s = it->second; float w = 0, h = 0; int loaded; istringstream(l.substr(t + 1)) >> w >> h >> s.n >> s.maskN >> loaded; s.w = int(w); s.h = int(h); if(s.n < 1) { fprintf(stderr, "mkart: %s has no frames in ES\n", n.c_str()); continue; } todo.push_back(s); files.erase(it); }
	for(const auto &[n, s] : files) fprintf(stderr, "mkart: %s is not in the sprite table\n", n.c_str());
	vector<Result> res(todo.size()); atomic<size_t> next{0}; vector<thread> pool; for(int i = 0; i < max(1, atoi(opt["threads"].c_str())); ++i) pool.emplace_back([&] { for(size_t k; (k = next++) < todo.size(); ) res[k] = convert(todo[k], opt["raw"], opt["sheet"]); }); for(thread &t : pool) t.join();
	FILE *pak = fopen((out / "ART.PAK").string().c_str(), "wb"); ofstream tsv(out / "art.tsv"); if(!pak || !tsv) die("cannot write the output"); tsv << "# name\twidth height frames sector bytes painted colours quality-dB worst  (made by tools/art/mkart.cpp from Endless Sky v0.11.4; licences: upstream/es-images/copyright)\n";
	map<uint32_t, string> hashes; size_t at = 0; int errors = 0; double worst = 99; string worstName; auto put = [&](const void *p, size_t n) { if(fwrite(p, 1, n, pak) != n) die("the disk is full"); at += n; };
	for(size_t k = 0; k < todo.size(); ++k) {
		const Result &r = res[k]; if(!r.ok) { ++errors; fprintf(stderr, "mkart: %s\n", r.error.c_str()); continue; }
		const int across = (r.w + 7) / 8, down = (r.h + 3) / 4; vector<uint8_t> t(size_t(across) * down * 32 * r.n, 0); for(int f = 0; f < r.n; ++f) for(int y = 0; y < r.h; ++y) for(int x = 0; x < r.w; ++x) t[(size_t(f) * across * down + size_t(y / 4) * across + x / 8) * 32 + (y & 3) * 8 + (x & 7)] = r.index[(size_t(f) * r.h + y) * r.w + x];
		auto entry = [&](const string &name, bool cover) { // one sprite in the file; returns its sector
			size_t sector = at / 512; vector<uint8_t> head(1536, 0); const uint32_t h[5] = {0x31545241, hashOf(name), uint32_t(r.w) | uint32_t(r.h) << 16, uint32_t(r.n), uint32_t(t.size())}; memcpy(head.data(), h, 20);
			if(!cover) { memcpy(&head[32], r.paint.data(), 32); memcpy(&head[512], r.palette.data(), 1024); } put(head.data(), 1536);
			if(cover) { vector<uint8_t> c(t.size()); for(size_t i = 0; i < c.size(); ++i) c[i] = r.palette[t[i]] >> 31 ? 255 : 0; put(c.data(), c.size()); } else put(t.data(), t.size());
			vector<uint8_t> fill((512 - at % 512) % 512); if(!fill.empty()) put(fill.data(), fill.size()); return sector;
		};
		if(!hashes.emplace(hashOf(todo[k].name), todo[k].name).second) die("two names with the same hash: " + todo[k].name);
		size_t sector = entry(todo[k].name, false); const string &nm = todo[k].name; if(!nm.compare(0, 5, "ship/") || !nm.compare(0, 9, "asteroid/")) { size_t c = entry("cover:" + nm, true); hashes.emplace(hashOf("cover:" + nm), nm); tsv << "cover:" << nm << "\t" << r.w << " " << r.h << " " << r.n << " " << c << " " << t.size() << " 0 0 0 0\n"; }
		char q[64]; snprintf(q, sizeof q, "%d %.1f %.0f", r.colours, r.psnr, r.worst); tsv << todo[k].name << "\t" << r.w << " " << r.h << " " << r.n << " " << sector << " " << t.size() << " " << r.painted << " " << q << "\n"; if(r.psnr < worst) worst = r.psnr, worstName = todo[k].name;
	}
	if(fclose(pak)) die("the disk is full"); printf("%zu sprites, %.2f MB, %d errors, %d without files; lowest quality %.1f dB (%s)\n", todo.size() - errors, at / 1e6, errors, missing, worst, worstName.c_str()); return errors || missing ? 1 : 0;
}
