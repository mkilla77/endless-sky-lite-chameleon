/* BatchDrawList.cpp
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

#include "BatchDrawList.h"

#include "../Angle.h"
#include "BatchShader.h"
#include "../Body.h"
#include "../Drawable.h"
#include "../Screen.h"
#include "../image/Sprite.h"

#include <cmath>

using namespace std;

#ifndef ES_ESLITE
namespace {
	void Push(vector<float> &v, const Point &pos, float s, float t, float frame, float alpha)
	{
		v.push_back(pos.X());
		v.push_back(pos.Y());
		v.push_back(s);
		v.push_back(t);
		v.push_back(frame);
		v.push_back(alpha);
	}
}
#endif



// Clear the list, also setting the global time step for animation.
void BatchDrawList::Clear(int step, double zoom)
{
#ifdef ES_ESLITE
	// Keep each sprite's vector, and its memory, from frame to frame; Draw skips empty ones.
	for(auto &it : data)
		it.second.clear();
	portSkip = false;
#else
	data.clear();
#endif
	this->step = step;
	this->zoom = zoom;
}



void BatchDrawList::SetCenter(const Point &center)
{
	this->center = center;
}



// Add an unswizzled object based on the Body class.
bool BatchDrawList::Add(const Body &body, float clip)
{
	// TODO: Rather than compensate using 1/2 the Visual | Projectile velocity, we should
	// extend the Sprite class to know its reference point. For most sprites, this will be
	// the horizontal and vertical middle of the sprite, but for "laser" projectiles, this
	// would be the middle of a sprite end. Adding such support will then help resolve issues
	// with drawing things such as very large effects that simulate projectiles. This offset
	// exists because we use the current position of a projectile, but have varied expectations
	// of what that position means. For a "laser" projectile, it is created at the ship hardpoint but
	// we want it to be drawn with its center halfway to the target. For longer-lived projectiles, we
	// expect the position to be the actual location of the projectile at that point in time.
#ifdef ES_ESLITE
	// ES-lite: a list that will not be drawn only has to advance the animation, and that
	// only matters until the first step (see Drawable::PortFirstStepPending).
	if(portSkip && (!body.PortFirstStepPending() || body.PortStill()))
		return true;
#endif
	Point position = (body.Position() + .5 * body.Velocity() - center) * zoom;
	return Add(body, position, body.Unit(), body.Alpha(center), clip);
}



bool BatchDrawList::Add(const Drawable &drawable, const Point &position, const Angle &facing, float clip)
{
	Point unit = facing.Unit() * (.5 * drawable.Zoom());
	return Add(drawable, position, unit, drawable.Alpha(), clip);
}



// TODO: Once we have sprite reference positions, this method will not be needed.
bool BatchDrawList::AddVisual(const Body &visual)
{
#ifdef ES_ESLITE
	if(portSkip && (!visual.PortFirstStepPending() || visual.PortStill()))
		return true;
#endif
	return Add(visual, (visual.Position() - center) * zoom, visual.Unit(), visual.Alpha(center), 1.f);
}



// Draw all the items in this list.
void BatchDrawList::Draw() const
{
	BatchShader::Bind();

#ifdef ES_ESLITE
	for(const pair<const Sprite *const, vector<PortQuad>> &it : data)
		if(!it.second.empty())
#else
	for(const pair<const Sprite *const, vector<float>> &it : data)
#endif
		BatchShader::Add(it.first, it.second);

	BatchShader::Unbind();
}



bool BatchDrawList::Cull(const Drawable &drawable, const Point &position, const Point &unit) const
{
	if(!drawable.HasSprite() || !drawable.Zoom())
		return true;

	// Cull sprites that are completely off screen, to reduce the number of draw
	// calls that we issue (which may be the bottleneck on some systems).
#ifdef ES_ESLITE
	const double width = drawable.Width();
	const double height = drawable.Height();
	Point size(
		fabs(unit.X() * height) + fabs(unit.Y() * width),
		fabs(unit.X() * width) + fabs(unit.Y() * height));
#else
	Point size(
		fabs(unit.X() * drawable.Height()) + fabs(unit.Y() * drawable.Width()),
		fabs(unit.X() * drawable.Width()) + fabs(unit.Y() * drawable.Height()));
#endif
	Point topLeft = position - size * zoom;
	Point bottomRight = position + size * zoom;
	if(bottomRight.X() < Screen::Left() || bottomRight.Y() < Screen::Top())
		return true;
	if(topLeft.X() > Screen::Right() || topLeft.Y() > Screen::Bottom())
		return true;

	return false;
}



bool BatchDrawList::Add(const Drawable &drawable, Point position, Point unit, double alpha, float clip)
{
	if(Cull(drawable, position, unit))
		return false;
#ifdef ES_ESLITE
	// A list that will not be drawn only advances the animation, as below.
	if(portSkip)
	{
		drawable.GetFrame(step);
		return true;
	}
#endif

	// Get the data vector for this particular sprite.
#ifdef ES_ESLITE
	vector<PortQuad> &v = data[drawable.GetSprite()];
#else
	vector<float> &v = data[drawable.GetSprite()];
#endif
	// The sprite frame is the same for every vertex.
	float frame = drawable.GetFrame(step);

	// Get unit vectors in the direction of the object's width and height.
	unit *= zoom;
	Point uw = Point(-unit.Y(), unit.X()) * drawable.Width();
	Point uh = unit * drawable.Height();

	// Get the "bottom" corner, the one that won't be clipped.
	Point topLeft = position - (uw + uh);
	// Scale the vectors and apply clipping to the "height" of the sprite.
	uw *= 2.;
	uh *= 2.f * clip;

	// Calculate the other three corners.
	Point topRight = topLeft + uw;
	Point bottomLeft = topLeft + uh;
#ifdef ES_ESLITE
	v.push_back(PortQuad{static_cast<float>(topLeft.X()), static_cast<float>(topLeft.Y()),
		static_cast<float>(topRight.X()), static_cast<float>(topRight.Y()),
		static_cast<float>(bottomLeft.X()), static_cast<float>(bottomLeft.Y()),
		1.f - clip, frame, static_cast<float>(alpha)});
#else
	Point bottomRight = bottomLeft + uw;

	// Push two copies of the first and last vertices to mark the break between
	// the sprites.
	Push(v, topLeft, 0.f, 1.f, frame, alpha);
	Push(v, topLeft, 0.f, 1.f, frame, alpha);
	Push(v, topRight, 1.f, 1.f, frame, alpha);
	Push(v, bottomLeft, 0.f, 1.f - clip, frame, alpha);
	Push(v, bottomRight, 1.f, 1.f - clip, frame, alpha);
	Push(v, bottomRight, 1.f, 1.f - clip, frame, alpha);
#endif

	return true;
}
