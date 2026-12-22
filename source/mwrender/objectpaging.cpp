// Distant land: see mwrender/objectpaging.hpp and tools/convert/distant.py (the file layout).
#include <cmath>
#include <cstdio>
#include <unordered_map>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <cstdint>
#include <climits>

#include "platform/console.hpp"
#include "mwrender/objectpaging.hpp"
#include "platform/linear.hpp"
#include "platform/cache.hpp"
#include "platform/paths.hpp"
#include "components/debug/log.hpp"
#include "components/files/zfile.hpp"
#include "platform/memstat.hpp"

namespace
{
struct __attribute__((packed)) Sample { s16 h; u8 r, g, b; };
struct __attribute__((packed)) Vertex { s16 x, y, z, w; s16 u, v; u8 r, g, b, a; };

const float kCell = 8192.0f;
const float kSkirt = 400.0f;      // edges hang down this far: no cracks against the loaded cells' finer land

std::vector<Sample> s_grid;
int s_x0 = 0, s_y0 = 0, s_nx = 0, s_ny = 0, s_per = 0, s_cols = 0;
u16* s_indices = nullptr;         // shared by every cell (same layout)
u32 s_numIndices = 0;
std::vector<DistantCell> s_cells;
bool s_rescan = true;             // distantUpdate looks for cells to build (moved, data changed, or some still owed)
int s_lastGx = 0, s_lastGy = 0, s_lastRadius = -1;
// Big objects per cell: where each cell's mesh starts in s_statics (the file's STAT section). A distant.bin
// stored as it is (not zlib'd: the converter's current output) stays on the card instead, read a cell at a time
// from s_file at that offset: the section is ~9 MB, a quarter of an Old 3DS's heap
struct __attribute__((packed)) StaticVertex { s16 x, y, z; u8 r, g, b, pad; };
std::vector<u8> s_statics;
std::unordered_map<uint64_t, size_t> s_staticAt;
FILE* s_file = nullptr;
long s_fileSize = 0;
long s_gridAt = 0;
std::vector<u8> s_read;           // one cell's objects, read from s_file
uint64_t cellKey(int gx, int gy) { return (static_cast<uint64_t>(static_cast<u32>(gx)) << 32) | static_cast<u32>(gy); }

static bool distantGridShape(s32 x0, s32 y0, u32 nx, u32 ny, u32 per, size_t& samples, size_t& bytes, int& columns)
{
	if (!nx || !ny || nx > INT_MAX || ny > INT_MAX || !per || per > 16
		|| static_cast<int64_t>(x0) + nx > INT_MAX || static_cast<int64_t>(y0) + ny > INT_MAX)
		return false;
	const uint64_t cols = static_cast<uint64_t>(nx) * per + 1;
	const uint64_t rows = static_cast<uint64_t>(ny) * per + 1;
	if (cols > INT_MAX || rows > INT_MAX) return false;
	const uint64_t count = cols * rows;
	if (count > std::numeric_limits<size_t>::max() / sizeof(Sample)) return false;
	columns = static_cast<int>(cols);
	samples = static_cast<size_t>(count);
	bytes = samples * sizeof(Sample);
	return true;
}

static bool indexStaticRecords(const u8* data, size_t bytes, u32 cells)
{
	s_staticAt.clear();
	if (cells > bytes / 16) return false;
	size_t off = 0;
	for (u32 k = 0; k < cells; ++k)
	{
		if (off > bytes || bytes - off < 16) return false;
		s32 g[2];
		u32 nv, ni;
		memcpy(g, data + off, sizeof(g));
		memcpy(&nv, data + off + 8, sizeof(nv));
		memcpy(&ni, data + off + 12, sizeof(ni));
		const uint64_t recordBytes = 16 + static_cast<uint64_t>(nv) * sizeof(StaticVertex)
			+ ((static_cast<uint64_t>(ni) * 2 + 3) & ~static_cast<uint64_t>(3));
		if (!nv || ni < 3 || ni % 3 || recordBytes > bytes - off
			|| !s_staticAt.emplace(cellKey(g[0], g[1]), off).second) return false;
		off += static_cast<size_t>(recordBytes);
	}
	return true;
}

void buildStatics(int gx, int gy, CellBatch& b)
{
	b = CellBatch();
	b.numIndices = 0;
	auto it = s_staticAt.find(cellKey(gx, gy));
	if (it == s_staticAt.end())
		return;
	const u8* p;
	u32 nv, ni;
	if (s_file)
	{
		const size_t off = it->second;
		if (s_fileSize < 0 || off > static_cast<size_t>(s_fileSize)
			|| static_cast<size_t>(s_fileSize) - off < 16 || off > static_cast<size_t>(std::numeric_limits<long>::max()))
			return;
		u8 head[16];
		if (fseek(s_file, static_cast<long>(off), SEEK_SET) != 0 || fread(head, 1, 16, s_file) != 16)
			return;
		memcpy(&nv, head + 8, 4);
		memcpy(&ni, head + 12, 4);
		const uint64_t wideLen = 16 + static_cast<uint64_t>(nv) * sizeof(StaticVertex)
			+ static_cast<uint64_t>(ni) * sizeof(u16);
		if (!nv || ni < 3 || ni % 3 || wideLen > std::numeric_limits<size_t>::max()
			|| wideLen > static_cast<size_t>(s_fileSize) - off) return;
		const size_t len = static_cast<size_t>(wideLen);
		if (!tryResize(s_read, len)) return;
		memcpy(s_read.data(), head, 16);
		if (fread(s_read.data() + 16, 1, len - 16, s_file) != len - 16)
			return;
		p = s_read.data();
	}
	else
	{
		if (it->second > s_statics.size() || s_statics.size() - it->second < 16) return;
		p = s_statics.data() + it->second;
		memcpy(&nv, p + 8, 4);
		memcpy(&ni, p + 12, 4);
		const uint64_t recordBytes = 16 + static_cast<uint64_t>(nv) * sizeof(StaticVertex)
			+ ((static_cast<uint64_t>(ni) * 2 + 3) & ~static_cast<uint64_t>(3));
		if (recordBytes > s_statics.size() - it->second) return;
	}
	if (!nv || ni < 3 || ni % 3) return;
	const StaticVertex* sv = (const StaticVertex*)(p + 16);
	const u8* ip = p + 16 + nv * sizeof(StaticVertex);
	for (u32 i = 0; i < ni; ++i)
	{
		u16 index;
		memcpy(&index, ip + static_cast<size_t>(i) * sizeof(index), sizeof(index));
		if (index >= nv) return;
	}
	const uint64_t wideVertexBytes = static_cast<uint64_t>(nv) * sizeof(Vertex);
	const uint64_t wideIndexBytes = static_cast<uint64_t>(ni) * sizeof(u16);
	if (wideVertexBytes > std::numeric_limits<size_t>::max() || wideIndexBytes > std::numeric_limits<size_t>::max()) return;
	Vertex* v = (Vertex*)lockedLinearAlloc(static_cast<size_t>(wideVertexBytes));
	u16* idx = (u16*)lockedLinearAlloc(static_cast<size_t>(wideIndexBytes));
	if (!v || !idx)
	{
		if (v) lockedLinearFree(v);
		if (idx) lockedLinearFree(idx);
		return;
	}
	float lo[3] = { 1e9f, 1e9f, 1e9f }, hi[3] = { -1e9f, -1e9f, -1e9f };
	for (u32 k = 0; k < nv; k++)
	{
		StaticVertex s;
		memcpy(&s, sv + k, sizeof(s));
		v[k] = { s.x, s.y, s.z, 0, 0, 0, s.r, s.g, s.b, 255 };
		float wp[3] = { gx * kCell + s.x * 0.5f, gy * kCell + s.y * 0.5f, (float)s.z };
		for (int a = 0; a < 3; a++)
		{
			lo[a] = fminf(lo[a], wp[a]);
			hi[a] = fmaxf(hi[a], wp[a]);
		}
	}
	memcpy(idx, ip, ni * sizeof(u16));
	platformWritebackDataCache(v, nv * sizeof(Vertex));
	platformWritebackDataCache(idx, ni * sizeof(u16));
	b.tex = -1;
	b.flags = BATCH_TWO_SIDED;
	b.numVerts = nv;
	b.numIndices = ni;
	b.verts = v;
	b.indices = idx;
	memcpy(b.bmin, lo, sizeof(lo));
	memcpy(b.bmax, hi, sizeof(hi));
	b.posOffset[0] = gx * kCell; b.posOffset[1] = gy * kCell; b.posOffset[2] = 0.0f;
	b.posScale[0] = b.posScale[1] = 0.5f; b.posScale[2] = 1.0f;
	b.stride = CELL_VERTEX_SIZE_PACKED;
}

void freeCell(DistantCell& c)
{
	lockedLinearFree(c.batch.verts);
	if (c.statics.numIndices)
	{
		lockedLinearFree(c.statics.verts);
		lockedLinearFree(c.statics.indices);
	}
}

void buildIndices()
{
	int n = s_per + 1;
	std::vector<u16> idx;
	for (int j = 0; j < s_per; j++)
		for (int i = 0; i < s_per; i++)
		{
			u16 a = j * n + i;
			u16 q[6] = { a, (u16)(a + 1), (u16)(a + n + 1), a, (u16)(a + n + 1), (u16)(a + n) };
			idx.insert(idx.end(), q, q + 6);
		}
	// the skirt: the edge ring, then the same ring lowered
	int ring = 4 * s_per, base = n * n;
	std::vector<u16> edge;
	for (int i = 0; i < s_per; i++) edge.push_back(i);                           // bottom, left to right
	for (int j = 0; j < s_per; j++) edge.push_back(j * n + s_per);               // right, upwards
	for (int i = s_per; i > 0; i--) edge.push_back(s_per * n + i);               // top, right to left
	for (int j = s_per; j > 0; j--) edge.push_back(j * n);                       // left, downwards
	for (int k = 0; k < ring; k++)
	{
		int k1 = (k + 1) % ring;
		u16 q[6] = { edge[k], edge[k1], (u16)(base + k1), edge[k], (u16)(base + k1), (u16)(base + k) };
		idx.insert(idx.end(), q, q + 6);
	}
	s_numIndices = idx.size();
	s_indices = (u16*)lockedLinearAlloc(idx.size() * sizeof(u16));
	if (s_indices)
	{
		memcpy(s_indices, idx.data(), idx.size() * sizeof(u16));
		platformWritebackDataCache(s_indices, idx.size() * sizeof(u16));
	}
}

bool fillTerrain(int gx, int gy, CellBatch& b, Vertex* v, size_t capacity)
{
	int cx = gx - s_x0, cy = gy - s_y0;
	if (cx < 0 || cy < 0 || cx >= s_nx || cy >= s_ny || !s_indices)
		return false;
	int n = s_per + 1, ring = 4 * s_per;
	if (capacity < (n * n + ring) * sizeof(Vertex))
		return false;
	float step = kCell / s_per;
	float lo = 1e9f, hi = -1e9f;
	Sample cellSamples[17 * 17];
#if defined(PSP)
	if (s_grid.empty())
	{
		if (!s_file || s_per > 16)
			return false;
		for (int j = 0; j < n; j++)
		{
			const long off = s_gridAt + static_cast<long>((((cy * s_per + j) * s_cols) + cx * s_per) * sizeof(Sample));
			if (std::fseek(s_file, off, SEEK_SET) != 0
				|| std::fread(cellSamples + j * n, sizeof(Sample), n, s_file) != static_cast<size_t>(n))
				return false;
		}
	}
#endif
	for (int j = 0; j < n; j++)
		for (int i = 0; i < n; i++)
		{
#if defined(PSP)
			const Sample& s = s_grid.empty() ? cellSamples[j * n + i]
				: s_grid[(cy * s_per + j) * s_cols + cx * s_per + i];
#else
			const Sample& s = s_grid[(cy * s_per + j) * s_cols + cx * s_per + i];
#endif
			Vertex& o = v[j * n + i];
			o = { (s16)(i * step * 2.0f), (s16)(j * step * 2.0f), s.h, 0, 0, 0, s.r, s.g, s.b, 255 };
			lo = fminf(lo, s.h);
			hi = fmaxf(hi, s.h);
		}
	int k = 0;
	auto lower = [&](int at) { Vertex o = v[at]; o.z = (s16)fmaxf(-32768.0f, o.z - kSkirt); v[n * n + k++] = o; };
	for (int i = 0; i < s_per; i++) lower(i);
	for (int j = 0; j < s_per; j++) lower(j * n + s_per);
	for (int i = s_per; i > 0; i--) lower(s_per * n + i);
	for (int j = s_per; j > 0; j--) lower(j * n);
	b = CellBatch();
	b.tex = -1;
	b.flags = BATCH_TWO_SIDED;
	b.alphaRef = 0;
	b.numVerts = n * n + ring;
	b.numIndices = s_numIndices;
	b.verts = v;
	b.indices = s_indices;
	b.bmin[0] = gx * kCell; b.bmin[1] = gy * kCell; b.bmin[2] = lo - kSkirt;
	b.bmax[0] = b.bmin[0] + kCell; b.bmax[1] = b.bmin[1] + kCell; b.bmax[2] = hi;
	b.maxDist = 0.0f;
	b.posOffset[0] = gx * kCell; b.posOffset[1] = gy * kCell; b.posOffset[2] = 0.0f;
	b.posScale[0] = b.posScale[1] = 0.5f; b.posScale[2] = 1.0f;
	b.stride = CELL_VERTEX_SIZE_PACKED;
	return true;
}

bool buildCell(int gx, int gy, DistantCell& out)
{
	const size_t bytes = ((s_per + 1) * (s_per + 1) + 4 * s_per) * sizeof(Vertex);
	Vertex* v = static_cast<Vertex*>(lockedLinearAlloc(bytes));
	if (!v)
		return false;
	if (!fillTerrain(gx, gy, out.batch, v, bytes))
	{
		lockedLinearFree(v);
		return false;
	}
	platformWritebackDataCache(v, bytes);
	out.gx = gx;
	out.gy = gy;
	buildStatics(gx, gy, out.statics);
	return true;
}
}

static std::string s_loadedFrom;

#if defined(PSP)
bool distantTerrainBatch(int gx, int gy, CellBatch& batch)
{
	// One CPU scratch cell. PSP expands it into its own GE buffer before requesting the next cell.
	static constexpr int maxSamplesPerSide = 16;
	static Vertex scratch[(maxSamplesPerSide + 1) * (maxSamplesPerSide + 1) + 4 * maxSamplesPerSide];
	return fillTerrain(gx, gy, batch, scratch, sizeof(scratch));
}
#endif

// distant.bin stored plain (f just past "MWD1"): the grid into memory, the objects' places only
static bool distantOpen(FILE* f, const char* path)
{
	long dataStart = ftell(f);
	if (dataStart < 0 || fseek(f, 0, SEEK_END) != 0)
	{
		fclose(f);
		return false;
	}
	s_fileSize = ftell(f);
	if (s_fileSize < 24 || fseek(f, dataStart, SEEK_SET) != 0)
	{
		fclose(f);
		return false;
	}
	s32 hdr[2];
	u32 dims[3];
	bool ok = fread(hdr, 4, 2, f) == 2 && fread(dims, 4, 3, f) == 3;
	if (ok)
	{
		size_t count = 0, gridBytes = 0;
		int columns = 0;
		const bool gridShapeOk = distantGridShape(hdr[0], hdr[1], dims[0], dims[1], dims[2],
			count, gridBytes, columns);
		const long gridAt = ftell(f);
		ok = gridShapeOk
			&& gridAt >= 0 && gridAt <= s_fileSize
			&& gridBytes <= static_cast<size_t>(s_fileSize - gridAt);
		if (ok)
		{
			s_x0 = hdr[0]; s_y0 = hdr[1]; s_nx = static_cast<int>(dims[0]);
			s_ny = static_cast<int>(dims[1]); s_per = static_cast<int>(dims[2]);
			s_cols = columns;
#if defined(PSP)
			// PSP keeps the grid on the card: one exterior cell's 9x9 samples are read when it is built, not the
			// whole ~1.1 MB grid in the game heap.
			s_gridAt = gridAt;
			ok = std::fseek(f, static_cast<long>(gridBytes), SEEK_CUR) == 0;
#else
			ok = tryResize(s_grid, count) && fread(s_grid.data(), 1, gridBytes, f) == gridBytes;
#endif
		}
		char tag[4];
		u32 cells = 0;
		if (ok)
		{
			const long tagAt = ftell(f);
			const size_t tagBytes = fread(tag, 1, 4, f);
			if (tagBytes == 0 && tagAt == s_fileSize)
				cells = 0; // Older distant files end after the terrain grid.
			else if (tagBytes != 4 || memcmp(tag, "STAT", 4) != 0 || fread(&cells, 4, 1, f) != 1)
				ok = false;
			long off = ok && cells ? ftell(f) : s_fileSize;
			if (ok && (off < 0 || off > s_fileSize || cells > static_cast<uint64_t>(s_fileSize - off) / 16))
				ok = false;
			for (u32 k = 0; ok && k < cells; k++)
			{
				u8 head[16];
				if (fseek(f, off, SEEK_SET) != 0 || fread(head, 1, 16, f) != 16)
				{
					ok = false;
					break;
				}
				s32 g[2];
				u32 nv, ni;
				memcpy(g, head, 8);
				memcpy(&nv, head + 8, 4);
				memcpy(&ni, head + 12, 4);
				const uint64_t recordBytes = 16 + static_cast<uint64_t>(nv) * sizeof(StaticVertex)
					+ ((static_cast<uint64_t>(ni) * 2 + 3) & ~static_cast<uint64_t>(3));
				if (!nv || ni < 3 || ni % 3 || recordBytes > static_cast<uint64_t>(s_fileSize - off)
					|| !s_staticAt.emplace(cellKey(g[0], g[1]), static_cast<size_t>(off)).second)
				{
					ok = false;
					break;
				}
				off += static_cast<long>(recordBytes);
			}
		}
	}
	if (!ok)
	{
		fclose(f);
		logf("distant: bad %s", path);
		distantFree();
		return false;
	}
	s_file = f;
	buildIndices();
	if (!s_indices)
	{
		distantFree();
		logf("distant: no linear memory for index buffer (%s)", path);
		return false;
	}
	s_loadedFrom = path;
	logf("distant: %d x %d cells from %d %d, %d samples a side, big objects in %d cells (read from the card as needed)",
		s_nx, s_ny, s_x0, s_y0, s_per, (int)s_staticAt.size());
	return true;
}

// A zlib'd distant.bin (MWZ1, from a converter that packs it) unpacked once to the card, then read from there as the plain
// file is: reading it into memory needs ~20 MB at once (the unpacked file, then the objects copied out), which a PSP or
// Old 3DS heap may not have after the game data (used on a small heap only). The key file holds the packed size and
// zlib's closing Adler-32 of the unpacked data, so a new conversion unpacks again. Returns the copy just past "MWD1", or
// null.
static FILE* unpackedCopy(const char* path)
{
	const std::string copy = platformCachePath("distant.bin");
	const std::string keyPath = platformCachePath("distant.key");
	const std::string tmp = platformCachePath("distant.tmp");
	const char* kCopy = copy.c_str();
	const char* kKey = keyPath.c_str();
	const char* kTmp = tmp.c_str();
	FILE* raw = fopen(path, "rb");
	if (!raw)
		return nullptr;
	char head[8];
	u32 size = 0;
	u8 tail[4] = {};
	bool packed = fread(head, 1, 8, raw) == 8 && memcmp(head, "MWZ1", 4) == 0;
	long packedSize = 0;
	if (packed)
	{
		memcpy(&size, head + 4, 4);
		fseek(raw, 0, SEEK_END);
		packedSize = ftell(raw);
		packed = packedSize > 12 && fseek(raw, -4, SEEK_END) == 0 && fread(tail, 1, 4, raw) == 4;
	}
	fclose(raw);
	if (!packed)
		return nullptr;
	char key[64];
	snprintf(key, sizeof(key), "%ld %lu %02x%02x%02x%02x", packedSize, (unsigned long)size, tail[0], tail[1], tail[2], tail[3]);

	char had[64] = {};
	if (FILE* k = fopen(kKey, "rb"))
	{
		fread(had, 1, sizeof(had) - 1, k);
		fclose(k);
	}
	if (strcmp(had, key) != 0)
	{
		remove(kKey);
		FILE* in = zopen(path);
		FILE* out = in ? fopen(kTmp, "wb") : nullptr;
		static char buf[16 * 1024];
		size_t done = 0;
		while (in && out)
		{
			size_t got = fread(buf, 1, sizeof(buf), in);
			if (got == 0 || done > size || got > static_cast<size_t>(size) - done
				|| fwrite(buf, 1, got, out) != got)
				break;
			done += got;
		}
		bool ok = out && fclose(out) == 0 && done == size;
		if (in)
			zclose(in);
		if (!ok)
		{
			remove(kTmp);
			logf("distant: could not unpack %s to the card (%lu of %lu KB)", path, (unsigned long)done / 1024,
				(unsigned long)size / 1024);
			return nullptr;
		}
		remove(kCopy);
		if (rename(kTmp, kCopy) != 0)
			return nullptr;
		if (FILE* k = fopen(kKey, "wb"))
		{
			fputs(key, k);
			fclose(k);
		}
		logf("distant: unpacked %s to the card (%lu KB)", path, (unsigned long)size / 1024);
	}
	FILE* f = fopen(kCopy, "rb");
	char magic[4] = {};
	if (f && fread(magic, 1, 4, f) == 4 && memcmp(magic, "MWD1", 4) == 0)
		return f;
	if (f)
		fclose(f);
	remove(kKey);
	return nullptr;
}

bool distantLoad(const char* dataDir)
{
	char path[256];
	snprintf(path, sizeof(path), "%s/distant.bin", dataDir);
	// the same data again (a save loaded): keep it. Reading it needs ~20 MB at once (the file, then the
	// objects copied out), which a heap fragmented by a session or two can't give.
	if (s_loadedFrom == path && (!s_grid.empty() || s_file))
	{
		for (auto& c : s_cells)
			freeCell(c);
		s_cells.clear();
		s_rescan = true;
		logf("distant: kept from the last session");
		return true;
	}
	distantFree();
	if (FILE* f = fopen(path, "rb"))
	{
		char magic[4] = {};
		bool plain = fread(magic, 1, 4, f) == 4 && memcmp(magic, "MWD1", 4) == 0;
		if (plain)
			return distantOpen(f, path);
		fclose(f);
	}
	// (a PSP or Old 3DS: if the file-backed cache can't be prepared, skip distant land rather than inflate its ~20 MB in
	// the game heap; a New 3DS keeps it there, as it always has)
	if (g_profile.smallHeap)
	{
		if (FILE* f = unpackedCopy(path))
			return distantOpen(f, path);
		logf("distant: could not prepare the file-backed copy; distant land is disabled for this session");
		return false;
	}
	size_t size = 0;
	char* data = zreadAll(path, &size);
	if (!data)
	{
		logf("distant: no %s", path);
		return false;
	}
	bool ok = size >= 24 && memcmp(data, "MWD1", 4) == 0;
	if (ok)
	{
		s32 hdr[2];
		u32 dims[3];
		memcpy(hdr, data + 4, 8);
		memcpy(dims, data + 12, 12);
		size_t count = 0, gridBytes = 0;
		int columns = 0;
		ok = distantGridShape(hdr[0], hdr[1], dims[0], dims[1], dims[2], count, gridBytes, columns)
			&& gridBytes <= size - 24;
		if (ok)
		{
			s_x0 = hdr[0]; s_y0 = hdr[1]; s_nx = static_cast<int>(dims[0]);
			s_ny = static_cast<int>(dims[1]); s_per = static_cast<int>(dims[2]);
			s_cols = columns;
			ok = tryResize(s_grid, count);
			if (ok) memcpy(s_grid.data(), data + 24, gridBytes);
			// Big objects (older files end with the grid)
			size_t at = 24 + gridBytes;
			if (ok && at < size)
			{
				u32 cells = 0;
				if (size - at < 8 || memcmp(data + at, "STAT", 4) != 0)
					ok = false;
				else
				{
					memcpy(&cells, data + at + 4, sizeof(cells));
					s_statics.assign((const u8*)data + at + 8, (const u8*)data + size);
					ok = indexStaticRecords(s_statics.data(), s_statics.size(), cells);
				}
			}
		}
	}
	free(data);
	if (!ok)
	{
		logf("distant: bad %s", path);
		distantFree();
		return false;
	}
	buildIndices();
	if (!s_indices)
	{
		distantFree();
		logf("distant: no linear memory for index buffer (%s)", path);
		return false;
	}
	s_loadedFrom = path;
	logf("distant: %d x %d cells from %d %d, %d samples a side, big objects in %d cells (%u KB)", s_nx, s_ny,
		s_x0, s_y0, s_per, (int)s_staticAt.size(), (unsigned)(s_statics.size() / 1024));
	return true;
}

void distantFree()
{
	if (s_file)
		fclose(s_file);
	s_file = nullptr;
	s_fileSize = 0;
	s_read.clear();
	s_read.shrink_to_fit();
	s_loadedFrom.clear();
	for (auto& c : s_cells)
		freeCell(c);
	s_cells.clear();
	s_rescan = true;
	s_statics.clear();
	s_statics.shrink_to_fit();
	s_staticAt.clear();
	if (s_indices)
		lockedLinearFree(s_indices);
	s_indices = nullptr;
	s_grid.clear();
	s_grid.shrink_to_fit();
	s_gridAt = 0;
}

void distantUpdate(int gx, int gy, int radius)
{
	if (s_grid.empty() && !s_file)
		return;
	// free what is out of reach
	for (size_t i = 0; i < s_cells.size();)
		if (abs(s_cells[i].gx - gx) > radius + 1 || abs(s_cells[i].gy - gy) > radius + 1)
		{
			freeCell(s_cells[i]);
			s_cells[i] = s_cells.back();
			s_cells.pop_back();
		}
		else
			i++;
	// build what came into reach: a few a frame, and of those with objects on the card (an Old 3DS's distant.bin stays
	// there) one a frame, each a seek and a read inside the frame. Nothing to look for until the player moves to another
	// cell or something is still owed
	if (gx != s_lastGx || gy != s_lastGy || radius != s_lastRadius)
		s_rescan = true;
	if (!s_rescan)
		return;
	s_lastGx = gx, s_lastGy = gy, s_lastRadius = radius;
	int built = 0, reads = 0;
	bool owed = false;
	for (int dy = -radius; dy <= radius; dy++)
		for (int dx = -radius; dx <= radius; dx++)
		{
			int cx = gx + dx - s_x0, cy = gy + dy - s_y0;
			if (cx < 0 || cy < 0 || cx >= s_nx || cy >= s_ny)
				continue;
			bool have = false;
			for (auto& c : s_cells)
				have |= c.gx == gx + dx && c.gy == gy + dy;
			if (have)
				continue;
			bool read = s_file && s_staticAt.count(cellKey(gx + dx, gy + dy));
			DistantCell c;
			if (built >= 4 || (read && reads >= 1))
				owed = true;
			else if (buildCell(gx + dx, gy + dy, c))
			{
				s_cells.push_back(c);
				built++;
				reads += read;
			}
			else
				owed = true;               // (no linear memory for it now: tried again next frame)
		}
	s_rescan = owed;
}

u32 distantBytes()
{
	u32 b = s_numIndices * 2;
	for (auto& c : s_cells)
		b += c.batch.numVerts * sizeof(Vertex) + (c.statics.numIndices ? c.statics.numVerts * sizeof(Vertex) + c.statics.numIndices * 2 : 0);
	return b;
}

const std::vector<DistantCell>& distantCells()
{
	return s_cells;
}
