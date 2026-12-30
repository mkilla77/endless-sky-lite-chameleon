/* Information.cpp
Copyright (c) 2014 by Michael Zahniser

Endless Sky is free software: you can redistribute it and/or modify it under the
terms of the GNU General Public License as published by the Free Software
Foundation, either version 3 of the License, or (at your option) any later version.

Endless Sky is distributed in the hope that it will be useful, but WITHOUT ANY
WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A
PARTICULAR PURPOSE. See the GNU General Public License for more details.

You should have received a copy of the GNU General Public License along with
this program. If not, see <https://www.gnu.org/licenses/>.
*/

#include "Information.h"

#include "image/Sprite.h"

using namespace std;



void Information::SetRegion(const Rectangle &rect)
{
	region = rect;
	hasCustomRegion = true;
}



const Rectangle &Information::GetCustomRegion() const
{
	return region;
}



bool Information::HasCustomRegion() const
{
	return hasCustomRegion;
}



void Information::SetSprite(const string &name, const Sprite *sprite, const Point &unit,
	float frame, const Swizzle *swizzle)
{
	sprites[name] = sprite;
	spriteUnits[name] = unit;
	spriteFrames[name] = frame;
	spriteSwizzles[name] = swizzle;
}



const Sprite *Information::GetSprite(const string &name) const
{
	static const Sprite empty;

#ifdef ES_ESLITE
	auto it = sprites.Find(name);
	return it ? *it : &empty;
#else
	auto it = sprites.find(name);
	return (it == sprites.end()) ? &empty : it->second;
#endif
}



const Point &Information::GetSpriteUnit(const string &name) const
{
	static const Point up(0., -1.);

#ifdef ES_ESLITE
	auto it = spriteUnits.Find(name);
	return it ? *it : up;
#else
	auto it = spriteUnits.find(name);
	return (it == spriteUnits.end()) ? up : it->second;
#endif
}



float Information::GetSpriteFrame(const string &name) const
{
#ifdef ES_ESLITE
	auto it = spriteFrames.Find(name);
	return it ? *it : 0.f;
#else
	auto it = spriteFrames.find(name);
	return (it == spriteFrames.end()) ? 0.f : it->second;
#endif
}



const Swizzle *Information::GetSwizzle(const string &name) const
{
#ifdef ES_ESLITE
	auto it = spriteSwizzles.Find(name);
	return it ? *it : 0;
#else
	auto it = spriteSwizzles.find(name);
	return it == spriteSwizzles.end() ? 0 : it->second;
#endif
}



void Information::SetString(const string &name, const string &value)
{
	strings[name] = value;
}



const string &Information::GetString(const string &name) const
{
	static const string empty;

#ifdef ES_ESLITE
	auto it = strings.Find(name);
	return it ? *it : empty;
#else
	auto it = strings.find(name);
	return (it == strings.end()) ? empty : it->second;
#endif
}



void Information::SetBar(const string &name, double value, double segments)
{
	bars[name] = value;
	barSegments[name] = segments;
}



double Information::BarValue(const string &name) const
{
#ifdef ES_ESLITE
	auto it = bars.Find(name);
	return it ? *it : 0.;
#else
	auto it = bars.find(name);

	return (it == bars.end()) ? 0. : it->second;
#endif
}



double Information::BarSegments(const string &name) const
{
#ifdef ES_ESLITE
	auto it = barSegments.Find(name);
	return it ? *it : 1.;
#else
	auto it = barSegments.find(name);

	return (it == barSegments.end()) ? 1. : it->second;
#endif
}



void Information::SetCondition(const string &condition)
{
#ifdef ES_ESLITE
	conditions[condition] = 1;
#else
	conditions.insert(condition);
#endif
}



bool Information::HasCondition(const string &condition) const
{
	if(condition.empty())
		return true;

#ifdef ES_ESLITE
	// As below, without the copy: "!!x" is x again, and "!" alone is never true.
	const char *name = condition.data();
	size_t size = condition.size();
	bool wanted = true;
	while(size && *name == '!')
	{
		++name;
		--size;
		wanted = !wanted;
	}
	return (!size || conditions.Find(name, size)) == wanted;
#else
	if(condition.front() == '!')
		return !HasCondition(condition.substr(1));

	return conditions.contains(condition);
#endif
}



void Information::SetOutlineColor(const Color &color)
{
	outlineColor = color;
}



const Color &Information::GetOutlineColor() const
{
	return outlineColor;
}
