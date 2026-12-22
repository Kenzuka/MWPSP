// Host check: refining a collision mesh's query grid changes only how many triangles a query visits, not what it
// answers. Builds a room with the converter's 128-unit grid, records a dense spread of floor / ray / sphere answers,
// refines the grid, and compares. (docs/psp/STATUS.md: with this the prison ship's player update went 4.6 ms to 0.76 ms
// and the triangles a frame's queries visited went 5,100 to 500.)
//
// Floors (the highest triangle) and rays (the nearest hit) are order-independent: they must match exactly. A sphere
// touching two triangles at once is pushed out in whichever order they come, and a finer grid visits them in another
// order, so its centre may settle a little differently: its contact flags must still agree, and the drift stays small.
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <vector>

#include "mwphysics/physicssystem.hpp"
#include "components/debug/profile.hpp"

// (the two symbols the physics code expects from the engine)
void logf(const char* format, ...)
{
	va_list args;
	va_start(args, format);
	vfprintf(stderr, format, args);
	fputc('\n', stderr);
	va_end(args);
}
int g_profCalls[PCALL_COUNT];
unsigned int g_collisionTrisVisited;
bool cadenceOn(int) { return true; }

namespace
{
// A loaded mesh has little room to grow once textures and actors are resident. Hiding the first
// reference must keep the original vertex allocation, including after a mesh is read again.
bool checkHiddenTriangle()
{
	FILE* file = std::tmpfile();
	if (!file)
		return false;
	// Format 6, four welded vertices, two triangles in one grid square, narrow indices.
	const u32 vertices = 4;
	const float transform[] = { 0, 0, 0, 1, 1, 1 };
	const s16 points[] = { 0, 0, 0, 10, 0, 0, 0, 10, 0, 10, 10, 0 };
	const u32 header[] = { 2, 0x0202 };
	const u16 triangles[] = { 0, 1, 2, 1, 3, 2 };
	const float grid[] = { 0, 0, 128 };
	const u32 buckets[] = { 1, 1, 0, 2 };
	const u16 members[] = { 0, 1 };
	auto write = [file](const auto& data) { return std::fwrite(&data, sizeof(data), 1, file) == 1; };
	bool ok = write(vertices) && write(transform) && write(points) && write(header) && write(triangles)
		&& write(grid) && write(buckets) && write(members);
	const long bytes = std::ftell(file);
	CollisionMesh m;
	for (int pass = 0; ok && bytes > 0 && pass < 2; ++pass)
	{
		std::rewind(file);
		BoundedFileReader reader(file, bytes);
		ok = collisionRead(m, reader, 6) && !reader.remaining() && m.verts.size() == 12 && !m.farVert;
		if (!ok)
			break;
		const float* base = m.verts.data();
		std::vector<u32> saved;
		float z;
		auto floorAt = [&](float x) { return collisionFloor(m, x, x, 1, -1, &z); };
		ok = floorAt(2) && floorAt(8);
		collisionHideTris(m, 0, 1, saved);
		ok = ok && base == m.verts.data() && m.verts.size() == 21 && !floorAt(2) && floorAt(8);
		collisionShowTris(m, 0, 1, saved);
		ok = ok && saved.empty() && floorAt(2) && floorAt(8);
		for (size_t i = 0; i < m.tris.size(); ++i)
			ok = ok && m.tris[i] == triangles[i];
	}
	std::fclose(file);
	return ok && bytes > 0;
}

// A grid at `cell` units, as tools/convert/convert_cell.py's build_grid makes it: every triangle in every cell its XY
// bounds touch, ascending triangle index within a cell.
void buildGrid(CollisionMesh& m, float cell)
{
	float lo[2] = { 1e30f, 1e30f }, hi[2] = { -1e30f, -1e30f };
	for (size_t i = 0; i + 2 < m.verts.size(); i += 3)
		for (int k = 0; k < 2; ++k)
		{
			lo[k] = std::fmin(lo[k], m.verts[i + k]);
			hi[k] = std::fmax(hi[k], m.verts[i + k]);
		}
	lo[0] -= 1.0f; lo[1] -= 1.0f; hi[0] += 1.0f; hi[1] += 1.0f;
	const unsigned int nx = static_cast<unsigned int>((hi[0] - lo[0]) / cell) + 1;
	const unsigned int ny = static_cast<unsigned int>((hi[1] - lo[1]) / cell) + 1;
	m.originX = lo[0];
	m.originY = lo[1];
	m.cellSize = cell;
	m.nx = nx;
	m.ny = ny;
	std::vector<std::vector<unsigned int>> bins(static_cast<size_t>(nx) * ny);
	for (size_t t = 0; t < m.tris.size() / 3; ++t)
	{
		float tlo[2] = { 1e30f, 1e30f }, thi[2] = { -1e30f, -1e30f };
		for (int v = 0; v < 3; ++v)
		{
			const float* p = &m.verts[m.tris[t * 3 + v] * 3];
			for (int k = 0; k < 2; ++k)
			{
				tlo[k] = std::fmin(tlo[k], p[k]);
				thi[k] = std::fmax(thi[k], p[k]);
			}
		}
		const int gx0 = static_cast<int>((tlo[0] - lo[0]) / cell), gx1 = static_cast<int>((thi[0] - lo[0]) / cell);
		const int gy0 = static_cast<int>((tlo[1] - lo[1]) / cell), gy1 = static_cast<int>((thi[1] - lo[1]) / cell);
		for (int gy = gy0; gy <= gy1; ++gy)
			for (int gx = gx0; gx <= gx1; ++gx)
				bins[static_cast<size_t>(gy) * nx + gx].push_back(static_cast<unsigned int>(t));
	}
	m.cellStart.assign(bins.size() + 1, 0);
	m.cellTris.narrow.clear();
	m.cellTris.wide.clear();
	m.cellTris.isWide = false;
	for (size_t i = 0; i < bins.size(); ++i)
		m.cellStart[i + 1] = m.cellStart[i] + static_cast<unsigned int>(bins[i].size());
	m.cellTris.narrow.reserve(m.cellStart.back());
	for (const auto& bin : bins)
		for (unsigned int t : bin)
			m.cellTris.narrow.push_back(static_cast<unsigned short>(t));
	m.stamp.assign(m.tris.size() / 3, 0);
}

// A room with a floor, a ceiling, four walls and three crates, in small triangles so a 128-unit grid holds many a cell.
void buildRoom(CollisionMesh& m)
{
	auto& v = m.verts;
	auto tri = [&](float ax, float ay, float az, float bx, float by, float bz, float cx, float cy, float cz) {
		const unsigned int base = static_cast<unsigned int>(v.size() / 3);
		v.push_back(ax); v.push_back(ay); v.push_back(az);
		v.push_back(bx); v.push_back(by); v.push_back(bz);
		v.push_back(cx); v.push_back(cy); v.push_back(cz);
		m.tris.narrow.push_back(static_cast<unsigned short>(base));
		m.tris.narrow.push_back(static_cast<unsigned short>(base + 1));
		m.tris.narrow.push_back(static_cast<unsigned short>(base + 2));
	};
	const float x0 = -150.0f, x1 = 150.0f, y0 = -230.0f, y1 = -20.0f, floorZ = -105.0f, roofZ = -40.0f;
	for (float x = x0; x < x1; x += 20.0f)
		for (float y = y0; y < y1; y += 20.0f)
		{
			tri(x, y, floorZ, x + 20.0f, y, floorZ, x + 20.0f, y + 20.0f, floorZ);
			tri(x, y, floorZ, x + 20.0f, y + 20.0f, floorZ, x, y + 20.0f, floorZ);
			tri(x, y, roofZ, x + 20.0f, y + 20.0f, roofZ, x + 20.0f, y, roofZ);
			tri(x, y, roofZ, x, y + 20.0f, roofZ, x + 20.0f, y + 20.0f, roofZ);
		}
	for (float y = y0; y < y1; y += 10.0f)
	{
		tri(x0, y, floorZ, x0, y + 10.0f, floorZ, x0, y + 10.0f, roofZ);
		tri(x0, y, floorZ, x0, y + 10.0f, roofZ, x0, y, roofZ);
		tri(x1, y, floorZ, x1, y + 10.0f, roofZ, x1, y + 10.0f, floorZ);
		tri(x1, y, floorZ, x1, y, roofZ, x1, y + 10.0f, roofZ);
	}
	for (float x = x0; x < x1; x += 10.0f)
	{
		tri(x, y0, floorZ, x + 10.0f, y0, floorZ, x + 10.0f, y0, roofZ);
		tri(x, y0, floorZ, x + 10.0f, y0, roofZ, x, y0, roofZ);
		tri(x, y1, floorZ, x + 10.0f, y1, roofZ, x + 10.0f, y1, floorZ);
		tri(x, y1, floorZ, x, y1, roofZ, x + 10.0f, y1, roofZ);
	}
	for (int i = 0; i < 3; ++i)
	{
		const float cx = -60.0f + i * 70.0f, cy = -170.0f + i * 45.0f;
		tri(cx - 15.0f, cy - 15.0f, floorZ, cx + 15.0f, cy - 15.0f, floorZ, cx + 15.0f, cy - 15.0f, floorZ + 25.0f);
		tri(cx - 15.0f, cy + 15.0f, floorZ, cx - 15.0f, cy + 15.0f, floorZ + 25.0f, cx + 15.0f, cy + 15.0f, floorZ);
		tri(cx - 15.0f, cy - 15.0f, floorZ, cx - 15.0f, cy + 15.0f, floorZ + 25.0f, cx - 15.0f, cy + 15.0f, floorZ);
		tri(cx + 15.0f, cy - 15.0f, floorZ, cx + 15.0f, cy + 15.0f, floorZ, cx + 15.0f, cy + 15.0f, floorZ + 25.0f);
	}
}

struct Answers
{
	std::vector<float> floors;
	std::vector<float> rays;
	std::vector<float> pushes;      // contact flag, then the centre
};

// Every sample inside the room: a floor test from above, a ray straight down, and a body-sized sphere mid-air.
void ask(CollisionMesh& m, Answers& out)
{
	for (int ix = -20; ix <= 20; ++ix)
		for (int iy = -27; iy <= 2; ++iy)
		{
			const float x = ix * 7.0f, y = -125.0f + iy * 7.0f;
			float z = 0.0f;
			out.floors.push_back(collisionFloor(m, x, y, 0.0f, -200.0f, &z) ? z : 1e9f);
			float a[3] = { x, y, -50.0f }, b[3] = { x, y, -200.0f }, t = 0.0f;
			out.rays.push_back(collisionRaycast(m, a, b, &t) ? t : 2.0f);
			float c[3] = { x, y, -70.0f };
			const bool touched = collisionPushSphere(m, c, 12.0f, true);
			out.pushes.push_back(touched ? 1.0f : 0.0f);
			out.pushes.push_back(c[0]);
			out.pushes.push_back(c[1]);
			out.pushes.push_back(c[2]);
		}
}
}

int main()
{
	if (!checkHiddenTriangle())
	{
		std::puts("FAIL: hiding/restoring collision changed the vertex allocation or query results");
		return 1;
	}
	std::puts("PASS: collision hide/show preserves vertex storage and restores the original triangles");
	g_collisionTrisVisited = 0;
	CollisionMesh coarse;
	buildRoom(coarse);
	buildGrid(coarse, 128.0f);
	Answers before;
	ask(coarse, before);
	const unsigned int coarseVisited = g_collisionTrisVisited;

	g_collisionTrisVisited = 0;
	CollisionMesh refined = coarse;   // (copies the arrays; the refine replaces only the buckets)
	collisionRefineGrid(refined);
	Answers after;
	ask(refined, after);
	const unsigned int refinedVisited = g_collisionTrisVisited;

	int floorBad = 0, rayBad = 0, contactBad = 0, pushBad = 0, buriedPush = 0;
	double worstFloor = 0.0, worstRay = 0.0, worstPush = 0.0;
	for (size_t i = 0; i < before.floors.size(); ++i)
	{
		const double d = std::fabs(static_cast<double>(before.floors[i]) - after.floors[i]);
		worstFloor = std::fmax(worstFloor, d);
		if (d > 1e-4)
		{
			if (floorBad < 3)
				std::printf("floor at sample %zu: %g vs %g\n", i, before.floors[i], after.floors[i]);
			++floorBad;
		}
		const double r = std::fabs(static_cast<double>(before.rays[i]) - after.rays[i]);
		worstRay = std::fmax(worstRay, r);
		if (r > 1e-4)
		{
			if (rayBad < 3)
				std::printf("ray at sample %zu: %g vs %g\n", i, before.rays[i], after.rays[i]);
			++rayBad;
		}
		const float* b = &before.pushes[i * 4];
		const float* a = &after.pushes[i * 4];
		if (b[0] != a[0])
		{
			if (contactBad < 3)
				std::printf("contact at sample %zu: %g vs %g\n", i, b[0], a[0]);
			++contactBad;
		}
		const double dx = std::fabs(static_cast<double>(b[1]) - a[1]);
		const double dy = std::fabs(static_cast<double>(b[2]) - a[2]);
		// (a sample beyond the room's walls is a sphere buried in the mesh: the two grids push it out through whichever
		// face they meet first, and neither answer is a body's position. Only a position inside the room is a body's own,
		// and there it must come out the same)
		const bool inside = b[1] > -135.0f && b[1] < 135.0f && b[2] > -215.0f && b[2] < -35.0f;
		if (inside)
		{
			worstPush = std::fmax(worstPush, std::fmax(dx, dy));
			if (dx > 0.01 || dy > 0.01)
				++pushBad;
		}
		else if (dx > 1.0 || dy > 1.0)
			++buriedPush;
	}

	std::printf("grid: %u x %u at %g units (%zu triangles) -> %u x %u at %g units; triangles visited %u -> %u\n",
		coarse.nx, coarse.ny, coarse.cellSize, coarse.tris.size() / 3, refined.nx, refined.ny, refined.cellSize,
		coarseVisited, refinedVisited);
	if (floorBad || rayBad || contactBad)
	{
		std::printf("FAIL: floors %d differ, rays %d differ, contacts %d differ\n", floorBad, rayBad, contactBad);
		return 1;
	}
	if (pushBad)
	{
		std::printf("FAIL: %d sphere pushes moved more than a unit (worst %g)\n", pushBad, worstPush);
		return 1;
	}
	if (refinedVisited * 3 > coarseVisited)
	{
		std::printf("FAIL: the refined grid visits %u of the %u triangles\n", refinedVisited, coarseVisited);
		return 1;
	}
	std::printf("PASS: %zu floors and rays identical (worst %g / %g), every sphere contact the same, worst drift inside "
		"the room %g\n", before.floors.size(), worstFloor, worstRay, worstPush);
	if (buriedPush)
		std::printf("note: %d samples were spheres buried in a wall (outside the room), where the grids push out through "
			"whichever face they meet first\n", buriedPush);
	std::printf("PASS: the refined grid visits %u%% of the triangles\n",
		static_cast<unsigned int>(refinedVisited * 100 / (coarseVisited ? coarseVisited : 1)));
	return 0;
}
