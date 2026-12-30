// Only for sim/exact.sh. ES keeps maps and sets sorted by the addresses of effects, outfits,
// governments, systems and planets, and walks them to pick explosions, to drop a wreck's outfits,
// to list the enemies and to choose between equally good jumps. The result depends on the memory layout, so any change of the program (or another
// compiler) can change it. Both test builds sort by the names these objects are stored under.
#pragma once
#ifdef __cplusplus
#include <functional>
#include <string>
#include <utility>
class Effect;
class Government;
class Outfit;
class Planet;
class System;
namespace PortOrder {
	// These objects live in nodes of a Set<Type>, a std::map<std::string, Type>: the name is
	// right before the object (8-byte alignment, 24-byte string).
	inline const std::string &Name(const void *object)
	{
		static_assert(sizeof(std::string) % 8 == 0);
		return reinterpret_cast<const std::string *>(object)[-1];
	}
	inline bool Less(const void *a, const void *b)
	{
		if(a == b || !a || !b)
			return !a && b;
		return Name(a) < Name(b);
	}
}
template<> struct std::less<const Effect *> {
	bool operator()(const Effect *a, const Effect *b) const { return PortOrder::Less(a, b); }
};
template<> struct std::less<const Government *> {
	bool operator()(const Government *a, const Government *b) const { return PortOrder::Less(a, b); }
};
template<> struct std::less<const Outfit *> {
	bool operator()(const Outfit *a, const Outfit *b) const { return PortOrder::Less(a, b); }
};
template<> struct std::less<const Planet *> {
	bool operator()(const Planet *a, const Planet *b) const { return PortOrder::Less(a, b); }
};
template<> struct std::less<const System *> {
	bool operator()(const System *a, const System *b) const { return PortOrder::Less(a, b); }
};
#endif
