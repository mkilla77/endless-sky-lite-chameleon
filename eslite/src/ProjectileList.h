// ES-lite: the container of the projectiles in flight.
#pragma once

#ifdef ES_ESLITE
// A list: removing a projectile does not move all the later ones, and adding the new ones
// does not copy them. The order is the same as in ES's vector.
#include <list>
class Projectile;
typedef std::list<Projectile> ProjectileList;
#else
#include <vector>
class Projectile;
typedef std::vector<Projectile> ProjectileList;
#endif
