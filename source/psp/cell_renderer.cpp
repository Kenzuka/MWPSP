#include "psp/cell_renderer.hpp"

#include <pspgu.h>
#include <pspgum.h>
#include <pspkernel.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <strings.h>

#include "mwrender/objects.hpp"
#include "mwrender/objectpaging.hpp"
#include "mwrender/animation.hpp"
#include "mwrender/npcanimation.hpp"
#include "mwrender/viewmodel.hpp"
#include "mwbase/session.hpp"
#include "mwworld/cellstore.hpp"
#include "mwworld/livecellref.hpp"
#include "components/debug/log.hpp"
#include "platform/cache.hpp"
#include "platform/linear.hpp"
#include "platform/render_types.hpp"
#include "psp/uv_animation.hpp"
#include "psp/effect_render.hpp"
#include "psp/render_profile.hpp"
#include "psp/gu_list.h"

float g_pspRenderProfile[PSP_RP_COUNT];

// Morrowind's water surface is a sequence of pictures the 3DS cycles at the game's water rate (art/water/waterNN.t3x).
// The PSP package carries the same frames as PTX1 (tools/convert/waterframes.py); a scrolling batch whose texture is the
// water surface draws with the frame due now instead of one static ripple slid along.
namespace
{
std::vector<PlatformTexture> s_waterFrames;
const PlatformTexture* s_waterFrameNow;
bool s_waterTried;
}

// Morrowind's water surface frames, read once before the first cell (while the heap still has room for them: after a cell
// there are tens of KB, and 32 frames of 64x64 paletted want 164 KB). tools/convert/waterframes.py writes them.
void pspRendererLoadWaterFrames(const char* dataDir)
{
	if (s_waterTried)
		return;
	s_waterTried = true;
	const std::string dir = std::string(dataDir ? dataDir : "") + "/art/water/water";
	for (int i = 0; i < 64; ++i)
	{
		char path[256];
		std::snprintf(path, sizeof(path), "%s%02d.ptx", dir.c_str(), i);
		PlatformTexture frame{};
		if (!texImportFile(&frame, path))
			break;
		s_waterFrames.push_back(frame);
	}
	logf("psp renderer: %d water frames from %s", (int)s_waterFrames.size(), dir.c_str());
}

void pspRendererFreeWaterFrames()
{
	for (PlatformTexture& frame : s_waterFrames)
		deferredTexDelete(&frame);
	s_waterFrames.clear();
	s_waterFrameNow = nullptr;
	s_waterTried = false;
}


namespace
{
// (the parts of a frame, as the profile line reports them; sceKernelGetSystemTimeLow is microseconds since boot)
inline std::uint32_t profNow()
{
	return sceKernelGetSystemTimeLow();
}

inline void profAdd(int part, std::uint32_t& since)
{
	const std::uint32_t now = sceKernelGetSystemTimeLow();
	g_pspRenderProfile[part] += static_cast<float>(now - since) / 1000.0f;
	since = now;
}
constexpr size_t kFrameGeometryBytes = 2 * 1024 * 1024;
constexpr size_t kStaticGeometryLimit = 3 * kFrameGeometryBytes / 4;
constexpr unsigned int kMaxTransparentDraws = 512;
constexpr unsigned int kMaxParticleSprites = 400;
constexpr unsigned int kSeaTilesPerSide = 8;

struct GuVertex
{
	float u, v;
	std::uint32_t color;
	float x, y, z;
};

// sceGumDrawArray records pointers; the GE can read them after the next draw is
// submitted. Keep each draw's expanded vertices and indices until frame sync.
alignas(64) unsigned char s_frameGeometry[kFrameGeometryBytes];
size_t s_frameGeometryUsed;

// The current cell's static vertices may stay at the start of this buffer.
// Transient geometry uses the rest and reuses it after a GE sync when it fills.
struct CachedBatch
{
	const void* verts;
	size_t vertexOffset;
};
constexpr unsigned int kMaxCachedBatches = 2048;
CachedBatch s_cachedBatches[kMaxCachedBatches];
unsigned int s_cachedBatchCount;
const Cell* s_cachedCell;
u32 s_cachedSerial;
size_t s_staticGeometryEnd;

struct SpriteSource { float x, y, z, u, v; std::uint32_t color; };
alignas(64) SpriteSource s_spriteVertices[kMaxParticleSprites * 4];
alignas(64) unsigned short s_spriteIndices[kMaxParticleSprites * 6];
alignas(64) SpriteSource s_sortedSpriteVertices[100 * 4];
alignas(64) unsigned short s_sortedSpriteIndices[100 * 6];
unsigned int s_spriteCount;
// The exterior sea tiles (drawExteriorFallback): runtime-made quads, like the sprites, with the GE's own UVs.
alignas(64) SpriteSource s_seaVertices[kSeaTilesPerSide * kSeaTilesPerSide * 4];

// Runtime-made quads (particle/effect sprites, the sea) carry UVs in the GE's own convention (V=0 at the top row of
// the stored picture, as the UI's quads do). Geometry read from the converted files carries the 3DS PICA's V instead
// (V=0 at the bottom: every converter flips the NIF's DirectX V), and the GE samples V=0 at the top, so those
// vertices are flipped back when expanded (makeVertex) -- without it world textures, faces and clothing render upside
// down (the previous head-only workaround flipped just actor heads with morph tracks).
bool isSpriteVertices(const void* verts)
{
	const unsigned char* p = static_cast<const unsigned char*>(verts);
	const unsigned char* sprites = reinterpret_cast<const unsigned char*>(s_spriteVertices);
	const unsigned char* sorted = reinterpret_cast<const unsigned char*>(s_sortedSpriteVertices);
	const unsigned char* sea = reinterpret_cast<const unsigned char*>(s_seaVertices);
	if (p >= sprites && p < sprites + sizeof(s_spriteVertices))
		return true;
	if (p >= sorted && p < sorted + sizeof(s_sortedSpriteVertices))
		return true;
	if (p >= sea && p < sea + sizeof(s_seaVertices))
		return true;
	return false;
}

struct TransparentDraw
{
	const Cell* cell;
	CellBatch batch;
	float transform[12];
	const unsigned char* colors;
	float alpha;
	float tint[3];
	const PlatformTexture* texture;
	float depth, uvOffsetU, uvOffsetV;
	bool hasTransform, hasTint, useTexture, isSprite, flipV, writeBlendDepth;
	int cacheSlot;
};

TransparentDraw s_transparent[kMaxTransparentDraws];
#if !MWPSP_NO_TRANSPARENT
unsigned short s_transparentOrder[kMaxTransparentDraws];
#endif
unsigned int s_transparentCount;
bool s_transparentOverflowLogged;
float s_cameraForward[3];
float s_worldTime;

void setTexture(const PlatformTexture* texture, const CellBatch& batch)
{
	if (!texture || !texture->data)
	{
		sceGuDisable(GU_TEXTURE_2D);
		return;
	}
	sceGuEnable(GU_TEXTURE_2D);
	sceGuTexMapMode(GU_TEXTURE_COORDS, 0, 0);
	sceGuTexScale(1.0f, 1.0f);
	sceGuTexOffset(0.0f, 0.0f);
	sceGuTexMode(texture->format, 0, 0, texture->swizzled ? GU_TRUE : GU_FALSE);
	if (texture->format == GU_PSM_T8 && texture->palette)
	{
		// (an indexed texture's CLUT: 256 entries, RGBA8888, loaded before the draw that uses it)
		sceGuClutMode(GU_PSM_8888, 0, 0xFF, 0);
		sceGuClutLoad(32, texture->palette);
	}
	sceGuTexImage(0, texture->width, texture->height, texture->stride, texture->data);
	sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
	sceGuTexFilter(GU_LINEAR, GU_LINEAR);
	sceGuTexWrap((batch.flags & BATCH_CLAMP) ? GU_CLAMP : GU_REPEAT,
		(batch.flags & BATCH_CLAMP) ? GU_CLAMP : GU_REPEAT);
}

// The 3DS vertex shader (source/shaders/cell.v.pica) adds two runtime light terms to the baked vertex colour:
//  - the low sun's side light: a side-lit opaque batch keeps its east/west facing in the colour's alpha; the sun's
//    current colour (World::sunSide) is added where the facing points at it;
//  - the lamps' share at night: the packed position's w is the vertex's brightness, and the batch carries the lamp
//    colour; it is added in the share the hour's land tint no longer covers.
// The PSP GE has no programmable vertex shader, so bake both into the expanded/cached vertex colours here. A cached
// cell is rebuilt when the sun's side light or the land tint changes materially (see pspRenderCellBatches).
// Interiors: the lowest baked vertex light the GE is given. The NIF vertex colours of some big static surfaces (the
// ship hold's hull, painted to black at its rim) left whole triangles pure black once multiplied by the texture and
// the cell's dim ambient; clamping the per-vertex colour keeps the shading gradient but removes the black wedges.
constexpr int kInteriorMinVertexLight = 24;
int s_interiorFloor;
// The baked vertex light is lifted by a gamma curve c^(1/2) (the 3DS shader's Auto gamma at its lit-room lift of 2.0,
// close to OpenMW rendering the light in linear RGB and encoding it to sRGB). The converter bakes the cell ambient and
// sun as gamma-space bytes multiplied by the NIF's own dark vertex colours (e.g. 0.1 at the foot of a wall, 0.9 at the
// top): in the original light those dark facets show soft shading; raw they are black wedges in interiors and huge
// sliding dark triangles on the exterior buildings as the camera passes. The lift goes on before the hour's tint,
// the side light and the lamps so the day compresses the contrast (as OpenMW's sRGB output does), a white base (the
// sky dome) is unchanged, and the night's land tint still darkens afterwards.
constexpr float kLightGamma = 2.0f;
unsigned char s_lightLut[256];
bool s_lightLutReady;

void buildLightLut()
{
	for (int i = 0; i < 256; ++i)
	{
		const float v = powf(i / 255.0f, 1.0f / kLightGamma);
		s_lightLut[i] = static_cast<unsigned char>(std::min(255.0f, v * 255.0f + 0.5f));
	}
	s_lightLutReady = true;
}

float s_sideNow[4] = { 0.0f, 0.0f, 0.0f, 0.0f };   // rgb on a wall facing the sun, w +1 east / -1 west
float s_landNow[3] = { 1.0f, 1.0f, 1.0f };          // daylight land tint (1: no lamps needed)
float s_cachedSide[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
float s_cachedLand[3] = { 1.0f, 1.0f, 1.0f };
bool s_cacheLightValid;

void makeVertex(const CellBatch& batch, unsigned int i, GuVertex& out, const float* transform,
	const unsigned char* colors, float uvOffsetU, float uvOffsetV,
	float alpha = 1.0f, const float* tint = nullptr, bool flipV = false)
{
	const unsigned char* src = static_cast<const unsigned char*>(batch.verts) + i * batch.stride;
	float lampBrightness = 0.0f;
	if (batch.stride == CELL_VERTEX_SIZE_PACKED || batch.stride == CELL_VERTEX_SIZE_SHARED)
	{
		std::int16_t pos[4] = {};
		std::int16_t uv[2] = {};
		std::memcpy(pos, src, sizeof(pos));
		std::memcpy(uv, src + sizeof(pos), sizeof(uv));
		lampBrightness = pos[3] * (1.0f / 16383.0f);   // convert_cell.py lamp_channel: k x LAMP_SCALE
		out.x = batch.posOffset[0] + pos[0] * batch.posScale[0];
		out.y = batch.posOffset[1] + pos[1] * batch.posScale[1];
		out.z = batch.posOffset[2] + pos[2] * batch.posScale[2];
		out.u = uv[0] * batch.uvScale[0];
		out.v = uv[1] * batch.uvScale[1];
		if (batch.stride == CELL_VERTEX_SIZE_PACKED)
			std::memcpy(&out.color, src + 12, sizeof(out.color));
		else if (colors)
			std::memcpy(&out.color, colors + i * 4, sizeof(out.color));
		else
			out.color = 0xFFFFFFFFu;
	}
	else
	{
		std::memcpy(&out.x, src, 3 * sizeof(float));
		std::memcpy(&out.u, src + 3 * sizeof(float), 2 * sizeof(float));
		std::memcpy(&out.color, src + 5 * sizeof(float), sizeof(out.color));
	}
	out.u += uvOffsetU;
	out.v += uvOffsetV;
	if (flipV)
		out.v = 1.0f - out.v;
	if (transform)
	{
		const float x = out.x, y = out.y, z = out.z;
		out.x = transform[0] * x + transform[1] * y + transform[2] * z + transform[3];
		out.y = transform[4] * x + transform[5] * y + transform[6] * z + transform[7];
		out.z = transform[8] * x + transform[9] * y + transform[10] * z + transform[11];
	}
	unsigned char* rgba = reinterpret_cast<unsigned char*>(&out.color);
	if (alpha < 0.999f)
		rgba[3] = static_cast<unsigned char>(rgba[3] * alpha);
	if (s_interiorFloor > 0)
		for (int c = 0; c < 3; ++c)
			if (rgba[c] < s_interiorFloor)
				rgba[c] = static_cast<unsigned char>(s_interiorFloor);
	if (!s_lightLutReady)
		buildLightLut();
	for (int c = 0; c < 3; ++c)
		rgba[c] = s_lightLut[rgba[c]];
	if (tint)
		for (int c = 0; c < 3; ++c)
			rgba[c] = static_cast<unsigned char>(std::min(255.0f, rgba[c] * tint[c]));
	const unsigned char facing = rgba[3];
	if (batch.side && s_sideNow[3] != 0.0f)
	{
		// shaders/cell.v.pica: r7 = sideLight.w x facing + lamp.w (w 2d/255 and -d), not below 0
		const float k = s_sideNow[3] * (2.0f * facing / 255.0f - 1.0f);
		if (k > 0.0f)
			for (int c = 0; c < 3; ++c)
				rgba[c] = static_cast<unsigned char>(std::min(255.0f, rgba[c] + k * s_sideNow[c] * 255.0f));
	}
	if (lampBrightness > 0.0f)
	{
		// shaders/cell.v.pica lamp x (1 - the land tint), x each vertex's brightness
		for (int c = 0; c < 3; ++c)
		{
			const float lit = batch.lamp[c] * lampBrightness * (1.0f - s_landNow[c]) * 255.0f;
			if (lit > 0.0f)
				rgba[c] = static_cast<unsigned char>(std::min(255.0f, rgba[c] + lit));
		}
	}
}

// (the sky dome is drawn with the depth test off, around the camera: it must not write depth either, or it fills the
// buffer at its own (near) depth and the sea beyond it never passes the test - the water was drawn every frame and
// never seen)
bool s_noDepthWrite;

#if !MWPSP_DEBUG_BATCH_COLORS
void setBlend(const CellBatch& batch, bool writeBlendDepth)
{
	const bool blended = batch.flags & BATCH_BLEND;
	if (blended)
	{
		sceGuEnable(GU_BLEND);
		if (batch.flags & BATCH_ADDITIVE)
			sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_FIX, 0, 0x00FFFFFF);
		else
			sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
	}
	else
		sceGuDisable(GU_BLEND);
	const bool writes = !s_noDepthWrite && !(batch.flags & BATCH_DECAL)
		&& (!blended || (batch.flags & BATCH_TEST) || writeBlendDepth);
	sceGuDepthMask(writes ? GU_FALSE : GU_TRUE);
}
#endif

inline size_t alignGeometry(size_t value, size_t alignment)
{
	return (value + alignment - 1) & ~(alignment - 1);
}

// While the HUD minimap renders into its off-screen VRAM target, a batch that does not fit the frame arena is
// skipped instead of flushing the GE list mid-pass: splitting the list while that target is bound loses the map
// pass's output from VRAM (seen on the emulator; the target read back zeroed). The next pass gets the space back.
bool s_mapNoFlush;


// The batches whose vertices (and UVs) never change: not a flipbook sheet, not scrolling water or lava.
bool staticBatch(const CellBatch& batch)
{
	return batch.flipFrames == 0 && !(batch.flags & (BATCH_SCROLL | BATCH_RISE))
		&& batch.scrollU == 0.0f && batch.scrollV == 0.0f;
}

// Expands the cell's unchanging batches into the front of the frame buffer, once per cell. Batches that move their UVs or
// are too big stay nil, and are expanded every frame as before.
void buildStaticCache(const Cell& cell)
{
	s_cachedCell = &cell;
	s_cachedSerial = cell.renderSerial;
	s_cachedBatchCount = static_cast<unsigned int>(cell.batches.size());
	s_staticGeometryEnd = 0;
	if (s_cachedBatchCount > kMaxCachedBatches)
	{
		logf("psp renderer: %u cell batches is more than the %u the cache holds; expanding every frame",
			s_cachedBatchCount, kMaxCachedBatches);
		for (unsigned int j = 0; j < kMaxCachedBatches; ++j)
			s_cachedBatches[j] = CachedBatch{};
		return;
	}
	unsigned int cachedBatches = 0;
	size_t used = 0;
	// (the actors, doors, shared placements, effects and moving UVs need the rest: keep a quarter of the buffer free)
	for (unsigned int i = 0; i < s_cachedBatchCount; ++i)
	{
		const CellBatch& batch = cell.batches[i];
		s_cachedBatches[i] = CachedBatch{};
		if (!batch.verts || !batch.indices || batch.numIndices < 3 || batch.numVerts == 0 || !staticBatch(batch))
			continue;
		const size_t vertexBytes = static_cast<size_t>(batch.numVerts) * sizeof(GuVertex);
		const size_t vertexOffset = alignGeometry(used, 64);
		if (vertexOffset + vertexBytes > kStaticGeometryLimit)
			continue;
		GuVertex* vertices = reinterpret_cast<GuVertex*>(s_frameGeometry + vertexOffset);
		for (unsigned int v = 0; v < batch.numVerts; ++v)
			makeVertex(batch, v, vertices[v], nullptr, nullptr, 0.0f, 0.0f, 1.0f, s_landNow, true);
		s_cachedBatches[i] = { batch.verts, vertexOffset };
		used = vertexOffset + vertexBytes;
		++cachedBatches;
	}
	s_staticGeometryEnd = alignGeometry(used, 64);
	platformWritebackDataCache(s_frameGeometry, s_staticGeometryEnd);
#if defined(MWPSP_PROFILE)
	{
		unsigned nonstatic = 0, overlimit = 0, cachedBytes = 0, skippedBytes = 0;
		for (unsigned int i = 0; i < s_cachedBatchCount; ++i)
		{
			const CellBatch& b = cell.batches[i];
			const size_t vb = static_cast<size_t>(b.numVerts) * sizeof(GuVertex);
			if (!s_cachedBatches[i].verts && b.verts)
			{
				if (!staticBatch(b)) ++nonstatic;
				else ++overlimit;
				skippedBytes += (unsigned)vb;
			}
			else if (s_cachedBatches[i].verts)
				cachedBytes += (unsigned)vb;
		}
		logf("psp renderer: static cache: %u non-static, %u over limit, %u KB cached, %u KB skipped",
			nonstatic, overlimit, cachedBytes / 1024, skippedBytes / 1024);
	}
#endif
	for (int c = 0; c < 4; ++c)
		s_cachedSide[c] = s_sideNow[c];
	for (int c = 0; c < 3; ++c)
		s_cachedLand[c] = s_landNow[c];
	s_cacheLightValid = true;
	logf("psp renderer: cached %u of %u static batches (%lu KB); %lu KB a frame left for animated draws",
		cachedBatches, s_cachedBatchCount, static_cast<unsigned long>(s_staticGeometryEnd / 1024),
		static_cast<unsigned long>((kFrameGeometryBytes - s_staticGeometryEnd) / 1024));
}

bool drawBatch(const Cell& cell, const CellBatch& batch, const float* transform = nullptr,
	const unsigned char* colors = nullptr, float alpha = 1.0f, const float* tint = nullptr,
	const PlatformTexture* overrideTexture = nullptr, bool useOverride = false,
	float extraUvU = 0.0f, float extraUvV = 0.0f, bool flipV = false, int cacheSlot = -1,
	bool writeBlendDepth = false)
{
	if (!batch.verts || !batch.indices || batch.numIndices < 3 || batch.numVerts == 0)
		return true;
	if (batch.numVerts > 65536)
		return false;
	float uvOffsetU = 0.0f, uvOffsetV = 0.0f;
	if (batch.flipFrames && batch.flipCols && batch.flipRows)
	{
		const unsigned int frame = pspUV::flipbookFrame(s_worldTime, batch.flipFrames, batch.flipFps);
		uvOffsetU = static_cast<float>(frame % batch.flipCols) / batch.flipCols;
		uvOffsetV = -static_cast<float>(frame / batch.flipCols) / batch.flipRows;
	}
	else if (batch.scrollU != 0.0f || batch.scrollV != 0.0f)
	{
		uvOffsetU = pspUV::scrollOffset(s_worldTime, batch.scrollU);
		uvOffsetV = pspUV::scrollOffset(s_worldTime, batch.scrollV);
	}
	else if (batch.flags & BATCH_SCROLL)
	{
		if (s_noDepthWrite)
			uvOffsetU = pspUV::scrollOffset(s_worldTime, 0.006f);
		else if (!s_waterFrameNow)
			uvOffsetU = pspUV::scrollOffset(s_worldTime, 0.04f);
	}
	uvOffsetU += extraUvU;
	uvOffsetV += extraUvV;
	if (batch.numIndices > kFrameGeometryBytes / sizeof(unsigned short))
		return false;
	const size_t vertexBytes = static_cast<size_t>(batch.numVerts) * sizeof(GuVertex);
	const size_t indexBytes = static_cast<size_t>(batch.numIndices) * sizeof(unsigned short);
	// Reuse expanded vertices. References may hide/show triangles by editing the live index buffer.
	const CachedBatch* cached = nullptr;
	if (s_cachedCell == &cell && cacheSlot >= 0 && static_cast<unsigned int>(cacheSlot) < s_cachedBatchCount
		&& static_cast<unsigned int>(cacheSlot) < kMaxCachedBatches)
	{
		const CachedBatch& entry = s_cachedBatches[cacheSlot];
		// (the cache bakes the current s_landNow tint; drawCellGeometry passes s_landNow as the tint, so requiring
		// !tint made every cached main-view batch miss and re-expand the whole cell every frame -- the 224 ms draw
		// seen on the PSP-3000 log)
		const bool sameTint = !tint || tint == s_landNow;
		if (entry.verts == batch.verts && uvOffsetU == 0.0f && uvOffsetV == 0.0f
			&& !transform && !colors && alpha >= 0.999f && sameTint && !flipV)
			cached = &entry;
	}
	const bool flipVNow = flipV || !isSpriteVertices(batch.verts);
	const bool copyIndices = batch.indices == s_sortedSpriteIndices || batch.indices == s_spriteIndices;
	const unsigned short* indices = batch.indices;
	size_t vertexOffset = cached ? cached->vertexOffset : alignGeometry(s_frameGeometryUsed, 64);
	std::uint32_t since = profNow();
	if (!cached)
	{
		const size_t bytes = copyIndices ? alignGeometry(vertexBytes, 16) + indexBytes : vertexBytes;
		if (bytes > kFrameGeometryBytes)
			return false;
		if (vertexOffset + bytes > kFrameGeometryBytes)
		{
			if (s_mapNoFlush)
				return true;
			pspFlushDrawList();
			if (s_staticGeometryEnd + bytes > kFrameGeometryBytes)
			{
				s_cachedCell = nullptr;
				s_staticGeometryEnd = 0;
			}
			vertexOffset = s_staticGeometryEnd;
		}
		GuVertex* vertices = reinterpret_cast<GuVertex*>(s_frameGeometry + vertexOffset);
		for (unsigned int i = 0; i < batch.numVerts; ++i)
			makeVertex(batch, i, vertices[i], transform, colors, uvOffsetU, uvOffsetV, alpha, tint, flipVNow);
		platformWritebackDataCache(vertices, vertexBytes);
		if (copyIndices)
		{
			void* indexCopy = s_frameGeometry + vertexOffset + alignGeometry(vertexBytes, 16);
			std::memcpy(indexCopy, indices, indexBytes);
			platformWritebackDataCache(indexCopy, indexBytes);
			indices = static_cast<const unsigned short*>(indexCopy);
		}
		s_frameGeometryUsed = vertexOffset + bytes;
		profAdd(PSP_RP_EXPAND, since);
	}
	GuVertex* vertices = reinterpret_cast<GuVertex*>(s_frameGeometry + vertexOffset);
#if MWPSP_DEBUG_BATCH_COLORS
	// Diagnostic: a flat colour per static batch (R = index low byte, G = index high byte), no texture, no blend, so a
	// screenshot's pixel names the geometry that covers it.
	{
		int index = -1;
		if (!cell.batches.empty() && &batch >= &cell.batches[0] && &batch < &cell.batches[0] + cell.batches.size())
			index = static_cast<int>(&batch - &cell.batches[0]);
		else if (!cell.shared.empty() && &batch >= &cell.shared[0] && &batch < &cell.shared[0] + cell.shared.size())
			index = static_cast<int>(cell.batches.size() + (&batch - &cell.shared[0]));
		if (index >= 0)
		{
			const std::uint32_t c = 0xFF000000u | ((index & 0xFF) << 0) | (((index >> 8) & 0xFF) << 8);
			for (unsigned int i = 0; i < batch.numVerts; ++i)
				vertices[i].color = c;
			platformWritebackDataCache(vertices, vertexBytes);
		}
	}
#endif
	const PlatformTexture* texture = useOverride ? overrideTexture : nullptr;
	if (!useOverride && batch.tex >= 0 && static_cast<size_t>(batch.tex) < cell.textures.size())
		texture = cell.textures[batch.tex];
	// (the water surface, once: what it is made of - a blended batch that never shows means its alpha, its texture or
	// its place in the queue, and this says which)
	static int waterLogged;
	if (waterLogged < 3 && !useOverride && batch.tex >= 0
		&& static_cast<size_t>(batch.tex) < cell.textureNames.size()
		&& cell.textureNames[batch.tex].compare(0, 6, "water_") == 0)
	{
		++waterLogged;
		logf("water batch: %lu verts, %lu indices, flags %lu, vert0 u %.3f v %.3f colour %08lx at %.1f %.1f %.1f, texture %s (%d)",
			(unsigned long)batch.numVerts, (unsigned long)batch.numIndices, (unsigned long)batch.flags,
			(double)vertices[0].u, (double)vertices[0].v,
			(unsigned long)vertices[0].color, (double)vertices[0].x, (double)vertices[0].y, (double)vertices[0].z,
			cell.textureNames[batch.tex].c_str(), texture && texture->data ? 1 : 0);
	}
	// (the water surface: a scrolling batch textured with the cell's water picture - water_water00 - takes the frame
	// due now, as the 3DS does, so the ripples change shape instead of one picture sliding)
	if (!s_noDepthWrite && !useOverride && s_waterFrameNow && (batch.flags & BATCH_SCROLL) && batch.tex >= 0
		&& static_cast<size_t>(batch.tex) < cell.textureNames.size())
	{
		const std::string& name = cell.textureNames[batch.tex];
		if (name.size() > 6 && name.compare(0, 6, "water_") == 0)
			texture = s_waterFrameNow;
	}
#if MWPSP_DEBUG_BATCH_COLORS
	texture = nullptr;
#endif
	pspReserveDrawList(512);
	setTexture(texture, batch);
#if MWPSP_DEBUG_BATCH_COLORS
	(void)writeBlendDepth;
	sceGuDisable(GU_BLEND);
	sceGuDisable(GU_ALPHA_TEST);
	sceGuDepthMask(GU_FALSE);
#else
	setBlend(batch, writeBlendDepth);
#endif
	// Match the inherited renderer: ordinary geometry needs a strict depth test;
	// only coplanar decals may pass at the depth already stored by their base mesh.
	sceGuDepthFunc((batch.flags & BATCH_DECAL) ? GU_GEQUAL : GU_GREATER);
	if (batch.flags & BATCH_TEST)
	{
		sceGuEnable(GU_ALPHA_TEST);
		sceGuAlphaFunc(GU_GREATER, batch.alphaRef, 0xFF);
	}
	else
		sceGuDisable(GU_ALPHA_TEST);
	if (batch.flags & BATCH_TWO_SIDED)
		sceGuDisable(GU_CULL_FACE);
	else
	{
		sceGuEnable(GU_CULL_FACE);
		// Match the inherited renderer's GPU_CULL_BACK_CCW front-face convention. (Tried GU_CW on the theory that the
		// GE's y-down viewport flips the winding: it culls the dock and the ground instead, so CCW is right here.)
		sceGuFrontFace(GU_CCW);
	}
	// GE PRIM has a 16-bit count. Split only between triangles.
	for (unsigned int first = 0; first < batch.numIndices;)
	{
		const unsigned int count = std::min<u32>(65532, batch.numIndices - first);
		pspReserveDrawList(128);
		sceGumDrawArray(GU_TRIANGLES,
			GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_INDEX_16BIT | GU_TRANSFORM_3D,
			count, indices + first, vertices);
		first += count;
	}
	profAdd(PSP_RP_STATE, since);
	return true;
}

float transparentDepth(const float center[3], const RenderCamera& camera)
{
	return (center[0] - camera.pos[0]) * s_cameraForward[0]
		+ (center[1] - camera.pos[1]) * s_cameraForward[1]
		+ (center[2] - camera.pos[2]) * s_cameraForward[2];
}

bool drawOrDefer(const Cell& cell, const CellBatch& batch, const RenderCamera& camera,
	const float center[3], const float* transform = nullptr, const unsigned char* colors = nullptr,
	float alpha = 1.0f, const float* tint = nullptr,
	const PlatformTexture* overrideTexture = nullptr, bool useOverride = false,
	float uvOffsetU = 0.0f, float uvOffsetV = 0.0f, bool isSprite = false, bool flipV = false,
	int cacheSlot = -1, bool writeBlendDepth = false)
{
	if (!batch.verts || !batch.indices || batch.numIndices < 3 || batch.numVerts == 0)
		return true;
	if (!(batch.flags & BATCH_BLEND) || (batch.flags & BATCH_DECAL))
		return drawBatch(cell, batch, transform, colors, alpha, tint, overrideTexture, useOverride, uvOffsetU, uvOffsetV,
			flipV, cacheSlot, writeBlendDepth);
	if (s_transparentCount >= kMaxTransparentDraws)
	{
		if (!s_transparentOverflowLogged)
		{
			logf("psp renderer: transparent draw queue exceeded %u entries", kMaxTransparentDraws);
			s_transparentOverflowLogged = true;
		}
		return false;
	}
	TransparentDraw& item = s_transparent[s_transparentCount++];
	item.cell = &cell;
	item.batch = batch;
	item.hasTransform = transform != nullptr;
	if (transform)
		std::memcpy(item.transform, transform, sizeof(item.transform));
	item.colors = colors;
	item.alpha = alpha;
	item.hasTint = tint != nullptr;
	if (tint)
		std::memcpy(item.tint, tint, sizeof(item.tint));
	item.texture = overrideTexture;
	item.useTexture = useOverride;
	item.isSprite = isSprite;
	item.flipV = flipV;
	item.writeBlendDepth = writeBlendDepth;
	item.depth = transparentDepth(center, camera);
	item.uvOffsetU = uvOffsetU;
	item.uvOffsetV = uvOffsetV;
	item.cacheSlot = cacheSlot;
	return true;
}

struct WorldView
{
	const RenderCamera& camera;
	float planes[5][3];
	float farPlane;
	float farReach;

	WorldView(const RenderCamera& camera, float fovDegrees, float farPlane)
		: camera(camera), farPlane(farPlane)
	{
		const float sy = std::sin(camera.yaw), cy = std::cos(camera.yaw);
		const float sp = std::sin(camera.pitch), cp = std::cos(camera.pitch);
		const float right[3] = { cy, -sy, 0.0f }, up[3] = { -sy * sp, -cy * sp, cp };
		const float vertical = std::tan(fovDegrees * (GU_PI / 360.0f)) * 1.05f;
		const float horizontal = vertical * (480.0f / 272.0f);
		farReach = farPlane * std::sqrt(1.0f + horizontal * horizontal + vertical * vertical);
		for (int k = 0; k < 3; ++k)
		{
			planes[0][k] = s_cameraForward[k] * horizontal + right[k];
			planes[1][k] = s_cameraForward[k] * horizontal - right[k];
			planes[2][k] = s_cameraForward[k] * vertical + up[k];
			planes[3][k] = s_cameraForward[k] * vertical - up[k];
			planes[4][k] = -s_cameraForward[k];
		}
	}

	bool visible(const float lo[3], const float hi[3]) const
	{
		for (int plane = 0; plane < 5; ++plane)
		{
			float distance = plane == 4 ? farPlane : 0.0f;
			for (int k = 0; k < 3; ++k)
			{
				const float n = planes[plane][k];
				distance += ((n >= 0.0f ? hi[k] : lo[k]) - camera.pos[k]) * n;
			}
			if (distance < -2.0f)
				return false;
		}
		return true;
	}
};

int drawCellGeometry(const Cell& cell, const WorldView& view, const World* world, bool decals)
{
	int draws = 0;
	// (the order by texture, and nothing entirely past the fog: a batch whose nearest point is beyond the fog's end is
	// already the fog colour, and expanding its vertices every frame was part of the town's draw cost)
	const bool ordered = cell.drawOrder.size() == cell.batches.size();
	const float fogLimit = cell.fogEnd > 0.0f ? cell.fogEnd + 512.0f : 0.0f;
	for (std::size_t k = 0; k < cell.batches.size(); ++k)
	{
		const std::size_t i = ordered ? cell.drawOrder[k] : k;
		const CellBatch& batch = cell.batches[i];
#if MWPSP_NO_TERRAIN
		if (!decals && batch.flags == BATCH_TWO_SIDED && batch.numVerts == 289 && batch.tex >= 0
			&& static_cast<size_t>(batch.tex) < cell.textureNames.size()
			&& cell.textureNames[batch.tex].compare(0, 6, "tx_bc_") == 0)
			continue;
#endif
		if (bool(batch.flags & BATCH_DECAL) != decals || !view.visible(batch.bmin, batch.bmax))
			continue;
		if (fogLimit > 0.0f)
		{
			float d2 = 0.0f;
			for (int a = 0; a < 3; ++a)
			{
				const float v = view.camera.pos[a] < batch.bmin[a] ? batch.bmin[a] - view.camera.pos[a]
					: view.camera.pos[a] > batch.bmax[a] ? view.camera.pos[a] - batch.bmax[a] : 0.0f;
				d2 += v * v;
			}
			if (d2 > fogLimit * fogLimit)
				continue;
		}
		const float center[3] = { (batch.bmin[0] + batch.bmax[0]) * 0.5f,
			(batch.bmin[1] + batch.bmax[1]) * 0.5f, (batch.bmin[2] + batch.bmax[2]) * 0.5f };
		if (!drawOrDefer(cell, batch, view.camera, center, nullptr, nullptr, 1.0f, s_landNow, nullptr, false, 0.0f, 0.0f,
			false, false, static_cast<int>(i)))
			return -1;
		if (batch.numIndices >= 3 && batch.verts && batch.indices)
			++draws;
	}
	if (decals)
		return draws;
	for (const SharedPlace& place : cell.places)
	{
		if (!view.visible(place.bmin, place.bmax) || place.model >= cell.models.size())
			continue;
		if (world && place.ref >= 0
			&& (static_cast<size_t>(place.ref) >= world->refs.size()
				|| world->refs[place.ref].at >= 0 || !world->refs[place.ref].visible()))
			continue;
		if (place.maxDist > 0.0f)
		{
			float d2 = 0.0f;
			for (int k = 0; k < 3; ++k)
			{
				const float p = view.camera.pos[k];
				const float distance = std::max(place.bmin[k] - p, std::max(p - place.bmax[k], 0.0f));
				d2 += distance * distance;
			}
			if (d2 > place.maxDist * place.maxDist)
				continue;
		}
		const SharedModel& model = cell.models[place.model];
		if (!model.colors || model.numVerts == 0)
			continue;
		const size_t placeIndex = &place - cell.places.data();
		const size_t colorSet = model.sets == 1 ? 0 : placeIndex - model.firstPlace;
		if (colorSet >= model.sets)
			continue;
		const unsigned char* placeColors = model.colors + colorSet * model.numVerts * 4;
		const float center[3] = { (place.bmin[0] + place.bmax[0]) * 0.5f,
			(place.bmin[1] + place.bmax[1]) * 0.5f, (place.bmin[2] + place.bmax[2]) * 0.5f };
		for (unsigned int i = model.firstBatch; i < model.firstBatch + model.numBatches; ++i)
		{
			const CellBatch& batch = cell.shared[i];
			if (batch.colorAt > model.numVerts || batch.numVerts > model.numVerts - batch.colorAt)
				continue;
			if (!drawOrDefer(cell, batch, view.camera, center, place.m, placeColors + batch.colorAt * 4,
				1.0f, s_landNow))
				return -1;
			if (batch.numIndices >= 3 && batch.verts && batch.indices)
				++draws;
		}
	}
	return draws;
}

constexpr float kExteriorCellUnits = 8192.0f, kSeaTileUnits = 1024.0f;

int drawExteriorFallback(const Cell& here, const World& world, const WorldView& view, bool water)
{
	// All cells intersecting the projection, including its diagonal at the far corners.
	const int radius = static_cast<int>(std::ceil(view.farReach / kExteriorCellUnits));
	const int centerX = static_cast<int>(std::floor(view.camera.pos[0] / kExteriorCellUnits));
	const int centerY = static_cast<int>(std::floor(view.camera.pos[1] / kExteriorCellUnits));
	const PlatformTexture* waterTexture = s_waterFrameNow;
	std::uint32_t waterColor = 0xB3CBC5C5u;
	if (water)
	{
		for (const LoadedCell* loaded : world.loaded)
		{
			if (!loaded)
				continue;
			for (const CellBatch& batch : loaded->cell.batches)
			{
				if (!(batch.flags & BATCH_SCROLL) || batch.tex < 0
					|| static_cast<size_t>(batch.tex) >= loaded->cell.textureNames.size()
					|| loaded->cell.textureNames[batch.tex].compare(0, 6, "water_") != 0
					|| !batch.verts || !batch.numVerts)
					continue;
				if (!waterTexture)
					waterTexture = loaded->cell.textures[batch.tex];
				GuVertex sample{};
				makeVertex(batch, 0, sample, nullptr, nullptr, 0.0f, 0.0f);
				waterColor = sample.color;
				break;
			}
			if (waterTexture)
				break;
		}
	}
	// The sea uses one repeat per tile, as in the converted exterior. Reuse CPU scratch after each batch expansion.
	SpriteSource* vertices = s_seaVertices;
	alignas(64) static unsigned short indices[kSeaTilesPerSide * kSeaTilesPerSide * 6];
	static bool indicesReady;
	if (water && !indicesReady)
	{
		for (unsigned int tile = 0; tile < kSeaTilesPerSide * kSeaTilesPerSide; ++tile)
		{
			const unsigned short base = tile * 4;
			const unsigned short quad[] = { base, u16(base + 1), u16(base + 2), base, u16(base + 2), u16(base + 3) };
			std::memcpy(indices + tile * 6, quad, sizeof(quad));
		}
		platformWritebackDataCache(indices, sizeof(indices));
		indicesReady = true;
	}
	int draws = 0;
	for (int gy = centerY - radius; gy <= centerY + radius; ++gy)
		for (int gx = centerX - radius; gx <= centerX + radius; ++gx)
		{
			const int index = world.gridCell(gx, gy);
			if (index >= 0 && world.cells[index].live)
				continue;
			// A loaded cell's detailed geometry (terrain included) is drawn by drawCellGeometry. Its coarse stand-in must
			// not be drawn over it: at the cell's border the two surfaces differ by a few units, and the coarse one wins
			// the depth test wherever it sits above, covering the detailed ground with big untextured triangles.
			bool loadedHere = false;
			for (const LoadedCell* l : world.loaded)
				if (l && l->index >= 0 && world.cells[l->index].gx == gx && world.cells[l->index].gy == gy)
				{
					loadedHere = true;
					break;
				}
			if (loadedHere)
				continue;
#if defined(MWPSP_PROFILE)
			static bool loggedFallback;
			if (!loggedFallback && !water)
			{
				logf("fallback terrain: drawing cell %d,%d (index %d, center %d,%d)", gx, gy, index, centerX, centerY);
				if (std::abs(gx - centerX) <= 1 && std::abs(gy - centerY) <= 1)
					loggedFallback = true;
			}
#endif
			CellBatch batch{};
			if (!water)
			{
				// (the 3x3 around the camera is the detailed streamed area: its cells' own terrain is drawn, and a coarse
				// stand-in there only competes with it in depth)
				if (std::abs(gx - centerX) <= 1 && std::abs(gy - centerY) <= 1)
					continue;
				if (!distantTerrainBatch(gx, gy, batch) || !view.visible(batch.bmin, batch.bmax))
					continue;
			}
			else
			{
				const float x = gx * kExteriorCellUnits, y = gy * kExteriorCellUnits, z = here.waterZ;
				const float lo[3] = { x, y, z }, hi[3] = { x + kExteriorCellUnits, y + kExteriorCellUnits, z };
				if (!view.visible(lo, hi))
					continue;
				for (unsigned int row = 0; row < kSeaTilesPerSide; ++row)
					for (unsigned int col = 0; col < kSeaTilesPerSide; ++col)
					{
						const float a = x + col * kSeaTileUnits, b = y + row * kSeaTileUnits;
						SpriteSource* v = vertices + (row * kSeaTilesPerSide + col) * 4;
						v[0] = { a, b, z, 0.0f, 1.0f, waterColor };
						v[1] = { a + kSeaTileUnits, b, z, 1.0f, 1.0f, waterColor };
						v[2] = { a + kSeaTileUnits, b + kSeaTileUnits, z, 1.0f, 0.0f, waterColor };
						v[3] = { a, b + kSeaTileUnits, z, 0.0f, 0.0f, waterColor };
					}
				batch.tex = -1;
				batch.flags = BATCH_BLEND | BATCH_TWO_SIDED | BATCH_SCROLL;
				batch.verts = vertices;
				batch.indices = indices;
				batch.numVerts = kSeaTilesPerSide * kSeaTilesPerSide * 4;
				batch.numIndices = kSeaTilesPerSide * kSeaTilesPerSide * 6;
			}
			if (!drawBatch(here, batch, nullptr, nullptr, 1.0f, s_landNow, waterTexture, water))
				return -1;
			++draws;
			// (the cell's big objects - buildings, walls, towers - as the converter simplified them: with the coarse land
			// they are what makes a distant village look like a village instead of a bare hillside. A neighbour's
			// simplified buildings can overlap the loaded cell at the border and cover it with untextured polygons:
			// leave the 3x3 cells around the camera to the detailed cells, and draw only the farther silhouettes.)
			if (!water && (std::abs(gx - centerX) > 1 || std::abs(gy - centerY) > 1))
				for (const DistantCell& distant : distantCells())
					if (distant.gx == gx && distant.gy == gy && distant.statics.verts && distant.statics.numIndices >= 3
						&& view.visible(distant.statics.bmin, distant.statics.bmax))
					{
						if (!drawBatch(here, distant.statics, nullptr, nullptr, 1.0f, s_landNow))
							return -1;
						++draws;
						break;
					}
		}
	return draws;
}

void transformPoint(const float transform[12], const float point[3], float out[3])
{
	for (int row = 0; row < 3; ++row)
		out[row] = transform[row * 4] * point[0] + transform[row * 4 + 1] * point[1]
			+ transform[row * 4 + 2] * point[2] + transform[row * 4 + 3];
}

#if !MWPSP_NO_TRANSPARENT
bool drawTransparentQueue()
{
	for (unsigned int i = 0; i < s_transparentCount; ++i)
		s_transparentOrder[i] = static_cast<unsigned short>(i);
	std::sort(s_transparentOrder, s_transparentOrder + s_transparentCount,
		[](unsigned short a, unsigned short b) {
			const float da = s_transparent[a].depth, db = s_transparent[b].depth;
			return da != db ? da > db : a < b;
		});
	for (unsigned int i = 0; i < s_transparentCount; ++i)
	{
		const TransparentDraw& item = s_transparent[s_transparentOrder[i]];
		if (item.isSprite && item.useTexture)
		{
			const PlatformTexture* texture = item.texture;
			const std::uint32_t flags = item.batch.flags;
			unsigned int count = 0;
			while (i + count < s_transparentCount && count < 100)
			{
				const TransparentDraw& next = s_transparent[s_transparentOrder[i + count]];
				if (!next.isSprite || next.texture != texture || next.batch.flags != flags || !next.useTexture)
					break;
				const unsigned int v = count * 4, ix = count * 6;
				std::memcpy(&s_sortedSpriteVertices[v], next.batch.verts, 4 * sizeof(SpriteSource));
				const unsigned short indices[6] = { static_cast<unsigned short>(v), static_cast<unsigned short>(v+1),
					static_cast<unsigned short>(v+2), static_cast<unsigned short>(v), static_cast<unsigned short>(v+2),
					static_cast<unsigned short>(v+3) };
				std::memcpy(&s_sortedSpriteIndices[ix], indices, sizeof(indices));
				++count;
			}
			CellBatch batch = item.batch;
			batch.numVerts = count * 4;
			batch.numIndices = count * 6;
			batch.verts = s_sortedSpriteVertices;
			batch.indices = s_sortedSpriteIndices;
			if (!drawBatch(*item.cell, batch, nullptr, nullptr, 1.0f, nullptr, texture, true))
				return false;
			i += count - 1;
			continue;
		}
		if (!drawBatch(*item.cell, item.batch, item.hasTransform ? item.transform : nullptr, item.colors,
			item.alpha, item.hasTint ? item.tint : nullptr, item.texture, item.useTexture,
			item.uvOffsetU, item.uvOffsetV, item.flipV, item.cacheSlot, item.writeBlendDepth))
			return false;
	}
	s_transparentCount = 0;
	return true;
}
#endif

bool drawActors(World& world, const RenderCamera& camera, const WorldView& view, PlayerBody* playerBody)
{
#if defined(MWPSP_PROFILE)
	static bool loggedActorVerts;
	if (!loggedActorVerts)
	{
		loggedActorVerts = true;
		int meshes = 0, verts = 0, indices = 0;
		for (LoadedCell* loaded : world.loaded)
			if (loaded)
				for (const Actor& actor : loaded->actors.actors)
					for (const ActorMesh& mesh : actor.meshes)
					{
						++meshes;
						verts += mesh.numVerts;
						indices += mesh.numIndices;
					}
		logf("actor mesh budget: %d meshes, %d verts, %d indices", meshes, verts, indices);
	}
#endif
	constexpr float actorDistance = 4000.0f;
	const float actorDistance2 = actorDistance * actorDistance;
	for (LoadedCell* loaded : world.loaded)
	{
		if (!loaded)
			continue;
		for (Actor& actor : loaded->actors.actors)
		{
			if (actor.ref < 0 || static_cast<size_t>(actor.ref) >= world.refs.size()
				|| !world.refs[actor.ref].visible())
				continue;
			const float dx = actor.place[3] - camera.pos[0];
			const float dy = actor.place[7] - camera.pos[1];
			if (dx * dx + dy * dy > actorDistance2)
				continue;
			// (behind or beside the view: its meshes were all expanded on the CPU first and thrown away by the GE. In the
			// town square a dozen people around the player cost 20 ms of expansion a frame, most of it out of sight)
			{
				const float lo[3] = { actor.place[3] - 110.0f, actor.place[7] - 110.0f, actor.place[11] - 60.0f };
				const float hi[3] = { actor.place[3] + 110.0f, actor.place[7] + 110.0f, actor.place[11] + 240.0f };
				if (!view.visible(lo, hi))
					continue;
			}
			if (!actor.deformed || actor.skinSerial != actor.poseSerial || actor.frozen)
			{
				std::uint32_t since = profNow();
				actorDeform(loaded->actors, actor);
				profAdd(PSP_RP_DEFORM, since);
				actor.deformed = true;
			}
			for (ActorMesh& mesh : actor.meshes)
			{
				if (((mesh.flags & ACTOR_MESH_WEAPON) && !actor.showWeapon) || !actorMeshShown(actor, mesh))
					continue;
				CellBatch batch{};
				batch.tex = mesh.tex;
				batch.flags = mesh.flags & (BATCH_BLEND | BATCH_TEST | BATCH_TWO_SIDED | BATCH_CLAMP | BATCH_ADDITIVE);
				batch.alphaRef = mesh.alphaRef;
				batch.numVerts = mesh.numVerts;
				batch.numIndices = mesh.numIndices;
				batch.verts = mesh.verts;
				batch.indices = mesh.indices;
				batch.stride = 24;
				float transform[12];
				actorMeshMatrix(actor, mesh, transform);
				const float alpha = actor.alpha * actorMeshFade(actor, mesh);
				if (alpha < 0.999f)
					batch.flags |= BATCH_BLEND;
				const float center[3] = { transform[3], transform[7], transform[11] };
				if (!drawOrDefer(loaded->cell, batch, camera, center, transform, nullptr, alpha,
					nullptr, nullptr, false, 0.0f, 0.0f, false, false, -1, mesh.zwrite && alpha >= 0.999f))
					return false;
			}
		}
	}
	if (playerBody && playerBody->ready && !playerBody->set.actors.empty())
	{
		Actor& actor = playerBody->set.actors[0];
		if (!actor.deformed || actor.skinSerial != actor.poseSerial || actor.frozen)
		{
			actorDeform(playerBody->set, actor);
			actor.deformed = true;
		}
		const Cell& textureCell = world.here();
		for (ActorMesh& mesh : actor.meshes)
		{
			if (((mesh.flags & ACTOR_MESH_WEAPON) && !actor.showWeapon) || !actorMeshShown(actor, mesh))
				continue;
			CellBatch batch{};
			batch.tex = mesh.tex;
			batch.flags = mesh.flags & (BATCH_BLEND | BATCH_TEST | BATCH_TWO_SIDED | BATCH_CLAMP | BATCH_ADDITIVE);
			batch.alphaRef = mesh.alphaRef;
			batch.numVerts = mesh.numVerts;
			batch.numIndices = mesh.numIndices;
			batch.verts = mesh.verts;
			batch.indices = mesh.indices;
			batch.stride = 24;
			float transform[12];
			actorMeshMatrix(actor, mesh, transform);
			const float alpha = actor.alpha * actorMeshFade(actor, mesh);
			if (alpha < 0.999f)
				batch.flags |= BATCH_BLEND;
			const float center[3] = { transform[3], transform[7], transform[11] };
			const PlatformTexture* texture = mesh.tex >= 0 && static_cast<size_t>(mesh.tex) < playerBody->textures.size()
				? playerBody->textures[mesh.tex] : nullptr;
			if (!drawOrDefer(textureCell, batch, camera, center, transform, nullptr, alpha, nullptr,
				texture, true, 0.0f, 0.0f, false, false, -1, mesh.zwrite && alpha >= 0.999f))
				return false;
		}
	}
	return true;
}

void multiply34(const float a[12], const float b[12], float out[12])
{
	float result[12];
	for (int row = 0; row < 3; ++row)
	{
		for (int col = 0; col < 3; ++col)
			result[row * 4 + col] = a[row * 4] * b[col] + a[row * 4 + 1] * b[4 + col]
				+ a[row * 4 + 2] * b[8 + col];
		result[row * 4 + 3] = a[row * 4] * b[3] + a[row * 4 + 1] * b[7]
			+ a[row * 4 + 2] * b[11] + a[row * 4 + 3];
	}
	std::memcpy(out, result, sizeof(result));
}

void rotationX(float angle, float out[12])
{
	const float c = std::cos(angle), s = std::sin(angle);
	const float matrix[12] = { 1, 0, 0, 0, 0, c, -s, 0, 0, s, c, 0 };
	std::memcpy(out, matrix, sizeof(matrix));
}

void rotationY(float angle, float out[12])
{
	const float c = std::cos(angle), s = std::sin(angle);
	const float matrix[12] = { c, 0, s, 0, 0, 1, 0, 0, -s, 0, c, 0 };
	std::memcpy(out, matrix, sizeof(matrix));
}

void rotationZ(float angle, float out[12])
{
	const float c = std::cos(angle), s = std::sin(angle);
	const float matrix[12] = { c, -s, 0, 0, s, c, 0, 0, 0, 0, 1, 0 };
	std::memcpy(out, matrix, sizeof(matrix));
}

void doorTransform(const Ref& ref, float out[12])
{
	const float identity[12] = { 1, 0, 0, ref.pos[0], 0, 1, 0, ref.pos[1], 0, 0, 1, ref.pos[2] };
	float x[12], y[12], z[12], swing[12];
	rotationX(-ref.rot[0], x);
	rotationY(-ref.rot[1], y);
	rotationZ(-ref.rot[2], z);
	rotationZ(-ref.doorAngle, swing);
	float transform[12], next[12];
	std::memcpy(transform, identity, sizeof(transform));
	multiply34(transform, x, next); std::memcpy(transform, next, sizeof(transform));
	multiply34(transform, y, next); std::memcpy(transform, next, sizeof(transform));
	multiply34(transform, z, next); std::memcpy(transform, next, sizeof(transform));
	multiply34(transform, swing, next); std::memcpy(transform, next, sizeof(transform));
	const float scale[12] = { ref.scale, 0, 0, 0, 0, ref.scale, 0, 0, 0, 0, ref.scale, 0 };
	multiply34(transform, scale, out);
}

bool drawDoors(World& world, const RenderCamera& camera, float maxDistance = 7168.0f)
{
	const float doorDistance2 = maxDistance * maxDistance;
	for (LoadedCell* loaded : world.loaded)
	{
		if (!loaded)
			continue;
		for (const DoorMesh& door : loaded->cell.doors)
		{
			if (door.ref < 0 || static_cast<size_t>(door.ref) >= world.refs.size())
				continue;
			const Ref& ref = world.refs[door.ref];
			if (!ref.visible())
				continue;
			const float dx = ref.pos[0] - camera.pos[0];
			const float dy = ref.pos[1] - camera.pos[1];
			const float dz = ref.pos[2] - camera.pos[2];
			if (dx * dx + dy * dy + dz * dz > doorDistance2)
				continue;
			float transform[12];
			doorTransform(ref, transform);
			for (const CellBatch& batch : door.batches)
			{
				const float objectCenter[3] = { (batch.bmin[0] + batch.bmax[0]) * 0.5f,
					(batch.bmin[1] + batch.bmax[1]) * 0.5f, (batch.bmin[2] + batch.bmax[2]) * 0.5f };
				float center[3];
				transformPoint(transform, objectCenter, center);
				if (!drawOrDefer(loaded->cell, batch, camera, center, transform, nullptr, 1.0f, s_landNow))
					return false;
			}
		}
	}
	return true;
}

#if !MWPSP_NO_SKY
bool drawSky(const Cell& cell, World& world, const RenderCamera& camera)
{
	if (cell.sky.empty() || world.underWater(camera.pos[2]))
		return true;
	sceGuDisable(GU_DEPTH_TEST);
	const float centered[12] = { 1, 0, 0, camera.pos[0], 0, 1, 0, camera.pos[1], 0, 0, 1, camera.pos[2] };
	const bool layered = cell.sky.size() >= 2 && cell.sky[1].tex < 0 && (cell.sky[1].flags & BATCH_BLEND);
	for (size_t i = 0; i < cell.sky.size(); ++i)
	{
		float tint[3] = { 1.0f, 1.0f, 1.0f };
		const float* tintPtr = nullptr;
		if (layered && world.game.hasWeather && i < 2)
		{
			const int channel = i == 0 ? 1 : 0; // horizon/fog dome, then overhead/sky dome
			for (int c = 0; c < 3; ++c)
				tint[c] = world.weatherColour(channel, c);
			tintPtr = tint;
		}
		else if (layered && world.game.hasWeather && i >= 2)
		{
			for (int c = 0; c < 3; ++c)
				tint[c] = world.weatherColour(1, c) + 0.13f;
			tintPtr = tint;
		}
		s_noDepthWrite = true;
		const bool ok = drawBatch(cell, cell.sky[i], centered, nullptr, 1.0f, tintPtr);
		s_noDepthWrite = false;
		if (!ok)
		{
			sceGuEnable(GU_DEPTH_TEST);
			return false;
		}
	}
	sceGuEnable(GU_DEPTH_TEST);
	return true;
}
#endif

void effectPlace(const World& world, const RenderState::Vfx& visual, const FpPiece& piece, float out[12])
{
	const float translated[12] = { 1, 0, 0, visual.pos[0], 0, 1, 0, visual.pos[1], 0, 0, 1, visual.pos[2] };
	std::memcpy(out, translated, sizeof(translated));
	if (visual.world && visual.follow >= 0 && static_cast<size_t>(visual.follow) < world.refs.size())
	{
		float x[12], y[12], next[12];
		rotationX(-world.refs[visual.follow].rot[0], x);
		rotationY(-world.refs[visual.follow].rot[1], y);
		multiply34(out, x, next); std::memcpy(out, next, sizeof(next));
		multiply34(out, y, next); std::memcpy(out, next, sizeof(next));
	}
	float z[12], next[12];
	rotationZ(-visual.yaw, z);
	multiply34(out, z, next); std::memcpy(out, next, sizeof(next));
	const float grow = visual.scale * (piece.length > 0.0f
		? 1.0f : 0.6f + 0.4f * std::min(1.0f, visual.age / 0.25f));
	const float scale[12] = { grow, 0, 0, 0, 0, grow, 0, 0, 0, 0, grow, 0 };
	multiply34(out, scale, next); std::memcpy(out, next, sizeof(next));
}

const PlatformTexture* effectTexture(Session& session, int effect, bool overrideTexture,
	const PlatformTexture* own)
{
	if (!overrideTexture || effect < 0) return own;
	auto name = session.w.game.firstPerson.ptex.find(effect);
	if (name == session.w.game.firstPerson.ptex.end() || name->second.empty()) return own;
	auto cached = session.skyTextures.find(name->second);
	if (cached != session.skyTextures.end()) return cached->second ? cached->second : own;
	PlatformTexture* texture = session.w.textures.acquire(session.w.dataDir, name->second);
	session.skyTextures[name->second] = texture;
	return texture ? texture : own;
}

bool drawEffectMeshes(const Cell& cell, Session& session, const RenderCamera& camera)
{
	World& world = session.w;
	for (RenderState::Vfx& visual : session.vfx)
	{
		const float dx = visual.pos[0] - camera.pos[0], dy = visual.pos[1] - camera.pos[1], dz = visual.pos[2] - camera.pos[2];
		const float range = visual.world ? RenderState::kWorldFxRange : RenderState::kVfxRange;
		if (dx * dx + dy * dy + dz * dz > range * range)
			continue;
		FpPiece* piece = session.vm.piece(world, visual.piece);
		if (!piece)
			continue;
		float base[12];
		effectPlace(world, visual, *piece, base);
		const float age = visual.loop && piece->length > 0.0f ? std::fmod(visual.age, piece->length) : visual.age;
		const float trackTime = visual.loop && piece->length > 0.0f ? age : visual.age;
		for (ActorMesh& mesh : piece->meshes)
		{
			if (!mesh.sprites.empty())
			{
				// MW3DS stores one emission record per loop cycle: birth, position, velocity, life, size.
				// Keep the PSP's per-frame work bounded and append geometry until the shared sprite cap.
				if (mesh.tex < 0 || static_cast<size_t>(mesh.tex) >= piece->textures.size())
					continue;
				const float cycle = visual.loop && piece->length > 0.0f ? std::fmod(visual.age, piece->length) : visual.age;
				for (size_t r = 0; r + 9 <= mesh.sprites.size() && s_spriteCount < kMaxParticleSprites; r += 9)
				{
					const float* p = &mesh.sprites[r];
					float particleAge = cycle - p[0];
					if (visual.loop && particleAge < 0.0f) particleAge += piece->length;
					if (particleAge < 0.0f || particleAge >= p[7] || p[7] <= 0.0f) continue;
					float local[3];
					for (int a = 0; a < 3; ++a) local[a] = p[1+a] + p[4+a]*particleAge + 0.5f*mesh.spriteAccel[a]*particleAge*particleAge;
					float center[3]; transformPoint(base, local, center);
					float half = p[8] * visual.scale;
					if (mesh.spriteGrow > 0.0f && particleAge < mesh.spriteGrow) half *= particleAge / mesh.spriteGrow;
					if (mesh.spriteFade > 0.0f && p[7] - particleAge < mesh.spriteFade) half *= (p[7] - particleAge) / mesh.spriteFade;
					if (half <= 0.001f) continue;
					std::uint32_t color = mesh.spriteKeyC.empty() ? 0xFFFFFFFFu : mesh.spriteKeyC[0];
					float f = particleAge / p[7];
					for (size_t k = 0; k + 1 < mesh.spriteKeyT.size() && k + 1 < mesh.spriteKeyC.size(); ++k)
						if (f >= mesh.spriteKeyT[k]) { float t0=mesh.spriteKeyT[k], t1=mesh.spriteKeyT[k+1]; float w=t1>t0?std::min(1.0f,(f-t0)/(t1-t0)):1.0f; color=0; for(int ch=0;ch<4;++ch){float x0=(mesh.spriteKeyC[k]>>(8*ch))&255, x1=(mesh.spriteKeyC[k+1]>>(8*ch))&255; color |= static_cast<std::uint32_t>(x0+(x1-x0)*w)<<(8*ch);} }
					const unsigned int q=s_spriteCount++, v=q*4, ix=q*6;
					float right[3]={std::cos(camera.yaw),-std::sin(camera.yaw),0}, up[3]={std::sin(camera.yaw)*std::sin(camera.pitch),std::cos(camera.yaw)*std::sin(camera.pitch),std::cos(camera.pitch)};
					const float signs[4][2]={{-1,-1},{1,-1},{1,1},{-1,1}};
					for(unsigned int c=0;c<4;++c){SpriteSource& out=s_spriteVertices[v+c]; out.u=(c==1||c==2)?1:0; out.v=(c>=2)?1:0; out.color=color; out.x=center[0]+half*(right[0]*signs[c][0]+up[0]*signs[c][1]); out.y=center[1]+half*(right[1]*signs[c][0]+up[1]*signs[c][1]); out.z=center[2]+half*(right[2]*signs[c][0]+up[2]*signs[c][1]);}
					const unsigned short inds[6]={static_cast<unsigned short>(v),static_cast<unsigned short>(v+1),static_cast<unsigned short>(v+2),static_cast<unsigned short>(v),static_cast<unsigned short>(v+2),static_cast<unsigned short>(v+3)}; std::memcpy(&s_spriteIndices[ix],inds,sizeof(inds));
					CellBatch sprite{}; sprite.tex=mesh.tex; sprite.flags=BATCH_BLEND|BATCH_TEST|BATCH_TWO_SIDED|BATCH_CLAMP|(mesh.flags&BATCH_ADDITIVE); sprite.numVerts=4; sprite.numIndices=6; sprite.verts=&s_spriteVertices[v]; sprite.indices=&s_spriteIndices[ix]; sprite.stride=sizeof(GuVertex); sprite.uvScale[0]=sprite.uvScale[1]=1.0f;
					const PlatformTexture* texture = effectTexture(session, visual.effect, mesh.fx, piece->textures[mesh.tex]);
					if (!drawOrDefer(cell,sprite,camera,center,nullptr,nullptr,1.0f,nullptr,texture,true,0.0f,0.0f,true)) return false;
				}
				continue;
			}
			float transform[12];
			if (!pspEffectRender::trackMatrix(mesh.track.data(), mesh.track.size() / 12, mesh.radius,
				mesh.billboard, base, age, camera.yaw, camera.pitch, transform))
				continue;
			CellBatch batch{};
			batch.tex = mesh.tex;
			batch.flags = mesh.flags & (BATCH_BLEND | BATCH_TEST | BATCH_TWO_SIDED | BATCH_CLAMP | BATCH_ADDITIVE);
			batch.alphaRef = mesh.alphaRef;
			batch.numVerts = mesh.numVerts;
			batch.numIndices = mesh.numIndices;
			batch.verts = mesh.verts;
			batch.indices = mesh.indices;
			batch.stride = 24;
			float alpha = 1.0f, uvU = 0.0f, uvV = 0.0f;
			if (!mesh.alphaTrack.empty())
			{
				const size_t count = mesh.alphaTrack.size();
				const size_t frame = pspEffectRender::frame(trackTime, kVfxFps, count, visual.loop);
				alpha = mesh.alphaTrack[frame];
			}
			if (!mesh.uvTrack.empty())
			{
				const size_t count = mesh.uvTrack.size() / 2;
				const size_t frame = pspEffectRender::frame(trackTime, kVfxFps, count, visual.loop);
				uvU = mesh.uvTrack[frame * 2];
				uvV = -mesh.uvTrack[frame * 2 + 1];
			}
			if (mesh.flipFrames && mesh.flipCols && mesh.flipRows)
			{
				const int frame = static_cast<int>(pspEffectRender::frame(visual.age, mesh.flipFps, mesh.flipFrames, visual.loop));
				uvU = static_cast<float>(frame % mesh.flipCols) / mesh.flipCols;
				uvV = -static_cast<float>(frame / mesh.flipCols) / mesh.flipRows;
			}
			if (alpha < 0.999f)
				batch.flags |= BATCH_BLEND;
			if (!mesh.pathFrames.empty())
			{
				const size_t frame = pspEffectRender::frame(visual.age, mesh.pathFps, mesh.pathFrames.size(), false);
				batch.verts = mesh.pathFrames[frame];
			}
			const PlatformTexture* texture = mesh.tex >= 0 && static_cast<size_t>(mesh.tex) < piece->textures.size()
				? piece->textures[mesh.tex] : nullptr;
			texture = effectTexture(session, visual.effect, mesh.fx, texture);
			const float center[3] = { transform[3], transform[7], transform[11] };
			if (!drawOrDefer(cell, batch, camera, center, transform, nullptr, alpha, nullptr, texture, true, uvU, uvV))
				return false;
		}
	}
	// Creature spray state is simulated by Session in bone/world space. Draw only visible refs in range;
	// the live list is already age-advanced and bounded per creature by updateCreatureFx.
	for (auto& entry : session.creatureFx)
	{
		const int refIndex = entry.first;
		if (refIndex < 0 || static_cast<size_t>(refIndex) >= world.refs.size()) continue;
		const Ref& ref = world.refs[refIndex];
		if (!ref.visible()) continue;
		Actor* actor = world.actorOf(refIndex);
		if (!actor) continue;
		const float dx = actor->place[3] - camera.pos[0], dy = actor->place[7] - camera.pos[1], dz = actor->place[11] - camera.pos[2];
		if (dx*dx + dy*dy + dz*dz > RenderState::kVfxRange * RenderState::kVfxRange) continue;
		FpPiece* piece = session.vm.piece(world, entry.second.piece);
		if (!piece) continue;
		const std::vector<float>& live = entry.second.live;
		for (size_t i = 0; i + 10 <= live.size() && s_spriteCount < kMaxParticleSprites; i += 10)
		{
			const size_t meshIndex = static_cast<size_t>(live[i]);
			if (meshIndex >= piece->meshes.size()) continue;
			const ActorMesh& mesh = piece->meshes[meshIndex];
			if (mesh.tex < 0 || static_cast<size_t>(mesh.tex) >= piece->textures.size()) continue;
			const float age = live[i+7], life = live[i+8];
			if (age < 0.0f || life <= 0.0f || age >= life) continue;
			float half = live[i+9];
			if (mesh.spriteGrow > 0.0f && age < mesh.spriteGrow) half *= age / mesh.spriteGrow;
			if (mesh.spriteFade > 0.0f && life-age < mesh.spriteFade) half *= (life-age) / mesh.spriteFade;
			if (half <= 0.001f) continue;
			const float fraction = age / life;
			std::uint32_t color = mesh.spriteKeyC.empty() ? 0xFFFFFFFFu : mesh.spriteKeyC[0];
			for (size_t k=0; k+1<mesh.spriteKeyT.size() && k+1<mesh.spriteKeyC.size(); ++k)
				if (fraction >= mesh.spriteKeyT[k])
				{
					const float t0=mesh.spriteKeyT[k], t1=mesh.spriteKeyT[k+1];
					const float weight=t1>t0 ? std::min(1.0f,(fraction-t0)/(t1-t0)) : 1.0f;
					color=0;
					for(int ch=0;ch<4;++ch)
					{
						const float a=(mesh.spriteKeyC[k]>>(8*ch))&255, b=(mesh.spriteKeyC[k+1]>>(8*ch))&255;
						color |= static_cast<std::uint32_t>(a+(b-a)*weight)<<(8*ch);
					}
				}
			const unsigned int q=s_spriteCount++, v=q*4, ix=q*6;
			const float right[3]={std::cos(camera.yaw),-std::sin(camera.yaw),0};
			const float up[3]={std::sin(camera.yaw)*std::sin(camera.pitch),std::cos(camera.yaw)*std::sin(camera.pitch),std::cos(camera.pitch)};
			const float signs[4][2]={{-1,-1},{1,-1},{1,1},{-1,1}};
			for(unsigned int c=0;c<4;++c)
			{
				SpriteSource& out=s_spriteVertices[v+c];
				out.u=(c==1||c==2)?1:0; out.v=(c>=2)?1:0; out.color=color;
				out.x=live[i+1]+half*(right[0]*signs[c][0]+up[0]*signs[c][1]);
				out.y=live[i+2]+half*(right[1]*signs[c][0]+up[1]*signs[c][1]);
				out.z=live[i+3]+half*(right[2]*signs[c][0]+up[2]*signs[c][1]);
			}
			const unsigned short inds[6]={static_cast<unsigned short>(v),static_cast<unsigned short>(v+1),static_cast<unsigned short>(v+2),static_cast<unsigned short>(v),static_cast<unsigned short>(v+2),static_cast<unsigned short>(v+3)};
			std::memcpy(&s_spriteIndices[ix],inds,sizeof(inds));
			CellBatch sprite{}; sprite.tex=mesh.tex; sprite.flags=BATCH_BLEND|BATCH_TEST|BATCH_TWO_SIDED|(mesh.flags&BATCH_ADDITIVE);
			sprite.flags |= BATCH_CLAMP;
			sprite.numVerts=4; sprite.numIndices=6; sprite.verts=&s_spriteVertices[v]; sprite.indices=&s_spriteIndices[ix];
			sprite.stride=sizeof(GuVertex); sprite.uvScale[0]=sprite.uvScale[1]=1.0f;
			const float center[3]={live[i+1],live[i+2],live[i+3]};
			if (!drawOrDefer(cell,sprite,camera,center,nullptr,nullptr,1.0f,nullptr,piece->textures[mesh.tex],true,0.0f,0.0f,true)) return false;
		}
	}
	return true;
}

void setupFog(const Cell& cell, const World* world, const RenderCamera& camera, float farPlane)
{
	sceGuDisable(GU_FOG);
	const bool underwater = world && world->underWater(camera.pos[2]);
	if (cell.fogEnd <= 0.0f && !underwater)
		return;
	float end = cell.fogEnd > 0.0f ? std::min(cell.fogEnd, farPlane) : farPlane;
	float start = std::min(cell.fogStart, end);
	const bool weather = world && world->game.hasWeather && cell.underSky();
	if (weather && world->weatherFogStart() > -1.5f)
		start = std::min(end, 7168.0f) * world->weatherFogStart();
	if (underwater)
		start = end * (1.0f - world->underwaterFog());
	start = fminf(start, end - 1.0f);
	const float underwaterColor[3] = { 12.0f, 30.0f, 37.0f };
	unsigned int color = 0xFF000000u;
	for (int c = 0; c < 3; ++c)
	{
		float rgb = weather ? world->weatherColour(1, c) * 255.0f : cell.fog[c];
		if (underwater)
			rgb = 0.85f * underwaterColor[c] + 0.15f * rgb;
		color |= static_cast<unsigned int>(fminf(255.0f, fmaxf(0.0f, rgb + 0.5f))) << (c * 8);
	}
	if (underwater)
	{
		sceGuClearColor(color);
		sceGuClear(GU_COLOR_BUFFER_BIT);
	}
	sceGuFog(start, end, color);
	sceGuEnable(GU_FOG);
}
}

int pspRenderCellBatches(const Cell& cell, const RenderCamera& camera, float fovDegrees,
	float nearPlane, float farPlane, World* world, PlayerBody* playerBody, Session* session)
{
	s_frameGeometryUsed = 0; // the preceding frame finished at main.c's sceGuSync
	if (!(fovDegrees > 0.0f && fovDegrees < 180.0f) || !(nearPlane > 0.0f) || !(farPlane > nearPlane))
		return -1;
	// The hour's side light and land tint (World::sunSide/daylight), as the 3DS shader gets them every frame.
	s_sideNow[0] = s_sideNow[1] = s_sideNow[2] = s_sideNow[3] = 0.0f;
	s_landNow[0] = s_landNow[1] = s_landNow[2] = 1.0f;
	// (interior cells only: the sky cells are lit like outdoors and keep their night darkness)
	const bool skyCell = (cell.flags & CELL_INTERIOR) && (cell.flags & CELL_SKY);
	s_interiorFloor = (cell.flags & CELL_INTERIOR) && !skyCell ? kInteriorMinVertexLight : 0;
	if (world && cell.underSky() && world->game.hasWeather)
	{
		world->sunSide(s_sideNow);
		float skyTint[3], fogTint[3];
		world->daylight(s_landNow, skyTint, fogTint);
	}
#if defined(MWPSP_PROFILE)
	static bool loggedSide;
	if (!loggedSide && cell.underSky())
	{
		logf("psp renderer: side light %.3f %.3f %.3f dir %.1f, land %.3f %.3f %.3f",
			(double)s_sideNow[0], (double)s_sideNow[1], (double)s_sideNow[2], (double)s_sideNow[3],
			(double)s_landNow[0], (double)s_landNow[1], (double)s_landNow[2]);
		loggedSide = true;
	}
#endif
	bool relight = !s_cacheLightValid;
	for (int c = 0; c < 3 && !relight; ++c)
		if (std::fabs(s_sideNow[c] - s_cachedSide[c]) > 0.04f
			|| std::fabs(s_landNow[c] - s_cachedLand[c]) > 0.04f)
			relight = true;
	if (std::fabs(s_sideNow[3] - s_cachedSide[3]) > 0.0f)
		relight = true;                 // east/west changes sign once a day
	if (s_cachedCell != &cell || s_cachedSerial != cell.renderSerial || relight)
		buildStaticCache(cell);
	s_frameGeometryUsed = s_staticGeometryEnd;
	s_worldTime = pspUV::sanitizeWorldTime(world ? world->time : 0.0f);
	if (!s_waterFrames.empty() && world)
	{
		// (the package may carry fewer frames than the game's sequence, evenly spaced: played slower so the ripples keep
		// the game's own loop instead of running fast)
		float fps = world->game.waterFps > 0.0f ? world->game.waterFps : 12.0f;
		if (s_waterFrames.size() < world->game.waterSourceFrames)
			fps *= static_cast<float>(s_waterFrames.size()) / world->game.waterSourceFrames;
		const unsigned int frame = pspUV::flipbookFrame(s_worldTime, s_waterFrames.size(), fps);
		s_waterFrameNow = &s_waterFrames[frame];
	}
	else
		s_waterFrameNow = nullptr;
	s_transparentCount = 0;
	s_spriteCount = 0;
	const float cp = std::cos(camera.pitch);
	s_cameraForward[0] = std::sin(camera.yaw) * cp;
	s_cameraForward[1] = std::cos(camera.yaw) * cp;
	s_cameraForward[2] = std::sin(camera.pitch);
	const WorldView view(camera, fovDegrees, farPlane);
	ScePspFVector3 eye = { camera.pos[0], camera.pos[1], camera.pos[2] };
	ScePspFVector3 target = { camera.pos[0] + std::sin(camera.yaw) * cp,
		camera.pos[1] + std::cos(camera.yaw) * cp, camera.pos[2] + std::sin(camera.pitch) };
	ScePspFVector3 up = { 0.0f, 0.0f, 1.0f };
	sceGumMatrixMode(GU_PROJECTION);
	sceGumLoadIdentity();
	sceGumPerspective(fovDegrees, 480.0f / 272.0f, nearPlane, farPlane);
	sceGumMatrixMode(GU_VIEW);
	sceGumLoadIdentity();
	sceGumLookAt(&eye, &target, &up);
	sceGumMatrixMode(GU_MODEL);
	sceGumLoadIdentity();
	sceGuDepthRange(65535, 0);
	sceGuEnable(GU_DEPTH_TEST);
	sceGuDepthFunc(GU_GEQUAL);
	// The GE clips the near plane. The conservative world bounds test handles off-screen batches.
	sceGuEnable(GU_CLIP_PLANES);
	sceGuEnable(GU_SCISSOR_TEST);
	sceGuScissor(0, 0, 480, 272);
	sceGuDisable(GU_FOG);
	std::uint32_t since = profNow();
#if !MWPSP_NO_SKY
	if (world && world->current >= 0 && !drawSky(cell, *world, camera))
		return -1;
#endif
	setupFog(cell, world, camera, farPlane);
	// One line per cell: how many of its textures are actually bound. A cell drawn white in vertex colours shows here
	// as 0/N even when the cell record was loaded, which separates a texture-load/budget problem from a GE problem.
	{
		static const Cell* loggedCell = nullptr;
		if (loggedCell != &cell)
		{
			loggedCell = &cell;
			int bound = 0;
			for (const PlatformTexture* t : cell.textures)
				if (t && t->data)
					++bound;
			logf("psp renderer: cell textures %d/%d bound, %lu KB resident, %lu KB budget",
				bound, (int)cell.textures.size(), (unsigned long)(cell.textureBytes / 1024),
				(unsigned long)(cell.textureBudget / 1024));
		}
	}
	profAdd(PSP_RP_SETUP, since);
	const bool exterior = world && !(cell.flags & CELL_INTERIOR);
	int draws = drawCellGeometry(cell, view, world, false);
	if (draws < 0)
		return -1;
	profAdd(PSP_RP_CELL, since);
	if (exterior)
		for (const LoadedCell* loaded : world->loaded)
		{
			if (!loaded || &loaded->cell == &cell || (loaded->cell.flags & CELL_INTERIOR))
				continue;
			const int neighborDraws = drawCellGeometry(loaded->cell, view, world, false);
			if (neighborDraws < 0)
				return -1;
			draws += neighborDraws;
#if defined(MWPSP_PROFILE)
			static bool reportedNeighbor;
			if (neighborDraws && !reportedNeighbor)
			{
				logf("psp renderer: submitted %d neighboring cell batches", neighborDraws);
				reportedNeighbor = true;
			}
#endif
		}
#if MWPSP_NO_DISTANT
	const int distantDraws = 0;
#else
#if defined(MWPSP_PROFILE)
	if (exterior && world)
	{
		static bool loggedCell;
		if (!loggedCell)
		{
			logf("psp renderer: cell %s at grid %d,%d (current %d)", cell.textureNames.empty() ? "?" : "cell",
				world->current >= 0 ? world->cells[world->current].gx : 0,
				world->current >= 0 ? world->cells[world->current].gy : 0, world->current);
			loggedCell = true;
		}
	}
#endif
	const int distantDraws = exterior ? drawExteriorFallback(cell, *world, view, false) : 0;
#endif
	if (distantDraws < 0)
		return -1;
	draws += distantDraws;
	profAdd(PSP_RP_SHARED, since);

	if (world && !drawActors(*world, camera, view, playerBody))
		return -1;
	profAdd(PSP_RP_ACTORS, since);
	if (world && !drawDoors(*world, camera))
		return -1;
	profAdd(PSP_RP_DOORS, since);
	if (session && !drawEffectMeshes(cell, *session, camera))
		return -1;
	profAdd(PSP_RP_EFFECTS, since);
	// Draw terrain overlays in package order after opaque depth is complete.
#if MWPSP_NO_DECALS
	const int decals = 0;
#else
	const int decals = drawCellGeometry(cell, view, world, true);
#endif
	if (decals < 0)
		return -1;
	draws += decals;
	if (exterior)
		for (const LoadedCell* loaded : world->loaded)
		{
			if (!loaded || &loaded->cell == &cell || (loaded->cell.flags & CELL_INTERIOR))
				continue;
#if MWPSP_NO_DECALS
			const int neighborDecals = 0;
#else
			const int neighborDecals = drawCellGeometry(loaded->cell, view, world, true);
#endif
			if (neighborDecals < 0)
				return -1;
			draws += neighborDecals;
		}
	const int seaDraws = exterior ? drawExteriorFallback(cell, *world, view, true) : 0;
	if (seaDraws < 0)
		return -1;
	draws += seaDraws;
#if defined(MWPSP_PROFILE)
	static bool reportedExterior;
	if (exterior && !reportedExterior)
	{
		logf("psp renderer: %d terrain overlays, %d distant land batches, %d sea fallback batches",
			decals, distantDraws, seaDraws);
		reportedExterior = true;
	}
#endif
#if !MWPSP_NO_TRANSPARENT
	if (!drawTransparentQueue())
		return -1;
#endif
	profAdd(PSP_RP_TRANSPARENT, since);
	sceGuDisable(GU_ALPHA_TEST);
	sceGuDisable(GU_BLEND);
	sceGuDisable(GU_CULL_FACE);
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_FOG);
	sceGuDepthMask(GU_FALSE);
	sceGuEnable(GU_CLIP_PLANES);
	profAdd(PSP_RP_TAIL, since);
	return draws;
}

int pspRenderViewModel(ViewModel& viewModel, World& world, const RenderCamera& camera)
{
#if defined(MWPSP_PROFILE)
	static int lastAction = -99, lastVisible = -1, lastReady = -1;
	const int shown = viewModel.visible ? 1 : 0, ready = viewModel.ready ? 1 : 0;
	if (viewModel.action != lastAction || shown != lastVisible || ready != lastReady)
	{
		logf("viewmodel draw: ready %d visible %d action %d meshes %lu", ready, shown, viewModel.action,
			(unsigned long)viewModel.set.actors.empty() ? 0UL : (unsigned long)viewModel.set.actors[0].meshes.size());
		lastAction = viewModel.action; lastVisible = shown; lastReady = ready;
	}
#endif
	if (!viewModel.ready || !viewModel.visible || viewModel.set.actors.empty())
		return 0;
	Actor& actor = viewModel.set.actors[0];
	if (actor.skeleton < 0 || static_cast<size_t>(actor.skeleton) >= viewModel.set.skeletons.size())
		return -1;
	const Skeleton& skeleton = actorSkeleton(viewModel.set, actor.skeleton);
	if (actor.pose.size() < skeleton.bones.size() * 12)
		return -1;
	float eyeOffset[3] = { 0.0f, 0.0f, 0.0f };
	for (size_t i = 0; i < skeleton.bones.size(); ++i)
		if (strcasecmp(skeleton.bones[i].name, "camera") == 0)
		{
			eyeOffset[0] = actor.pose[i * 12 + 3];
			eyeOffset[1] = actor.pose[i * 12 + 7];
			eyeOffset[2] = actor.pose[i * 12 + 11];
			break;
		}
	const float cy = std::cos(camera.yaw), sy = std::sin(camera.yaw);
	const float cp = std::cos(camera.pitch), sp = std::sin(camera.pitch);
	const float place[12] = {
		cy, sy * cp, -sy * sp, camera.pos[0] - cy * eyeOffset[0] - sy * cp * eyeOffset[1] + sy * sp * eyeOffset[2],
		-sy, cy * cp, -cy * sp, camera.pos[1] + sy * eyeOffset[0] - cy * cp * eyeOffset[1] + cy * sp * eyeOffset[2],
		0.0f, sp, cp, camera.pos[2] - sp * eyeOffset[1] - cp * eyeOffset[2]
	};
	std::memcpy(actor.place, place, sizeof(place));
	std::uint32_t since = profNow();
	if (!actor.deformed || actor.skinSerial != actor.poseSerial || actor.frozen)
	{
		actorDeform(viewModel.set, actor);
		actor.deformed = true;
	}
	int shieldBone = -1;
	const bool torchOnly = viewModel.action == VM_NONE && viewModel.torch;
	if (torchOnly)
		for (size_t i = 0; i < skeleton.bones.size(); ++i)
			if (strcasecmp(skeleton.bones[i].name, "shield bone") == 0)
			{
				shieldBone = static_cast<int>(i);
				break;
			}
	// The 3DS renderer squeezes the view model's depth in front of the world (C3D_DepthMap(-0.1, 0.9)) so the arms
	// never sink into walls. The GE has no depth map: clear the world's depth now, then draw the arms with their own
	// depth test. The colour buffer is untouched, and the 2D HUD after this does not use depth.
	pspReserveDrawList(256);
	sceGuClearDepth(0);
	sceGuClear(GU_DEPTH_BUFFER_BIT);
	sceGuDepthRange(65535, 0);
	sceGuDepthFunc(GU_GREATER);
	sceGuDepthMask(GU_FALSE);
	// The arms sit just below the world camera's 60-degree vertical view (their first vertices about 32-39 units from
	// the eye). The 3DS gives the first-person rig its own focus; the GE gets its own, wider first-person projection.
	sceGumMatrixMode(GU_PROJECTION);
	sceGumLoadIdentity();
	sceGumPerspective(75.0f, 480.0f / 272.0f, 1.0f, 7168.0f);
	sceGumMatrixMode(GU_MODEL);
	int draws = 0;
	const Cell& textureCell = world.here();
	for (ActorMesh& mesh : actor.meshes)
	{
		if (torchOnly && mesh.bone != shieldBone)
			continue;
		if (((mesh.flags & ACTOR_MESH_WEAPON) && !actor.showWeapon) || !actorMeshShown(actor, mesh))
			continue;
		CellBatch batch{};
		batch.tex = mesh.tex;
		batch.flags = mesh.flags & (BATCH_BLEND | BATCH_TEST | BATCH_TWO_SIDED | BATCH_CLAMP | BATCH_ADDITIVE);
		batch.alphaRef = mesh.alphaRef;
		batch.numVerts = mesh.numVerts;
		batch.numIndices = mesh.numIndices;
		batch.verts = mesh.verts;
		batch.indices = mesh.indices;
		batch.stride = 24;
		const float alpha = actor.alpha * actorMeshFade(actor, mesh);
		if (alpha < 0.999f)
			batch.flags |= BATCH_BLEND;
		float transform[12];
		actorMeshMatrix(actor, mesh, transform);
#if defined(MWPSP_PROFILE)
		static int loggedMeshes;
		if (loggedMeshes < 6 && mesh.verts && mesh.numVerts)
		{
			const float* v = static_cast<const float*>(mesh.verts);
			float world[3];
			transformPoint(transform, v, world);
			const float dx = world[0] - camera.pos[0], dy = world[1] - camera.pos[1], dz = world[2] - camera.pos[2];
			logf("viewmodel mesh %d tex %d first %.1f %.1f %.1f world %.1f %.1f %.1f dist %.1f",
				loggedMeshes, mesh.tex, (double)v[0], (double)v[1], (double)v[2],
				(double)world[0], (double)world[1], (double)world[2],
				(double)std::sqrt(dx * dx + dy * dy + dz * dz));
			++loggedMeshes;
		}
#endif
		const PlatformTexture* texture = mesh.tex >= 0 && static_cast<size_t>(mesh.tex) < viewModel.textures.size()
			? viewModel.textures[mesh.tex] : nullptr;
		if (!drawBatch(textureCell, batch, transform, nullptr, alpha, nullptr, texture, true,
			0.0f, 0.0f, false, -1, mesh.zwrite && alpha >= 0.999f))
			return -1;
		if (mesh.numIndices >= 3 && mesh.verts && mesh.indices)
			++draws;
	}
#if defined(MWPSP_PROFILE)
	static int loggedDraws = -1;
	if (draws != loggedDraws)
	{
		logf("viewmodel draw: %d mesh draws", draws);
		loggedDraws = draws;
	}
#endif
	// Restore the world projection for any later 3D pass.
	sceGumMatrixMode(GU_PROJECTION);
	sceGumLoadIdentity();
	sceGumPerspective(60.0f, 480.0f / 272.0f, 5.0f, 7168.0f);
	sceGumMatrixMode(GU_MODEL);
	// First-person particle records use the animated mesh's bone transform. Evaluate their ages from
	// the current animation clock, including the converter's bounded repeat schedule.
	for (ActorMesh& mesh : actor.meshes)
	{
		if (mesh.sprites.empty() || mesh.tex < 0 || static_cast<size_t>(mesh.tex) >= viewModel.textures.size()) continue;
		float transform[12]; actorMeshMatrix(actor, mesh, transform);
		const float now = mesh.driven ? actor.driveT : actor.time;
		const float period = mesh.spriteRepeat[0], from = mesh.spriteRepeat[1], until = mesh.spriteRepeat[2];
		const unsigned int firstSprite = s_spriteCount;
		for (size_t r=0; r+9<=mesh.sprites.size() && s_spriteCount<kMaxParticleSprites; r+=9)
		{
			const float* p=&mesh.sprites[r];
			float age=now-p[0];
			if (period>0.0f)
			{
				if (now<from || now>=until) continue;
				const float offset=p[0]-from;
				const float emission=offset+std::floor((now-offset)/period)*period;
				age=now-emission;
			}
			if (age<0.0f || age>=p[7] || p[7]<=0.0f) continue;
			float local[3];
			for(int a=0;a<3;++a) local[a]=p[1+a]+p[4+a]*age+0.5f*mesh.spriteAccel[a]*age*age;
			float center[3]; transformPoint(transform,local,center);
			float half=p[8];
			if(mesh.spriteGrow>0.0f && age<mesh.spriteGrow) half*=age/mesh.spriteGrow;
			if(mesh.spriteFade>0.0f && p[7]-age<mesh.spriteFade) half*=(p[7]-age)/mesh.spriteFade;
			if(half<=0.001f) continue;
			std::uint32_t color=mesh.spriteKeyC.empty()?0xFFFFFFFFu:mesh.spriteKeyC[0];
			const float fraction=age/p[7];
			for(size_t k=0;k+1<mesh.spriteKeyT.size()&&k+1<mesh.spriteKeyC.size();++k) if(fraction>=mesh.spriteKeyT[k])
			{
				const float t0=mesh.spriteKeyT[k],t1=mesh.spriteKeyT[k+1],w=t1>t0?std::min(1.0f,(fraction-t0)/(t1-t0)):1.0f;
				color=0;
				for(int ch=0;ch<4;++ch){const float a=(mesh.spriteKeyC[k]>>(8*ch))&255,b=(mesh.spriteKeyC[k+1]>>(8*ch))&255;color|=static_cast<std::uint32_t>(a+(b-a)*w)<<(8*ch);}
			}
			const unsigned int q=s_spriteCount++,v=q*4;
			const float right[3]={std::cos(camera.yaw),-std::sin(camera.yaw),0};
			const float up[3]={std::sin(camera.yaw)*std::sin(camera.pitch),std::cos(camera.yaw)*std::sin(camera.pitch),std::cos(camera.pitch)};
			const float signs[4][2]={{-1,-1},{1,-1},{1,1},{-1,1}};
			for(unsigned int c=0;c<4;++c){SpriteSource& out=s_spriteVertices[v+c];out.x=center[0]+half*(right[0]*signs[c][0]+up[0]*signs[c][1]);out.y=center[1]+half*(right[1]*signs[c][0]+up[1]*signs[c][1]);out.z=center[2]+half*(right[2]*signs[c][0]+up[2]*signs[c][1]);out.u=(c==1||c==2)?1:0;out.v=(c>=2)?1:0;out.color=color;}
		}
		const unsigned int spriteTotal = s_spriteCount - firstSprite;
		for (unsigned int offset = 0; offset < spriteTotal; offset += 100)
		{
			const unsigned int count = std::min(100u, spriteTotal - offset);
			for (unsigned int q = 0; q < count; ++q)
			{
				std::memcpy(&s_sortedSpriteVertices[q * 4], &s_spriteVertices[(firstSprite + offset + q) * 4],
					4 * sizeof(SpriteSource));
				const unsigned int v = q * 4, ix = q * 6;
				const unsigned short indices[6] = { static_cast<unsigned short>(v), static_cast<unsigned short>(v+1),
					static_cast<unsigned short>(v+2), static_cast<unsigned short>(v), static_cast<unsigned short>(v+2),
					static_cast<unsigned short>(v+3) };
				std::memcpy(&s_sortedSpriteIndices[ix], indices, sizeof(indices));
			}
			CellBatch sprite{};
			sprite.tex = mesh.tex;
			sprite.flags = BATCH_BLEND | BATCH_TEST | BATCH_TWO_SIDED | BATCH_CLAMP | (mesh.flags & BATCH_ADDITIVE);
			sprite.numVerts = count * 4;
			sprite.numIndices = count * 6;
			sprite.verts = s_sortedSpriteVertices;
			sprite.indices = s_sortedSpriteIndices;
			sprite.stride = sizeof(SpriteSource);
			if (!drawBatch(world.here(), sprite, nullptr, nullptr, 1.0f, nullptr, viewModel.textures[mesh.tex], true))
				return -1;
		}
	}
	sceGuDisable(GU_ALPHA_TEST);
	sceGuDisable(GU_BLEND);
	sceGuDisable(GU_TEXTURE_2D);
	profAdd(PSP_RP_VIEWMODEL, since);
	return draws;
}

int pspRenderLocalMapRect(World& world, float centerX, float centerY, float extent, float topZ, float depth,
	int vx, int vy, int vw, int vh)
{
	if (world.current < 0 || !(extent > 0.0f) || !(depth > 0.5f) || vw <= 0 || vh <= 0)
		return -1;
	s_worldTime = pspUV::sanitizeWorldTime(world.time);
	const float mapHeight = extent * (static_cast<float>(vh) / static_cast<float>(vw));
	struct MapPassGuard { MapPassGuard() { s_mapNoFlush = true; } ~MapPassGuard() { s_mapNoFlush = false; } };
	MapPassGuard mapPass;
	ScePspFVector3 eye = { centerX, centerY, topZ };
	ScePspFVector3 target = { centerX, centerY, topZ - 1.0f };
	ScePspFVector3 up = { 0.0f, 1.0f, 0.0f };
	sceGuEnable(GU_SCISSOR_TEST);
	sceGuScissor(vx, vy, vw, vh);
	// The world relies on the init viewport (center 2048, offset 2048 - screen/2) to map NDC to 480x272. A sub-viewport
	// keeps the center and shifts the offset by the rect's own center, so the map's NDC lands inside the rect.
	sceGuOffset(2048 - (vx + vw / 2), 2048 - (vy + vh / 2));
	sceGuViewport(2048, 2048, vw, vh);
	sceGuClearDepth(0);
	sceGuClear(GU_DEPTH_BUFFER_BIT);
	sceGuDisable(GU_FOG);
	sceGuDisable(GU_ALPHA_TEST);
	sceGuDepthRange(65535, 0);
	sceGuEnable(GU_DEPTH_TEST);
	sceGuDepthFunc(GU_GEQUAL);
	sceGuDepthMask(GU_TRUE);
	sceGumMatrixMode(GU_PROJECTION);
	sceGumLoadIdentity();
	sceGumOrtho(-extent * 0.5f, extent * 0.5f, -mapHeight * 0.5f, mapHeight * 0.5f, 0.5f, depth);
	sceGumMatrixMode(GU_VIEW);
	sceGumLoadIdentity();
	sceGumLookAt(&eye, &target, &up);
	sceGumMatrixMode(GU_MODEL);
	sceGumLoadIdentity();
	const bool cull = vw < 480;
	const float x0 = centerX - extent * 0.5f, x1 = centerX + extent * 0.5f;
	const float y0 = centerY - mapHeight * 0.5f, y1 = centerY + mapHeight * 0.5f;
	const Cell& cell = world.here();
	int draws = 0;
	for (std::size_t i = 0; i < cell.batches.size(); ++i)
	{
		const CellBatch& batch = cell.batches[i];
		if (cull && (batch.bmax[0] < x0 || batch.bmin[0] > x1 || batch.bmax[1] < y0 || batch.bmin[1] > y1))
			continue;
		if (!drawBatch(cell, batch, nullptr, nullptr, 1.0f, nullptr, nullptr, false, 0.0f, 0.0f, false,
			static_cast<int>(i)))
			return -1;
		if (batch.verts && batch.indices && batch.numIndices >= 3)
			++draws;
	}
	for (const SharedPlace& place : cell.places)
	{
		if (cull && (place.bmax[0] < x0 || place.bmin[0] > x1 || place.bmax[1] < y0 || place.bmin[1] > y1))
			continue;
		if (place.ref >= 0 && (static_cast<size_t>(place.ref) >= world.refs.size()
			|| world.refs[place.ref].at >= 0 || !world.refs[place.ref].visible()))
			continue;
		if (place.model >= cell.models.size())
			continue;
		const SharedModel& model = cell.models[place.model];
		if (!model.colors || model.numVerts == 0)
			continue;
		const size_t placeIndex = &place - cell.places.data();
		const size_t colorSet = model.sets == 1 ? 0 : placeIndex - model.firstPlace;
		if (colorSet >= model.sets)
			continue;
		const unsigned char* placeColors = model.colors + colorSet * model.numVerts * 4;
		for (unsigned int i = model.firstBatch; i < model.firstBatch + model.numBatches; ++i)
		{
			const CellBatch& batch = cell.shared[i];
			if (batch.colorAt > model.numVerts || batch.numVerts > model.numVerts - batch.colorAt)
				continue;
			if (!drawBatch(cell, batch, place.m, placeColors + batch.colorAt * 4))
				return -1;
			if (batch.verts && batch.indices && batch.numIndices >= 3)
				++draws;
		}
	}
	RenderCamera mapCamera{};
	mapCamera.pos[0] = centerX;
	mapCamera.pos[1] = centerY;
	mapCamera.pos[2] = world.player.feet[2];
	if (!drawDoors(world, mapCamera, std::max(7168.0f, extent)))
		return -1;
	sceGuDisable(GU_ALPHA_TEST);
	sceGuDisable(GU_BLEND);
	sceGuDisable(GU_CULL_FACE);
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_FOG);
	sceGuDepthMask(GU_FALSE);
	sceGuDepthFunc(GU_GEQUAL);
	sceGumMatrixMode(GU_PROJECTION);
	sceGumLoadIdentity();
	sceGumPerspective(60.0f, 480.0f / 272.0f, 0.5f, 7168.0f);
	sceGumMatrixMode(GU_VIEW);
	sceGumLoadIdentity();
	sceGumMatrixMode(GU_MODEL);
	sceGumLoadIdentity();
	// Restore the world/2D viewport exactly: the next frame's scene draws need the 2048 center and the init offset.
	sceGuViewport(2048, 2048, 480, 272);
	sceGuScissor(0, 0, 480, 272);
	sceGuOffset(2048 - 480 / 2, 2048 - 272 / 2);
	// The HUD and map overlays that follow are 2D: the local map's depth test and its depth writes stop here.
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDepthMask(GU_FALSE);
	sceGuDisable(GU_BLEND);
	sceGuDisable(GU_ALPHA_TEST);
	sceGuDisable(GU_TEXTURE_2D);
	return draws;
}

int pspRenderLocalMapCache(World& world, float centerX, float centerY, float extent, float topZ, float depth,
	void* restoreDrawBuffer, unsigned int clearColor)
{
	if (world.current < 0)
		return -1;
	// The GE addresses VRAM with pointers relative to the start of VRAM (the framebuffers use the same convention).
	sceGuDrawBufferList(GU_PSM_4444, (void*)kPspMinimapCacheVramOffset, kPspMinimapCacheSize);
	sceGuEnable(GU_SCISSOR_TEST);
	sceGuScissor(0, 0, kPspMinimapCacheSize, kPspMinimapCacheSize);
	sceGuClearColor(clearColor);
	sceGuClearDepth(0);
	sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
	// The local map renderer clears the depth buffer again and restores the 480x272 viewport, scissor and matrices.
	const int draws = pspRenderLocalMapRect(world, centerX, centerY, extent, topZ, depth, 0, 0,
		kPspMinimapCacheSize, kPspMinimapCacheSize);
	sceGuDrawBufferList(GU_PSM_8888, restoreDrawBuffer, 512);
	return draws;
}

int pspRenderLocalMap(World& world, float centerX, float centerY, float extent, float topZ, float depth)
{
	return pspRenderLocalMapRect(world, centerX, centerY, extent, topZ, depth, 0, 0, 480, 272);
}
