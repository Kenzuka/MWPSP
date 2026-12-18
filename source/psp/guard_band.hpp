#pragma once

#include <algorithm>
#include <cmath>

namespace pspGuard
{
struct Point
{
	float x, y, z;
};

inline float dot(Point a, Point b)
{
	return a.x * b.x + a.y * b.y + a.z * b.z;
}

struct View
{
	Point right, up, forward;
	float nearZ, slopeX, slopeY, guard;

	// The GE clips Z but discards a whole triangle beyond the 0..4096 XY window.
	// Keep the replacement polygon within +/-1200 pixels of the viewport centre.
	void setup(float yaw, float pitch, float tanHalfFov, float nearPlane)
	{
		const float sy = std::sin(yaw), cy = std::cos(yaw);
		const float sp = std::sin(pitch), cp = std::cos(pitch);
		right = { cy, -sy, 0 };
		up = { -sy * sp, -cy * sp, cp };
		forward = { sy * cp, cy * cp, sp };
		nearZ = nearPlane;
		slopeY = tanHalfFov;
		slopeX = tanHalfFov * (480.0f / 272.0f);
		guard = tanHalfFov * (1200.0f / 136.0f);
	}

	Point project(Point p) const
	{
		return { dot(p, right), dot(p, up), dot(p, forward) };
	}

	// Horizontal footprint of the eye and all four far-plane corners. Use
	// the same 5% overscan as world culling, plus room for plane tolerance.
	void footprint(float farPlane, float lo[2], float hi[2]) const
	{
		auto bounds = [&](int axis, float f, float r, float u) {
			const float spread = 1.05f * (std::fabs(r) * slopeX + std::fabs(u) * slopeY);
			lo[axis] = std::min(0.0f, farPlane * (f - spread)) - 16.0f;
			hi[axis] = std::max(0.0f, farPlane * (f + spread)) + 16.0f;
		};
		bounds(0, forward.x, right.x, up.x);
		bounds(1, forward.y, right.y, up.y);
	}

	// Project an axis-aligned box onto the three camera axes. The small
	// expansion covers GE rounding at the screen edges.
	enum Class { Outside, Inside, Check };
	Class classify(Point center, Point half) const
	{
		auto extent = [half](Point axis) {
			return std::fabs(axis.x) * half.x + std::fabs(axis.y) * half.y + std::fabs(axis.z) * half.z + 2.0f;
		};
		const Point p = project(center);
		const float dz = extent(forward), dx = extent(right), dy = extent(up);
		const float farZ = p.z + dz;
		if (farZ < nearZ || std::fabs(p.x) > farZ * slopeX + dx || std::fabs(p.y) > farZ * slopeY + dy)
			return Outside;
		const float side = std::max(std::fabs(p.x) + dx, std::fabs(p.y) + dy);
		return side <= (p.z - dz) * guard ? Inside : Check;
	}

	unsigned int outcode(Point p) const
	{
		const float w = slopeX * p.z + 1.0f, h = slopeY * p.z + 1.0f;
		return (p.x < -w ? 1 : 0) | (p.x > w ? 2 : 0) | (p.y < -h ? 4 : 0)
			| (p.y > h ? 8 : 0) | (p.z < nearZ ? 16 : 0)
			| (std::max(std::fabs(p.x), std::fabs(p.y)) > guard * p.z ? 32 : 0);
	}

	// Common screen outcode means the original triangle cannot cover a pixel.
	// Leave such triangles in their indexed run to avoid splitting it needlessly.
	static bool needsClip(unsigned int a, unsigned int b, unsigned int c)
	{
		return ((a | b | c) & 32) && !(a & b & c & 31);
	}

	float distance(Point p, int plane) const
	{
		switch (plane)
		{
			case 0: return p.z - nearZ;
			case 1: return guard * p.z + p.x;
			case 2: return guard * p.z - p.x;
			case 3: return guard * p.z + p.y;
			default: return guard * p.z - p.y;
		}
	}
};

// Retain model coordinates for the GE. Projected coordinates serve only to find
// intersections. UVs, position and RGBA interpolate before perspective division.
struct Vertex
{
	Point eye, model;
	float u, v, rgba[4];
};

inline Vertex intersect(const Vertex& inside, const Vertex& outside, float di, float dOutside)
{
	// Always start from the inside endpoint, even for an oppositely wound shared edge.
	const float t = di / (di - dOutside);
	auto lerp = [t](float a, float b) { return a + (b - a) * t; };
	auto mix = [lerp](Point a, Point b) {
		return Point{ lerp(a.x, b.x), lerp(a.y, b.y), lerp(a.z, b.z) };
	};
	Vertex v;
	v.eye = mix(inside.eye, outside.eye);
	v.model = mix(inside.model, outside.model);
	v.u = lerp(inside.u, outside.u);
	v.v = lerp(inside.v, outside.v);
	for (int k = 0; k < 4; ++k)
		v.rgba[k] = lerp(inside.rgba[k], outside.rgba[k]);
	return v;
}

// A convex polygon gains at most one vertex per plane.
constexpr int kMaxVertices = 3 + 5;
inline int clip(const View& view, const Vertex triangle[3], Vertex output[kMaxVertices])
{
	Vertex temp[kMaxVertices];
	const Vertex* src = triangle;
	int count = 3;
	for (int plane = 0; plane < 5; ++plane)
	{
		// Once the first pass has removed any duplicate input corners, a
		// wholly inside polygon needs neither a copy nor another cleanup.
		float distances[kMaxVertices];
		int outside = 0;
		for (int i = 0; i < count; ++i)
		{
			distances[i] = view.distance(src[i].eye, plane);
			outside += distances[i] < 0;
		}
		if (outside == count)
			return 0;
		if (!outside && plane != 0)
			continue;
		Vertex* dst = src == output ? temp : output;
		int n = 0;
		const Vertex* prev = &src[count - 1];
		float dp = distances[count - 1];
		for (int i = 0; i < count; ++i)
		{
			const Vertex& cur = src[i];
			const float dc = distances[i];
			if (dp > 0 && dc < 0)
				dst[n++] = intersect(*prev, cur, dp, dc);
			else if (dp < 0 && dc > 0)
				dst[n++] = intersect(cur, *prev, dc, dp);
			if (dc >= 0)
				dst[n++] = cur;
			prev = &cur;
			dp = dc;
		}
		// Corner intersections generated by two planes can repeat the same point;
		// drop consecutive (and wrap-around) duplicates so the clipped fan keeps
		// no zero-area triangles and shared edges generate identical corner sets.
		if (n > 1)
		{
			auto same = [](const Vertex& a, const Vertex& b) {
				return std::fabs(a.eye.x - b.eye.x) < 1e-4f && std::fabs(a.eye.y - b.eye.y) < 1e-4f
					&& std::fabs(a.eye.z - b.eye.z) < 1e-4f;
			};
			int unique = 1;
			for (int i = 1; i < n; ++i)
				if (!same(dst[unique - 1], dst[i]))
				{
					if (unique != i)
						dst[unique] = dst[i];
					++unique;
				}
			if (unique > 1 && same(dst[0], dst[unique - 1]))
				--unique;
			n = unique;
		}
		if (n < 3)
			return 0;
		src = dst;
		count = n;
	}
	if (src != output)
		std::copy_n(src, count, output);
	return count;
}
}
