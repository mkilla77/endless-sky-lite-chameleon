// ES-lite float port (Stage 1b): pre-included in every file of the float build
// (make FLOAT=1, see tools/floatport.py).
//
// The data parser (DataNode::Value) stays in double, so expressions such as
// max(0., node.Value(1)) mix float and double, which std::max, min and clamp do
// not accept. These overloads take both and compute in float. pow(float, int)
// returns double in C++11; the overload keeps it in float.
#pragma once

#include <algorithm>
#include <cmath>

namespace std {
	inline float max(float a, double b) { return max(a, static_cast<float>(b)); }
	inline float max(double a, float b) { return max(static_cast<float>(a), b); }
	inline float min(float a, double b) { return min(a, static_cast<float>(b)); }
	inline float min(double a, float b) { return min(static_cast<float>(a), b); }
	inline float clamp(double v, float lo, float hi) { return clamp(static_cast<float>(v), lo, hi); }
	inline float clamp(float v, double lo, double hi)
	{
		return clamp(v, static_cast<float>(lo), static_cast<float>(hi));
	}
	inline float clamp(double v, double lo, float hi)
	{
		return clamp(static_cast<float>(v), static_cast<float>(lo), hi);
	}
	inline float clamp(double v, float lo, double hi)
	{
		return clamp(static_cast<float>(v), lo, static_cast<float>(hi));
	}
	inline float clamp(float v, float lo, double hi) { return clamp(v, lo, static_cast<float>(hi)); }
	inline float clamp(float v, double lo, float hi) { return clamp(v, static_cast<float>(lo), hi); }
	inline float pow(float base, int exponent) { return pow(base, static_cast<float>(exponent)); }
}
