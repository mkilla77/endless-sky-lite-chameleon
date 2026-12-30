/* Dictionary.cpp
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

#include "Dictionary.h"

#include "StringInterner.h"

#include <cstdint>
#ifdef ES_CHECK_GET
#include <cstdio>
#endif
#include <cstring>

using namespace std;

#ifdef ES_ESLITE
namespace {
	// See Dictionary.h.
	uint32_t portDictionaryVersion = 0;
	struct PortGetEntry {
		const void *dictionary = nullptr;
		const char *key = nullptr;
		uint32_t version = 0;
		int32_t index = -1;
	};
	constexpr size_t PORT_GET_ENTRIES = 1024;
	PortGetEntry portGetCache[PORT_GET_ENTRIES];
}



template<class Type>
uint32_t Dictionary<Type>::NextVersion()
{
	return ++portDictionaryVersion;
}
#endif

namespace {
	// Perform a binary search on a sorted vector. Return the key's location (or
	// proper insertion spot) in the first element of the pair, and "true" in
	// the second element if the key is already in the vector.
	template<class Type>
	pair<size_t, bool> Search(const char *key, const vector<pair<const char *, Type>> &v)
	{
		// At each step of the search, we know the key is in [low, high).
		size_t low = 0;
		size_t high = v.size();

		while(low != high)
		{
			size_t mid = (low + high) / 2;
			int cmp = strcmp(key, v[mid].first);
			if(!cmp)
				return make_pair(mid, true);

			if(cmp < 0)
				high = mid;
			else
				low = mid + 1;
		}
		return make_pair(low, false);
	}
}



template<class Type>
Type &Dictionary<Type>::operator[](const char *key)
{
	pair<size_t, bool> pos = Search(key, *this);
	if(pos.second)
		return this->data()[pos.first].second;

#ifdef ES_ESLITE
	portVersion = NextVersion();
#endif
	return this->insert(begin() + pos.first, make_pair(StringInterner::Intern(key), 0.))->second;
}



template<class Type>
Type &Dictionary<Type>::operator[](const string &key)
{
	return (*this)[key.c_str()];
}



template<class Type>
Type Dictionary<Type>::Get(const char *key) const
{
#ifdef ES_ESLITE
	uintptr_t h = reinterpret_cast<uintptr_t>(this) * 0x9E3779B1u ^ reinterpret_cast<uintptr_t>(key) * 0x85EBCA77u;
	PortGetEntry &entry = portGetCache[(h ^ h >> 15) % PORT_GET_ENTRIES];
	if(entry.dictionary == this && entry.key == key && entry.version == portVersion)
#ifdef ES_CHECK_GET
	{
		// Test build: every remembered answer against a real search.
		pair<size_t, bool> right = Search(key, *this);
		if(entry.index != (right.second ? static_cast<int32_t>(right.first) : -1))
			fprintf(stderr, "ERROR wrong remembered attribute: %s\n", key);
		return (right.second ? this->data()[right.first].second : Type());
	}
#else
		return (entry.index >= 0 ? this->data()[entry.index].second : Type());
#endif
	pair<size_t, bool> pos = Search(key, *this);
	entry.dictionary = this;
	entry.key = key;
	entry.version = portVersion;
	entry.index = pos.second ? static_cast<int32_t>(pos.first) : -1;
#else
	pair<size_t, bool> pos = Search(key, *this);
#endif
	return (pos.second ? this->data()[pos.first].second : 0.);
}



template<class Type>
Type Dictionary<Type>::Get(const string &key) const
{
#ifdef ES_ESLITE
	// Not cached: the key's buffer may be a temporary.
	pair<size_t, bool> pos = Search(key.c_str(), *this);
	return (pos.second ? this->data()[pos.first].second : Type());
#else
	return Get(key.c_str());
#endif
}



template<class Type>
void Dictionary<Type>::Erase(const char *key)
{
	auto [pos, exists] = Search(key, *this);
	if(exists)
	{
		this->erase(next(this->begin(), pos));
#ifdef ES_ESLITE
		portVersion = NextVersion();
#endif
	}
}



template<class Type>
void Dictionary<Type>::Clear()
{
	this->clear();
#ifdef ES_ESLITE
	portVersion = NextVersion();
#endif
}



template class Dictionary<int64_t>;
template class Dictionary<double>;
