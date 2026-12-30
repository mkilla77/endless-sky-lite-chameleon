// ES-lite port, Stage 3d: Endless Sky's own images, converted by tools/art/mkart.cpp.
#pragma once

#include <cstdint>
#include <string>

namespace BlitRef {
	struct Texture;
}

namespace PortArt {
	// The folder with art.tsv and ART.PAK (--art DIR). Empty: made-up shapes for everything.
	extern std::string folder;

	struct Entry {
		uint32_t hash = 0;      // of the name; mkart.cpp makes sure that no two names have the same
		uint32_t sector = 0;    // place in ART.PAK in units of 512 bytes
		uint16_t w = 0, h = 0, frames = 0;
		// The size of the pixels behind the head (512 bytes) and the palette (1024): tiles of 8 x 4.
		uint32_t Bytes() const { return ((w + 7u) / 8) * ((h + 3u) / 4) * 32 * frames; }
	};
	constexpr uint32_t PIXELS = 1536, PALETTE = 512, PAINT = 32, MAGIC = 0x31545241;
	// A sprite's entry, or null if it has no real image. "cover:NAME" is the form of a sprite (for outlines).
	const Entry *Find(const std::string &name);
	const Entry *First();
	size_t Count();
	// Read palette and pixels into a texture for the reference blitter (rows instead of tiles).
	bool Load(const Entry &entry, BlitRef::Texture &texture);
}
