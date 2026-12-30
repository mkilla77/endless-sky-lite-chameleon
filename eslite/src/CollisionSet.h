/* CollisionSet.h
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

#pragma once

#include "Collision.h"
#include "CollisionType.h"

#include <cstdint>
#include <vector>

class Body;
class Government;
class Mask;
class Point;
class Projectile;



// A CollisionSet allows efficient collision detection by splitting space up
// into a grid and keeping track of which objects are in each grid cell. A check
// for collisions can then only examine objects in certain cells.
class CollisionSet {
public:
	// Initialize a collision set. The cell size and cell count should both be
	// powers of two; otherwise, they are rounded down to a power of two.
	CollisionSet(unsigned cellSize, unsigned cellCount, CollisionType collisionType);

	// Clear all objects in the set. Specify which engine step we are on, so we
	// know what animation frame each object is on.
	void Clear(int step);
	// Add an object to the set.
	void Add(Body &body);
#ifdef ES_ESLITE
	// The same for an object whose place and radius are given.
	void PortAdd(Body &body, const Point &position, double radius);
#endif
	// Finish adding objects (and organize them into the final lookup table).
	void Finish();

	// Get all possible collisions for the given projectile. Collisions are not necessarily
	// sorted by distance.
	void Line(const Projectile &projectile, std::vector<Collision> &result) const;

	// Get all possible collisions along a line. Collisions are not necessarily sorted by
	// distance.
	void Line(const Point &from, const Point &to, std::vector<Collision> &result,
		const Government *pGov = nullptr, const Body *target = nullptr) const;

	// Get all objects within the given range of the given point.
	void Circle(const Point &center, double radius, std::vector<Body *> &result) const;
	// Get all objects touching a ring with a given inner and outer range
	// centered at the given point.
	void Ring(const Point &center, double inner, double outer, std::vector<Body *> &result) const;

	// Get all objects within this collision set.
	const std::vector<Body *> &All() const;


private:
	class Entry {
	public:
		Entry() = default;
		Entry(Body *body, unsigned seenIndex, int x, int y) : body(body), seenIndex(seenIndex), x(x), y(y) {}

		Body *body;
		unsigned seenIndex;
		int x;
		int y;
	};


private:
	// The type of collisions this CollisionSet is responsible for.
	CollisionType collisionType;

	// The size of individual cells of the grid.
	unsigned CELL_SIZE;
	unsigned SHIFT;
	unsigned CELL_MASK;

	// The number of grid cells.
	unsigned CELLS;
	unsigned WRAP_MASK;

	// The current game engine step.
	int step;

	// Vectors to store the objects in the collision set.
	std::vector<Body *> all;
	std::vector<Entry> added;
	std::vector<Entry> sorted;
	// After Finish(), counts[index] is where a certain bin begins.
	std::vector<unsigned> counts;
#ifdef ES_ESLITE
	// ES-lite: instead of clearing and prefix-summing every cell of the grid each step,
	// a cell holds the stamp of the step that last filled it and its range in sorted.
	// Only the cells in use are visited. Within a cell, the entries keep the order in
	// which they were added, and queries visit cells in the same order, so they return
	// the same bodies in the same order.
	struct PortCell {
		uint32_t stamp = 0;
		uint32_t start = 0;
		uint32_t end = 0;
	};
	std::vector<PortCell> portCells;
	std::vector<uint32_t> portTouched;

	// ES-lite: one record per object, in the order of all. The first query in a step that
	// reaches an object asks for its mask (which also sets the object's animation step, as
	// in ES) and stores a box of whole pixels around it, at least one pixel larger than the
	// mask on every side. A line or ring outside the box cannot touch the mask, so later
	// queries only compare integers. The masks and positions do not change between queries.
	struct PortBox {
		int x0, y0, x1, y1;
		const Mask *mask = nullptr;
		// The last query that looked at this object.
		uint32_t seen = 0;
	};
	mutable std::vector<PortBox> portBoxes;
	mutable uint32_t portQuery = 0;
	void PortPrepare(PortBox &box, const Body &body) const;
	// Test the objects of one grid cell against the line.
	struct PortLine;
	void PortTestCell(int gx, int gy, const PortLine &line, std::vector<Collision> &result) const;
	template<class T>
	void PortWalk(int x, int y, int endX, int endY, const PortLine &line, std::vector<Collision> &result) const;
	void PortFullLine(const Point &from, const Point &to, std::vector<Collision> &result,
		const Government *pGov, const Body *target, bool empty) const;
	void PortFindLine(const Point &from, const Point &to, std::vector<Collision> &result,
		const Government *pGov, const Body *target) const;
	void PortFindRing(const Point &center, double inner, double outer, std::vector<Body *> &result) const;
	void PortOldLine(const Point &from, const Point &to, std::vector<Collision> &result,
		const Government *pGov, const Body *target) const;
	void PortOldRing(const Point &center, double inner, double outer, std::vector<Body *> &result) const;
	uint32_t portStamp = 0;
	void PortRange(unsigned index, std::vector<Entry>::const_iterator &it,
		std::vector<Entry>::const_iterator &end) const
	{
		const PortCell &cell = portCells[index];
		if(cell.stamp != portStamp)
			it = end = sorted.begin();
		else
		{
			it = sorted.begin() + cell.start;
			end = sorted.begin() + cell.end;
		}
	}
#endif
};
