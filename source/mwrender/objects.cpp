#include "mwrender/objects.hpp"
#include <sys/stat.h>
#include "components/misc/planes.hpp"
#include "components/files/datapath.hpp"

#include <algorithm>
#include <cstdio>
#include <cmath>
#include <cstring>
#include <limits>
#include <malloc.h>

#include "platform/console.hpp"
#include "platform/linear.hpp"
#include "components/debug/log.hpp"
#include "platform/cache.hpp"
#include "platform/memstat.hpp"
#include "platform/threadid.hpp"
#include "platform/psp_memory.h"
#include "components/files/zfile.hpp"
#include "platform/mwc1_format.hpp"
#include "platform/ptx1_format.hpp"

#if defined(PSP)
#include <pspgu.h>
#endif

#if !defined(PSP)
#include <3ds.h>
#include <citro3d.h>
#include <tex3ds.h>
#include "components/debug/debuglog.hpp"
#endif

struct __attribute__((packed)) CellHeader
{
	char magic[4];
	u32 version, flags;
	float spawn[3], yaw, pitch;
	u8 ambient[4], fog[4];
	float fogDensity;
};

struct __attribute__((packed)) CellHeaderV4
{
	float fogStart, fogEnd, waterZ;
	float bounds[4];
};

struct __attribute__((packed)) BatchHeader
{
	s32 tex;
	u8 flags, alphaRef;
	u16 pad;              // v4: maximum draw distance / 8
	u32 numVerts, numIndices;
};

#if !defined(PSP)
bool texImportFile(C3D_Tex* tex, const char* path)
{
	MarkScope mark("texture read");
	FILE* f = fopen(path, "rb");
	if (!f)
		return false;
	Tex3DS_Texture t3x = Tex3DS_TextureImportStdio(f, tex, nullptr, false);
	fclose(f);
	if (!t3x)
		return false;
	Tex3DS_TextureFree(t3x);
	return true;
}

static bool loadTexture(C3D_Tex* tex, const char* path)
{
	if (!texImportFile(tex, path))
		return false;
	C3D_TexSetFilter(tex, GPU_LINEAR, GPU_LINEAR);
	C3D_TexSetFilterMipmap(tex, GPU_LINEAR);
	return true;
}
#endif

// A blended batch's triangles whose three corners are fully see-through add nothing to the picture but cost the GPU
// their fill: the sky dome's rings below the horizon (its share of the sky's colour is 0 there) cover half the screen.
// They are left out of the index list (the colour's alpha is a vertex's last byte)
static void trimClearTriangles(CellBatch& b)
{
	if (!(b.flags & BATCH_BLEND) || !b.verts || !b.indices)
		return;
	const u8* v = (const u8*)b.verts;
	auto clear = [&](u16 i) { return i >= b.numVerts || v[i * b.stride + b.stride - 1] == 0; };
	u32 kept = 0;
	for (u32 t = 0; t + 2 < b.numIndices; t += 3)
	{
		if (clear(b.indices[t]) && clear(b.indices[t + 1]) && clear(b.indices[t + 2]))
			continue;
		for (int k = 0; k < 3; k++)
			b.indices[kept + k] = b.indices[t + k];
		kept += 3;
	}
	if (kept == b.numIndices)
		return;
	b.numIndices = kept;
	platformWritebackDataCache(b.indices, kept * 2);
}

static bool checkedBytes(u32 count, size_t stride, size_t& bytes)
{
	const uint64_t wide = static_cast<uint64_t>(count) * stride;
	if (wide > std::numeric_limits<size_t>::max())
		return false;
	bytes = static_cast<size_t>(wide);
	return true;
}

static bool finiteValues(const float* values, size_t count)
{
	for (size_t i = 0; i < count; ++i)
		if (!std::isfinite(values[i])) return false;
	return true;
}

// shared: a shared model's batches (format 11), 12-byte vertices without colour
static bool readBatches(BoundedFileReader& f, std::vector<CellBatch>& out, Cell& cell, u32 version,
	bool shared = false)
{
	u32 count = 0;
	if (!f.read(&count, sizeof(count)) || count > f.remaining() / sizeof(BatchHeader)
		|| count > out.max_size() - out.size())
		return false;
	// (a big interior's are one 160 KB block: if the heap has none, the load fails and waits, rather than `new` stopping the game)
	if (!tryReserve(out, out.size() + count))
		return false;
	for (u32 i = 0; i < count; i++)
	{
		BatchHeader bh;
		if (!f.read(&bh, sizeof(bh)))
		{
			logf("cell: truncated at batch %lu", i);
			return false;
		}
		if (bh.tex < -1 || (bh.tex >= 0 && static_cast<size_t>(bh.tex) >= cell.textures.size()))
		{
			logf("cell: invalid texture index %ld in batch %lu", (long)bh.tex, (unsigned long)i);
			return false;
		}
		if (!mwc1::supportedBatchIndexCount(bh.numIndices))
		{
			logf("cell: batch %lu has an incomplete triangle index list", (unsigned long)i);
			return false;
		}
		CellBatch b = { bh.tex, bh.flags, bh.alphaRef, bh.numVerts, bh.numIndices, nullptr, nullptr, {}, {},
			version >= 4 ? bh.pad * 8.0f : 0.0f };
		if (version >= 4)
		{
			if (!f.read(b.bmin, sizeof(b.bmin)) || !f.read(b.bmax, sizeof(b.bmax)))
				return false;
			if (!finiteValues(b.bmin, 3) || !finiteValues(b.bmax, 3)
				|| b.bmin[0] > b.bmax[0] || b.bmin[1] > b.bmax[1] || b.bmin[2] > b.bmax[2])
				return false;
		}
		if (version >= 5)
		{
			// Quantized vertices: pos = offset + s16 * scale, uv = s16 * uvScale
			if (!f.read(b.posOffset, sizeof(b.posOffset)) || !f.read(b.posScale, sizeof(b.posScale))
				|| !f.read(b.uvScale, sizeof(b.uvScale)))
				return false;
			if (!finiteValues(b.posOffset, 3) || !finiteValues(b.posScale, 3) || !finiteValues(b.uvScale, 2)
				|| b.posScale[0] < 0 || b.posScale[1] < 0 || b.posScale[2] < 0) return false;
			b.stride = shared ? CELL_VERTEX_SIZE_SHARED : CELL_VERTEX_SIZE_PACKED;
			if (version >= 8)
			{
				if (!f.read(&b.flipFrames, 1) || !f.read(&b.flipCols, 1)
					|| !f.read(&b.flipRows, 1) || !f.read(&b.flipFps, 1))
					return false;
			}
			if (version >= 9)
			{
				s16 su = 0, sv = 0;
				if (!f.read(&su, sizeof(su)) || !f.read(&sv, sizeof(sv)))
					return false;
				b.scrollU = su / 256.0f;
				b.scrollV = sv / 256.0f;
			}
			if (version >= 10)
			{
				// The lamp light's colour; the vertices' w is its brightness (convert_cell.py lamp_channel)
				u8 lamp[4] = { 0, 0, 0, 0 };
				if (!f.read(lamp, sizeof(lamp)))
					return false;
				for (int k = 0; k < 3; k++)
					b.lamp[k] = lamp[k] / 255.0f;
				b.side = lamp[3] != 0;     // (the colours' alpha is the side light's facing: convert_cell.py side_facing)
			}
		}
		else
		{
			// Older files have no bounds: never culled
			b.bmin[0] = b.bmin[1] = b.bmin[2] = -1e9f;
			b.bmax[0] = b.bmax[1] = b.bmax[2] = 1e9f;
		}
		size_t vbytes = 0, ibytes = 0;
		if (!checkedBytes(bh.numVerts, b.stride, vbytes) || !checkedBytes(bh.numIndices, 2, ibytes))
			return false;
		const size_t padding = (bh.numIndices & 1) ? 2 : 0;
		if (vbytes > f.remaining() || ibytes > f.remaining() - vbytes
			|| padding > f.remaining() - vbytes - ibytes)
		{
			logf("cell: batch %lu payload exceeds file bounds", i);
			return false;
		}
		if (bh.numIndices < 3 || bh.numVerts == 0)
		{
			// Nothing to draw (a draw of no triangles would hang the GPU): kept without buffers, so
			// references' batch numbers still match, and never drawn
			if (!f.skip(vbytes + ibytes + padding))
				return false;
			logf("cell: empty batch %lu", i);
			b.numIndices = 0;
			out.push_back(b);
			continue;
		}
		b.verts = lockedLinearAlloc(vbytes);
		b.indices = (u16*)lockedLinearAlloc(ibytes);
		if (!b.verts || !b.indices)
		{
			logf("cell: out of linear memory at batch %lu (%lu KB free)", (unsigned long)i,
				(unsigned long)(linearSpaceFree() / 1024));
			lockedLinearFree(b.verts);
			lockedLinearFree(b.indices);
			return false;
		}
		if (!f.read(b.verts, vbytes) || !f.read(b.indices, ibytes))
		{
			lockedLinearFree(b.verts);
			lockedLinearFree(b.indices);
			return false;
		}
		if (version >= 7)
		{
			// Planes, positions and indices as differences (components/misc/planes.hpp)
			unplane((u8*)b.verts, bh.numVerts, b.stride);
			for (int k = 0; k < 3; k++)
				undelta16((u8*)b.verts, bh.numVerts, b.stride, k * 2);
			unpackInts((u8*)b.indices, bh.numIndices, 2);
		}
		for (u32 index = 0; index < bh.numIndices; ++index)
			if (b.indices[index] >= bh.numVerts)
			{
				logf("cell: invalid vertex index %u in batch %lu", (unsigned)b.indices[index], (unsigned long)i);
				lockedLinearFree(b.verts);
				lockedLinearFree(b.indices);
				return false;
			}
		// The CPU wrote them through its data cache: the GPU reads memory, so write it back first
		// (without this a real 3DS draws from stale memory and can hang; emulators have no cache)
		platformWritebackDataCache(b.verts, vbytes);
		platformWritebackDataCache(b.indices, ibytes);
		if (padding && !f.skip(padding))
		{
			lockedLinearFree(b.verts);
			lockedLinearFree(b.indices);
			return false;
		}
		if (vbytes + ibytes > std::numeric_limits<size_t>::max() - cell.geometryBytes
			|| bh.numIndices / 3 > std::numeric_limits<u32>::max() - cell.numTris)
		{
			lockedLinearFree(b.verts);
			lockedLinearFree(b.indices);
			return false;
		}
		cell.geometryBytes += vbytes + ibytes;
		cell.numTris += bh.numIndices / 3;
		out.push_back(b);
	}
	return true;
}

// Format 11's shared models (objects.hpp SharedModel): each one's batches, its placements, then their colours
static bool readShared(BoundedFileReader& f, Cell& cell, u32 version)
{
	u32 count = 0;
	if (!f.read(&count, sizeof(count)) || count > f.remaining() / sizeof(u32)
		|| count > cell.models.max_size() - cell.models.size()
		|| !tryReserve(cell.models, cell.models.size() + count))
		return false;
	for (u32 k = 0; k < count; k++)
	{
		SharedModel sm;
		sm.firstBatch = cell.shared.size();
		if (!readBatches(f, cell.shared, cell, version, true))
			return false;
		sm.numBatches = cell.shared.size() - sm.firstBatch;
		for (u32 j = sm.firstBatch; j < cell.shared.size(); j++)
		{
			if (cell.shared[j].numVerts > std::numeric_limits<u32>::max() - sm.numVerts) return false;
			cell.shared[j].colorAt = sm.numVerts;
			sm.numVerts += cell.shared[j].numVerts;
		}
		u32 n = 0;
		if (!f.read(&n, sizeof(n)) || n > cell.places.max_size() - cell.places.size()
			|| n > f.remaining() / (19 * sizeof(float) + sizeof(u32))
			|| !tryReserve(cell.places, cell.places.size() + n))
			return false;
		sm.firstPlace = cell.places.size();
		sm.numPlaces = n;
		for (u32 i = 0; i < n; i++)
		{
			SharedPlace p;
			if (!f.read(p.m, sizeof(p.m)) || !f.read(p.bmin, sizeof(p.bmin))
				|| !f.read(p.bmax, sizeof(p.bmax)) || !f.read(&p.maxDist, sizeof(p.maxDist))
				|| !finiteValues(p.m, 12) || !finiteValues(p.bmin, 3) || !finiteValues(p.bmax, 3)
				|| !std::isfinite(p.maxDist) || p.bmin[0] > p.bmax[0] || p.bmin[1] > p.bmax[1]
				|| p.bmin[2] > p.bmax[2]) return false;
			u32 ref = 0;
			if (!f.read(&ref, sizeof(ref))) return false;
			p.ref = (int)ref;
			p.model = k;
			cell.places.push_back(p);
		}
		if (!f.read(&sm.sets, sizeof(sm.sets))) return false;
		if (sm.sets != 1 && sm.sets != n)
		{
			logf("cell: shared model %lu has %lu colour sets for %lu placements", k, sm.sets, n);
			return false;
		}
		size_t bytes = 0;
		const uint64_t wideColorCount = static_cast<uint64_t>(sm.sets) * sm.numVerts;
		if (wideColorCount > std::numeric_limits<u32>::max()
			|| wideColorCount > std::numeric_limits<size_t>::max() / 4) return false;
		bytes = static_cast<size_t>(wideColorCount * 4);
		if (bytes > std::numeric_limits<size_t>::max() - cell.geometryBytes) return false;
		if (bytes > f.remaining()) return false;
		if (bytes)
		{
			sm.colors = (u8*)lockedLinearAlloc(bytes);
			if (!sm.colors)
			{
				logf("cell: out of linear memory at shared model %lu (%lu KB free)", (unsigned long)k,
					(unsigned long)(linearSpaceFree() / 1024));
				return false;
			}
			if (!f.read(sm.colors, bytes))
			{
				lockedLinearFree(sm.colors);
				return false;
			}
			unplane(sm.colors, sm.sets * sm.numVerts, 4);
			platformWritebackDataCache(sm.colors, bytes);
			cell.geometryBytes += bytes;
		}
		cell.models.push_back(sm);
	}
	return true;
}

volatile bool g_streamCancel = false;

#if defined(PSP)
// What a texture holds: 16-bit texels, or 8-bit indices with a 256-entry palette (the two places that add and subtract
// it must agree, or the cache's own count wraps)
static size_t platformTextureBytes(const PlatformTexture& tex)
{
	return tex.format == GU_PSM_T8
		? ptx1::paletteOffset(tex.stride, tex.height) + ptx1::kPaletteBytes
		: static_cast<size_t>(tex.stride) * tex.height * 2;
}
#endif

struct TextureCache::Entry
{
	TextureHandle tex{};
	bool ok = false;
	int refs = 0;
	int fails = 0;
	bool missing = false;       // no such file (never tried again)
};

// Holds a TextureCache's own lock for a scope (the map and the entries are shared between the
// main and the streaming thread). Taken before any linear-heap lock, never after one.
struct CacheGuard
{
#if !defined(PSP)
	PlatformMutex* l;
	explicit CacheGuard(PlatformMutex* lock) : l(lock) { l->lock(); }
	~CacheGuard() { l->unlock(); }
#else
	// The PSP cell loader is synchronous (finishStreamJob has no PSP worker), so this cache is main-thread-only.
	explicit CacheGuard(PlatformMutex*) {}
#endif
};

// A failed texture is tried again up to 3 times: the first failure is often linear memory full at that
// moment, and a cached failure kept the weapon or hair white for good.
// On threaded builds, called with the cache lock held; the SD read runs without it, then the texture
// loads into a copy that goes in under the lock. On PSP the synchronous loader is main-thread-only,
// so the cache guard is a no-op. The caller holds a reference, so the entry outlives the read; when
// both threads loaded it meanwhile, the second copy is dropped.
static void tryLoad(TextureCache& c, TextureCache::Entry* e, const char* dataDir, const std::string& name)
{
	// (the quit waited for the streaming thread to read every texture of a cell it then threw away: up to 5 s on
	// hardware after the save, on a screen that looked frozen)
	if (g_streamCancel && !platformIsMainThread())
		return;
	char path[256] = {};
	TextureHandle tex = {};
	#if !defined(PSP)
	snprintf(path, sizeof(path), "%s", shardedPath(dataDir, "tex", name).c_str());
	c.lock.unlock();
	bool ok = loadTexture(&tex, path);
	c.lock.lock();
	#else
	// The optional tex.pak holds every PTX in one file: 243 separate opens cost ~15-18 ms each on the Memory Stick.
	// Fall back to the sharded file for packages converted before the pack existed (or names absent from it).
	bool ok = texImportPacked(&tex, dataDir, name.c_str());
	if (!ok)
	{
		snprintf(path, sizeof(path), "%s", shardedPath(dataDir, "tex", name).c_str());
		ok = texImportFile(&tex, path);
	}
	#endif
	if (e->ok)
	{
		if (ok)
			deferredTexDelete(&tex);      // never drawn
		return;
	}
	if (ok)
	{
		e->tex = tex;
		e->ok = true;
		#if defined(PSP)
		c.bytes += platformTextureBytes(e->tex);
		#else
		c.bytes += C3D_TexCalcTotalSize(e->tex.size, e->tex.maxLevel);
		#endif
	}
	else
	{
		// (no such file, the converter wrote none: not worth a read every few seconds while a cell holds it)
		if (!path[0])
			snprintf(path, sizeof(path), "%s", shardedPath(dataDir, "tex", name).c_str());
		struct stat st;
		e->missing = stat(path, &st) != 0;
		if (e->fails++ == 0)
			logf("cell: texture failed: %s%s", path, e->missing ? " (no such file)" : "");
	}
}

TextureHandle* TextureCache::acquire(const char* dataDir, const std::string& name)
{
	CacheGuard guard(&lock);      // not the linear heap's lock: every allocation in the game waited on it
	CellScopeOff heap;            // (the cache outlives the cell reading it)
	Entry*& slot = entries[name];
	if (!slot)
		slot = new Entry();       // (zeroed: not loaded, no references, no failures)
	Entry* e = slot;
	// The reference first: the load lets go of the lock, and the other thread may release the name meanwhile
	e->refs++;
	if (!e->ok && !e->missing && e->fails < 3)
		tryLoad(*this, e, dataDir, name);
	return e->ok ? &e->tex : nullptr;
}

TextureHandle* TextureCache::recheck(const char* dataDir, const std::string& name)
{
	CacheGuard guard(&lock);
	auto it = entries.find(name);
	if (it == entries.end())
		return nullptr;
	if (!it->second->ok && !it->second->missing && it->second->fails < 3)
		tryLoad(*this, it->second, dataDir, name);
	return it->second->ok ? &it->second->tex : nullptr;
}

TextureHandle* TextureCache::retry(const char* dataDir, const std::string& name)
{
	static const u32 kRoom = 2 * 1024 * 1024;     // free linear memory to try with
	CacheGuard guard(&lock);
	auto it = entries.find(name);
	if (it == entries.end())
		return nullptr;
	if (!it->second->ok && !it->second->missing && (it->second->fails < 3 || linearSpaceFree() > kRoom))
		tryLoad(*this, it->second, dataDir, name);
	return it->second->ok ? &it->second->tex : nullptr;
}

// Already loaded: a cell that shares a neighbour's textures needs room only for its own (0 until something has loaded)
bool TextureCache::has(const std::string& name)
{
	CacheGuard guard(&lock);
	auto it = entries.find(name);
	return it != entries.end() && it->second->ok;
}

// The average a loaded texture takes, for a cell's room check before it reads any
size_t TextureCache::averageBytes()
{
	CacheGuard guard(&lock);
	size_t loaded = 0;
	for (const auto& entry : entries)
		if (entry.second->ok)
			++loaded;
	return loaded ? bytes / loaded : 0;
}

TextureCache::~TextureCache()
{
#if defined(PSP)
	pspTexturePackRelease();
#endif
	for (auto& entry : entries)
	{
		if (entry.second->ok)
		{
#if defined(PSP)
			deferredTexDelete(&entry.second->tex);
#else
			C3D_TexDelete(&entry.second->tex);
#endif
		}
		delete entry.second;
	}
	entries.clear();
	bytes = 0;
}

size_t TextureCache::handleBytes(const TextureHandle* tex) const
{
	if (!tex)
		return 0;
#if defined(PSP)
	return platformTextureBytes(*tex);
#else
	return C3D_TexCalcTotalSize(tex->size, tex->maxLevel);
#endif
}

void TextureCache::release(const std::string& name){
	CacheGuard guard(&lock);
	auto it = entries.find(name);
	if (it == entries.end() || --it->second->refs > 0)
		return;
	if (it->second->ok)
	{
		#if defined(PSP)
		bytes -= platformTextureBytes(it->second->tex);
		#else
		bytes -= C3D_TexCalcTotalSize(it->second->tex.size, it->second->tex.maxLevel);
		#endif
		deferredTexDelete(&it->second->tex);
	}
	delete it->second;
	entries.erase(it);
}

bool cellLoad(Cell& cell, const char* dataDir, const char* cellFile)
{
	std::string name = cellFile, ext;
	size_t dot = name.rfind('.');
	if (dot != std::string::npos)
	{
		ext = name.substr(dot);
		name.resize(dot);
	}
	std::string p = cellPath(dataDir, name, ext.c_str());
	const char* path = p.c_str();
#if !defined(PSP)
	MarkScope mark("cell read");
#endif
	size_t fileSize = 0;
	FILE* f = zopen(path, &fileSize);
	if (!f)
	{
		logf("cell: cannot open %s", path);
		return false;
	}

	BoundedFileReader reader(f, fileSize);
	CellHeader h;
	if (!reader.read(&h, sizeof(h)))
	{
		logf("cell: bad header in %s", path);
		zclose(f);
		return false;
	}
	float spawn[3];
	memcpy(spawn, h.spawn, sizeof(spawn));
	if (memcmp(h.magic, "MWC1", 4) != 0 || h.version < 1 || h.version > 11
		|| !finiteValues(spawn, 3) || !std::isfinite(h.yaw) || !std::isfinite(h.pitch)
		|| !std::isfinite(h.fogDensity))
	{
		logf("cell: bad header in %s", path);
		zclose(f);
		return false;
	}
	cell.flags = h.version >= 4 ? h.flags : static_cast<u32>(CELL_INTERIOR);
	if (h.version >= 4)
	{
		CellHeaderV4 h4;
		if (!reader.read(&h4, sizeof(h4)))
		{
			zclose(f);
			return false;
		}
		float bounds[4];
		memcpy(bounds, h4.bounds, sizeof(bounds));
		if (!std::isfinite(h4.fogStart) || !std::isfinite(h4.fogEnd) || !std::isfinite(h4.waterZ)
			|| !finiteValues(bounds, 4) || bounds[0] > bounds[2] || bounds[1] > bounds[3])
		{
			zclose(f);
			return false;
		}
		cell.fogStart = h4.fogStart;
		cell.fogEnd = h4.fogEnd;
		// Outdoors the view reaches past the loaded cells now (distant land): the converter's
		// 1800 / 6000 was the loaded cells' edge. An interior under the sky (Mournhold) has the weather's fog over the
		// same view, as OpenMW's quasi-exteriors
		if (cell.fogEnd > 0.0f && (!(cell.flags & CELL_INTERIOR) || (cell.flags & CELL_SKY)))
		{
			cell.fogStart = kExteriorFogStart;
			cell.fogEnd = kExteriorFogEnd;
		}
		cell.waterZ = cell.waterZBaked = h4.waterZ;
		memcpy(cell.bounds, h4.bounds, sizeof(cell.bounds));
	}
	memcpy(cell.spawn, h.spawn, sizeof(cell.spawn));
	cell.yaw = h.yaw;
	cell.pitch = h.pitch;
	memcpy(cell.ambient, h.ambient, 4);
	memcpy(cell.fog, h.fog, 4);
	cell.fogDensity = h.fogDensity;
	// Indoors the cell's fog density sets how near its fog colour closes in (OpenMW: viewing distance x (1 - density)
	// to the viewing distance; density 0, none). Shurdan-Raplay's red haze and the shrines' green-grey come from it
	if ((cell.flags & CELL_INTERIOR) && cell.fogEnd <= 0.0f && cell.fogDensity != 0.0f)
	{
		cell.fogStart = kInteriorFogView * (1.0f - cell.fogDensity);
		cell.fogEnd = kInteriorFogView;
	}

	u32 numTextures = 0;
	if (!reader.read(&numTextures, sizeof(numTextures)) || numTextures > reader.remaining() / 64
		|| numTextures > cell.textures.max_size() || numTextures > cell.textureNames.max_size())
	{
		zclose(f);
		return false;
	}
	if (!tryResize(cell.textures, numTextures) || !tryResize(cell.textureNames, numTextures)
		|| !tryResize(cell.textureSizes, numTextures))
	{
		zclose(f);
		return false;
	}
	// (the names first, the geometry and the rest next: the textures are optional residency, read by cellLoadTextures
	// after the cell and its actors are in, so they cannot take the room the mandatory data needs. R11 in
	// docs/psp/RUNTIME_ISSUE_TRIAGE.md)
	for (u32 i = 0; i < numTextures; i++)
	{
		char name[65] = {};
		if (!reader.read(name, 64)) { zclose(f); return false; }
		cell.textureNames[i] = name;
	}

	bool ok = readBatches(reader, cell.batches, cell, h.version);
	if (ok && h.version >= 2)
	{
		if (!collisionRead(cell.collision, reader, h.version))
		{
			// No block of heap for it: the cell fails (a cell without its collision would let the player fall through the
			// floor) and waits for room; a short file is only logged, as ever
			if (g_heapProbeFailed)
			{
				logf("cell: %s: no free block of heap for its collision, it waits for room", cellFile);
				ok = false;
			}
			else
				logf("cell: collision data truncated");
		}
		else
			collisionRefineGrid(cell.collision);
		u32 numActors = 0;
		if (ok)
		{
			if (!reader.read(&numActors, sizeof(numActors)) || numActors > reader.remaining() / sizeof(CellActorFile)
				|| numActors > cell.actors.max_size()) ok = false;
			std::vector<CellActorFile> file;
			if (ok && (!tryResize(file, numActors) || !reader.read(file.data(), static_cast<size_t>(numActors) * sizeof(CellActorFile))
				|| !tryResize(cell.actors, numActors))) ok = false;
			if (!ok) { zclose(f); return false; }
			for (u32 k = 0; k < numActors; k++)
			{
				CellActor& a = cell.actors[k];
				memcpy(a.id, file[k].id, sizeof(a.id));
				memcpy(a.name, file[k].name, sizeof(a.name));
				memcpy(a.pos, file[k].pos, sizeof(a.pos));
				a.yaw = file[k].yaw;
				a.radius = file[k].radius;
				a.height = file[k].height;
			}
		}
	}
	if (ok && h.version >= 3)
	{
		u32 numDoors = 0;
		if (!reader.read(&numDoors, sizeof(numDoors)) || numDoors > reader.remaining() / sizeof(u32)
			|| numDoors > cell.doors.max_size() - cell.doors.size()
			|| !tryReserve(cell.doors, cell.doors.size() + numDoors)) ok = false;
		for (u32 i = 0; i < numDoors && ok; i++)
		{
			DoorMesh d;
			u32 ref = 0;
			if (!reader.read(&ref, sizeof(ref))) { ok = false; break; }
			d.ref = ref;
			ok = readBatches(reader, d.batches, cell, h.version);
			cell.doors.push_back(std::move(d)); // retain partial allocations so cellFree can release them on failure
		}
	}
	if (ok && h.version >= 4)
		ok = readBatches(reader, cell.sky, cell, h.version);
	if (ok && h.version >= 11)
		ok = readShared(reader, cell, h.version);
	if (ok)
		for (CellBatch& b : cell.sky)
			trimClearTriangles(b);
	zclose(f);
	if (ok)
	{
		// The order the batches are drawn in: by texture, so the GE's texture and CLUT changes come in runs
		cell.drawOrder.resize(cell.batches.size());
		for (size_t i = 0; i < cell.drawOrder.size(); ++i)
			cell.drawOrder[i] = static_cast<u32>(i);
		std::stable_sort(cell.drawOrder.begin(), cell.drawOrder.end(), [&](u32 a, u32 b) {
			const CellBatch& x = cell.batches[a];
			const CellBatch& y = cell.batches[b];
			if (x.tex != y.tex)
				return x.tex < y.tex;
			return (x.flags & (BATCH_BLEND | BATCH_TEST | BATCH_DECAL)) < (y.flags & (BATCH_BLEND | BATCH_TEST | BATCH_DECAL));
		});
	}
	if (!cell.models.empty())
		logf("cell: %s: %d shared models, %d placements", cellFile, (int)cell.models.size(), (int)cell.places.size());
#if defined(PSP)
	static u32 nextRenderSerial = 0;
	if (ok)
		cell.renderSerial = ++nextRenderSerial;
#endif
	return ok;
}

// The cell's textures: optional residency, read only once the cell's geometry, collision, objects and actors are in.
// What is left of the heap then is the cap (less a reserve for the rest of the load); the streaming pass keeps to the
// same figure. A town whose 233 textures are 5,895 KB beside 5.7 MB of tables cannot hold them all: its far half gives
// way (drawn in their vertex colours, as any missing texture is) and the streaming pass brings the near ones back and
// forth. On a profile without a texture budget (the 3DS) every texture is read, as cellLoad used to.
bool cellLoadTextures(Cell& cell, const char* dataDir, const char* cellFile, TextureCache& cache, const float* near)
{
	const u32 numTextures = static_cast<u32>(cell.textureNames.size());
	std::vector<float> best;
	u32 missing = 0;
	if (g_streamCancel && !platformIsMainThread())
		return true;      // (a cancelled read: no textures and no heap probe; its geometry goes with the cell)
	size_t budget = g_profile.cellTextureBudget;
	cell.textureBudgeted = g_profile.cellTextureBudget != 0;
	if (budget)
	{
		// One probe of the heap's largest real allocation, then the aggregate free floor. mallinfo's free-inside-the-arena
		// can be much larger than one contiguous block (a fragmented heap), while the largest block alone can be small;
		// max() is the conservative amount a cell's many small textures can have. Adding the two counts the same space
		// twice. Less 2 MiB of headroom for the rest of the load (the save's objects, the view model, the frame's work)
		// Textures are many small allocations (16-64 KB), so the room is the heap's total free bytes, not one
		// contiguous block: a fragmented heap with 5 MB free in 100 KB holes had a 1.5 MB largest block and capped a
		// town to 1.5 MB of its 4.8 MB textures (white buildings). The probe stays as a fallback for a heap that can
		// still grow, and only 384 KB is held back for the load's tail (save objects, view model, the frame's work).
		const size_t largest = heapLargestBlock();
		const size_t aggregate = pspHeapFreeBytes();
		const struct mallinfo mi = mallinfo();
		const size_t totalFree = mi.arena > mi.uordblks ? static_cast<size_t>(mi.arena - mi.uordblks) : 0;
		const size_t available = std::max(std::max(largest, aggregate), totalFree);
		const size_t reserve = 384u << 10;
		if (available < reserve)
		{
			logf("cell: %s: waits for room after its geometry and actors", cellFile);
			g_heapProbeFailed = true;
			return false;
		}
		const size_t afford = available - reserve;
		if (afford < budget)
			budget = afford;
		// (the cap kept for the streaming pass is the profile's, not this instant's clamped value: a cell that went in
		// with a tight heap can take the rest of its textures as the place left lets go, instead of staying white)
		cell.textureBudget = g_profile.cellTextureBudget;
		// (always logged: on hardware this is where a white, untextured cell is explained)
		logf("cell: %s: texture budget %lu KB of %lu KB (the heap can give %lu KB after geometry and actors: largest %lu KB, total free %lu KB)",
			cellFile, (unsigned long)(budget / 1024), (unsigned long)(g_profile.cellTextureBudget / 1024),
			(unsigned long)(available / 1024), (unsigned long)(largest / 1024), (unsigned long)(totalFree / 1024));
	}
#if defined(PSP)
	// Exact payload sizes from the optional tex.pak index (one file/seek, no per-texture stat): the 243 stat calls
	// before the 243 opens were half the travel pause. Without a pack the values stay 0 and the loop below measures
	// each acquired texture instead.
	for (u32 i = 0; i < numTextures; ++i)
	{
		size_t payload = 0;
		if (!cell.textureNames[i].empty() && texPackedSize(&payload, dataDir, cell.textureNames[i].c_str()))
			cell.textureSizes[i] = static_cast<u32>(std::min<size_t>(payload, 0xffffffffu));
	}
#endif
	if (cell.textureBudgeted && numTextures)
	{
		// The order the textures are read in: nearest the player first. A town whose whole set does not fit keeps its
		// near half and the streaming pass exchanges the rest as the player looks around
		std::vector<u32> order(numTextures);
		for (u32 i = 0; i < numTextures; ++i)
			order[i] = i;
		const float* at = near ? near : cell.spawn;
		best.assign(numTextures, -1.0f);
		for (const CellBatch& b : cell.batches)
		{
			if (b.tex < 0 || static_cast<u32>(b.tex) >= numTextures)
				continue;
			float d = 0.0f;
			for (int a = 0; a < 3; ++a)
			{
				const float v = at[a] < b.bmin[a] ? b.bmin[a] - at[a] : at[a] > b.bmax[a] ? at[a] - b.bmax[a] : 0.0f;
				d += v * v;
			}
			if (best[b.tex] < 0.0f || d < best[b.tex])
				best[b.tex] = d;
		}
		std::sort(order.begin(), order.end(), [&](u32 a, u32 b) {
			const float da = best[a] < 0.0f ? 0.0f : best[a], db = best[b] < 0.0f ? 0.0f : best[b];
			return da != db ? da < db : a < b;
		});
		// Plan the set nearest-first. With tex.pak each slot's exact payload bytes are known without opening the
		// texture: skip a too-large one but keep trying smaller later. Without a pack (older package) acquire the
		// next texture and measure it, stopping once a read tells us the budget is full (average estimate avoids
		// reading every remaining texture on a tight heap).
		const size_t average = cache.averageBytes();
		const size_t estimate = average ? average : (64u << 10);
		size_t planned = 0;
		u32 deferred = 0;
		bool budgetFull = false;
		for (u32 k = 0; k < numTextures; ++k)
		{
			const u32 i = order[k];
			const std::string& name = cell.textureNames[i];
			if (name.empty())
			{
				cell.textures[i] = nullptr;
				continue;
			}
			if (budgetFull)
			{
				cell.textures[i] = nullptr;
				++deferred;
				continue;
			}
			const size_t known = i < cell.textureSizes.size() ? cell.textureSizes[i] : 0;
			if (known)
			{
				if (planned > budget || known > budget - planned)
				{
					cell.textures[i] = nullptr;
					++deferred;
					continue;
				}
			}
			else if (planned > budget || estimate > budget - planned)
			{
				cell.textures[i] = nullptr;
				++deferred;
				if (planned > 0)
					budgetFull = true;
				continue;
			}
			cell.textures[i] = cache.acquire(dataDir, name);
			if (cell.textures[i])
			{
				const size_t got = cache.handleBytes(cell.textures[i]);
				if (planned > budget || got > budget - planned)     // (shared included: the cap is about residency)
				{
					cache.release(name);
					cell.textures[i] = nullptr;
					++deferred;
					if (!known && planned > 0)
						budgetFull = true;
					continue;
				}
				planned += got;
			}
			else
			{
				// (a cancelled read skips them: not missing)
				if (g_streamCancel && !platformIsMainThread())
					++deferred;
				else
				{
					++missing;
					CellScopeOff heap;        // (the warnings' list outlives the cell)
					monitorOnce((std::string("tex:") + name).c_str(), "missing texture %s (first seen in %s)", name.c_str(), cellFile);
				}
			}
		}
		cell.textureDeferred = deferred;
#if defined(MWPSP_PROFILE)
		if (deferred && !best.empty())
		{
			int nearDeferred = 0, shown = 0;
			for (u32 i = 0; i < numTextures; ++i)
				if (!cell.textures[i] && best[i] >= 0.0f && best[i] < 400.0f * 400.0f)
				{
					++nearDeferred;
					if (shown++ < 6)
						logf("cell: %s: near texture deferred: %s (%.0f units)", cellFile,
							cell.textureNames[i].c_str(), (double)sqrtf(best[i]));
				}
			if (nearDeferred)
				logf("cell: %s: %d deferred textures are within 400 units", cellFile, nearDeferred);
		}
#endif
	}
	else if (!cell.textureBudgeted)
		for (u32 i = 0; i < numTextures; ++i)
		{
			cell.textures[i] = cell.textureNames[i].empty() ? nullptr : cache.acquire(dataDir, cell.textureNames[i]);
			if (!cell.textures[i] && !cell.textureNames[i].empty())
				++missing;
		}
	// what this cell holds now: its own handles, shared ones included (the cache counts a shared texture once, but the
	// budget is about what this cell needs resident)
	size_t own = 0;
	u32 nulls = 0;
	for (u32 i = 0; i < numTextures; ++i)
	{
		if (cell.textures[i])
			own += cache.handleBytes(cell.textures[i]);
		else
			++nulls;
	}
	cell.textureBytes = static_cast<u32>(own);
	cell.textureDeferred = nulls > missing ? nulls - missing : 0;
	int lamps = 0;
	for (auto& b : cell.batches)
		lamps += b.lamp[0] > 0.0f || b.lamp[1] > 0.0f || b.lamp[2] > 0.0f;
	logf("cell: %s: %d batches (%d lamp lit), %lu tris, %d doors, %d sky, %d actors, collision %d tris, geometry %lu KB, textures %lu KB (%u missing, %u deferred)",
		cellFile, (int)cell.batches.size(), lamps, (unsigned long)cell.numTris, (int)cell.doors.size(), (int)cell.sky.size(), (int)cell.actors.size(),
		(int)cell.collision.tris.size() / 3, (unsigned long)(cell.geometryBytes / 1024), (unsigned long)(cell.textureBytes / 1024),
		static_cast<unsigned>(missing), static_cast<unsigned>(cell.textureDeferred));
	return true;
}

static void freeBatches(std::vector<CellBatch>& batches)
{
	for (auto& b : batches)
	{
		lockedLinearFree(b.verts);
		lockedLinearFree(b.indices);
	}
	batches.clear();
}

void cellFree(Cell& cell, TextureCache& cache)
{
	freeBatches(cell.batches);
	cell.batchBoundsOf = 0;
	freeBatches(cell.sky);
	freeBatches(cell.shared);
	for (auto& m : cell.models)
		lockedLinearFree(m.colors);
	for (auto& d : cell.doors)
		freeBatches(d.batches);
	// (only the names this cell actually acquired a reference for: under a texture budget the rest are deferred, and
	// releasing a deferred name would take a neighbour's - or an actor's - reference off a texture still in use, freeing
	// it under the GE. That is what drew Seyda Neen's walls as rainbow noise)
	const size_t held = std::min(cell.textures.size(), cell.textureNames.size());
	for (size_t i = 0; i < held; ++i)
		if (cell.textures[i])
			cache.release(cell.textureNames[i]);
	cell = Cell();
}
