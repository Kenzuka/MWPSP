#include "psp/guard_band.hpp"

#include <cassert>
#include <cstdio>

using namespace pspGuard;

static Vertex vertex(Point p)
{
	// Affine channels let the test check every generated corner without
	// computing its barycentric weights using the implementation under test.
	return { p, { p.x / 16, p.y / 8, p.z / 4 }, p.x / 32, 1 - p.y / 32,
		{ 100 + p.x / 32, 50 + p.y / 32, 25 + p.z / 32, 128 - p.z / 32 } };
}

static void checkPolygon(const View& view, const Vertex* polygon, int n)
{
	assert(n >= 3 && n <= kMaxVertices);
	for (int i = 0; i < n; ++i)
	{
		const Vertex& v = polygon[i];
		const Point p = v.eye;
		for (int plane = 0; plane < 5; ++plane)
			assert(view.distance(p, plane) >= -0.003f);
		assert(std::fabs(v.model.x * 16 - p.x) < 0.001f);
		assert(std::fabs(v.model.y * 8 - p.y) < 0.001f);
		assert(std::fabs(v.model.z * 4 - p.z) < 0.001f);
		assert(std::fabs(v.u - p.x / 32) < 0.001f);
		assert(std::fabs(v.v - (1 - p.y / 32)) < 0.001f);
		assert(std::fabs(v.rgba[0] - (100 + p.x / 32)) < 0.001f);
		assert(std::fabs(v.rgba[3] - (128 - p.z / 32)) < 0.001f);
	}
}

// A CCW polygon containing all four screen corners cannot leave a hole in the
// middle. Test edge half-spaces after projection, including the original winding.
static void coversScreen(const View& view, const Vertex* polygon, int n)
{
	for (int i = 0; i < n; ++i)
	{
		const Point a = polygon[i].eye, b = polygon[(i + 1) % n].eye;
		const float ax = a.x / a.z, ay = a.y / a.z;
		for (float x : { -view.slopeX, view.slopeX })
			for (float y : { -view.slopeY, view.slopeY })
				assert((b.x / b.z - ax) * (y - ay) - (b.y / b.z - ay) * (x - ax) >= -0.001f);
	}
}

int main()
{
	View view;
	view.setup(0, 0, std::tan(3.14159265f / 6), 5);
	assert(view.classify({ 0, 200, 0 }, { 10, 10, 10 }) == View::Inside);
	assert(view.classify({ 400, 200, 0 }, { 10, 10, 10 }) == View::Outside);
	assert(view.classify({ 0, 5, 0 }, { 300, 10, 40 }) == View::Check);
	assert(!View::needsClip(0, 0, 0));
	assert(!View::needsClip(33, 1, 1));
	assert(View::needsClip(33, 2, 0));

	Vertex poly[kMaxVertices];
	const Vertex inside[] = { vertex({ 0, 0, 10 }), vertex({ 1, 0, 10 }), vertex({ 0, 1, 10 }) };
	assert(clip(view, inside, poly) == 3);
	checkPolygon(view, poly, 3);
	const Vertex repeated[] = { inside[0], inside[1], inside[0] };
	assert(clip(view, repeated, poly) == 0);
	// A single side cut leaves the result in the alternate buffer.
	for (const Point p : { Point{ -100, 0, 10 }, Point{ 100, 0, 10 }, Point{ 0, -100, 10 }, Point{ 0, 100, 10 } })
	{
		const Vertex side[] = { inside[1], inside[2], vertex(p) };
		assert(clip(view, side, poly) == 4);
		checkPolygon(view, poly, 4);
		assert(poly[1].eye.x == 1 && poly[2].eye.y == 1);
	}
	const Vertex behind[] = { vertex({ 0, 0, -1 }), vertex({ 0, 4, 2 }), vertex({ 1, 2, 3 }) };
	assert(clip(view, behind, poly) == 0);
	const Vertex crossing[] = { vertex({ 0, 0, -20 }), vertex({ 10, 4, 20 }), vertex({ -2, 8, 20 }) };
	assert(clip(view, crossing, poly) == 4);
	checkPolygon(view, poly, 4);
	const Vertex onPlane[] = { vertex({ 0, 0, 5 }), vertex({ 10, 4, 20 }), vertex({ -2, 8, 1 }) };
	assert(clip(view, onPlane, poly) == 3);
	checkPolygon(view, poly, 3);

	// The two sides of a water quad meet along the same diagonal. Reversing
	// that edge must generate the same points even with repeating UVs.
	const Vertex a = vertex({ -1024, -1024, 80 }), b = vertex({ 1024, 1024, 80 });
	const Vertex left[] = { a, b, vertex({ -1024, 1024, 80 }) };
	const Vertex right[] = { b, a, vertex({ 1024, -1024, 80 }) };
	Vertex other[kMaxVertices];
	const int nl = clip(view, left, poly), nr = clip(view, right, other);
	checkPolygon(view, poly, nl);
	checkPolygon(view, other, nr);
	int shared = 0;
	for (int i = 0; i < nl; ++i)
		for (int j = 0; j < nr; ++j)
			if (poly[i].model.x == other[j].model.x && poly[i].model.y == other[j].model.y)
			{
				assert(poly[i].u == other[j].u && poly[i].v == other[j].v);
				++shared;
			}
	assert(shared == 2);

	// Sweep past a wall fixed ten units away. One or more original vertices
	// exceed the GE window for every angle, including crossings behind the eye.
	for (int step = -65; step <= 65; ++step)
	{
		view.setup(step * 0.01f, 0, std::tan(3.14159265f / 6), 5);
		const Vertex wall[] = { vertex(view.project({ -1024, 10, -512 })),
			vertex(view.project({ 1024, 10, -512 })), vertex(view.project({ 0, 10, 512 })) };
		assert(View::needsClip(view.outcode(wall[0].eye), view.outcode(wall[1].eye), view.outcode(wall[2].eye)));
		const int n = clip(view, wall, poly);
		checkPolygon(view, poly, n);
		coversScreen(view, poly, n);
	}
	// Every ray in the view pyramid lies between the eye and the four far
	// corners. Include steep pitches, diagonals and negative map coordinates.
	constexpr float farZ = 7168;
	for (int yaw = 0; yaw < 360; yaw += 5)
		for (int pitch = -85; pitch <= 85; pitch += 5)
		{
			view.setup(yaw * 0.017453293f, pitch * 0.017453293f, std::tan(3.14159265f / 6), 5);
			float lo[2], hi[2];
			view.footprint(farZ, lo, hi);
			for (float z : { 0.0f, farZ })
				for (float x : { -view.slopeX, view.slopeX })
					for (float y : { -view.slopeY, view.slopeY })
					{
						const float dx = z * (view.forward.x + x * view.right.x + y * view.up.x);
						const float dy = z * (view.forward.y + x * view.right.y + y * view.up.y);
						assert(lo[0] <= dx && dx <= hi[0] && lo[1] <= dy && dy <= hi[1]);
					}
			assert(hi[0] - lo[0] < 3 * 8192 && hi[1] - lo[1] < 3 * 8192);
		}
	std::puts("PSP guard band: PASS");
}
