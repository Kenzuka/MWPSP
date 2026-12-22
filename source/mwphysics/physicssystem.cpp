#include <algorithm>
#include <limits>
#include <new>
#include <vector>
#include "mwphysics/physicssystem.hpp"

#include <cmath>

#include "platform/memstat.hpp"
#include "components/debug/profile.hpp"
#include "components/misc/planes.hpp"

// Reads n indices stored as u16 (width 2) or u32 (width 4), padded to 4 bytes; planes of
// differences in format 7. These arrays are a cell's single biggest heap blocks: tryResize, so a
// fragmented heap fails the load cleanly (the cell waits) instead of retrying the allocation forever
static bool readIndices(BoundedFileReader& f, IndexList& out, u32 n, u32 width, bool planar)
{
	if ((width != 2 && width != 4) || n > f.remaining() / width
		|| (width == 4 ? n > out.wide.max_size() : n > out.narrow.max_size()))
		return false;
	out.isWide = width == 4;
	CellVec<u32>().swap(out.wide);
	CellVec<u16>().swap(out.narrow);
	if (width == 4)
	{
		if (!tryResize(out.wide, n))
			return false;
		bool ok = f.read(out.wide.data(), static_cast<size_t>(n) * 4);
		if (planar)
			unpackInts((u8*)out.wide.data(), n, 4);
		return ok;
	}
	if (!tryResize(out.narrow, n))
		return false;
	bool ok = f.read(out.narrow.data(), static_cast<size_t>(n) * 2);
	if (planar)
		unpackInts((u8*)out.narrow.data(), n, 2);
	if (n & 1)
		if (!f.skip(2)) return false;
	return ok;
}

static bool readU32(BoundedFileReader& f, u32& value) { return f.read(&value, sizeof(value)); }
static bool checkedProduct(u32 a, u32 b, size_t& result)
{
	const uint64_t wide = static_cast<uint64_t>(a) * b;
	if (wide > std::numeric_limits<size_t>::max()) return false;
	result = static_cast<size_t>(wide);
	return true;
}

static bool finiteValues(const float* values, size_t count)
{
	for (size_t i = 0; i < count; ++i)
		if (!std::isfinite(values[i])) return false;
	return true;
}

// A query's visit marks: a new number each query, the marks cleared when it runs past 16 bits
static void nextQuery(CollisionMesh& m)
{
	if (m.stamp.size() != m.tris.size() / 3)
		m.stamp.assign(m.tris.size() / 3, 0);
	if (++m.queryId > 0xFFFF)
	{
		std::fill(m.stamp.begin(), m.stamp.end(), 0);
		m.queryId = 1;
	}
}

// collisionHideTris appends one shared triangle below the world on the first disable.
static constexpr float kHiddenTriangle[] = { 0, 0, -1e6f, 1, 0, -1e6f, 0, 1, -1e6f };
static constexpr size_t kHiddenFloats = sizeof(kHiddenTriangle) / sizeof(float);

bool collisionRead(CollisionMesh& m, BoundedFileReader& f, u32 version)
{
	bool packed = version >= 6, planar = version >= 7;
	u32 numVerts = 0, numTris = 0;
	size_t vertCount = 0;
	if (!readU32(f, numVerts) || !checkedProduct(numVerts, 3, vertCount) || vertCount > m.verts.max_size() - kHiddenFloats
		|| vertCount > f.remaining() / (packed ? sizeof(s16) : sizeof(float)))
		return false;
	// Reserve the nine floats at load time. Appending them to an exact-size vector otherwise
	// doubles the entire mesh after the cell's textures have consumed the remaining large blocks.
	if (vertCount && !tryReserve(m.verts, vertCount + kHiddenFloats))
		return false;
	m.verts.resize(vertCount);
	m.farVert = 0;
	if (packed)
	{
		// Cell format 6: welded vertices as s16 on one grid (offset + value * scale), narrow indices
		float offset[3], scale[3];
		if (!f.read(offset, sizeof(offset)) || !f.read(scale, sizeof(scale))
			|| !finiteValues(offset, 3) || !finiteValues(scale, 3)
			|| scale[0] < 0 || scale[1] < 0 || scale[2] < 0) return false;
		std::vector<s16> q;
		if (!tryResize(q, vertCount))
			return false;
		if (q.size() > f.remaining() / 2 || !f.read(q.data(), q.size() * 2)) return false;
		if (q.size() & 1) if (!f.skip(2)) return false;
		if (planar)
		{
			unplane((u8*)q.data(), numVerts, 6);
			for (int k = 0; k < 3; k++)
				undelta16((u8*)q.data(), numVerts, 6, k * 2);
		}
		for (size_t i = 0; i < vertCount; i++)
		{
			m.verts[i] = offset[i % 3] + q[i] * scale[i % 3];
			if (!std::isfinite(m.verts[i])) return false;
		}
		u32 widths = 0;
		size_t triIndexCount = 0;
		if (!readU32(f, numTris) || !checkedProduct(numTris, 3, triIndexCount)
			|| triIndexCount > std::numeric_limits<u32>::max() || !readU32(f, widths)) return false;
		const u32 triWidth = widths & 0xFF;
		if ((triWidth != 2 && triWidth != 4)
			|| triIndexCount > (triWidth == 2 ? m.tris.narrow.max_size() : m.tris.wide.max_size())
			|| !readIndices(f, m.tris, static_cast<u32>(triIndexCount), triWidth, planar)) return false;
		float grid[3];
		if (!f.read(grid, sizeof(grid))) return false;
		if (!finiteValues(grid, 3) || grid[2] <= 0.0f) return false;
		m.originX = grid[0];
		m.originY = grid[1];
		m.cellSize = grid[2];
		if (!readU32(f, m.nx) || !readU32(f, m.ny) || !m.nx || !m.ny
			|| static_cast<uint64_t>(m.nx) * m.ny >= m.cellStart.max_size()) return false;
		const size_t gridCount = static_cast<size_t>(m.nx) * m.ny + 1;
		if (gridCount > f.remaining() / sizeof(u32) || !tryResize(m.cellStart, gridCount))
			return false;
		if (!f.read(m.cellStart.data(), m.cellStart.size() * sizeof(u32))) return false;
		if (planar)
			unpackInts((u8*)m.cellStart.data(), m.cellStart.size(), 4);
		if (m.cellStart.front() != 0) return false;
		for (size_t i = 1; i < m.cellStart.size(); ++i)
			if (m.cellStart[i] < m.cellStart[i - 1]) return false;
		if (!readIndices(f, m.cellTris, m.cellStart.back(), (widths >> 8) & 0xFF, planar)) return false;
		for (size_t i = 0; i < m.tris.size(); ++i) if (m.tris[i] >= numVerts) return false;
		for (size_t i = 0; i < m.cellTris.size(); ++i) if (m.cellTris[i] >= numTris) return false;
		return true;
	}
	if (vertCount > f.remaining() / sizeof(float) || !f.read(m.verts.data(), vertCount * sizeof(float))
		|| !finiteValues(m.verts.data(), vertCount)) return false;
	size_t triIndexCount = 0;
	if (!readU32(f, numTris) || !checkedProduct(numTris, 3, triIndexCount)
		|| triIndexCount > m.tris.wide.max_size() || triIndexCount > std::numeric_limits<u32>::max()
		|| !readIndices(f, m.tris, static_cast<u32>(triIndexCount), 4, false))
		return false;
	float grid[3];
	if (!f.read(grid, sizeof(grid))) return false;
	if (!finiteValues(grid, 3) || grid[2] <= 0.0f) return false;
	m.originX = grid[0];
	m.originY = grid[1];
	m.cellSize = grid[2];
	if (!readU32(f, m.nx) || !readU32(f, m.ny) || !m.nx || !m.ny
		|| static_cast<uint64_t>(m.nx) * m.ny >= m.cellStart.max_size()) return false;
	const size_t gridCount = static_cast<size_t>(m.nx) * m.ny + 1;
	if (gridCount > f.remaining() / sizeof(u32) || !tryResize(m.cellStart, gridCount))
		return false;
	if (!f.read(m.cellStart.data(), m.cellStart.size() * sizeof(u32))) return false;
	if (m.cellStart.front() != 0) return false;
	for (size_t i = 1; i < m.cellStart.size(); ++i)
		if (m.cellStart[i] < m.cellStart[i - 1]) return false;
	if (!readIndices(f, m.cellTris, m.cellStart.back(), 4, false)) return false;
	for (size_t i = 0; i < m.tris.size(); ++i) if (m.tris[i] >= numVerts) return false;
	for (size_t i = 0; i < m.cellTris.size(); ++i) if (m.cellTris[i] >= numTris) return false;
	return true;
}

// The file's grid has one cell per 128 world units (the converter's GRID_CELL), which suits the land but not an
// interior: the prison ship's 3,198 collision triangles land about 200 to a cell, and the body's five spheres ask the
// grid ten times a frame - measured on the PSP build at 5,100 triangles visited a frame by eight queries. Rebuild the
// buckets finer (at most 64 by 64 cells), so a query looks at a handful of triangles instead of a couple of hundred.
// The same triangles go in, each in every cell its XY bounds touch: every query answers exactly what it did before.
void collisionRefineGrid(CollisionMesh& m)
{
	const size_t numTris = m.tris.size() / 3;
	if (!numTris || m.verts.size() < 9)
		return;
	float lo[2] = { 1e30f, 1e30f }, hi[2] = { -1e30f, -1e30f };
	for (size_t i = 0; i + 2 < m.verts.size(); i += 3)
		for (int k = 0; k < 2; ++k)
		{
			const float v = m.verts[i + k];
			if (v < lo[k]) lo[k] = v;
			if (v > hi[k]) hi[k] = v;
		}
	for (int k = 0; k < 2; ++k)
	{
		lo[k] -= 1.0f;
		hi[k] += 1.0f;
	}
	// (a cell about a body's radius: a sphere query covers nine of them, and a floor's point one)
	float cell = 16.0f;
	const float extent = std::max(hi[0] - lo[0], hi[1] - lo[1]);
	if (extent / cell > 64.0f)
		cell = extent / 64.0f;
	if (cell >= m.cellSize * 0.9f)
		return;   // (the file's grid is already this fine: an exterior cell)
	const u32 nx = static_cast<u32>((hi[0] - lo[0]) / cell) + 1;
	const u32 ny = static_cast<u32>((hi[1] - lo[1]) / cell) + 1;
	const size_t cells = static_cast<size_t>(nx) * ny;
	CellVec<u32> start;
	IndexList list;
	if (!tryResize(start, cells + 1))
		return;
	list.isWide = numTris > 0xFFFF;
	std::vector<u32> cursor;
	try
	{
		cursor.assign(cells, 0);
	}
	catch (const std::bad_alloc&)
	{
		return;
	}
	for (size_t i = 0; i < cells; ++i)
		start[i] = 0;
	// (count, then lay the triangles out: each in every cell its bounds touch, as the converter's grid does)
	for (int pass = 0; pass < 2; ++pass)
	{
		if (pass == 1)
		{
			u32 total = 0;
			for (size_t i = 0; i < cells; ++i)
			{
				const u32 count = start[i];
				start[i] = total;
				total += count;
				cursor[i] = start[i];
			}
			start[cells] = total;
			if (list.isWide ? !tryResize(list.wide, total) : !tryResize(list.narrow, total))
				return;
		}
		for (size_t t = 0; t < numTris; ++t)
		{
			const float* p[3] = { &m.verts[m.tris[t * 3] * 3], &m.verts[m.tris[t * 3 + 1] * 3],
				&m.verts[m.tris[t * 3 + 2] * 3] };
			float tlo[2] = { p[0][0], p[0][1] }, thi[2] = { p[0][0], p[0][1] };
			for (int v = 1; v < 3; ++v)
				for (int k = 0; k < 2; ++k)
				{
					if (p[v][k] < tlo[k]) tlo[k] = p[v][k];
					if (p[v][k] > thi[k]) thi[k] = p[v][k];
				}
			int gx0 = static_cast<int>((tlo[0] - lo[0]) / cell), gx1 = static_cast<int>((thi[0] - lo[0]) / cell);
			int gy0 = static_cast<int>((tlo[1] - lo[1]) / cell), gy1 = static_cast<int>((thi[1] - lo[1]) / cell);
			if (gx0 < 0) gx0 = 0;
			if (gy0 < 0) gy0 = 0;
			if (gx1 >= static_cast<int>(nx)) gx1 = nx - 1;
			if (gy1 >= static_cast<int>(ny)) gy1 = ny - 1;
			for (int gy = gy0; gy <= gy1; ++gy)
				for (int gx = gx0; gx <= gx1; ++gx)
				{
					const size_t at = static_cast<size_t>(gy) * nx + gx;
					if (pass == 0)
						++start[at];
					else if (list.isWide)
						list.wide[cursor[at]++] = static_cast<u32>(t);
					else
						list.narrow[cursor[at]++] = static_cast<u16>(t);
				}
		}
	}
	m.originX = lo[0];
	m.originY = lo[1];
	m.cellSize = cell;
	m.nx = nx;
	m.ny = ny;
	m.cellStart.swap(start);
	m.cellTris = std::move(list);
}
// Calls fn(triangle index) once for every triangle in grid cells overlapping the XY box.
template <typename Fn>
static void forTrianglesIn(CollisionMesh& m, float x0, float y0, float x1, float y1, Fn fn)
{
	if (m.nx == 0)
		return;
	nextQuery(m);
	int gx0 = (int)floorf((x0 - m.originX) / m.cellSize), gx1 = (int)floorf((x1 - m.originX) / m.cellSize);
	int gy0 = (int)floorf((y0 - m.originY) / m.cellSize), gy1 = (int)floorf((y1 - m.originY) / m.cellSize);
	if (gx0 < 0) gx0 = 0;
	if (gy0 < 0) gy0 = 0;
	if (gx1 >= (int)m.nx) gx1 = m.nx - 1;
	if (gy1 >= (int)m.ny) gy1 = m.ny - 1;
	for (int gy = gy0; gy <= gy1; gy++)
		for (int gx = gx0; gx <= gx1; gx++)
		{
			u32 cell = gy * m.nx + gx;
			for (u32 i = m.cellStart[cell]; i < m.cellStart[cell + 1]; i++)
			{
				u32 t = m.cellTris[i];
				if (m.stamp[t] == m.queryId)
					continue;
				m.stamp[t] = m.queryId;
				++g_collisionTrisVisited;
				fn(t);
			}
		}
}

static inline void sub(const float* a, const float* b, float* out)
{
	out[0] = a[0] - b[0]; out[1] = a[1] - b[1]; out[2] = a[2] - b[2];
}

static inline float dot(const float* a, const float* b)
{
	return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

// Closest point on triangle abc to p (Ericson, Real-Time Collision Detection 5.1.5)
static void closestOnTriangle(const float* p, const float* a, const float* b, const float* c, float* out)
{
	float ab[3], ac[3], ap[3];
	sub(b, a, ab); sub(c, a, ac); sub(p, a, ap);
	float d1 = dot(ab, ap), d2 = dot(ac, ap);
	if (d1 <= 0 && d2 <= 0) { out[0] = a[0]; out[1] = a[1]; out[2] = a[2]; return; }
	float bp[3];
	sub(p, b, bp);
	float d3 = dot(ab, bp), d4 = dot(ac, bp);
	if (d3 >= 0 && d4 <= d3) { out[0] = b[0]; out[1] = b[1]; out[2] = b[2]; return; }
	float vc = d1 * d4 - d3 * d2;
	if (vc <= 0 && d1 >= 0 && d3 <= 0)
	{
		float v = d1 / (d1 - d3);
		for (int i = 0; i < 3; i++) out[i] = a[i] + v * ab[i];
		return;
	}
	float cp[3];
	sub(p, c, cp);
	float d5 = dot(ab, cp), d6 = dot(ac, cp);
	if (d6 >= 0 && d5 <= d6) { out[0] = c[0]; out[1] = c[1]; out[2] = c[2]; return; }
	float vb = d5 * d2 - d1 * d6;
	if (vb <= 0 && d2 >= 0 && d6 <= 0)
	{
		float w = d2 / (d2 - d6);
		for (int i = 0; i < 3; i++) out[i] = a[i] + w * ac[i];
		return;
	}
	float va = d3 * d6 - d5 * d4;
	if (va <= 0 && (d4 - d3) >= 0 && (d5 - d6) >= 0)
	{
		float w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
		for (int i = 0; i < 3; i++) out[i] = b[i] + w * (c[i] - b[i]);
		return;
	}
	float denom = 1.0f / (va + vb + vc);
	float v = vb * denom, w = vc * denom;
	for (int i = 0; i < 3; i++) out[i] = a[i] + ab[i] * v + ac[i] * w;
}

bool collisionPushSphere(CollisionMesh& m, float c[3], float r, bool horizontalOnly)
{
	bool touched = false;
	forTrianglesIn(m, c[0] - r, c[1] - r, c[0] + r, c[1] + r, [&](u32 t) {
		const float* a = &m.verts[m.tris[t * 3 + 0] * 3];
		const float* b = &m.verts[m.tris[t * 3 + 1] * 3];
		const float* cc = &m.verts[m.tris[t * 3 + 2] * 3];
		float p[3], d[3];
		closestOnTriangle(c, a, b, cc, p);
		sub(c, p, d);
		// Overlap is decided in 3D; body spheres are then pushed only sideways
		if (dot(d, d) >= r * r)
			return;
		if (horizontalOnly)
			d[2] = 0;
		float dist2 = dot(d, d);
		if (dist2 < 1e-6f)
			return;
		float dist = sqrtf(dist2);
		float push = (r - dist) / dist;
		c[0] += d[0] * push;
		c[1] += d[1] * push;
		c[2] += d[2] * push;
		touched = true;
	});
	return touched;
}

// A triangle of the land (terrain.py's collision: corners on the 128-unit vertex grid, one quad across), not of an
// object (vertices are stored quantized: within a unit)
static bool landTriangle(const float* a, const float* b, const float* c)
{
	for (const float* v : { a, b, c })
		for (int k = 0; k < 2; k++)
		{
			float g = v[k] * (1.0f / 128.0f);
			if (fabsf(g - roundf(g)) > 0.01f)
				return false;
		}
	return fabsf(a[0] - b[0]) < 130.0f && fabsf(a[1] - b[1]) < 130.0f && fabsf(a[0] - c[0]) < 130.0f && fabsf(a[1] - c[1]) < 130.0f
		&& fabsf(b[0] - c[0]) < 130.0f && fabsf(b[1] - c[1]) < 130.0f;
}

bool collisionFloor(CollisionMesh& m, float x, float y, float zTop, float zBottom, float* zOut, float maxSlope, float objectSlope)
{
	g_profCalls[PCALL_FLOORS]++;
	// the normal's z against its length, squared: cos(maxSlope)^2 (a hot path: the usual limits as constants)
	float minZ2 = maxSlope == 60.0f ? 0.25f : maxSlope == kWalkSlope ? 0.48255f : cosf(maxSlope * 0.017453293f) * cosf(maxSlope * 0.017453293f);
	float objZ2 = objectSlope >= 90.0f ? 0.0f : objectSlope == kWalkSlope ? 0.48255f : cosf(objectSlope * 0.017453293f) * cosf(objectSlope * 0.017453293f);
	bool found = false;
	float best = zBottom;
	forTrianglesIn(m, x, y, x, y, [&](u32 t) {
		const float* a = &m.verts[m.tris[t * 3 + 0] * 3];
		const float* b = &m.verts[m.tris[t * 3 + 1] * 3];
		const float* c = &m.verts[m.tris[t * 3 + 2] * 3];
		// Barycentric coordinates of (x, y) in the triangle's XY projection
		float det = (b[1] - c[1]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[1] - c[1]);
		if (fabsf(det) < 1e-4f)
			return;   // vertical wall
		// Steeper than maxSlope is a wall too (a leaning one would otherwise be climbed): the
		// normal's z against its length
		float e1[3], e2[3];
		sub(b, a, e1);
		sub(c, a, e2);
		float n[3] = { e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0] };
		// A walking limit under 60 is for the land only; objects keep 60 degrees: a stair's collision is often a steep
		// ramp, which OpenMW's stepper climbs a step at a time (its stair hacks), and our floor test has no stepper.
		// objectSlope holds objects to a limit of their own (an actor off the path grid: the prison ship's hull)
		float nz2 = n[2] * n[2], len2 = dot(n, n);
		if (nz2 < minZ2 * len2 && (maxSlope >= 60.0f || landTriangle(a, b, c) || nz2 < 0.25f * len2))
			return;
		if (nz2 < objZ2 * len2 && !landTriangle(a, b, c))
			return;
		float l1 = ((b[1] - c[1]) * (x - c[0]) + (c[0] - b[0]) * (y - c[1])) / det;
		float l2 = ((c[1] - a[1]) * (x - c[0]) + (a[0] - c[0]) * (y - c[1])) / det;
		float l3 = 1.0f - l1 - l2;
		if (l1 < 0 || l2 < 0 || l3 < 0)
			return;
		float z = l1 * a[2] + l2 * b[2] + l3 * c[2];
		if (z <= zTop && z >= best)
		{
			best = z;
			found = true;
		}
	});
	if (found)
		*zOut = best;
	return found;
}

bool collisionLandFloor(CollisionMesh& m, float x, float y, float zTop, float zBottom, float* zOut)
{
	bool found = false;
	float best = zBottom;
	forTrianglesIn(m, x, y, x, y, [&](u32 t) {
		const float* a = &m.verts[m.tris[t * 3 + 0] * 3];
		const float* b = &m.verts[m.tris[t * 3 + 1] * 3];
		const float* c = &m.verts[m.tris[t * 3 + 2] * 3];
		if (!landTriangle(a, b, c))
			return;
		float det = (b[1] - c[1]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[1] - c[1]);
		if (fabsf(det) < 1e-4f)
			return;
		float l1 = ((b[1] - c[1]) * (x - c[0]) + (c[0] - b[0]) * (y - c[1])) / det;
		float l2 = ((c[1] - a[1]) * (x - c[0]) + (a[0] - c[0]) * (y - c[1])) / det;
		float l3 = 1.0f - l1 - l2;
		if (l1 < 0 || l2 < 0 || l3 < 0)
			return;
		float z = l1 * a[2] + l2 * b[2] + l3 * c[2];
		if (z <= zTop && z >= best)
		{
			best = z;
			found = true;
		}
	});
	if (found)
		*zOut = best;
	return found;
}

bool collisionFootFloor(CollisionMesh& m, float x, float y, float reach, float zTop, float zBottom, float* zOut, float maxSlope,
	float objectSlope)
{
	// The five spots in one walk of the grid (they sit in one or two of its cells): each triangle's slope test, edges
	// and 1 / det once, then the five points against it. Five walks with the slope test five times over cost a walking
	// NPC an Old 3DS a good part of its frame
	g_profCalls[PCALL_FLOORS]++;
	static const float offs[5][2] = { { 0, 0 }, { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
	if (!cadenceOn(CAD_FLOOR))
	{
		bool any = false;
		for (auto& o : offs)
		{
			float z;
			if (collisionFloor(m, x + o[0] * reach, y + o[1] * reach, zTop, zBottom, &z, maxSlope, objectSlope) && (!any || z > *zOut))
			{
				*zOut = z;
				any = true;
			}
		}
		return any;
	}
	float minZ2 = maxSlope == 60.0f ? 0.25f : maxSlope == kWalkSlope ? 0.48255f : cosf(maxSlope * 0.017453293f) * cosf(maxSlope * 0.017453293f);
	float objZ2 = objectSlope >= 90.0f ? 0.0f : objectSlope == kWalkSlope ? 0.48255f : cosf(objectSlope * 0.017453293f) * cosf(objectSlope * 0.017453293f);
	bool found = false;
	float best = zBottom;
	forTrianglesIn(m, x - reach, y - reach, x + reach, y + reach, [&](u32 t) {
		const float* a = &m.verts[m.tris[t * 3 + 0] * 3];
		const float* b = &m.verts[m.tris[t * 3 + 1] * 3];
		const float* c = &m.verts[m.tris[t * 3 + 2] * 3];
		float det = (b[1] - c[1]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[1] - c[1]);
		if (fabsf(det) < 1e-4f)
			return;   // vertical wall
		// (the triangle's reach in x and y against the five spots' box: most of a grid cell's triangles lie elsewhere)
		float lo0 = fminf(a[0], fminf(b[0], c[0])), hi0 = fmaxf(a[0], fmaxf(b[0], c[0]));
		float lo1 = fminf(a[1], fminf(b[1], c[1])), hi1 = fmaxf(a[1], fmaxf(b[1], c[1]));
		if (hi0 < x - reach || lo0 > x + reach || hi1 < y - reach || lo1 > y + reach)
			return;
		float e1[3], e2[3];
		sub(b, a, e1);
		sub(c, a, e2);
		float n[3] = { e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0] };
		float nz2 = n[2] * n[2], len2 = dot(n, n);
		bool land = false, landKnown = false;
		auto isLand = [&]() { if (!landKnown) { land = landTriangle(a, b, c); landKnown = true; } return land; };
		if (nz2 < minZ2 * len2 && (maxSlope >= 60.0f || isLand() || nz2 < 0.25f * len2))
			return;
		if (nz2 < objZ2 * len2 && !isLand())
			return;
		float inv = 1.0f / det;
		for (auto& o : offs)
		{
			float px = x + o[0] * reach, py = y + o[1] * reach;
			if (px < lo0 || px > hi0 || py < lo1 || py > hi1)
				continue;
			float l1 = ((b[1] - c[1]) * (px - c[0]) + (c[0] - b[0]) * (py - c[1])) * inv;
			float l2 = ((c[1] - a[1]) * (px - c[0]) + (a[0] - c[0]) * (py - c[1])) * inv;
			float l3 = 1.0f - l1 - l2;
			if (l1 < 0 || l2 < 0 || l3 < 0)
				continue;
			float z = l1 * a[2] + l2 * b[2] + l3 * c[2];
			if (z <= zTop && z >= best)
			{
				best = z;
				found = true;
			}
		}
	});
	if (found)
		*zOut = best;
	return found;
}

// Segment a -> b against the mesh: nearest hit as a fraction of the way (Moller-Trumbore), walking
// the grid cells along the segment
static const float kEdgeSlack = 1e-3f;

bool collisionRaycast(CollisionMesh& m, const float a[3], const float b[3], float* tOut)
{
	if (m.nx == 0)
		return false;
	g_profCalls[PCALL_RAYS]++;
	nextQuery(m);
	float d[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] };
	float len = sqrtf(d[0] * d[0] + d[1] * d[1]);
	int steps = (int)(len / (m.cellSize * 0.5f)) + 1;
	float best = 2.0f;
	int lastCell = -1;
	for (int s = 0; s <= steps; s++)
	{
		float f = (float)s / steps;
		float x = a[0] + d[0] * f, y = a[1] + d[1] * f;
		// the cell under this point and its neighbours (the segment can clip a corner between steps)
		int gx = (int)floorf((x - m.originX) / m.cellSize), gy = (int)floorf((y - m.originY) / m.cellSize);
		if (gy * (int)m.nx + gx == lastCell)
			continue;
		lastCell = gy * m.nx + gx;
		for (int oy = -1; oy <= 1; oy++)
			for (int ox = -1; ox <= 1; ox++)
			{
				int cx = gx + ox, cy = gy + oy;
				if (cx < 0 || cy < 0 || cx >= (int)m.nx || cy >= (int)m.ny)
					continue;
				u32 cell = cy * m.nx + cx;
				for (u32 i = m.cellStart[cell]; i < m.cellStart[cell + 1]; i++)
				{
					u32 t = m.cellTris[i];
					if (m.stamp[t] == m.queryId)
						continue;
					m.stamp[t] = m.queryId;
					const float* p0 = &m.verts[m.tris[t * 3 + 0] * 3];
					const float* p1 = &m.verts[m.tris[t * 3 + 1] * 3];
					const float* p2 = &m.verts[m.tris[t * 3 + 2] * 3];
					float e1[3], e2[3], pv[3], tv[3], qv[3];
					sub(p1, p0, e1);
					sub(p2, p0, e2);
					pv[0] = d[1] * e2[2] - d[2] * e2[1]; pv[1] = d[2] * e2[0] - d[0] * e2[2]; pv[2] = d[0] * e2[1] - d[1] * e2[0];
					float det = dot(e1, pv);
					if (fabsf(det) < 1e-6f)
						continue;
					float inv = 1.0f / det;
					sub(a, p0, tv);
					// A little past the edges: a segment exactly along the seam between two triangles
					// (a round tower's rows of wall) otherwise slips between both
					float u = dot(tv, pv) * inv;
					if (u < -kEdgeSlack || u > 1.0f + kEdgeSlack)
						continue;
					qv[0] = tv[1] * e1[2] - tv[2] * e1[1]; qv[1] = tv[2] * e1[0] - tv[0] * e1[2]; qv[2] = tv[0] * e1[1] - tv[1] * e1[0];
					float v = dot(d, qv) * inv;
					if (v < -kEdgeSlack || u + v > 1.0f + kEdgeSlack)
						continue;
					float tt = dot(e2, qv) * inv;
					if (tt >= 0.0f && tt <= 1.0f && tt < best)
						best = tt;
				}
			}
		if (best <= f)
			break;               // nothing later along the segment can be nearer
	}
	if (best > 1.0f)
		return false;
	*tOut = best;
	return true;
}

void collisionHideTris(CollisionMesh& m, u32 first, u32 count, std::vector<u32>& saved)
{
	if (!saved.empty() || (first + count) * 3 > m.tris.size())
		return;
	if (!m.farVert)
	{
		m.farVert = m.verts.size() / 3;
		m.verts.insert(m.verts.end(), kHiddenTriangle, kHiddenTriangle + kHiddenFloats);
	}
	saved.resize(count * 3);
	for (u32 k = 0; k < count * 3; k++)
		saved[k] = m.tris[first * 3 + k];
	for (u32 k = first; k < first + count; k++)
	{
		m.tris.set(k * 3, m.farVert);
		m.tris.set(k * 3 + 1, m.farVert + 1);
		m.tris.set(k * 3 + 2, m.farVert + 2);
	}
}

void collisionShowTris(CollisionMesh& m, u32 first, u32 count, std::vector<u32>& saved)
{
	if (saved.size() != count * 3 || (first + count) * 3 > m.tris.size())
		return;
	for (u32 k = 0; k < count * 3; k++)
		m.tris.set(first * 3 + k, saved[k]);
	saved.clear();
}
