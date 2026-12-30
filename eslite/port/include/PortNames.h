// ES-lite: a small table from names to values, for the few dozen names of the HUD, which are
// looked up in every frame. It keeps the names in the order they were added and compares a
// 32-bit code first, so a lookup needs one string comparison instead of about five.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

template<class T>
class PortNames {
public:
	T &operator[](const std::string &name)
	{
		if(const T *value = Find(name.data(), name.size()))
			return const_cast<T &>(*value);
		if(items.empty())
			items.reserve(16);
		items.emplace_back(Code(name.data(), name.size()), name);
		return items.back().value;
	}
	// The value of a name, or null.
	const T *Find(const std::string &name) const { return Find(name.data(), name.size()); }
	const T *Find(const char *name, size_t size) const
	{
		const uint32_t code = Code(name, size);
		for(const Item &item : items)
			if(item.code == code && item.name.size() == size && !memcmp(item.name.data(), name, size))
				return &item.value;
		return nullptr;
	}

private:
	struct Item {
		Item(uint32_t code, const std::string &name) : code(code), name(name) {}
		uint32_t code;
		T value = T();
		std::string name;
	};
	// The length and up to eight characters from the start and the end.
	static uint32_t Code(const char *name, size_t size)
	{
		const unsigned char *s = reinterpret_cast<const unsigned char *>(name);
		if(size < 4)
			return size | (size ? s[0] << 8 | s[size - 1] << 16 : 0);
		const unsigned char *e = s + size - 4;
		uint32_t a = s[0] | s[1] << 8 | s[2] << 16 | static_cast<uint32_t>(s[3]) << 24;
		uint32_t b = e[0] | e[1] << 8 | e[2] << 16 | static_cast<uint32_t>(e[3]) << 24;
		return a * 31u ^ b ^ static_cast<uint32_t>(size) << 11;
	}
	std::vector<Item> items;
};
