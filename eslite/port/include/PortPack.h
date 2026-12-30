// SPDX-License-Identifier: CC0-1.0
// ES-lite: saved games are kept in memory (there is no disk on the core), several for each pilot, each 60 to 150 KB of text. PortPack makes them
// about three times smaller without any loss: a byte-wise Lempel-Ziv packing with a window of 64 KB.
#pragma once

#include <string>
#include <string_view>

namespace PortPack {
	// Texts shorter than this are kept as they are.
	constexpr size_t SHORTEST = 2048;
	std::string Pack(std::string_view text);
	// True for something that Pack made.
	bool IsPacked(std::string_view data);
	// The text again; data that is not packed comes back as it is. Damaged data gives an empty text.
	std::string Unpack(std::string_view data);
}
