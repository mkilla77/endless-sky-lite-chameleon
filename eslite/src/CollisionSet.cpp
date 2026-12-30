/* CollisionSet.cpp
Copyright (c) 2016 by Michael Zahniser

Endless Sky is free software: you can redistribute it and/or modify it under the
terms of the GNU General Public License as published by the Free Software
Foundation, either version 3 of the License, or (at your option) any later version.

Endless Sky is distributed in the hope that it will be useful, but WITHOUT ANY
WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A
PARTICULAR PURPOSE. See the GNU General Public License for more details.

You should have received a copy of the GNU General Public License along with
this program. If not, see <https://www.gnu.org/licenses/>.
*/

#include "CollisionSet.h"

#include "Body.h"
#include "Collision.h"
#include "Government.h"
#include "Logger.h"
#include "image/Mask.h"
#include "Point.h"
#include "Projectile.h"
#include "Ship.h"
#ifdef ES_ESLITE
#include "PortCheck.h"
#endif

#include <algorithm>
#include <cstdlib>
#include <numeric>
#include <set>
#include <string>

using namespace std;

namespace {
	// Maximum allowed projectile velocity.
	constexpr int MAX_VELOCITY = 450000;
	// Velocity used for any projectiles with v > MAX_VELOCITY
	constexpr int USED_MAX_VELOCITY = MAX_VELOCITY - 1;
	// Warn the user only once about too-large projectile velocities.
	bool warned = false;

	thread_local vector<bool> seen;
}


// Initialize a collision set. The cell size and cell count should both be
// powers of two; otherwise, they are rounded down to a power of two.
CollisionSet::CollisionSet(unsigned cellSize, unsigned cellCount, CollisionType collisionType)
	: collisionType(collisionType)
{
	// Right shift amount to convert from (x, y) location to grid (x, y).
	SHIFT = 0u;
	while(cellSize >>= 1u)
		++SHIFT;
	CELL_SIZE = (1u << SHIFT);
	CELL_MASK = CELL_SIZE - 1u;

	// Number of grid rows and columns.
	CELLS = 1u;
	while(cellCount >>= 1u)
		CELLS <<= 1;
	WRAP_MASK = CELLS - 1u;

	// Just in case Clear() isn't called before objects are added:
	Clear(0);
}



// Clear all objects in the set.
void CollisionSet::Clear(int step)
{
	this->step = step;

	added.clear();
	sorted.clear();
	all.clear();
#ifdef ES_ESLITE
	if(portCells.size() != CELLS * CELLS)
		portCells.assign(CELLS * CELLS, PortCell());
	if(++portStamp == 0)
	{
		for(PortCell &cell : portCells)
			cell.stamp = 0;
		portStamp = 1;
	}
	portTouched.clear();
	portBoxes.clear();
	portQuery = 0;
#else
	counts.clear();
	// The counts vector starts with two sentinel slots that will be used in the
	// course of performing the radix sort.
	counts.resize(CELLS * CELLS + 2u, 0u);
#endif
}



// Add an object to the set.
void CollisionSet::Add(Body &body)
#ifdef ES_ESLITE
{
	// ES-lite: the radius once (a square root), not four times.
	PortAdd(body, body.Position(), body.Radius());
}



void CollisionSet::PortAdd(Body &body, const Point &position, double radius)
#endif
{
	// Calculate the range of (x, y) grid coordinates this object covers.
#ifdef ES_ESLITE
	int minX = static_cast<int>(position.X() - radius) >> SHIFT;
	int minY = static_cast<int>(position.Y() - radius) >> SHIFT;
	int maxX = static_cast<int>(position.X() + radius) >> SHIFT;
	int maxY = static_cast<int>(position.Y() + radius) >> SHIFT;
#else
	int minX = static_cast<int>(body.Position().X() - body.Radius()) >> SHIFT;
	int minY = static_cast<int>(body.Position().Y() - body.Radius()) >> SHIFT;
	int maxX = static_cast<int>(body.Position().X() + body.Radius()) >> SHIFT;
	int maxY = static_cast<int>(body.Position().Y() + body.Radius()) >> SHIFT;
#endif

	// Add a pointer to this object in every grid cell it occupies.
	for(int y = minY; y <= maxY; ++y)
	{
		auto gy = y & WRAP_MASK;
		for(int x = minX; x <= maxX; ++x)
		{
			auto gx = x & WRAP_MASK;
			added.emplace_back(&body, all.size(), x, y);
#ifdef ES_ESLITE
			const unsigned index = gy * CELLS + gx;
			PortCell &cell = portCells[index];
			if(cell.stamp != portStamp)
			{
				cell.stamp = portStamp;
				cell.end = 0;
				portTouched.push_back(index);
			}
			++cell.end;
#else
			++counts[gy * CELLS + gx + 2];
#endif
		}
	}

	// Also save a pointer to this object irrespective of its grid location.
	all.emplace_back(&body);
#ifdef ES_ESLITE
	portBoxes.emplace_back();
#endif
}



// Finish adding objects (and organize them into the final lookup table).
void CollisionSet::Finish()
{
#ifdef ES_ESLITE
	// Give each cell in use its range, then fill the ranges in the order of added.
	uint32_t offset = 0;
	for(uint32_t index : portTouched)
	{
		PortCell &cell = portCells[index];
		cell.start = offset;
		offset += cell.end;
		cell.end = cell.start;
	}
	sorted.resize(added.size());
	for(const Entry &entry : added)
	{
		PortCell &cell = portCells[(entry.y & WRAP_MASK) * CELLS + (entry.x & WRAP_MASK)];
		sorted[cell.end++] = entry;
	}
	return;
#endif
	// Perform a partial sum to convert the counts of items in each bin into the
	// index of the output element where that bin begins.
	partial_sum(counts.begin(), counts.end(), counts.begin());

	// Allocate space for a sorted copy of the vector.
	sorted.resize(added.size());

	// Now, perform a radix sort.
	for(const Entry &entry : added)
	{
		auto gx = entry.x & WRAP_MASK;
		auto gy = entry.y & WRAP_MASK;
		auto index = gy * CELLS + gx + 1;

		sorted[counts[index]++] = entry;
	}
	// Now, counts[index] is where a certain bin begins.
}



// Get all possible collisions for the given projectile. Collisions are not necessarily
// sorted by distance.
void CollisionSet::Line(const Projectile &projectile, vector<Collision> &result) const
{
	// What objects the projectile hits depends on its government.
	const Government *pGov = projectile.GetGovernment();

	// Convert the projectile to a line represented by its start and end points.
	Point from = projectile.Position();
	Point to = from + projectile.Velocity();
	Line(from, to, result, pGov, projectile.Target());
}



// Get all possible collisions along a line. Collisions are not necessarily sorted by
// distance.
#ifdef ES_ESLITE
// ES-lite: the same collisions in the same order as ES's own search, which follows as
// PortOldLine and is what --check compares with.
void CollisionSet::Line(const Point &from, const Point &to, vector<Collision> &lineResult,
		const Government *pGov, const Body *target) const
{
	if(all.empty())
		return;
	// Many lines are short and meet only empty cells: look at the cells they can touch first.
	const int x = static_cast<int>(from.X()) >> SHIFT;
	const int y = static_cast<int>(from.Y()) >> SHIFT;
	const int endX = static_cast<int>(to.X()) >> SHIFT;
	const int endY = static_cast<int>(to.Y()) >> SHIFT;
	const PortCell *cells = portCells.data();
	auto used = [&](int gx, int gy) -> bool
	{
		return cells[(gy & WRAP_MASK) * CELLS + (gx & WRAP_MASK)].stamp == portStamp;
	};
	bool empty = false;
	if(x == endX && y == endY)
		empty = !used(x, y);
	else if(abs(endX - x) <= 1 && abs(endY - y) <= 1)
		empty = !used(x, y) && !used(endX, endY) && !used(x, endY) && !used(endX, y);
	if(!empty || PortCheck::enabled)
		PortFullLine(from, to, lineResult, pGov, target, empty);
}



[[gnu::noinline]] void CollisionSet::PortFullLine(const Point &from, const Point &to, vector<Collision> &lineResult,
		const Government *pGov, const Body *target, bool empty) const
{
	const size_t before = lineResult.size();
	if(!empty)
		PortFindLine(from, to, lineResult, pGov, target);
	if(PortCheck::enabled)
	{
		vector<Collision> old;
		PortOldLine(from, to, old, pGov, target);
		bool same = (lineResult.size() - before == old.size());
		for(size_t i = 0; same && i < old.size(); ++i)
			same = lineResult[before + i].HitBody() == old[i].HitBody()
				&& lineResult[before + i].IntersectionRange() == old[i].IntersectionRange();
		if(!same)
			PortCheck::Fail("line collisions");
		++PortCheck::lines;
	}
}



struct CollisionSet::PortLine {
	const Point &from;
	const Point velocity;
	const Government *gov;
	const Body *target;
	// The line's box in whole pixels, one pixel larger on every side.
	int x0, y0, x1, y1;
};



void CollisionSet::PortPrepare(PortBox &box, const Body &body) const
{
	const Mask &mask = body.GetMask(step);
	box.mask = &mask;
	// Casting to int can move an edge by less than one pixel.
	const double radius = mask.Radius() + 2.;
	box.x0 = static_cast<int>(body.Position().X() - radius);
	box.y0 = static_cast<int>(body.Position().Y() - radius);
	box.x1 = static_cast<int>(body.Position().X() + radius);
	box.y1 = static_cast<int>(body.Position().Y() + radius);
}



inline void CollisionSet::PortTestCell(int gx, int gy, const PortLine &line, vector<Collision> &result) const
{
	const PortCell &cell = portCells[(gy & WRAP_MASK) * CELLS + (gx & WRAP_MASK)];
	if(cell.stamp != portStamp)
		return;
	const Entry *it = sorted.data() + cell.start;
	const Entry *end = sorted.data() + cell.end;
	for( ; it != end; ++it)
	{
		// Skip objects that were put in this same grid cell only because
		// of the cell coordinates wrapping around.
		if(it->x != gx || it->y != gy)
			continue;
		PortBox &box = portBoxes[it->seenIndex];
		if(box.seen == portQuery)
			continue;
		box.seen = portQuery;
		if(box.mask && (line.x1 < box.x0 || line.x0 > box.x1 || line.y1 < box.y0 || line.y0 > box.y1))
			continue;

		// Check if this projectile can hit this object. If either the
		// projectile or the object has no government, it will always hit.
		const Body *body = it->body;
		const Government *iGov = body->GetGovernment();
		if(body != line.target && iGov && line.gov && !iGov->IsEnemy(line.gov))
			continue;
		if(!box.mask)
		{
			PortPrepare(box, *body);
			if(line.x1 < box.x0 || line.x0 > box.x1 || line.y1 < box.y0 || line.y0 > box.y1)
				continue;
		}

		Point offset = line.from - body->Position();
		const double range = box.mask->Collide(offset, line.velocity, body->Facing());
		if(range < 1.)
			result.emplace_back(it->body, collisionType, range);
	}
}



// Visit the grid cells from (x, y) to (endX, endY): ES's algorithm (see PortOldLine). T must
// hold CELL_SIZE * width * height of the line; the products of two of them take 64 bits.
template<class T>
void CollisionSet::PortWalk(int x, int y, int endX, int endY, const PortLine &line, vector<Collision> &result) const
{
	int gx = x >> SHIFT;
	int gy = y >> SHIFT;
	const int endGX = endX >> SHIFT;
	const int endGY = endY >> SHIFT;
	const int stepX = (x <= endX ? 1 : -1);
	const int stepY = (y <= endY ? 1 : -1);
	const T mx = abs(endX - x);
	const T my = abs(endY - y);
	const T scale = max<T>(mx, 1) * max<T>(my, 1);
	const T fullScale = CELL_SIZE * scale;
	T rx = scale * (x & CELL_MASK);
	T ry = scale * (y & CELL_MASK);
	if(stepX > 0)
		rx = fullScale - rx;
	if(stepY > 0)
		ry = fullScale - ry;

	while(true)
	{
		PortTestCell(gx, gy, line, result);
		if(gx == endGX && gy == endGY)
			break;
		const uint64_t a = static_cast<uint64_t>(rx) * my;
		const uint64_t b = static_cast<uint64_t>(ry) * mx;
		if(a == b)
		{
			rx = fullScale;
			ry = fullScale;
			if(gx == endGX && gy + stepY == endGY)
				break;
			if(gy == endGY && gx + stepX == endGX)
				break;
			gx += stepX;
			gy += stepY;
		}
		else if(static_cast<int64_t>(a - b) < 0)
		{
			ry -= my * (rx / mx);
			rx = fullScale;
			gx += stepX;
		}
		else
		{
			rx -= mx * (ry / my);
			ry = fullScale;
			gy += stepY;
		}
	}
}



void CollisionSet::PortFindLine(const Point &from, const Point &to, vector<Collision> &result,
		const Government *pGov, const Body *target) const
{
	const int x = from.X();
	const int y = from.Y();
	const int endX = to.X();
	const int endY = to.Y();
	++portQuery;
	const PortLine line{from, to - from, pGov, target,
		min(x, endX) - 1, min(y, endY) - 1, max(x, endX) + 1, max(y, endY) + 1};

	if((x >> SHIFT) == (endX >> SHIFT) && (y >> SHIFT) == (endY >> SHIFT))
		PortTestCell(x >> SHIFT, y >> SHIFT, line, result);
	else if(SHIFT <= 8 && abs(endX - x) < 4096 && abs(endY - y) < 4096)
		PortWalk<uint32_t>(x, y, endX, endY, line, result);
	else if(line.velocity.Length() > MAX_VELOCITY)
		PortOldLine(from, to, result, pGov, target);
	else
		PortWalk<uint64_t>(x, y, endX, endY, line, result);
}



void CollisionSet::PortOldLine(const Point &from, const Point &to, vector<Collision> &lineResult,
		const Government *pGov, const Body *target) const
#else
void CollisionSet::Line(const Point &from, const Point &to, vector<Collision> &lineResult,
		const Government *pGov, const Body *target) const
#endif
{
	const int x = from.X();
	const int y = from.Y();
	const int endX = to.X();
	const int endY = to.Y();

	// Figure out which grid cell the line starts and ends in.
	int gx = x >> SHIFT;
	int gy = y >> SHIFT;
	const int endGX = endX >> SHIFT;
	const int endGY = endY >> SHIFT;

	// Special case, very common: the projectile is contained in one grid cell.
	// In this case, all the complicated code below can be skipped.
	if(gx == endGX && gy == endGY)
	{
		// Examine all objects in the current grid cell.
		const auto index = (gy & WRAP_MASK) * CELLS + (gx & WRAP_MASK);
#ifdef ES_ESLITE
		vector<Entry>::const_iterator it, end;
		PortRange(index, it, end);
#else
		vector<Entry>::const_iterator it = sorted.begin() + counts[index];
		vector<Entry>::const_iterator end = sorted.begin() + counts[index + 1];
#endif
		for( ; it != end; ++it)
		{
			// Skip objects that were put in this same grid cell only because
			// of the cell coordinates wrapping around.
			if(it->x != gx || it->y != gy)
				continue;

			// Check if this projectile can hit this object. If either the
			// projectile or the object has no government, it will always hit.
			const Government *iGov = it->body->GetGovernment();
			if(it->body != target && iGov && pGov && !iGov->IsEnemy(pGov))
				continue;

			const Mask &mask = it->body->GetMask(step);
			Point offset = from - it->body->Position();
			const double range = mask.Collide(offset, to - from, it->body->Facing());

			if(range < 1.)
				lineResult.emplace_back(it->body, collisionType, range);
		}

		return;
	}

	const Point pVelocity = (to - from);
	if(pVelocity.Length() > MAX_VELOCITY)
	{
		// Cap projectile velocity to prevent integer overflows.
		if(!warned)
		{
			Logger::Log("A projectile exceeded the maximum allowed velocity (" + to_string(MAX_VELOCITY) + ").",
				Logger::Level::WARNING);
			warned = true;
		}
		Point newEnd = from + pVelocity.Unit() * USED_MAX_VELOCITY;

#ifdef ES_ESLITE
		PortOldLine(from, newEnd, lineResult, pGov, target);
#else
		Line(from, newEnd, lineResult, pGov, target);
#endif
		return;
	}

	// When stepping from one grid cell to the next, we'll go in this direction.
	const int stepX = (x <= endX ? 1 : -1);
	const int stepY = (y <= endY ? 1 : -1);
	// Calculate the slope of the line, shifted so it is positive in both axes.
	const uint64_t mx = abs(endX - x);
	const uint64_t my = abs(endY - y);
	// Behave as if each grid cell has this width and height. This guarantees
	// that we only need to work with integer coordinates.
	const uint64_t scale = max<uint64_t>(mx, 1) * max<uint64_t>(my, 1);
	const uint64_t fullScale = CELL_SIZE * scale;

	// Get the "remainder" distance that we must travel in x and y in order to
	// reach the next grid cell. These ensure we only check grid cells which the
	// line will pass through.
	uint64_t rx = scale * (x & CELL_MASK);
	uint64_t ry = scale * (y & CELL_MASK);
	if(stepX > 0)
		rx = fullScale - rx;
	if(stepY > 0)
		ry = fullScale - ry;

	seen.clear();
	seen.resize(all.size());

	while(true)
	{
		// Examine all objects in the current grid cell.
		auto i = (gy & WRAP_MASK) * CELLS + (gx & WRAP_MASK);
#ifdef ES_ESLITE
		vector<Entry>::const_iterator it, end;
		PortRange(i, it, end);
#else
		vector<Entry>::const_iterator it = sorted.begin() + counts[i];
		vector<Entry>::const_iterator end = sorted.begin() + counts[i + 1];
#endif
		for( ; it != end; ++it)
		{
			// Skip objects that were put in this same grid cell only because
			// of the cell coordinates wrapping around.
			if(it->x != gx || it->y != gy)
				continue;

			if(seen[it->seenIndex])
				continue;
			seen[it->seenIndex] = true;

			// Check if this projectile can hit this object. If either the
			// projectile or the object has no government, it will always hit.
			const Government *iGov = it->body->GetGovernment();
			if(it->body != target && iGov && pGov && !iGov->IsEnemy(pGov))
				continue;

			const Mask &mask = it->body->GetMask(step);
			Point offset = from - it->body->Position();
			const double range = mask.Collide(offset, to - from, it->body->Facing());

			if(range < 1.)
				lineResult.emplace_back(it->body, collisionType, range);
		}

		// Check if we've reached the final grid cell.
		if(gx == endGX && gy == endGY)
			break;
		// If not, move to the next one. Check whether rx / mx < ry / my.
		const int64_t diff = rx * my - ry * mx;
		if(!diff)
		{
			// The line is exactly intersecting a corner.
			rx = fullScale;
			ry = fullScale;
			// Make sure we don't step past the end grid.
			if(gx == endGX && gy + stepY == endGY)
				break;
			if(gy == endGY && gx + stepX == endGX)
				break;
			gx += stepX;
			gy += stepY;
		}
		else if(diff < 0)
		{
			// Because of the scale used, the rx coordinate is always divisible
			// by mx, so this will always come out even. The mx will always be
			// nonzero because otherwise, the comparison would have been false.
			ry -= my * (rx / mx);
			rx = fullScale;
			gx += stepX;
		}
		else
		{
			// Calculate how much x distance remains until the edge of the cell
			// after moving forward to the edge in the y direction.
			rx -= mx * (ry / my);
			ry = fullScale;
			gy += stepY;
		}
	}
}



// Get all objects within the given range of the given point.
void CollisionSet::Circle(const Point &center, double radius, vector<Body *> &result) const
{
	Ring(center, 0., radius, result);
}



// Get all objects touching a ring with a given inner and outer range
// centered at the given point.
#ifdef ES_ESLITE
void CollisionSet::Ring(const Point &center, double inner, double outer, vector<Body *> &circleResult) const
{
	if(all.empty())
		return;
	const size_t before = circleResult.size();
	PortFindRing(center, inner, outer, circleResult);
	if(PortCheck::enabled)
	{
		vector<Body *> old;
		PortOldRing(center, inner, outer, old);
		if(!equal(circleResult.begin() + before, circleResult.end(), old.begin(), old.end()))
			PortCheck::Fail("ring collisions");
		++PortCheck::rings;
	}
}



void CollisionSet::PortFindRing(const Point &center, double inner, double outer, vector<Body *> &circleResult) const
{
	const int left = static_cast<int>(center.X() - outer);
	const int top = static_cast<int>(center.Y() - outer);
	const int right = static_cast<int>(center.X() + outer);
	const int bottom = static_cast<int>(center.Y() + outer);
	++portQuery;
	for(int y = top >> SHIFT; y <= bottom >> SHIFT; ++y)
		for(int x = left >> SHIFT; x <= right >> SHIFT; ++x)
		{
			const PortCell &cell = portCells[(y & WRAP_MASK) * CELLS + (x & WRAP_MASK)];
			if(cell.stamp != portStamp)
				continue;
			const Entry *it = sorted.data() + cell.start;
			const Entry *end = sorted.data() + cell.end;
			for( ; it != end; ++it)
			{
				if(it->x != x || it->y != y)
					continue;
				PortBox &box = portBoxes[it->seenIndex];
				if(box.seen == portQuery)
					continue;
				box.seen = portQuery;
				if(!box.mask)
					PortPrepare(box, *it->body);
				if(right + 1 < box.x0 || left - 1 > box.x1 || bottom + 1 < box.y0 || top - 1 > box.y1)
					continue;
				Point offset = center - it->body->Position();
				const double length = offset.Length();
				if((length <= outer && length >= inner)
					|| box.mask->WithinRing(offset, it->body->Facing(), inner, outer))
					circleResult.push_back(it->body);
			}
		}
}



void CollisionSet::PortOldRing(const Point &center, double inner, double outer, vector<Body *> &circleResult) const
#else
void CollisionSet::Ring(const Point &center, double inner, double outer, vector<Body *> &circleResult) const
#endif
{
	// Calculate the range of (x, y) grid coordinates this ring covers.
	const int minX = static_cast<int>(center.X() - outer) >> SHIFT;
	const int minY = static_cast<int>(center.Y() - outer) >> SHIFT;
	const int maxX = static_cast<int>(center.X() + outer) >> SHIFT;
	const int maxY = static_cast<int>(center.Y() + outer) >> SHIFT;

	seen.clear();
	seen.resize(all.size());

	for(int y = minY; y <= maxY; ++y)
	{
		const auto gy = y & WRAP_MASK;
		for(int x = minX; x <= maxX; ++x)
		{
			const auto gx = x & WRAP_MASK;
			const auto index = gy * CELLS + gx;
#ifdef ES_ESLITE
			vector<Entry>::const_iterator it, end;
			PortRange(index, it, end);
#else
			vector<Entry>::const_iterator it = sorted.begin() + counts[index];
			vector<Entry>::const_iterator end = sorted.begin() + counts[index + 1];
#endif

			for( ; it != end; ++it)
			{
				// Skip objects that were put in this same grid cell only because
				// of the cell coordinates wrapping around.
				if(it->x != x || it->y != y)
					continue;

				if(seen[it->seenIndex])
					continue;
				seen[it->seenIndex] = true;

				const Mask &mask = it->body->GetMask(step);
				Point offset = center - it->body->Position();
				const double length = offset.Length();
				if((length <= outer && length >= inner)
					|| mask.WithinRing(offset, it->body->Facing(), inner, outer))
					circleResult.push_back(it->body);
			}
		}
	}
}



const vector<Body *> &CollisionSet::All() const
{
	return all;
}
