// SPDX-License-Identifier: CC0-1.0
// ES-lite: see PortPack.h. The packed form: the 4 bytes 01 'P' 'K' '1', the length of the text (4 bytes, lowest first), then groups of
//   token   high 4 bits: number of literal bytes, low 4 bits: length of the copy - 4; 15 = more bytes follow, each 255 = go on
//   [more literal length] literals, distance of the copy (2 bytes, lowest first) [more copy length]
// The last group has only literals.
#include "PortPack.h"

#include <cstdint>
#include <cstring>
#include <vector>

using namespace std;

namespace {
	const char MARK[4] = {1, 'P', 'K', '1'};
	constexpr int BITS = 12;

	uint32_t Four(const char *p)
	{
		uint32_t v;
		memcpy(&v, p, 4);
		return v;
	}

	void More(string &out, size_t n)
	{
		for( ; n >= 255; n -= 255)
			out += static_cast<char>(255);
		out += static_cast<char>(n);
	}

	void Group(string &out, const char *literals, size_t count, size_t distance, size_t length)
	{
		const size_t copy = length ? length - 4 : 0;
		out += static_cast<char>((count < 15 ? count : 15) << 4 | (copy < 15 ? copy : 15));
		if(count >= 15)
			More(out, count - 15);
		out.append(literals, count);
		if(!length)
			return;
		out += static_cast<char>(distance);
		out += static_cast<char>(distance >> 8);
		if(copy >= 15)
			More(out, copy - 15);
	}
}



string PortPack::Pack(string_view text)
{
	string out;
	// Saved games come down to a third; the string is cut to its length at the end.
	out.reserve(text.size() / 2 + 64);
	out.append(MARK, 4);
	for(int i = 0; i < 32; i += 8)
		out += static_cast<char>(text.size() >> i);
	vector<uint32_t> last(size_t(1) << BITS, 0);
	const char *const p = text.data();
	const size_t size = text.size();
	size_t start = 0;
	for(size_t at = 0; at + 4 <= size; )
	{
		uint32_t &entry = last[(Four(p + at) * 2654435761u) >> (32 - BITS)];
		const size_t before = entry;
		entry = at + 1;
		if(!before || at + 1 - before > 65535 || Four(p + before - 1) != Four(p + at))
		{
			++at;
			continue;
		}
		const size_t distance = at + 1 - before;
		size_t length = 4;
		while(at + length < size && p[at + length] == p[at + length - distance])
			++length;
		Group(out, p + start, at - start, distance, length);
		at += length;
		start = at;
	}
	Group(out, p + start, size - start, 0, 0);
	return string(out.data(), out.size());
}



bool PortPack::IsPacked(string_view data)
{
	return data.size() > 8 && !memcmp(data.data(), MARK, 4);
}



string PortPack::Unpack(string_view data)
{
	if(!IsPacked(data))
		return string(data);
	const unsigned char *p = reinterpret_cast<const unsigned char *>(data.data()) + 4, *const end = p + data.size() - 4;
	const size_t size = p[0] | p[1] << 8 | p[2] << 16 | static_cast<size_t>(p[3]) << 24;
	p += 4;
	string out;
	// No text packs better than 1 : 255.
	if(size > data.size() * 255)
		return out;
	out.reserve(size);
	auto more = [&p, end](size_t n) {
		if(n == 15)
			while(p < end)
			{
				n += *p;
				if(*p++ != 255)
					break;
			}
		return n;
	};
	while(p < end)
	{
		const unsigned token = *p++;
		const size_t literals = more(token >> 4);
		if(literals > static_cast<size_t>(end - p) || out.size() + literals > size)
			return {};
		out.append(reinterpret_cast<const char *>(p), literals);
		p += literals;
		if(p == end)
			break;
		if(end - p < 2)
			return {};
		const size_t distance = p[0] | p[1] << 8;
		p += 2;
		const size_t length = more(token & 15) + 4;
		if(!distance || distance > out.size() || out.size() + length > size)
			return {};
		for(size_t i = 0; i < length; ++i)
			out += out[out.size() - distance];
	}
	if(out.size() != size)
		return {};
	return out;
}
