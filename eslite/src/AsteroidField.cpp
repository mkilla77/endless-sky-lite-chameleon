/* AsteroidField.cpp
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

#include "AsteroidField.h"

#include "Collision.h"
#include "CollisionType.h"
#include "shader/DrawList.h"
#include "image/Mask.h"
#include "Minable.h"
#include "Projectile.h"
#include "Random.h"
#include "Screen.h"
#include "image/SpriteSet.h"
#ifdef ES_ESLITE
#include "PortCheck.h"
#endif

#include <algorithm>
#include <cmath>
#include <cstdlib>

using namespace std;

namespace {
	constexpr double WRAP = 4096.;
	constexpr unsigned CELL_SIZE = 256u;
	constexpr unsigned CELL_COUNT = WRAP / CELL_SIZE;

#ifdef ES_ESLITE
	// ES-lite: floor() through an int, for values far inside the range of int.
	inline double PortFloor(double value)
	{
		const double whole = static_cast<double>(static_cast<int>(value));
		return whole > value ? whole - 1. : whole;
	}

	// ES-lite: fmod(value, WRAP). WRAP is a power of two, so nothing here is rounded.
	inline double PortMod(double value)
	{
		if(fabs(value) < WRAP)
			return value;
		if(fabs(value) >= 1024. * WRAP)
			return fmod(value, WRAP);
		return value - static_cast<double>(static_cast<int>(value * (1. / WRAP))) * WRAP;
	}

	constexpr int SHIFT = 8;
	static_assert(CELL_SIZE == 1u << SHIFT && CELL_COUNT == 16);

	// --check: the same collisions from "first" on? The bodies are in lists that begin at aBase and at bBase.
	void PortCompare(const vector<Collision> &a, size_t first, const void *aBase, const vector<Collision> &b, const void *bBase, const char *what)
	{
		const auto offset = [](const Body *body, const void *base) { return reinterpret_cast<uintptr_t>(body) - reinterpret_cast<uintptr_t>(base); };
		bool same = (a.size() - first == b.size());
		for(size_t i = 0; same && i < b.size(); ++i)
			same = offset(a[first + i].HitBody(), aBase) == offset(b[i].HitBody(), bBase)
				&& a[first + i].IntersectionRange() == b[i].IntersectionRange();
		if(!same)
			PortCheck::Fail(what);
		++PortCheck::lines;
	}
#endif
}



#ifdef ES_ESLITE
struct AsteroidField::PortOld {
	vector<Asteroid> asteroids;
	CollisionSet plain{CELL_SIZE, CELL_COUNT, CollisionType::ASTEROID};
	CollisionSet minable{CELL_SIZE, CELL_COUNT, CollisionType::MINABLE};
	bool plainFiled = true;
	bool minableFiled = true;
};



AsteroidField::~AsteroidField() = default;
#endif



// Constructor, to set up the collision set parameters.
AsteroidField::AsteroidField()
	: asteroidCollisions(CELL_SIZE, CELL_COUNT, CollisionType::ASTEROID),
	minableCollisions(CELL_SIZE, CELL_COUNT, CollisionType::MINABLE)
{
}



// Clear the list of asteroids.
void AsteroidField::Clear()
{
#ifdef ES_ESLITE
	PortClearPlain();
	PortClearMinables();
#else
	asteroids.clear();
	minables.clear();
#endif
}



#ifdef ES_ESLITE
void AsteroidField::PortClearPlain()
{
	asteroids.clear();
	portMoving.clear();
	portBehind = 0;
	portStepPending = false;
	portAsteroidsFiled = false;
	portOld.reset();
}



void AsteroidField::PortClearMinables()
{
	minables.clear();
	portReach = 0.;
	portMinablePending = false;
	portMinablesFiled = portMinablesAll = false;
}
#endif



// Add a new asteroid to the list, using the sprite with the given name.
void AsteroidField::Add(const string &name, int count, double energy)
{
	const Sprite *sprite = SpriteSet::Get("asteroid/" + name + "/spin");
#ifdef ES_ESLITE
	PortAdvance(portBehind);
	if(PortCheck::enabled && !portOld)
		portOld = make_unique<PortOld>();
#endif
	for(int i = 0; i < count; ++i)
	{
		asteroids.emplace_back(sprite, energy);
#ifdef ES_ESLITE
		Asteroid &it = asteroids.back();
		it.portTurned = portSteps;
		portMoving.push_back({it.Position(), it.Velocity(), it.PortRadius()});
		portStepPending |= it.PortFirstStepPending();
		if(portOld)
			portOld->asteroids.push_back(it);
#endif
	}
}



void AsteroidField::Add(const Minable *minable, int count, double energy, const WeightedList<double> &belts)
{
	// Double check that the given asteroid is defined.
	if(!minable || !minable->GetMask().IsLoaded())
		return;

#ifdef ES_ESLITE
	if(PortCheck::enabled && !portOld)
		portOld = make_unique<PortOld>();
#endif
	// Place copies of the given minable asteroid throughout the system.
	for(int i = 0; i < count; ++i)
	{
		minables.emplace_back(new Minable(*minable));
		minables.back()->Place(energy, belts.Get());
#ifdef ES_ESLITE
		const Minable &it = *minables.back();
		portReach = max(portReach, .5 * (it.Width() + it.Height()) + 1.);
		portMinablePending |= it.PortFirstStepPending();
#endif
	}
}



// Move all the asteroids forward one step.
void AsteroidField::Step(vector<Visual> &visuals, list<shared_ptr<Flotsam>> &flotsam, int step)
{
#ifdef ES_ESLITE
	portStep = step;
	portAsteroidsFiled = false;
	portMinablesFiled = portMinablesAll = false;
	++portSteps;
	++portBehind;
	if(portOld)
	{
		portOld->plainFiled = portOld->minableFiled = false;
		for(Asteroid &asteroid : portOld->asteroids)
		{
			asteroid.portBefore = asteroid.Position();
			asteroid.Step();
		}
	}
#else
	asteroidCollisions.Clear(step);
	for(Asteroid &asteroid : asteroids)
	{
		asteroidCollisions.Add(asteroid);
		asteroid.Step();
	}
	asteroidCollisions.Finish();
#endif

	// Step through the minables. Since they are destructible, we may need to
	// remove them from the list.
#ifndef ES_ESLITE
	minableCollisions.Clear(step);
#endif
	auto it = minables.begin();
	while(it != minables.end())
	{
		if((*it)->Move(visuals, flotsam))
		{
#ifndef ES_ESLITE
			minableCollisions.Add(**it);
#endif
			++it;
		}
		else
			it = minables.erase(it);
	}
#ifndef ES_ESLITE
	minableCollisions.Finish();
#endif
}



#ifdef ES_ESLITE
// Asteroid::Step() for all of them, so many times.
void AsteroidField::PortAdvance(uint32_t steps) const
{
	if(!steps)
		return;
	portBehind -= steps;
	for(PortMoving &it : portMoving)
	{
		double x = it.position.X();
		double y = it.position.Y();
		const double vx = it.velocity.X();
		const double vy = it.velocity.Y();
		for(uint32_t i = steps; i; --i)
		{
			x += vx;
			if(x < 0.)
				x += WRAP;
			else if(x >= WRAP)
				x -= WRAP;
			y += vy;
			if(y < 0.)
				y += WRAP;
			else if(y >= WRAP)
				y -= WRAP;
		}
		it.position.Set(x, y);
	}
}



void AsteroidField::PortPut(size_t index) const
{
	Asteroid &asteroid = const_cast<Asteroid &>(asteroids[index]);
	asteroid.PortPut(portMoving[index].position, portSteps - portBehind);
	if(portOld && (asteroid.Position() != portOld->asteroids[index].Position()
			|| asteroid.Facing() != portOld->asteroids[index].Facing()
			|| asteroid.Velocity() != portOld->asteroids[index].Velocity()))
		PortCheck::Fail("an asteroid's place");
}



void AsteroidField::PortExpect(const ProjectileList &projectiles)
{
	if(projectiles.empty() || (asteroids.empty() && minables.empty()))
		return;
	fill(begin(portCells), end(portCells), 0u);
	for(const Projectile &projectile : projectiles)
	{
		// Two pixels more: bringing the shot into the square of the asteroids can round its place, and int cuts off.
		const Point from = projectile.Position();
		const Point to = from + projectile.Velocity();
		const int minX = static_cast<int>(min(from.X(), to.X()) - 2.) >> SHIFT;
		const int maxX = static_cast<int>(max(from.X(), to.X()) + 2.) >> SHIFT;
		const int minY = static_cast<int>(min(from.Y(), to.Y()) - 2.) >> SHIFT;
		const int maxY = static_cast<int>(max(from.Y(), to.Y()) + 2.) >> SHIFT;
		uint32_t row = 0;
		for(int x = minX; x <= maxX && x < minX + 16; ++x)
			row |= 1u << (x & 15);
		for(int y = minY; y <= maxY && y < minY + 16; ++y)
			portCells[y & 15] |= row;
	}
}



// Whether CollisionSet::PortAdd() would file this in a cell that a shot can touch.
inline bool AsteroidField::PortExpected(const Point &position, double radius) const
{
	const int minX = static_cast<int>(position.X() - radius) >> SHIFT;
	const int maxX = static_cast<int>(position.X() + radius) >> SHIFT;
	const int maxY = static_cast<int>(position.Y() + radius) >> SHIFT;
	uint32_t rows = 0;
	for(int y = static_cast<int>(position.Y() - radius) >> SHIFT; y <= maxY; ++y)
		rows |= portCells[y & 15];
	if(rows)
		for(int x = minX; x <= maxX; ++x)
			if(rows >> (x & 15) & 1)
				return true;
	return false;
}



void AsteroidField::PortFileAsteroids() const
{
	portAsteroidsFiled = true;
	asteroidCollisions.Clear(portStep);
	// ES files an asteroid where it was before this step, but tests it where it is now.
	if(portBehind)
		PortAdvance(portBehind - 1);
	const size_t count = portMoving.size();
	portFound.clear();
	for(size_t i = 0; i < count; ++i)
		if(PortExpected(portMoving[i].position, portMoving[i].radius))
		{
			portFound.push_back(i);
			asteroidCollisions.PortAdd(const_cast<Asteroid &>(asteroids[i]), portMoving[i].position, portMoving[i].radius);
		}
	PortAdvance(portBehind);
	for(uint32_t i : portFound)
		PortPut(i);
	asteroidCollisions.Finish();
}



// "all": also those that no shot can touch in this step, for explosions.
void AsteroidField::PortFileMinables(bool all) const
{
	portMinablesFiled = true;
	portMinablesAll = all;
	minableCollisions.Clear(portStep);
	for(const shared_ptr<Minable> &minable : minables)
	{
		const double radius = minable->Radius();
		if(all || PortExpected(minable->Position(), radius))
			minableCollisions.PortAdd(*minable, minable->Position(), radius);
	}
	minableCollisions.Finish();
}
#endif



// Draw the asteroids, centered on the given location.
void AsteroidField::Draw(DrawList &draw, const Point &center, double zoom) const
{
#ifdef ES_ESLITE
	// ES-lite: on a step that is not drawn, drawing an asteroid only sets its animation
	// step, which a later call redoes the same way (see Drawable::PortFirstStepPending()).
	if(!draw.PortSkipping() || portStepPending)
	{
		// The same as Asteroid::Draw(), but only those on the screen are touched.
		PortAdvance(portBehind);
		const size_t count = portMoving.size();
		double radius = -1.;
		Point topLeft;
		Point bottomRight;
		for(size_t i = 0; i < count; ++i)
		{
			const PortMoving &it = portMoving[i];
			if(it.radius != radius)
			{
				radius = it.radius;
				const Point size = Point(1., 1.) * radius;
				topLeft = center + (Screen::TopLeft() - size) / zoom;
				bottomRight = center + (Screen::BottomRight() + size) / zoom;
			}
			double startX = PortMod(it.position.X() - topLeft.X());
			double startY = PortMod(it.position.Y() - topLeft.Y());
			if(portOld)
			{
				PortPut(i);
				if(startX != fmod(it.position.X() - topLeft.X(), WRAP) || startY != fmod(it.position.Y() - topLeft.Y(), WRAP)
						|| asteroids[i].PortRadius() != radius)
					PortCheck::Fail("an asteroid on the screen");
			}
			startX += topLeft.X() + WRAP * (startX < 0.);
			if(!(startX < bottomRight.X()))
				continue;
			startY += topLeft.Y() + WRAP * (startY < 0.);
			if(!(startY < bottomRight.Y()))
				continue;
			PortPut(i);
			for(double y = startY; y < bottomRight.Y(); y += WRAP)
				for(double x = startX; x < bottomRight.X(); x += WRAP)
					draw.Add(asteroids[i], Point(x, y));
		}
	}
	if(!draw.PortSkipping() || portMinablePending)
		for(const shared_ptr<Minable> &minable : minables)
			if(!draw.PortFar(*minable, portReach))
				draw.Add(*minable);
#else
	for(const Asteroid &asteroid : asteroids)
		asteroid.Draw(draw, center, zoom);
	for(const shared_ptr<Minable> &minable : minables)
		draw.Add(*minable);
#endif
}



// Check if the given projectile collides with any asteroids. This excludes minables.
void AsteroidField::CollideAsteroids(const Projectile &projectile, vector<Collision> &result) const
{
#ifdef ES_ESLITE
	if(asteroids.empty())
		return;
	if(!portAsteroidsFiled)
		PortFileAsteroids();
#endif
	// Check for collisions with ordinary asteroids, which are tiled.
	// Rather than tiling the collision set, tile the projectile.
	Point from = projectile.Position();
	Point to = from + projectile.Velocity();

	// Map the projectile to a position within the wrap square.
	Point minimum = Point(min(from.X(), to.X()), min(from.Y(), to.Y()));
	Point maximum = from + to - minimum;
#ifdef ES_ESLITE
	Point grid = WRAP * Point(PortFloor(maximum.X() / WRAP), PortFloor(maximum.Y() / WRAP));
#else
	Point grid = WRAP * Point(floor(maximum.X() / WRAP), floor(maximum.Y() / WRAP));
#endif
	from -= grid;
	to -= grid;
	// The projectile's bounding rectangle now overlaps the wrap square. If it
	// extends outside that square, it does so only on the low end (assuming no
	// projectile has a length longer than the wrap distance). If it does extend
	// outside the square, it must be "tiled" once in that direction.
	int tileX = 1 + (minimum.X() < grid.X());
	int tileY = 1 + (minimum.Y() < grid.Y());
#ifdef ES_ESLITE
	const size_t before = result.size();
#endif
	for(int y = 0; y < tileY; ++y)
		for(int x = 0; x < tileX; ++x)
		{
			Point offset = Point(x, y) * WRAP;
			asteroidCollisions.Line(from + offset, to + offset, result);
		}
#ifdef ES_ESLITE
	// Not if a new asteroid still draws a random number: the second one would draw another.
	if(portOld && !portStepPending)
	{
		if(!portOld->plainFiled)
		{
			portOld->plainFiled = true;
			portOld->plain.Clear(portStep);
			for(Asteroid &asteroid : portOld->asteroids)
				portOld->plain.PortAdd(asteroid, asteroid.portBefore, asteroid.Radius());
			portOld->plain.Finish();
		}
		vector<Collision> old;
		for(int y = 0; y < tileY; ++y)
			for(int x = 0; x < tileX; ++x)
				portOld->plain.Line(from + Point(x, y) * WRAP, to + Point(x, y) * WRAP, old);
		PortCompare(result, before, asteroids.data(), old, portOld->asteroids.data(), "a shot at the asteroids");
	}
#endif
}



// Check if the given projectile collides with any minables.
void AsteroidField::CollideMinables(const Projectile &projectile, vector<Collision> &result) const
{
#ifdef ES_ESLITE
	if(minables.empty())
		return;
	if(!portMinablesFiled)
		PortFileMinables(false);
	const size_t before = result.size();
#endif
	minableCollisions.Line(projectile, result);
#ifdef ES_ESLITE
	if(portOld && !portMinablePending)
	{
		if(!portOld->minableFiled)
		{
			portOld->minableFiled = true;
			portOld->minable.Clear(portStep);
			for(const shared_ptr<Minable> &minable : minables)
				portOld->minable.Add(*minable);
			portOld->minable.Finish();
		}
		vector<Collision> old;
		portOld->minable.Line(projectile, old);
		PortCompare(result, before, nullptr, old, nullptr, "a shot at the minables");
	}
#endif
}



// Get a list of minables affected by an explosion with blast radius.
void AsteroidField::MinablesCollisionsCircle(const Point &center, double radius, vector<Body *> &result) const
{
#ifdef ES_ESLITE
	if(!portMinablesAll)
		PortFileMinables(true);
#endif
	minableCollisions.Circle(center, radius, result);
}



// Get the list of minable asteroids.
const list<shared_ptr<Minable>> &AsteroidField::Minables() const
{
	return minables;
}



// Construct an asteroid with the given sprite and "energy level."
AsteroidField::Asteroid::Asteroid(const Sprite *sprite, double energy)
{
	// Energy level determines how fast the asteroid rotates.
	SetSprite(sprite);
	SetFrameRate(Random::Real() * 4. * energy + 5.);

	// Pick a random position within the wrapped square.
	position = Point(Random::Real() * WRAP, Random::Real() * WRAP);

	// In addition to the "spin" inherent in the animation, the asteroid should
	// spin in screen coordinates. This makes the animation more interesting
	// because every time it comes back to the same frame it is pointing in a
	// new direction, so the asteroids don't all appear to be spinning on
	// exactly the same axis.
	angle = Angle::Random();
	spin = Angle::Random(energy) - Angle::Random(energy);

	// The asteroid's velocity is also determined by the energy level.
	velocity = angle.Unit() * Random::Real() * energy;

	// Store how big an area the asteroid can cover, so we can figure out when
	// it is potentially on screen.
	size = Point(1., 1.) * Radius();
}



#ifdef ES_ESLITE
void AsteroidField::Asteroid::PortPut(const Point &place, uint32_t steps)
{
	position = place;
	angle.PortTurn(spin, steps - portTurned);
	portTurned = steps;
}



#endif
// Move the asteroid forward one time step.
void AsteroidField::Asteroid::Step()
{
	angle += spin;
	position += velocity;

	// Keep the position within the wrap square.
	if(position.X() < 0.)
		position = Point(position.X() + WRAP, position.Y());
	else if(position.X() >= WRAP)
		position = Point(position.X() - WRAP, position.Y());

	if(position.Y() < 0.)
		position = Point(position.X(), position.Y() + WRAP);
	else if(position.Y() >= WRAP)
		position = Point(position.X(), position.Y() - WRAP);
}



// Draw any instances of this asteroid that are on screen.
void AsteroidField::Asteroid::Draw(DrawList &draw, const Point &center, double zoom) const
{
	// Any object within this range must be drawn.
	Point topLeft = center + (Screen::TopLeft() - size) / zoom;
	Point bottomRight = center + (Screen::BottomRight() + size) / zoom;

	// Figure out the position of the first instance of this asteroid that is to
	// the right of and below the top left corner of the screen.
	double startX = fmod(position.X() - topLeft.X(), WRAP);
	startX += topLeft.X() + WRAP * (startX < 0.);
	double startY = fmod(position.Y() - topLeft.Y(), WRAP);
	startY += topLeft.Y() + WRAP * (startY < 0.);

	// Draw any instances of this asteroid that are on screen.
	for(double y = startY; y < bottomRight.Y(); y += WRAP)
		for(double x = startX; x < bottomRight.X(); x += WRAP)
			draw.Add(*this, Point(x, y));
}
