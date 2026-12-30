/* Dictionary.h
Copyright (c) 2017 by Michael Zahniser

Endless Sky is free software: you can redistribute it and/or modify it under the
terms of the GNU General Public License as published by the Free Software
Foundation, either version 3 of the License, or (at your option) any later version.

Endless Sky is distributed in the hope that it will be useful, but WITHOUT ANY
WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A
PARTICULAR PURPOSE. See the GNU General Public License for more details.

You should have received a copy of the GNU General Public License along with
this program. If not, see <https://www.gnu.org/licenses/>.
*/

#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>



// This class stores a mapping from character string keys to values, in a way
// that prioritizes fast lookup time at the expense of longer construction time
// compared to an STL map. That makes it suitable for ship attributes, which are
// changed much less frequently than they are queried.
template<class Type>
class Dictionary : private std::vector<std::pair<const char *, Type>> {
public:
	// Access a key for modifying it:
	Type &operator[](const char *key);
	Type &operator[](const std::string &key);
	// Get the value of a key, or 0 if it does not exist:
	Type Get(const char *key) const;
	Type Get(const std::string &key) const;
	// Erase the given element.
	void Erase(const char *key);
	void Clear();

	// Expose certain functions from the underlying vector:
	using std::vector<std::pair<const char *, Type>>::empty;
	using std::vector<std::pair<const char *, Type>>::begin;
	using std::vector<std::pair<const char *, Type>>::end;
	using typename std::vector<std::pair<const char *, Type>>::iterator;
	using typename std::vector<std::pair<const char *, Type>>::const_iterator;

#ifdef ES_ESLITE
	// ES-lite: Get(const char *) remembers, in a global table, the index it found for a
	// key pointer in this dictionary, tagged with the dictionary's version. Every change of
	// the key set, and every construction, copy or move, takes a new version that was
	// never used before, so a remembered index is only used while it is still right. Key
	// pointers given to Get(const char *) must name the same string for as long as they
	// are used: ES passes string literals (Get(const std::string &) is not cached).
	Dictionary() = default;
	Dictionary(const Dictionary &other)
		: std::vector<std::pair<const char *, Type>>(other), portVersion(NextVersion()) {}
	Dictionary(Dictionary &&other) noexcept
		: std::vector<std::pair<const char *, Type>>(std::move(other)), portVersion(NextVersion())
	{
		other.portVersion = NextVersion();
	}
	Dictionary &operator=(const Dictionary &other)
	{
		std::vector<std::pair<const char *, Type>>::operator=(other);
		portVersion = NextVersion();
		return *this;
	}
	Dictionary &operator=(Dictionary &&other) noexcept
	{
		std::vector<std::pair<const char *, Type>>::operator=(std::move(other));
		portVersion = NextVersion();
		other.portVersion = NextVersion();
		return *this;
	}

	// Changes whenever a key is added or removed; never 0.
	uint32_t PortVersion() const { return portVersion; }

private:
	static uint32_t NextVersion();
	uint32_t portVersion = NextVersion();
#endif
};
