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
#include "mwphysics/physicssystem.hpp"
#include "components/esm3/loadregn.hpp"
#include "components/debug/log.hpp"
#include "components/files/datapath.hpp"
#include "platform/cache.hpp"
#include "platform/linear.hpp"
#include "platform/render_types.hpp"
#include "platform/psp_light.hpp"
#include "platform/console.hpp"
#include "psp/uv_animation.hpp"
#include "psp/effect_render.hpp"
#include "psp/render_profile.hpp"
#include "psp/gu_list.h"
#include "psp/guard_band.hpp"

float g_pspRenderProfile[PSP_RP_COUNT];
unsigned long long g_pspProfileTriangles, g_pspProfileDrawCalls;
unsigned long long g_pspProfilePassTris[PSP_PASS_COUNT], g_pspProfilePassDraws[PSP_PASS_COUNT];
int g_pspProfilePass = PSP_PASS_OTHER;

// Morrowind's water surface is a sequence of pictures the 3DS cycles at the game's water rate (art/water/waterNN.t3x).
// The PSP package carries the same frames as PTX1 (tools/convert/waterframes.py); a scrolling batch whose texture is the
// water surface draws with the frame due now instead of one static ripple slid along.
namespace
{
std::vector<PlatformTexture> s_waterFrames;
const PlatformTexture* s_waterFrameNow;
bool s_waterTried;
std::vector<PlatformTexture> s_causticFrames;
bool s_causticTried;
bool s_causticWanted;

// The weather particle pictures (art/weather/*.ptx), loaded once before a cell like the water frames. rain/ash
// flakes are tiny; the cloud sheets and the far-rain/ripple art cost ~133 KB together for the base game.
enum WeatherTexId { WT_RAIN, WT_FLAKE, WT_ASH, WT_BLIGHT, WT_SHEET, WT_SPLASH, WT_SNOW, WT_BLIZZARD, WT_COUNT };
const char* const kWeatherTexNames[WT_COUNT] = { "rain", "ash_flake", "ash_cloud", "blight_cloud", "rain_sheet",
	"splash", "snow_flake", "blizzard_cloud" };
PlatformTexture s_weatherTex[WT_COUNT];
bool s_weatherTexOk[WT_COUNT];
bool s_weatherTexTried[WT_COUNT];
std::string s_weatherDataDir;

// Dynamic sky art (sun/glare/stars, both moons' phase/disk and current weather clouds). Each slot owns its texture and
// is released when the current time/weather no longer asks for it, so phases/clouds do not accumulate over a session.
enum SkyTexSlot { SKY_TEX_SUN, SKY_TEX_GLARE, SKY_TEX_STARS, SKY_TEX_CIRCLE_M, SKY_TEX_CIRCLE_S, SKY_TEX_MASSER,
	SKY_TEX_SECUNDA, SKY_TEX_CLOUD0, SKY_TEX_CLOUD1, SKY_TEX_COUNT };
struct SkyTextureSlot { PlatformTexture tex; bool ok = false, tried = false; std::string name; };
SkyTextureSlot s_skyTex[SKY_TEX_COUNT];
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

// Enchanted items' 32-frame caustic shimmer (art/magicitem/caust00..31.ptx, 32x32 RGB565): 66 KB, loaded once before
// the first cell with the water frames so their heap room is not taken by a cell's textures.
bool pspRendererCausticWanted()
{
	return s_causticWanted;
}

void pspRendererLoadCausticFrames(const char* dataDir)
{
	if (s_causticTried)
		return;
	s_causticTried = true;
	s_causticWanted = false;
	const std::string dir = std::string(dataDir ? dataDir : "") + "/art/magicitem/caust";
	for (int i = 0; i < 32; ++i)
	{
		char path[256];
		std::snprintf(path, sizeof(path), "%s%02d.ptx", dir.c_str(), i);
		PlatformTexture frame{};
		if (!texImportFile(&frame, path))
			break;
		s_causticFrames.push_back(frame);
	}
	logf("renderer: %d enchantment shimmer frames", (int)s_causticFrames.size());
}

void pspRendererFreeCausticFrames()
{
	for (PlatformTexture& frame : s_causticFrames)
		deferredTexDelete(&frame);
	s_causticFrames.clear();
	s_causticTried = false;
	s_causticWanted = false;
}

void pspRendererLoadWeatherTextures(const char* dataDir)
{
	// Weather pictures are loaded lazily, like the 3DS reference's drawPrecipitation first-use path: keeping the
	// ~133 KB of rain/ash/blight sheets out of the initial load leaves room for the weather ambient loop sounds.
	s_weatherDataDir = std::string(dataDir ? dataDir : "") + "/art/weather/";
}

void pspRendererFreeWeatherTextures()
{
	for (int i = 0; i < WT_COUNT; ++i)
	{
		if (s_weatherTexOk[i])
			deferredTexDelete(&s_weatherTex[i]);
		s_weatherTex[i] = PlatformTexture{};
		s_weatherTexOk[i] = false;
		s_weatherTexTried[i] = false;
	}
	s_weatherDataDir.clear();
}

void pspRendererFreeSkyTextures()
{
	for (SkyTextureSlot& slot : s_skyTex)
	{
		if (slot.ok)
			deferredTexDelete(&slot.tex);
		slot = SkyTextureSlot{};
	}
}


namespace
{
// (the parts of a frame, as the profile line reports them; sceKernelGetSystemTimeLow is microseconds since boot)
#if defined(MWPSP_PROFILE)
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
#else
inline std::uint32_t profNow() { return 0; }
inline void profAdd(int, std::uint32_t&) {}
#endif

// The view matrix rotates only. Subtract the eye in float32 before sending
// matrices or world-space vertices to the GE's lower precision transform.
pspGuard::Point s_eye;
pspGuard::View s_view;
bool s_worldPass;
constexpr size_t kFrameGeometryBytes = 2 * 1024 * 1024;
// The compact static geometry of two loaded town cells (about 1917 KB) must fit, leaving 128 KB for doors, sky, moving
// UVs, the view model and effects through the float path.
constexpr size_t kStaticGeometryLimit = kFrameGeometryBytes - 128 * 1024;
constexpr unsigned int kMaxTransparentDraws = 512;
constexpr unsigned int kMaxParticleSprites = 400;
constexpr unsigned int kSeaTilesPerSide = 8;

struct GuVertex
{
	float u, v;
	std::uint32_t color;
	float x, y, z;
};

// sceGuDrawArray records pointers; the GE can read them after the next draw is
// submitted. Keep each draw's expanded vertices and indices until frame sync.
alignas(64) unsigned char s_frameGeometry[kFrameGeometryBytes];
size_t s_frameGeometryUsed;

// Static geometry of the loaded cells (the current cell and, outdoors, its streamed neighbours) stays in the front of
// this buffer, compacted once per cell/light change: 16-bit quantised positions relative to a per-cell box, 16-bit
// texture coordinates and the shifted colours. A batch is drawn straight from that cached array with the cell's
// quantisation matrix in GU_MODEL and its per-batch UV affine in GU_TEXTURE: 12 bytes a vertex instead of 24, and no
// per-frame expansion. Transient geometry uses the rest and reuses it after a GE sync when it fills.
// GE vertex layout (order matters: texture coords, colour, position). The GE pads the vertex stride to 4 bytes
// (PSPSDK vertex sample getVertexSize): 4 + 2 + 6 = 12 bytes, already aligned. Colours are RGBA4444 (R in bits 0-3,
// G 4-7, B 8-11, A 12-15): 4 bits a channel, exact 0/15 alpha for opaque and alpha-tested material.
struct CompactVertex
{
	std::uint16_t u, v;            // nonnegative baked s16 texture coordinates (see buildStaticCache)
	std::uint16_t color;           // RGBA4444
	std::int16_t x, y, z;          // position in the cell's quantisation box
};
static_assert(sizeof(CompactVertex) == 12, "compact vertex layout");

constexpr unsigned int kGroupIndices = 24 * 3;
struct GroupBounds
{
	pspGuard::Point center, half;
};

struct CachedBatch
{
	const void* verts;             // source identity while source is kept (doors); null once compact source is freed
	std::uint32_t vertexOffset;
	// REPEAT batches take an integer repeat shift. CLAMP batches keep their exact range.
	float uvScale[2];
	float uvOffset[2];
	const GroupBounds* groups = nullptr;
	bool cached = false;
	u32 metaOffset = 0;            // into CellCache::meta (5 bytes per vertex: rgba8888 + lamp8)
};
constexpr unsigned int kMaxCachedCells = 9;
struct CellCache
{
	const Cell* cell = nullptr;
	u32 serial = 0;
	std::vector<CachedBatch> batches;
	float offset[3], scale[3];
	float model[12];
	size_t blockOffset = 0, blockSize = 0;   // in s_frameGeometry
	std::vector<u8> meta;                    // 5 bytes per cached vertex
};
CellCache s_cellCaches[kMaxCachedCells];
unsigned int s_cellCacheCount;
size_t s_staticGeometryEnd;
bool s_doorsDirty = false;
// Swinging-door meshes are static in object space; compact them with a per-door box and compose the ref's door
// transform with the box matrix when drawing.
struct DoorCache
{
	const DoorMesh* door;
	std::vector<CachedBatch> batches;
	float offset[3], scale[3];
	float model[12];
	int interiorFloor = 0;
};
std::vector<DoorCache> s_doorCaches;

struct SpriteSource { float x, y, z, u, v; std::uint32_t color; };
alignas(64) SpriteSource s_spriteVertices[kMaxParticleSprites * 4];
alignas(64) unsigned short s_spriteIndices[kMaxParticleSprites * 6];
// Spell-bolt fallback/glow trail quads (untextured additive billboards, bounded per frame).
constexpr unsigned int kMaxProjectileGlows = 64;
alignas(64) SpriteSource s_projectileGlowVertices[kMaxProjectileGlows * 4];
alignas(64) unsigned short s_projectileGlowIndices[kMaxProjectileGlows * 6];
unsigned int s_projectileGlowCount;
alignas(64) SpriteSource s_sortedSpriteVertices[100 * 4];
alignas(64) unsigned short s_sortedSpriteIndices[100 * 6];
unsigned int s_spriteCount;
// The weather's quads are built into one bounded scratch batch (the largest group is the 450 rain streaks) and
// expanded by drawBatch straight into the frame arena; the GE reads the expanded copy, so this is reused per draw.
constexpr unsigned int kPrecipQuadsPerDraw = 64;
using PrecipVertex = SpriteSource;
alignas(64) PrecipVertex s_precipVerts[kPrecipQuadsPerDraw * 4];
alignas(64) unsigned short s_precipIndices[kPrecipQuadsPerDraw * 6];
// The exterior sea fallback draws one persistent camera-relative patch (see drawExteriorFallback) with a model
// matrix per cell, so its vertices never expand every frame. Its vertices and indices live in the helper's statics.

// Runtime-made quads (particle/effect sprites, the sea) carry UVs in the GE's own convention (V=0 at the top row of
// the stored picture, as the UI's quads do). Geometry read from the converted files carries the 3DS PICA's V instead
// (V=0 at the bottom: every converter flips the NIF's DirectX V), and the GE samples V=0 at the top, so those
// vertices are flipped back when expanded (makeVertex) -- without it world textures, faces and clothing render upside
// down (the previous head-only workaround flipped just actor heads with morph tracks).
bool isSpriteVertices(const void* verts)
{
	const std::uintptr_t p = reinterpret_cast<std::uintptr_t>(verts);
	auto in = [p](const void* base, std::size_t bytes) {
		const std::uintptr_t b = reinterpret_cast<std::uintptr_t>(base);
		return p >= b && p - b < bytes;
	};
	return in(s_spriteVertices, sizeof(s_spriteVertices))
		|| in(s_sortedSpriteVertices, sizeof(s_sortedSpriteVertices))
		|| in(s_precipVerts, sizeof(s_precipVerts));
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
	bool geLayout;               // PSP actor GE-layout mesh (expanded here with transform/alpha)
	int cacheSlot;
};

TransparentDraw s_transparent[kMaxTransparentDraws];
#if !MWPSP_NO_TRANSPARENT
unsigned short s_transparentOrder[kMaxTransparentDraws];
#endif
unsigned int s_transparentCount;
bool s_transparentOverflowLogged;
float s_worldTime;

// The PSP GE command list is only 64 KiB and every state command costs CPU and GE bandwidth. drawOrder walks batches by
// texture, so consecutive batches often share a texture and most state; cache the GE state and only emit changes.
// Invalidate at every entry point that issues state commands directly (frame setup/tail, view model, local map, ...).
struct GuTexCache
{
	bool valid = false;
	bool enabled = false;
	const PlatformTexture* texture = nullptr;
	const void* palette = nullptr;
	unsigned char format = 0xFF;
	unsigned char swizzled = 0xFF;
	unsigned char clamp = 0xFF;
	bool clutMode = false;
	bool transformValid = false;
	float scaleU = 1.0f, scaleV = 1.0f, offU = 0.0f, offV = 0.0f;
};
struct GuDrawCache
{
	bool valid = false;
	unsigned char flags = 0;
	unsigned char alphaRef = 0;
	bool writeBlendDepth = false, noDepthWrite = false;
};
GuTexCache s_texCache;
GuDrawCache s_drawCache;
bool s_modelIdentity;

void invalidateGuState()
{
	s_texCache.valid = false;
	s_drawCache.valid = false;
	s_modelIdentity = false;
}

void setTexTransform(float scaleU, float scaleV, float offU, float offV)
{
	if (s_texCache.transformValid && s_texCache.scaleU == scaleU && s_texCache.scaleV == scaleV
		&& s_texCache.offU == offU && s_texCache.offV == offV)
		return;
	sceGuTexScale(scaleU, scaleV);
	sceGuTexOffset(offU, offV);
	s_texCache.transformValid = true;
	s_texCache.scaleU = scaleU;
	s_texCache.scaleV = scaleV;
	s_texCache.offU = offU;
	s_texCache.offV = offV;
}

void setTextureState(const PlatformTexture* texture, const CellBatch& batch)
{
	if (!texture || !texture->data)
	{
		if (!s_texCache.valid || s_texCache.enabled)
		{
			sceGuDisable(GU_TEXTURE_2D);
			s_texCache.valid = true;
			s_texCache.enabled = false;
			// (the untextured draw may change GE state behind the cache's back: force a full reload next time)
			s_texCache.texture = nullptr;
			s_texCache.palette = nullptr;
			s_texCache.format = 0xFF;
			s_texCache.swizzled = 0xFF;
			s_texCache.clamp = 0xFF;
			s_texCache.clutMode = false;
			s_texCache.transformValid = false;
		}
		return;
	}
	if (!s_texCache.valid || !s_texCache.enabled)
	{
		sceGuEnable(GU_TEXTURE_2D);
		sceGuTexMapMode(GU_TEXTURE_COORDS, 0, 0);
		sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
		sceGuTexFilter(GU_LINEAR, GU_LINEAR);
		s_texCache.valid = true;
		s_texCache.enabled = true;
		s_texCache.texture = nullptr;
		s_texCache.palette = nullptr;
		s_texCache.format = 0xFF;
		s_texCache.swizzled = 0xFF;
		s_texCache.clamp = 0xFF;
		s_texCache.clutMode = false;
		s_texCache.transformValid = false;
	}
	const unsigned char swizzled = texture->swizzled ? 1 : 0;
	if (s_texCache.format != texture->format || s_texCache.swizzled != swizzled)
	{
		sceGuTexMode(texture->format, 0, 0, swizzled ? GU_TRUE : GU_FALSE);
		s_texCache.format = texture->format;
		s_texCache.swizzled = swizzled;
	}
	const unsigned char clamp = (batch.flags & BATCH_CLAMP) ? 1 : 0;
	if (s_texCache.clamp != clamp)
	{
		sceGuTexWrap(clamp ? GU_CLAMP : GU_REPEAT, clamp ? GU_CLAMP : GU_REPEAT);
		s_texCache.clamp = clamp;
	}
	if (texture->format == GU_PSM_T8 && texture->palette && s_texCache.palette != texture->palette)
	{
		// (an indexed texture's CLUT: 256 entries, RGBA8888, loaded before the draw that uses it)
		if (!s_texCache.clutMode)
		{
			sceGuClutMode(GU_PSM_8888, 0, 0xFF, 0);
			s_texCache.clutMode = true;
		}
		sceGuClutLoad(32, texture->palette);
		s_texCache.palette = texture->palette;
	}
	if (s_texCache.texture != texture)
	{
		sceGuTexImage(0, texture->width, texture->height, texture->stride, texture->data);
		s_texCache.texture = texture;
	}
}

void setTexture(const PlatformTexture* texture, const CellBatch& batch)
{
	setTextureState(texture, batch);
	setTexTransform(1.0f, 1.0f, 0.0f, 0.0f);
}

// The 3DS vertex shader (source/shaders/cell.v.pica) adds two runtime light terms to the baked vertex colour:
//  - the low sun's side light: a side-lit opaque batch keeps its east/west facing in the colour's alpha; the sun's
//    current colour (World::sunSide) is added where the facing points at it;
//  - the lamps' share at night: the packed position's w is the vertex's brightness, and the batch carries the lamp
//    colour; it is added in the share the hour's land tint no longer covers.
// The PSP GE has no programmable vertex shader, so bake both into the expanded/cached vertex colours here. The cell
// cache is rebuilt when the sun's side light or the land tint changes materially (see pspRenderCellBatches).
// Interiors: the lowest baked vertex light the GE is given. The NIF vertex colours of some big static surfaces (the
// ship hold's hull, painted to black at its rim) left whole triangles pure black once multiplied by the texture and
// the cell's dim ambient; clamping the per-vertex colour keeps the shading gradient but removes the black wedges.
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
float s_ambientAdd = 0.0f;                          // Night Eye (0..1), added to world vertex light
float s_carriedPos[3] = { 0, 0, 0 }, s_carriedRgb[3] = { 0, 0, 0 }, s_carriedRadius = 0.0f;
float s_dynPrevPos[3] = { 0, 0, 0 }, s_dynPrevRgb[3] = { 0, 0, 0 }, s_dynPrevRadius = 0.0f;
bool s_dynPrevValid = false;
float s_cachedAmbient = -1.0f;
bool s_noDepthWrite;
bool s_mapNoFlush;

// The colour pipeline for one vertex (rgba already has its alpha scaled by the draw's alpha, if any): interior
// floor, lift, hour tint, the low sun's side light, the lamps' share. Shared by the float expansion and the compact
// static cache so cached and uncached batches match.
void shadeColor(const CellBatch& batch, unsigned char* rgba, float lampBrightness, int interiorFloor, const float* tint)
{
	if (interiorFloor > 0)
		for (int c = 0; c < 3; ++c)
			if (rgba[c] < interiorFloor)
				rgba[c] = static_cast<unsigned char>(interiorFloor);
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
	if (s_ambientAdd > 0.0f && !s_noDepthWrite)
	{
		const int add = static_cast<int>(s_ambientAdd * 255.0f + 0.5f);
		for (int c = 0; c < 3; ++c)
			rgba[c] = static_cast<unsigned char>(std::min(255, static_cast<int>(rgba[c]) + add));
	}
}

void addCarriedLight(unsigned char* rgba, float wx, float wy, float wz)
{
	if (s_noDepthWrite || s_mapNoFlush || s_carriedRadius <= 0.0f)
		return;
	if (s_carriedRgb[0] <= 0.0f && s_carriedRgb[1] <= 0.0f && s_carriedRgb[2] <= 0.0f)
		return;
	const float dx = wx - s_carriedPos[0], dy = wy - s_carriedPos[1], dz = wz - s_carriedPos[2];
	const float d2 = dx * dx + dy * dy + dz * dz;
	const float r2 = s_carriedRadius * s_carriedRadius;
	if (d2 >= r2)
		return;
	const float falloff = 1.0f - d2 / r2;
	for (int c = 0; c < 3; ++c)
	{
		const float add = s_carriedRgb[c] * falloff * 255.0f;
		rgba[c] = static_cast<unsigned char>(std::min(255.0f, rgba[c] + add));
	}
}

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
	const float worldX = out.x, worldY = out.y, worldZ = out.z;
	out.x -= s_eye.x;
	out.y -= s_eye.y;
	out.z -= s_eye.z;
	unsigned char* rgba = reinterpret_cast<unsigned char*>(&out.color);
	if (alpha < 0.999f)
		rgba[3] = static_cast<unsigned char>(rgba[3] * alpha);
	shadeColor(batch, rgba, lampBrightness, s_interiorFloor, tint);
	addCarriedLight(rgba, worldX, worldY, worldZ);
}

inline size_t alignGeometry(size_t value, size_t alignment)
{
	return (value + alignment - 1) & ~(alignment - 1);
}

// The batches whose vertices (and UVs) never change: not a flipbook sheet, not scrolling water or lava.
bool staticBatch(const CellBatch& batch)
{
	return batch.flipFrames == 0 && !(batch.flags & (BATCH_SCROLL | BATCH_RISE))
		&& batch.scrollU == 0.0f && batch.scrollV == 0.0f;
}

bool compactableBatch(const CellBatch& batch)
{
	return staticBatch(batch) && batch.verts && batch.indices && batch.numIndices >= 3 && batch.numVerts > 0
		&& batch.numVerts <= 65536 && batch.stride == CELL_VERTEX_SIZE_PACKED;
}

bool compactableGeometry(const CellBatch& batch)
{
	return staticBatch(batch) && batch.indices && batch.numIndices >= 3 && batch.numVerts > 0
		&& batch.numVerts <= 65536 && batch.stride == CELL_VERTEX_SIZE_PACKED;
}

// GE model matrix from a 3x4 row-major transform (object space to world, v' = m * v). The GUM/GE matrix layout takes
// a row vector (v * M): its rows x/y/z are the transform's columns and the translation sits in row w (as GUM's
// sceGumTranslate stores it, and sceGumFastInverse reads it).
void setModelMatrix(const float m[12], pspGuard::Point origin = s_eye)
{
	ScePspFMatrix4 mat;
	mat.x.x = m[0]; mat.x.y = m[4]; mat.x.z = m[8]; mat.x.w = 0.0f;
	mat.y.x = m[1]; mat.y.y = m[5]; mat.y.z = m[9]; mat.y.w = 0.0f;
	mat.z.x = m[2]; mat.z.y = m[6]; mat.z.z = m[10]; mat.z.w = 0.0f;
	mat.w.x = m[3] - origin.x; mat.w.y = m[7] - origin.y; mat.w.z = m[11] - origin.z; mat.w.w = 1.0f;
	sceGuSetMatrix(GU_MODEL, &mat);
	s_modelIdentity = false;
}

// Every draw path binds its own model. Avoid uploading a 12-word identity
// between adjacent actor meshes or for every world-space batch.
void setModelIdentity()
{
	if (s_modelIdentity)
		return;
	static const float identity[12] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 };
	setModelMatrix(identity, {});
	s_modelIdentity = true;
}

void setDrawState(const CellBatch& batch, bool writeBlendDepth)
{
#if MWPSP_DEBUG_BATCH_COLORS
	(void)writeBlendDepth;
	sceGuDisable(GU_BLEND);
	sceGuDisable(GU_ALPHA_TEST);
	sceGuDepthMask(GU_FALSE);
	s_drawCache.valid = false;
	return;
#else
	const unsigned char flags = batch.flags;
	const bool blend = (flags & BATCH_BLEND) != 0;
	const bool additive = (flags & BATCH_ADDITIVE) != 0;
	const bool test = (flags & BATCH_TEST) != 0;
	const bool twoSided = (flags & BATCH_TWO_SIDED) != 0;
	const bool decal = (flags & BATCH_DECAL) != 0;
	const bool writes = !s_noDepthWrite && !decal && (!blend || test || writeBlendDepth);
	if (!s_drawCache.valid || s_drawCache.flags != flags || s_drawCache.writeBlendDepth != writeBlendDepth
		|| s_drawCache.noDepthWrite != s_noDepthWrite || (test && s_drawCache.alphaRef != batch.alphaRef))
	{
		const bool oldValid = s_drawCache.valid;
		const unsigned char oldFlags = s_drawCache.flags;
		const bool oldWrites = oldValid && !s_drawCache.noDepthWrite && !(oldFlags & BATCH_DECAL)
			&& (!(oldFlags & BATCH_BLEND) || (oldFlags & BATCH_TEST) || s_drawCache.writeBlendDepth);
		if (!oldValid || ((oldFlags & BATCH_BLEND) != 0) != blend
			|| (blend && ((oldFlags & BATCH_ADDITIVE) != 0) != additive))
		{
			if (blend)
			{
				sceGuEnable(GU_BLEND);
				if (additive)
					sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_FIX, 0, 0x00FFFFFF);
				else
					sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
			}
			else
				sceGuDisable(GU_BLEND);
		}
		if (!oldValid || oldWrites != writes)
			sceGuDepthMask(writes ? GU_FALSE : GU_TRUE);
		if (!oldValid || ((oldFlags & BATCH_DECAL) != 0) != decal)
			// Match the inherited renderer: ordinary geometry needs a strict depth test; only coplanar decals may
			// pass at the depth already stored by their base mesh.
			sceGuDepthFunc(decal ? GU_GEQUAL : GU_GREATER);
		if (!oldValid || ((oldFlags & BATCH_TEST) != 0) != test
			|| (test && s_drawCache.alphaRef != batch.alphaRef))
		{
			if (test)
			{
				sceGuEnable(GU_ALPHA_TEST);
				sceGuAlphaFunc(GU_GREATER, batch.alphaRef, 0xFF);
			}
			else
				sceGuDisable(GU_ALPHA_TEST);
		}
		if (!oldValid || ((oldFlags & BATCH_TWO_SIDED) != 0) != twoSided)
		{
			if (twoSided)
				sceGuDisable(GU_CULL_FACE);
			else
			{
				sceGuEnable(GU_CULL_FACE);
				// Match the inherited renderer's GPU_CULL_BACK_CCW front-face convention.
				sceGuFrontFace(GU_CCW);
			}
		}
		s_drawCache.valid = true;
		s_drawCache.flags = flags;
		s_drawCache.alphaRef = batch.alphaRef;
		s_drawCache.writeBlendDepth = writeBlendDepth;
		s_drawCache.noDepthWrite = s_noDepthWrite;
	}
#endif
}

CellCache* findCellCache(const Cell& cell)
{
	for (unsigned int i = 0; i < s_cellCacheCount; ++i)
		if (s_cellCaches[i].cell == &cell && s_cellCaches[i].serial == cell.renderSerial)
			return &s_cellCaches[i];
	return nullptr;
}

const CachedBatch* cachedBatchFor(const CellCache* cache, size_t index, const CellBatch&)
{
	if (!cache || index >= cache->batches.size())
		return nullptr;
	const CachedBatch& entry = cache->batches[index];
	return entry.cached ? &entry : nullptr;
}

// Far distant-land terrain cells: packed s16 cell-local geometry (the converter's distant grid) is drawn straight from
// a 12-byte GE vertex cache rather than expanded into 24-byte float vertices each frame. Invalidated whenever the cell
// cache is rebuilt (cell change or daylight relight).
constexpr unsigned int kDistantCacheSlots = 32;
constexpr unsigned int kDistantCacheMaxVerts = 128;
struct DistantTerrainCache
{
	bool valid = false;
	int gx = 0, gy = 0;
	float model[12];
	CellBatch batch;
};
alignas(64) CompactVertex s_distantCacheVerts[kDistantCacheSlots * kDistantCacheMaxVerts];
int s_distantCacheCenterGx = 0, s_distantCacheCenterGy = 0;
bool s_distantCacheCenterValid = false;
DistantTerrainCache s_distantCache[kDistantCacheSlots];

void invalidateDistantTerrainCache()
{
	for (DistantTerrainCache& e : s_distantCache)
		e.valid = false;
	s_distantCacheCenterValid = false;
}

void invalidateCellCaches()
{
	invalidateDistantTerrainCache();
	for (unsigned int i = 0; i < kMaxCachedCells; ++i)
	{
		s_cellCaches[i].cell = nullptr;
		s_cellCaches[i].serial = 0;
		s_cellCaches[i].batches.clear();
		s_cellCaches[i].meta.clear();
		s_cellCaches[i].blockOffset = s_cellCaches[i].blockSize = 0;
	}
	s_cellCacheCount = 0;
	s_doorCaches.clear();
	s_dynPrevValid = false;
	s_cachedAmbient = -1.0f;
	s_cacheLightValid = false;
	s_staticGeometryEnd = 0;
}

inline u16 packColor4444(const unsigned char* rgba)
{
	return static_cast<u16>((rgba[0] * 15 + 127) / 255)
		| static_cast<u16>(((rgba[1] * 15 + 127) / 255) << 4)
		| static_cast<u16>(((rgba[2] * 15 + 127) / 255) << 8)
		| static_cast<u16>(((rgba[3] * 15 + 127) / 255) << 12);
}

// Fill one compact cached batch at `vertexOffset` in the frame buffer from its packed source (positions, UV range
// affine, shaded RGBA4444 colour).
void buildCompactEntry(const CellBatch& batch, const float offset[3], const float inv[3],
	int interiorFloor, CompactVertex* out, CachedBatch& entry)
{
	const unsigned char* src = static_cast<const unsigned char*>(batch.verts);
	// Desired UVs are u = raw_u * uvScale_u, v = 1 - raw_v * uvScale_v (the GE's top-down V). Map the batch's
	// range into nonnegative 16-bit coordinates (plus an integer repeat shift for REPEAT so no offset is negative); the
	// GE gets the affine scale/offset per batch.
	float uMin = 1e30f, uMax = -1e30f, vMin = 1e30f, vMax = -1e30f;
	for (unsigned int v = 0; v < batch.numVerts; ++v)
	{
		const unsigned char* vert = src + v * batch.stride;
		std::int16_t uv[2];
		std::memcpy(uv, vert + 8, sizeof(uv));
		const float u = uv[0] * batch.uvScale[0];
		const float w = 1.0f - uv[1] * batch.uvScale[1];
		if (u < uMin) uMin = u;
		if (u > uMax) uMax = u;
		if (w < vMin) vMin = w;
		if (w > vMax) vMax = w;
	}
	const bool repeat = (batch.flags & BATCH_CLAMP) == 0;
	const float uShift = repeat && uMin < 0.0f ? std::ceil(-uMin) : 0.0f;
	const float vShift = repeat && vMin < 0.0f ? std::ceil(-vMin) : 0.0f;
	const float uSpan = uMax - uMin;
	const float vSpan = vMax - vMin;
	entry = CachedBatch{};
	entry.verts = nullptr;
	entry.uvOffset[0] = uMin + uShift;
	entry.uvOffset[1] = vMin + vShift;
	entry.uvScale[0] = uSpan > 1e-6f ? uSpan * (32768.0f / 32767.0f) : 1.0f;
	entry.uvScale[1] = vSpan > 1e-6f ? vSpan * (32768.0f / 32767.0f) : 1.0f;
	const float uInv = uSpan > 1e-6f ? 32767.0f / uSpan : 0.0f;
	const float vInv = vSpan > 1e-6f ? 32767.0f / vSpan : 0.0f;
	for (unsigned int v = 0; v < batch.numVerts; ++v)
	{
		const unsigned char* vert = src + v * batch.stride;
		std::int16_t pos[4];
		std::int16_t uv[2];
		std::uint32_t color = 0;
		std::memcpy(pos, vert, sizeof(pos));
		std::memcpy(uv, vert + sizeof(pos), sizeof(uv));
		std::memcpy(&color, vert + 12, sizeof(color));
		unsigned char* rgba = reinterpret_cast<unsigned char*>(&color);
		shadeColor(batch, rgba, pos[3] * (1.0f / 16383.0f), interiorFloor, s_landNow);
		const float world[3] = {
			batch.posOffset[0] + pos[0] * batch.posScale[0],
			batch.posOffset[1] + pos[1] * batch.posScale[1],
			batch.posOffset[2] + pos[2] * batch.posScale[2]
		};
		int q[3];
		for (int k = 0; k < 3; ++k)
		{
			const int value = static_cast<int>(std::lround((world[k] - offset[k]) * inv[k]));
			q[k] = std::max(-32768, std::min(32767, value));
		}
		const float u = uv[0] * batch.uvScale[0] + uShift - entry.uvOffset[0];
		const float w = 1.0f - uv[1] * batch.uvScale[1] + vShift - entry.uvOffset[1];
		const int qu = uSpan > 1e-6f ? static_cast<int>(std::lround(u * uInv)) : 0;
		const int qv = vSpan > 1e-6f ? static_cast<int>(std::lround(w * vInv)) : 0;
		CompactVertex& cv = out[v];
		cv.u = static_cast<std::uint16_t>(std::max(0, std::min(32767, qu)));
		cv.v = static_cast<std::uint16_t>(std::max(0, std::min(32767, qv)));
		cv.color = packColor4444(rgba);
		cv.x = static_cast<std::int16_t>(q[0]);
		cv.y = static_cast<std::int16_t>(q[1]);
		cv.z = static_cast<std::int16_t>(q[2]);
	}
}

// Material batches can span an entire cell. Bound consecutive index runs once
// at cache build time so only geometry near the eye needs per-triangle work.
// Use the existing arena. A full cache falls back to checking the whole batch.
void cacheGroups(const CellBatch& batch, const CellCache& cell, CachedBatch& entry,
	const CompactVertex* vertices, GroupBounds* groups)
{
	entry.groups = groups;
	for (unsigned int start = 0; start < batch.numIndices; start += kGroupIndices)
	{
		const unsigned int end = std::min<unsigned int>(batch.numIndices, start + kGroupIndices);
		int lo[3] = { 32767, 32767, 32767 }, hi[3] = { -32768, -32768, -32768 };
		for (unsigned int i = start; i < end; ++i)
		{
			const CompactVertex& v = vertices[batch.indices[i]];
			const int pos[3] = { v.x, v.y, v.z };
			for (int k = 0; k < 3; ++k)
			{
				lo[k] = std::min(lo[k], pos[k]);
				hi[k] = std::max(hi[k], pos[k]);
			}
		}
		float center[3], half[3];
		for (int k = 0; k < 3; ++k)
		{
			center[k] = cell.offset[k] + (lo[k] + hi[k]) * (0.5f * cell.scale[k]);
			half[k] = (hi[k] - lo[k]) * (0.5f * cell.scale[k]);
		}
		groups[start / kGroupIndices] = { { center[0], center[1], center[2] }, { half[0], half[1], half[2] } };
	}
}

// Compacts a cell's static batches into a per-cell heap cache only once, freeing the packed source vertex buffers
// after their compact form (12 bytes a vertex) and relight metadata (5 bytes: base RGBA8888 + lamp8) are made.
// The compact vertices live in s_frameGeometry in a contiguous per-cell block (repacked on cell changes), so later
// day/night or carried-light changes only re-shade colours from metadata; the source buffers are not needed again.
// Returns the number of batches cached and leaves blockOffset/blockSize set.
size_t buildCellCache(CellCache& cc, const Cell* cellPtr, size_t& used, unsigned int& cachedBatches,
	unsigned int& totalBatches, unsigned int& overLimit, unsigned int& nonStatic, size_t& skippedBytes)
{
	Cell& cell = const_cast<Cell&>(*cellPtr);
	cc = CellCache{};
	cc.cell = cellPtr;
	cc.serial = cell.renderSerial;
	cc.batches.assign(cell.batches.size(), CachedBatch{});
	cc.blockOffset = used;

	// Bounds of the compactable batches' vertices in world space (all source batches still present for a new cell).
	bool have = false;
	float lo[3] = { 0.0f, 0.0f, 0.0f }, hi[3] = { 0.0f, 0.0f, 0.0f };
	for (const CellBatch& batch : cell.batches)
	{
		if (!compactableGeometry(batch))
		{
			if (batch.verts && batch.indices && batch.numIndices >= 3 && batch.numVerts)
			{
				if (staticBatch(batch))
				{
					++overLimit;
					skippedBytes += static_cast<size_t>(batch.numVerts) * sizeof(CompactVertex);
				}
				else
					++nonStatic;
			}
			continue;
		}
		if (!batch.verts)
			continue;
		const unsigned char* src = static_cast<const unsigned char*>(batch.verts);
		for (unsigned int v = 0; v < batch.numVerts; ++v)
		{
			std::int16_t pos[4];
			std::memcpy(pos, src + v * batch.stride, sizeof(pos));
			const float world[3] = {
				batch.posOffset[0] + pos[0] * batch.posScale[0],
				batch.posOffset[1] + pos[1] * batch.posScale[1],
				batch.posOffset[2] + pos[2] * batch.posScale[2]
			};
			for (int k = 0; k < 3; ++k)
			{
				if (!have || world[k] < lo[k]) lo[k] = world[k];
				if (!have || world[k] > hi[k]) hi[k] = world[k];
			}
			have = true;
		}
	}
	float inv[3] = { 1.0f, 1.0f, 1.0f };
	if (have)
	{
		for (int k = 0; k < 3; ++k)
		{
			cc.offset[k] = (lo[k] + hi[k]) * 0.5f;
			cc.scale[k] = std::max(hi[k] - lo[k], 1e-3f) / 65534.0f;
			inv[k] = 1.0f / cc.scale[k];
		}
		cc.model[0] = cc.scale[0] * 32768.0f; cc.model[1] = 0.0f; cc.model[2] = 0.0f; cc.model[3] = cc.offset[0];
		cc.model[4] = 0.0f; cc.model[5] = cc.scale[1] * 32768.0f; cc.model[6] = 0.0f; cc.model[7] = cc.offset[1];
		cc.model[8] = 0.0f; cc.model[9] = 0.0f; cc.model[10] = cc.scale[2] * 32768.0f; cc.model[11] = cc.offset[2];
	}
	else
	{
		for (int k = 0; k < 3; ++k)
		{
			cc.offset[k] = 0.0f;
			cc.scale[k] = 1.0f;
			inv[k] = 1.0f;
		}
		cc.model[0] = 32768.0f; cc.model[1] = 0.0f; cc.model[2] = 0.0f; cc.model[3] = 0.0f;
		cc.model[4] = 0.0f; cc.model[5] = 32768.0f; cc.model[6] = 0.0f; cc.model[7] = 0.0f;
		cc.model[8] = 0.0f; cc.model[9] = 0.0f; cc.model[10] = 32768.0f; cc.model[11] = 0.0f;
	}
	const int interiorFloor = (cell.flags & CELL_INTERIOR) && !(cell.flags & CELL_SKY)
		? kPspInteriorMinVertexLight : 0;
	// Reserve the metadata once: growing it batch by batch reallocated through the heap while the source buffers were
	// still resident and pushed the PSP arena to its high-water mark, leaving no large contiguous block.
	size_t metaNeed = 0;
	for (const CellBatch& b : cell.batches)
		if (compactableGeometry(b) && b.verts)
			metaNeed += static_cast<size_t>(b.numVerts) * 5;
	cc.meta.reserve(metaNeed);
	size_t cached = 0;
	for (unsigned int i = 0; i < cell.batches.size(); ++i)
	{
		CellBatch& batch = cell.batches[i];
		if (!compactableGeometry(batch))
			continue;
		++totalBatches;
		if (!batch.verts)
			continue;              // already cached or source gone: leave entry uncached (no source to relight)
		const size_t vertexBytes = static_cast<size_t>(batch.numVerts) * sizeof(CompactVertex);
		const size_t groupCount = (static_cast<size_t>(batch.numIndices) + kGroupIndices - 1) / kGroupIndices;
		const size_t groupBytes = groupCount * sizeof(GroupBounds);
		const size_t vertexOffset = alignGeometry(used, 16);
		const size_t groupOffset = alignGeometry(vertexOffset + vertexBytes, 16);
		if (groupOffset + groupBytes > kStaticGeometryLimit)
		{
			++overLimit;
			skippedBytes += vertexBytes;
			continue;
		}
		CachedBatch& entry = cc.batches[i];
		entry.metaOffset = static_cast<u32>(cc.meta.size());
		const size_t metaAt = cc.meta.size();
		cc.meta.resize(metaAt + static_cast<size_t>(batch.numVerts) * 5);
		const unsigned char* src = static_cast<const unsigned char*>(batch.verts);
		for (u32 v = 0; v < batch.numVerts; ++v)
		{
			const unsigned char* p = src + static_cast<size_t>(v) * batch.stride;
			std::int16_t pos[4];
			std::memcpy(pos, p, sizeof(pos));
			const int w = pos[3] < 0 ? 0 : pos[3] > 16383 ? 16383 : pos[3];
			cc.meta[metaAt + v * 5 + 0] = p[12];
			cc.meta[metaAt + v * 5 + 1] = p[13];
			cc.meta[metaAt + v * 5 + 2] = p[14];
			cc.meta[metaAt + v * 5 + 3] = p[15];
			cc.meta[metaAt + v * 5 + 4] = static_cast<u8>((w * 255 + 8191) / 16383);
		}
		CompactVertex* out = reinterpret_cast<CompactVertex*>(s_frameGeometry + vertexOffset);
		buildCompactEntry(batch, cc.offset, inv, interiorFloor, out, entry);
		entry.vertexOffset = static_cast<std::uint32_t>(vertexOffset);
		entry.cached = true;
		entry.groups = reinterpret_cast<GroupBounds*>(s_frameGeometry + groupOffset);
		cacheGroups(batch, cc, entry, out, const_cast<GroupBounds*>(entry.groups));
		used = groupOffset + groupBytes;
		// The packed source vertices are no longer needed (indices are kept for indexed draws).
		lockedLinearFree(batch.verts);
		if (cell.geometryBytes >= batch.numVerts * batch.stride)
			cell.geometryBytes -= batch.numVerts * batch.stride;
		batch.verts = nullptr;
		++cached;
		++cachedBatches;
	}
	cc.blockSize = used - cc.blockOffset;
	return cached;
}

// Repack active cell blocks to the front of s_frameGeometry after a cache is dropped/added. Ascending moves; each
// cell's compact vertices + group bounds are contiguous.
size_t repackCellBlocks()
{
	size_t used = 0;
	for (unsigned int i = 0; i < s_cellCacheCount; ++i)
	{
		CellCache& cc = s_cellCaches[i];
		const size_t oldOffset = cc.blockOffset;
		const size_t newOffset = used;
		if (newOffset != oldOffset && cc.blockSize)
		{
			std::memmove(s_frameGeometry + newOffset, s_frameGeometry + oldOffset, cc.blockSize);
			const ptrdiff_t delta = static_cast<ptrdiff_t>(newOffset) - static_cast<ptrdiff_t>(oldOffset);
			for (CachedBatch& e : cc.batches)
				if (e.cached)
				{
					e.vertexOffset = static_cast<std::uint32_t>(static_cast<ptrdiff_t>(e.vertexOffset) + delta);
					if (e.groups)
						e.groups = reinterpret_cast<const GroupBounds*>(reinterpret_cast<const char*>(e.groups) + delta);
				}
		}
		cc.blockOffset = newOffset;
		used += cc.blockSize;
	}
	return used;
}

// Door caches: door source buffers stay resident (small), so they can be rebuilt from source on cell/light changes.
void rebuildDoorCaches(const Cell* const* cells, unsigned int cellCount, size_t& used)
{
	s_doorCaches.clear();
	unsigned int cachedBatches = 0, totalBatches = 0, overLimit = 0;
	for (unsigned int c = 0; c < cellCount && c < kMaxCachedCells; ++c)
	{
		const Cell& cell = *cells[c];
		const int interiorFloor = (cell.flags & CELL_INTERIOR) && !(cell.flags & CELL_SKY)
			? kPspInteriorMinVertexLight : 0;
		for (const DoorMesh& door : cell.doors)
		{
			bool have = false;
			float lo[3] = { 0.0f, 0.0f, 0.0f }, hi[3] = { 0.0f, 0.0f, 0.0f };
			for (const CellBatch& batch : door.batches)
			{
				if (!compactableBatch(batch) || ((batch.flags & BATCH_BLEND) && !(batch.flags & BATCH_DECAL)))
					continue;
				const unsigned char* src = static_cast<const unsigned char*>(batch.verts);
				for (unsigned int v = 0; v < batch.numVerts; ++v)
				{
					std::int16_t pos[4];
					std::memcpy(pos, src + v * batch.stride, sizeof(pos));
					const float world[3] = {
						batch.posOffset[0] + pos[0] * batch.posScale[0],
						batch.posOffset[1] + pos[1] * batch.posScale[1],
						batch.posOffset[2] + pos[2] * batch.posScale[2]
					};
					for (int k = 0; k < 3; ++k)
					{
						if (!have || world[k] < lo[k]) lo[k] = world[k];
						if (!have || world[k] > hi[k]) hi[k] = world[k];
					}
					have = true;
				}
			}
			if (!have)
				continue;
			DoorCache dc;
			dc.door = &door;
			dc.interiorFloor = interiorFloor;
			dc.batches.assign(door.batches.size(), CachedBatch{});
			float inv[3];
			for (int k = 0; k < 3; ++k)
			{
				dc.offset[k] = (lo[k] + hi[k]) * 0.5f;
				dc.scale[k] = std::max(hi[k] - lo[k], 1e-3f) / 65534.0f;
				inv[k] = 1.0f / dc.scale[k];
			}
			dc.model[0] = dc.scale[0] * 32768.0f; dc.model[1] = 0.0f; dc.model[2] = 0.0f; dc.model[3] = dc.offset[0];
			dc.model[4] = 0.0f; dc.model[5] = dc.scale[1] * 32768.0f; dc.model[6] = 0.0f; dc.model[7] = dc.offset[1];
			dc.model[8] = 0.0f; dc.model[9] = 0.0f; dc.model[10] = dc.scale[2] * 32768.0f; dc.model[11] = dc.offset[2];
			for (unsigned int i = 0; i < door.batches.size(); ++i)
			{
				const CellBatch& batch = door.batches[i];
				if (!compactableBatch(batch) || ((batch.flags & BATCH_BLEND) && !(batch.flags & BATCH_DECAL)))
					continue;
				++totalBatches;
				const size_t vertexBytes = static_cast<size_t>(batch.numVerts) * sizeof(CompactVertex);
				const size_t vertexOffset = alignGeometry(used, 16);
				if (vertexOffset + vertexBytes > kStaticGeometryLimit)
				{
					++overLimit;
					continue;
				}
				CompactVertex* out = reinterpret_cast<CompactVertex*>(s_frameGeometry + vertexOffset);
				buildCompactEntry(batch, dc.offset, inv, interiorFloor, out, dc.batches[i]);
				dc.batches[i].vertexOffset = static_cast<std::uint32_t>(vertexOffset);
				dc.batches[i].verts = batch.verts;
				dc.batches[i].cached = true;
				used = vertexOffset + vertexBytes;
				++cachedBatches;
			}
			s_doorCaches.push_back(std::move(dc));
		}
	}
	(void)cachedBatches; (void)totalBatches; (void)overLimit;
}

// Re-shades cached cell colours from the compact metadata (no source vertices), and rebuilds door caches from their
// still-resident source. Called when the hour/weather/light changes.
void relightCellCaches(const Cell* const* cells, unsigned int cellCount)
{
	for (unsigned int c = 0; c < s_cellCacheCount; ++c)
	{
		CellCache& cc = s_cellCaches[c];
		const Cell& cell = *cc.cell;
		const int interiorFloor = (cell.flags & CELL_INTERIOR) && !(cell.flags & CELL_SKY)
			? kPspInteriorMinVertexLight : 0;
		for (size_t i = 0; i < cc.batches.size(); ++i)
		{
			CachedBatch& ce = cc.batches[i];
			if (!ce.cached || i >= cell.batches.size())
				continue;
			const CellBatch& batch = cell.batches[i];
			CompactVertex* cv = reinterpret_cast<CompactVertex*>(s_frameGeometry + ce.vertexOffset);
			const u8* meta = &cc.meta[ce.metaOffset];
			for (u32 v = 0; v < batch.numVerts; ++v)
			{
				unsigned char rgba[4] = { meta[v * 5 + 0], meta[v * 5 + 1], meta[v * 5 + 2], meta[v * 5 + 3] };
				shadeColor(batch, rgba, meta[v * 5 + 4] * (1.0f / 255.0f), interiorFloor, s_landNow);
				cv[v].color = packColor4444(rgba);
			}
			platformWritebackDataCache(cv, static_cast<size_t>(batch.numVerts) * sizeof(CompactVertex));
		}
	}
	// Door caches use the resident door source; keep their vertex block after the cell blocks.
	size_t used = 0;
	for (unsigned int c = 0; c < s_cellCacheCount; ++c)
		used = std::max(used, s_cellCaches[c].blockOffset + s_cellCaches[c].blockSize);
	rebuildDoorCaches(cells, cellCount, used);
	s_staticGeometryEnd = alignGeometry(used, 64);
	if (s_staticGeometryEnd > kFrameGeometryBytes)
		s_staticGeometryEnd = kFrameGeometryBytes;
}

// Updates the cell and door caches for the loaded cells: retains matching caches, repacks their compact blocks,
// builds only newly loaded cells (freeing their source vertex buffers), and compacts the static area.
void updateStaticCaches(const Cell* const* cells, unsigned int cellCount, bool relight)
{
	unsigned int totalBatches = 0, overLimit = 0, nonStatic = 0;
	size_t skippedBytes = 0;
	// Drop caches for cells no longer loaded and compact the cache array.
	unsigned int live = 0;
	for (unsigned int i = 0; i < s_cellCacheCount; ++i)
	{
		CellCache& cc = s_cellCaches[i];
		bool wanted = false;
		for (unsigned int k = 0; k < cellCount && k < kMaxCachedCells; ++k)
			if (cells[k] == cc.cell && cells[k]->renderSerial == cc.serial)
			{
				wanted = true;
				break;
			}
		if (!wanted)
		{
			cc = CellCache{};
			continue;
		}
		if (live != i)
			s_cellCaches[live] = std::move(cc);
		++live;
	}
	s_cellCacheCount = live;
	for (unsigned int i = live; i < kMaxCachedCells; ++i)
		s_cellCaches[i] = CellCache{};

	// Repack retained cell blocks to the front (ascending moves; memmove handles overlap).
	size_t used = repackCellBlocks();

	// Build caches for newly loaded cells.
	unsigned int cachedBatches = 0;
	for (unsigned int k = 0; k < cellCount && k < kMaxCachedCells; ++k)
	{
		bool found = false;
		for (unsigned int i = 0; i < s_cellCacheCount; ++i)
			if (s_cellCaches[i].cell == cells[k] && s_cellCaches[i].serial == cells[k]->renderSerial)
			{
				found = true;
				break;
			}
		if (found)
			continue;
		if (s_cellCacheCount >= kMaxCachedCells)
			continue;
		CellCache& cc = s_cellCaches[s_cellCacheCount++];
		buildCellCache(cc, cells[k], used, cachedBatches, totalBatches, overLimit, nonStatic, skippedBytes);
	}

	// Door caches use the remaining static area; rebuild them from their resident source.
	rebuildDoorCaches(cells, cellCount, used);
	s_staticGeometryEnd = alignGeometry(used, 64);
	if (s_staticGeometryEnd > kFrameGeometryBytes)
		s_staticGeometryEnd = kFrameGeometryBytes;

	if (relight)
		relightCellCaches(cells, cellCount);
#if defined(MWPSP_PROFILE)
	unsigned int activeBatches = 0, cachedBatchesTotal = 0;
	for (unsigned int i = 0; i < s_cellCacheCount; ++i)
		for (const CachedBatch& e : s_cellCaches[i].batches)
			if (e.cached)
				++cachedBatchesTotal;
	for (const DoorCache& dc : s_doorCaches)
		for (const CachedBatch& e : dc.batches)
			if (e.cached)
				++activeBatches;
	logf("psp renderer: static cache: %u cells, %u batch entries cached (%u door batches), %lu KB cached, %lu KB skipped",
		cellCount, cachedBatchesTotal, activeBatches, static_cast<unsigned long>((s_staticGeometryEnd + 1023) / 1024),
		static_cast<unsigned long>((skippedBytes + 1023) / 1024));
	logf("psp renderer: cached %u newly cached batches from %u cells (%lu KB); %lu KB a frame left for animated draws",
		cachedBatches + activeBatches, cellCount, static_cast<unsigned long>(s_staticGeometryEnd / 1024),
		static_cast<unsigned long>((kFrameGeometryBytes - s_staticGeometryEnd) / 1024));
	(void)nonStatic; (void)overLimit; (void)totalBatches;
#endif
	for (int c = 0; c < 4; ++c)
		s_cachedSide[c] = s_sideNow[c];
	for (int c = 0; c < 3; ++c)
		s_cachedLand[c] = s_landNow[c];
	s_cachedAmbient = s_ambientAdd;
	s_dynPrevValid = false;
	s_cacheLightValid = true;
	s_doorsDirty = false;
}

void precacheCellGeometryInternal(Cell& cell)
{
	if (s_cellCacheCount >= kMaxCachedCells)
		return;
	for (unsigned int i = 0; i < s_cellCacheCount; ++i)
		if (s_cellCaches[i].cell == &cell && s_cellCaches[i].serial == cell.renderSerial)
			return;
	// Drop any stale cache whose cell object has gone, then repack and append the new cell.
	size_t used = repackCellBlocks();
	unsigned int cachedBatches = 0, totalBatches = 0, overLimit = 0, nonStatic = 0;
	size_t skippedBytes = 0;
	CellCache& cc = s_cellCaches[s_cellCacheCount++];
	buildCellCache(cc, &cell, used, cachedBatches, totalBatches, overLimit, nonStatic, skippedBytes);
	s_staticGeometryEnd = alignGeometry(used, 64);
	s_doorsDirty = true;
	// Return the source vertex blocks before the next cell loads; no frame is in flight between loads.
	linearRetire();
}

void forgetCellGeometryInternal(const Cell* cell)
{
	for (unsigned int i = 0; i < s_cellCacheCount;)
	{
		if (s_cellCaches[i].cell != cell)
		{
			++i;
			continue;
		}
		s_cellCaches[i] = CellCache{};
		for (unsigned int k = i + 1; k < s_cellCacheCount; ++k)
			s_cellCaches[k - 1] = std::move(s_cellCaches[k]);
		s_cellCaches[--s_cellCacheCount] = CellCache{};
	}
	s_doorsDirty = true;
}

const PlatformTexture* resolveBatchTexture(const Cell& cell, const CellBatch& batch,
	const PlatformTexture* overrideTexture, bool useOverride)
{
	if (useOverride)
		return overrideTexture;
	const PlatformTexture* texture = nullptr;
	if (batch.tex >= 0 && static_cast<size_t>(batch.tex) < cell.textures.size())
		texture = cell.textures[batch.tex];
	// (the water surface: a scrolling batch textured with the cell's water picture - water_water00 - takes the frame
	// due now, as the 3DS does, so the ripples change shape instead of one picture sliding)
	if (!s_noDepthWrite && !useOverride && s_waterFrameNow && (batch.flags & BATCH_SCROLL) && batch.tex >= 0
		&& static_cast<size_t>(batch.tex) < cell.textureNames.size())
	{
		const std::string& name = cell.textureNames[batch.tex];
		if (name.size() > 6 && name.compare(0, 6, "water_") == 0)
			texture = s_waterFrameNow;
	}
	return texture;
}

using pspGuard::Point;

inline Point position(const CompactVertex& v)
{
	constexpr float unit = 1.0f / 32768.0f;
	return { v.x * unit, v.y * unit, v.z * unit };
}

inline Point position(const GuVertex& v)
{
	return { v.x, v.y, v.z };
}

inline Point relative(Point p, const float* model)
{
	if (!model)
		return p; // expanded vertices already have the eye subtracted
	return {
		model[0] * p.x + model[1] * p.y + model[2] * p.z + (model[3] - s_eye.x),
		model[4] * p.x + model[5] * p.y + model[6] * p.z + (model[7] - s_eye.y),
		model[8] * p.x + model[9] * p.y + model[10] * p.z + (model[11] - s_eye.z)
	};
}

pspGuard::Vertex unpack(const CompactVertex& v, Point eye)
{
	pspGuard::Vertex out{ eye, position(v), v.u / 32768.0f, v.v / 32768.0f, {} };
	for (int k = 0; k < 4; ++k)
		out.rgba[k] = ((v.color >> (4 * k)) & 15) * 17;
	return out;
}

pspGuard::Vertex unpack(const GuVertex& v, Point eye)
{
	pspGuard::Vertex out{ eye, position(v), v.u, v.v, {} };
	for (int k = 0; k < 4; ++k)
		out.rgba[k] = (v.color >> (8 * k)) & 255;
	return out;
}

constexpr int kFloatFormat = GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D;
constexpr int kCompactFormat = GU_TEXTURE_16BIT | GU_COLOR_4444 | GU_VERTEX_16BIT | GU_TRANSFORM_3D;

void drawClipped(const pspGuard::Vertex triangle[3])
{
	pspGuard::Vertex poly[pspGuard::kMaxVertices];
	const int count = pspGuard::clip(s_view, triangle, poly);
	if (!count)
		return;
	// List-owned memory survives until the same sync as the draw. Keep the GE
	// model matrix and UV transform of the original indexed run.
	pspReserveDrawList(128 + count * sizeof(GuVertex));
	auto* out = static_cast<GuVertex*>(sceGuGetMemory(count * sizeof(GuVertex)));
	for (int i = 0; i < count; ++i)
	{
		const auto& v = poly[i];
		std::uint32_t color = 0;
		for (int k = 0; k < 4; ++k)
			color |= static_cast<std::uint32_t>(v.rgba[k] + 0.5f) << (8 * k);
		out[i] = { v.u, v.v, color, v.model.x, v.model.y, v.model.z };
	}
	sceGuDrawArray(GU_TRIANGLE_FAN, kFloatFormat, count, nullptr, out);
#if defined(MWPSP_PROFILE)
	++g_pspRenderProfile[PSP_RP_CLIPPED];
	g_pspProfileTriangles += static_cast<unsigned long long>(count - 2);
	++g_pspProfileDrawCalls;
	g_pspProfilePassTris[g_pspProfilePass] += static_cast<unsigned long long>(count - 2);
	++g_pspProfilePassDraws[g_pspProfilePass];
#endif
}

void drawIndexed(int format, const void* vertices, const unsigned short* indices, unsigned int count)
{
	while (count >= 3)
	{
		// PRIM has a 16-bit count. Split only between triangles.
		const unsigned int n = std::min(count, 65532u);
		pspReserveDrawList(128);
		sceGuDrawArray(GU_TRIANGLES, format | GU_INDEX_16BIT, n, indices, vertices);
#if defined(MWPSP_PROFILE)
		g_pspProfileTriangles += n / 3;
		++g_pspProfileDrawCalls;
		g_pspProfilePassTris[g_pspProfilePass] += n / 3;
		++g_pspProfilePassDraws[g_pspProfilePass];
#endif
		count -= n;
		indices += n;
	}
}

// A batch's bounds are local to its optional placement. Project the box
// before inspecting individual vertices of shared scenery, doors and water.
pspGuard::View::Class classifyBatch(const CellBatch& batch, const float* placement)
{
	const float* lo = batch.bmin;
	const float* hi = batch.bmax;
	Point c = { (hi[0] + lo[0]) * 0.5f, (hi[1] + lo[1]) * 0.5f, (hi[2] + lo[2]) * 0.5f };
	Point h = { (hi[0] - lo[0]) * 0.5f, (hi[1] - lo[1]) * 0.5f, (hi[2] - lo[2]) * 0.5f };
	if (placement)
	{
		c = relative(c, placement);
		auto extent = [h](const float* row) {
			return std::fabs(row[0]) * h.x + std::fabs(row[1]) * h.y + std::fabs(row[2]) * h.z;
		};
		h = { extent(placement), extent(placement + 4), extent(placement + 8) };
	}
	else
		c = { c.x - s_eye.x, c.y - s_eye.y, c.z - s_eye.z };
	return s_view.classify(c, h);
}

// Preserve the original index order, splitting only around rejected runs or
// replacements. Drawing the originals as well would double-blend water and decals.
template<class V>
void drawGuarded(int format, const V* vertices, const unsigned short* indices, unsigned int count,
	const float* model, const GroupBounds* groups = nullptr)
{
	// Reuse the screen and guard bits of shared indexed corners. A fresh
	// generation tags each draw, including instances of the same mesh.
	struct Code { unsigned int draw; unsigned short index, bits; };
	static Code codes[256];
	static unsigned int serial;
	if (++serial == 0)
	{
		std::memset(codes, 0, sizeof(codes));
		++serial;
	}
	auto project = [&](unsigned short index) {
		return s_view.project(relative(position(vertices[index]), model));
	};
	auto code = [&](unsigned short index) {
		Code& cached = codes[index & 255];
		if (cached.draw != serial || cached.index != index)
		{
			cached.draw = serial;
			cached.index = index;
			cached.bits = s_view.outcode(project(index));
		}
		return cached.bits;
	};
	unsigned int first = 0;
	for (unsigned int start = 0; start < count; start += kGroupIndices)
	{
		const unsigned int end = std::min(count, start + kGroupIndices);
		if (groups)
		{
			const GroupBounds& g = groups[start / kGroupIndices];
			const Point center = { g.center.x - s_eye.x, g.center.y - s_eye.y, g.center.z - s_eye.z };
			const auto result = s_view.classify(center, g.half);
			if (result == pspGuard::View::Outside)
			{
				drawIndexed(format, vertices, indices + first, start - first);
				first = end;
#if defined(MWPSP_PROFILE)
				g_pspRenderProfile[PSP_RP_CULLED] += (end - start) / 3;
#endif
				continue;
			}
			if (result == pspGuard::View::Inside)
				continue;
		}
#if defined(MWPSP_PROFILE)
		g_pspRenderProfile[PSP_RP_CHECKED] += (end - start) / 3;
#endif
		for (unsigned int i = start; i + 2 < end; i += 3)
		{
			// A reference hidden by hideRanges() has every index of its ranges replaced by the first one. Do not run
			// the guard-band clipper on such a zero-area triangle (it has nothing to draw and keeps the clip path
			// away from degenerate input on hardware).
			if (indices[i] == indices[i + 1] && indices[i + 1] == indices[i + 2])
				continue;
			const unsigned int a = code(indices[i]), b = code(indices[i + 1]), c = code(indices[i + 2]);
			if (!s_view.needsClip(a, b, c))
				continue;
			drawIndexed(format, vertices, indices + first, i - first);
			pspGuard::Vertex triangle[3];
			for (int k = 0; k < 3; ++k)
				triangle[k] = unpack(vertices[indices[i + k]], project(indices[i + k]));
			drawClipped(triangle);
			first = i + 3;
		}
	}
	drawIndexed(format, vertices, indices + first, count - first);
}

void drawCompactBatch(const CellBatch& batch, const CachedBatch& entry, const PlatformTexture* texture,
	bool writeBlendDepth, const float* model)
{
	pspReserveDrawList(512);
	setTextureState(texture, batch);
	// The GE divides unsigned 16-bit UVs by 32768. Undo the per-batch remap.
	setTexTransform(entry.uvScale[0], entry.uvScale[1], entry.uvOffset[0], entry.uvOffset[1]);
	setDrawState(batch, writeBlendDepth);
	const auto* vertices = reinterpret_cast<const CompactVertex*>(s_frameGeometry + entry.vertexOffset);
	if (s_worldPass && model)
		drawGuarded(kCompactFormat, vertices, batch.indices, batch.numIndices, model, entry.groups);
	else
		drawIndexed(kCompactFormat, vertices, batch.indices, batch.numIndices);
}

bool drawBatch(const Cell& cell, const CellBatch& batch, const float* transform = nullptr,
	const unsigned char* colors = nullptr, float alpha = 1.0f, const float* tint = nullptr,
	const PlatformTexture* overrideTexture = nullptr, bool useOverride = false,
	float extraUvU = 0.0f, float extraUvV = 0.0f, bool flipV = false, int cacheSlot = -1,
	bool writeBlendDepth = false)
{
	if (!batch.indices || batch.numIndices < 3 || batch.numVerts == 0)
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
	const CellCache* cache = nullptr;
	const CachedBatch* cached = nullptr;
	if (cacheSlot >= 0)
	{
		cache = findCellCache(cell);
		if (cache && static_cast<unsigned int>(cacheSlot) < cache->batches.size())
		{
			const CachedBatch& entry = cache->batches[cacheSlot];
			// (the cache bakes the current s_landNow tint; drawCellGeometry passes s_landNow as the tint, and the
			// transparent queue copies the tint's values, so compare the values rather than their address)
			const bool sameTint = !tint || tint == s_landNow
				|| (tint[0] == s_landNow[0] && tint[1] == s_landNow[1] && tint[2] == s_landNow[2]);
			if (batch.stride == CELL_VERTEX_SIZE_PACKED && entry.cached
				&& uvOffsetU == 0.0f && uvOffsetV == 0.0f
				&& !transform && !colors && alpha >= 0.999f && sameTint && !flipV)
				cached = &entry;
		}
	}
	if (cached)
	{
		const PlatformTexture* texture = resolveBatchTexture(cell, batch, overrideTexture, useOverride);
		std::uint32_t since = profNow();
		pspReserveDrawList(1024);
		setModelMatrix(cache->model);
#if MWPSP_DEBUG_BATCH_COLORS
		texture = nullptr;
#endif
		drawCompactBatch(batch, *cached, texture, writeBlendDepth, cache->model);
		profAdd(PSP_RP_STATE, since);
		return true;
	}
	if (!batch.verts)
		return true;
	const size_t vertexBytes = static_cast<size_t>(batch.numVerts) * sizeof(GuVertex);
	const size_t indexBytes = static_cast<size_t>(batch.numIndices) * sizeof(unsigned short);
	const bool flipVNow = flipV || !isSpriteVertices(batch.verts);
	const bool copyIndices = batch.indices == s_sortedSpriteIndices || batch.indices == s_spriteIndices
		|| batch.indices == s_precipIndices;
	const unsigned short* indices = batch.indices;
	size_t vertexOffset = alignGeometry(s_frameGeometryUsed, 64);
	std::uint32_t since = profNow();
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
				invalidateCellCaches();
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
	const PlatformTexture* texture = resolveBatchTexture(cell, batch, overrideTexture, useOverride);
#if defined(MWPSP_PROFILE)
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
#endif
#if MWPSP_DEBUG_BATCH_COLORS
	texture = nullptr;
#endif
	std::uint32_t stateSince = profNow();
	pspReserveDrawList(512);
	setTexture(texture, batch);
	setDrawState(batch, writeBlendDepth);
	setModelIdentity();
	// The 16-bit GE depth buffer cannot separate a water plane from terrain a few dozen units below it in the
	// distance (the far half of a pond z-fights with the lake bed and vanishes as the camera turns). Bias water toward
	// the eye by a few depth steps as terrain decals are: enough to stay in front of the bed, small enough not to
	// climb banks or rocks above the surface.
	const bool water = !useOverride && transform == nullptr && (batch.flags & BATCH_SCROLL) && batch.tex >= 0
		&& static_cast<size_t>(batch.tex) < cell.textureNames.size()
		&& cell.textureNames[batch.tex].compare(0, 6, "water_") == 0;
	if (water)
		sceGuDepthOffset(4);
	const bool scenery = cacheSlot >= 0 || water || batch.stride == CELL_VERTEX_SIZE_SHARED
		|| batch.stride == CELL_VERTEX_SIZE_PACKED;
	if (s_worldPass && !s_noDepthWrite && scenery && classifyBatch(batch, transform) == pspGuard::View::Check)
		drawGuarded(kFloatFormat, vertices, indices, batch.numIndices, nullptr);
	else
		drawIndexed(kFloatFormat, vertices, indices, batch.numIndices);
	if (water)
		sceGuDepthOffset(0);
	profAdd(PSP_RP_STATE, stateSince);
	return true;
}

float transparentDepth(const float center[3], const RenderCamera& camera)
{
	return (center[0] - camera.pos[0]) * s_view.forward.x
		+ (center[1] - camera.pos[1]) * s_view.forward.y
		+ (center[2] - camera.pos[2]) * s_view.forward.z;
}

bool drawOrDefer(const Cell& cell, const CellBatch& batch, const RenderCamera& camera,
	const float center[3], const float* transform = nullptr, const unsigned char* colors = nullptr,
	float alpha = 1.0f, const float* tint = nullptr,
	const PlatformTexture* overrideTexture = nullptr, bool useOverride = false,
	float uvOffsetU = 0.0f, float uvOffsetV = 0.0f, bool isSprite = false, bool flipV = false,
	int cacheSlot = -1, bool writeBlendDepth = false)
{
	if (!batch.indices || batch.numIndices < 3 || batch.numVerts == 0 || (!batch.verts && cacheSlot < 0))
		return true;
	if (!(batch.flags & BATCH_BLEND) || (batch.flags & BATCH_DECAL))
		return drawBatch(cell, batch, transform, colors, alpha, tint, overrideTexture, useOverride, uvOffsetU, uvOffsetV,
			flipV, cacheSlot, writeBlendDepth);
	if (s_transparentCount >= kMaxTransparentDraws)
	{
		// (dropping a blended draw is better than aborting the whole frame; the queue holds all of a town's foliage)
		if (!s_transparentOverflowLogged)
		{
			logf("psp renderer: transparent draw queue exceeded %u entries", kMaxTransparentDraws);
			s_transparentOverflowLogged = true;
		}
		return true;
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
	item.geLayout = false;
	return true;
}

constexpr float kExteriorCellUnits = 8192.0f;

struct WorldView
{
	const RenderCamera& camera;
	float planes[5][3];
	float farPlane;
	float fogScale;
	int minCell[2], maxCell[2];

	WorldView(const RenderCamera& camera, float farPlane, float fogScale)
		: camera(camera), farPlane(farPlane), fogScale(fogScale)
	{
		const float right[3] = { s_view.right.x, s_view.right.y, s_view.right.z };
		const float up[3] = { s_view.up.x, s_view.up.y, s_view.up.z };
		const float forward[3] = { s_view.forward.x, s_view.forward.y, s_view.forward.z };
		const float vertical = s_view.slopeY * 1.05f;
		const float horizontal = vertical * (480.0f / 272.0f);
		float lo[2], hi[2];
		s_view.footprint(farPlane, lo, hi);
		for (int k = 0; k < 2; ++k)
		{
			minCell[k] = static_cast<int>(std::floor((camera.pos[k] + lo[k]) / kExteriorCellUnits));
			maxCell[k] = static_cast<int>(std::floor((camera.pos[k] + hi[k]) / kExteriorCellUnits));
		}
		for (int k = 0; k < 3; ++k)
		{
			planes[0][k] = forward[k] * horizontal + right[k];
			planes[1][k] = forward[k] * horizontal - right[k];
			planes[2][k] = forward[k] * vertical + up[k];
			planes[3][k] = forward[k] * vertical - up[k];
			planes[4][k] = -forward[k];
		}
	}

	bool visible(const float lo[3], const float hi[3], float fogLimit = 0.0f) const
	{
		for (int plane = 0; plane < 5; ++plane)
		{
			float distance = plane == 4 ? (fogLimit > 0.0f ? std::min(fogLimit, farPlane) : farPlane) : 0.0f;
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

bool withinMaxDist(const float bmin[3], const float bmax[3], const RenderCamera& camera, float maxDist)
{
	if (!(maxDist > 0.0f))
		return true;
	float d2 = 0.0f;
	for (int k = 0; k < 3; ++k)
	{
		const float p = camera.pos[k];
		const float d = std::max(bmin[k] - p, std::max(p - bmax[k], 0.0f));
		d2 += d * d;
	}
	return d2 <= maxDist * maxDist;
}

int drawCellGeometry(const Cell& cell, const WorldView& view, const World* world, bool decals)
{
	int draws = 0;
	const bool ordered = !decals && cell.drawOrder.size() == cell.batches.size();
	const float fogLimit = cell.fogEnd > 0.0f ? cell.fogEnd * view.fogScale + 512.0f : 0.0f;
	const CellCache* cache = findCellCache(cell);
	auto visibleBatch = [&](const CellBatch& batch) -> bool {
#if MWPSP_NO_TERRAIN
		if (!decals && batch.flags == BATCH_TWO_SIDED && batch.numVerts == 289 && batch.tex >= 0
			&& static_cast<size_t>(batch.tex) < cell.textureNames.size()
			&& cell.textureNames[batch.tex].compare(0, 6, "tx_bc_") == 0)
			return false;
#endif
		if (bool(batch.flags & BATCH_DECAL) != decals)
			return false;
		// The inherited renderer's clutter cutoff and terrain-layer distance, scaled with the adaptive view
		// (renderingmanager.cpp: maxDist * fogScale * detailScale; decals: kTerrainLayerDistance * fogScale).
		float maxDist = (batch.flags & BATCH_DECAL) ? 4000.0f * view.fogScale
			: batch.maxDist * view.fogScale * g_profile.detailScale;
		if (!withinMaxDist(batch.bmin, batch.bmax, view.camera, maxDist))
			return false;
		// PSP GE is triangle/state bound: drop untextured-size clutter whose projected radius is under two pixels
		// (the 3DS relies on the converter's size tiers; many small pieces here have no tier, especially interiors).
		if (decals == bool(batch.flags & BATCH_DECAL) && !(batch.flags & BATCH_DECAL))
		{
			const float dx = (batch.bmax[0] - batch.bmin[0]) * 0.5f;
			const float dy = (batch.bmax[1] - batch.bmin[1]) * 0.5f;
			const float dz = (batch.bmax[2] - batch.bmin[2]) * 0.5f;
			const float radius = std::sqrt(dx * dx + dy * dy + dz * dz);
			const float cx = (batch.bmin[0] + batch.bmax[0]) * 0.5f - view.camera.pos[0];
			const float cy = (batch.bmin[1] + batch.bmax[1]) * 0.5f - view.camera.pos[1];
			const float cz = (batch.bmin[2] + batch.bmax[2]) * 0.5f - view.camera.pos[2];
			const float dist2 = cx * cx + cy * cy + cz * cz;
			const float minPixels = 2.0f;
			const float fovScale = s_view.slopeY > 0.01f ? s_view.slopeY : 0.577f;
			if (dist2 > 1.0f && radius * 136.0f < minPixels * std::sqrt(dist2) * fovScale)
				return false;
		}
		// GU fog uses forward depth, like MW3DS boxVisible. Radial distance
		// dropped still-visible geometry at the corners of the widescreen view.
		return view.visible(batch.bmin, batch.bmax, fogLimit);
	};
	// Walk once. Terrain layers have cumulative alpha weights and must stay
	// in package order even when only some fit in the compact cache.
	bool matrixSet = false;
	for (std::size_t k = 0; k < cell.batches.size(); ++k)
	{
		const std::size_t i = ordered ? cell.drawOrder[k] : k;
		const CellBatch& batch = cell.batches[i];
		if (!visibleBatch(batch))
			continue;
		const bool deferredBlend = (batch.flags & BATCH_BLEND) && !decals;
		const CachedBatch* entry = cachedBatchFor(cache, i, batch);
		if (entry && !deferredBlend)
		{
			if (!matrixSet)
			{
				pspReserveDrawList(256);
				setModelMatrix(cache->model);
				matrixSet = true;
			}
			const PlatformTexture* texture = batch.tex >= 0 && static_cast<size_t>(batch.tex) < cell.textures.size()
				? cell.textures[batch.tex] : nullptr;
#if MWPSP_DEBUG_BATCH_COLORS
			texture = nullptr;
#endif
			std::uint32_t since = profNow();
			drawCompactBatch(batch, *entry, texture, false, cache->model);
			profAdd(PSP_RP_STATE, since);
			++draws;
			continue;
		}
		if (matrixSet && !deferredBlend)
		{
			pspReserveDrawList(256);
			setModelIdentity();
			matrixSet = false;
		}
		const float center[3] = { (batch.bmin[0] + batch.bmax[0]) * 0.5f,
			(batch.bmin[1] + batch.bmax[1]) * 0.5f, (batch.bmin[2] + batch.bmax[2]) * 0.5f };
		if (!drawOrDefer(cell, batch, view.camera, center, nullptr, nullptr, 1.0f, s_landNow, nullptr, false, 0.0f, 0.0f,
			false, false, static_cast<int>(i)))
			return -1;
		if (batch.numIndices >= 3 && (batch.verts || entry) && batch.indices)
			++draws;
	}
	if (matrixSet)
	{
		pspReserveDrawList(256);
		setModelIdentity();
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
		const float placeMaxDist = place.maxDist * view.fogScale * g_profile.detailScale;
		if (!withinMaxDist(place.bmin, place.bmax, view.camera, placeMaxDist))
			continue;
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

constexpr float kSeaTileUnits = 1024.0f;

// Draw one distant-land terrain cell from the compact cache (building it on first use for this gx/gy). Falls back to
// the float expansion when a cell is larger than the cache slot.
bool distantTerrainCached(int gx, int gy, CellBatch& batch)
{
	for (DistantTerrainCache& e : s_distantCache)
		if (e.valid && e.gx == gx && e.gy == gy)
		{
			batch = e.batch;
			return true;
		}
	return false;
}

bool drawDistantTerrain(const Cell& here, int gx, int gy, const CellBatch& batch)
{
	if (batch.numVerts > kDistantCacheMaxVerts)
		return drawBatch(here, batch, nullptr, nullptr, 1.0f, s_landNow);
	DistantTerrainCache* entry = nullptr;
	for (DistantTerrainCache& e : s_distantCache)
		if (e.valid && e.gx == gx && e.gy == gy)
		{
			entry = &e;
			break;
		}
	if (!entry)
	{
		// Never overwrite vertices still referenced by an unsynced GE list.
		unsigned int slot = kDistantCacheSlots;
		for (unsigned int i = 0; i < kDistantCacheSlots; ++i)
			if (!s_distantCache[i].valid)
			{
				slot = i;
				break;
			}
		if (slot == kDistantCacheSlots)
			return drawBatch(here, batch, nullptr, nullptr, 1.0f, s_landNow);
		entry = &s_distantCache[slot];
		entry->valid = true;
		entry->gx = gx;
		entry->gy = gy;
		entry->batch = batch;
		entry->batch.verts = nullptr;
		for (int k = 0; k < 3; ++k)
		{
			entry->model[k * 4 + 0] = k == 0 ? batch.posScale[0] * 32768.0f : 0.0f;
			entry->model[k * 4 + 1] = k == 1 ? batch.posScale[1] * 32768.0f : 0.0f;
			entry->model[k * 4 + 2] = k == 2 ? batch.posScale[2] * 32768.0f : 0.0f;
			entry->model[k * 4 + 3] = batch.posOffset[k];
		}
		CompactVertex* out = s_distantCacheVerts + slot * kDistantCacheMaxVerts;
		const unsigned char* src = static_cast<const unsigned char*>(batch.verts);
		for (unsigned int v = 0; v < batch.numVerts; ++v)
		{
			const unsigned char* vert = src + v * batch.stride;
			std::int16_t pos[4];
			std::uint32_t color = 0;
			std::memcpy(pos, vert, sizeof(pos));
			std::memcpy(&color, vert + 12, sizeof(color));
			unsigned char* rgba = reinterpret_cast<unsigned char*>(&color);
			shadeColor(batch, rgba, pos[3] * (1.0f / 16383.0f), 0, s_landNow);
			out[v].u = 0;
			out[v].v = 0;
			out[v].color = packColor4444(rgba);
			out[v].x = pos[0];
			out[v].y = pos[1];
			out[v].z = pos[2];
		}
		platformWritebackDataCache(out, static_cast<size_t>(batch.numVerts) * sizeof(CompactVertex));
	}
	const unsigned int slot = static_cast<unsigned int>(entry - s_distantCache);
	CompactVertex* verts = s_distantCacheVerts + slot * kDistantCacheMaxVerts;
	std::uint32_t since = profNow();
	pspReserveDrawList(1024);
	setTexture(nullptr, batch);
	setDrawState(batch, false);
	setModelMatrix(entry->model);
	if (classifyBatch(batch, nullptr) == pspGuard::View::Check)
		drawGuarded(kCompactFormat, verts, batch.indices, batch.numIndices, entry->model);
	else
		drawIndexed(kCompactFormat, verts, batch.indices, batch.numIndices);
	setModelIdentity();
	profAdd(PSP_RP_STATE, since);
	return true;
}

int drawExteriorFallback(const Cell& here, const World& world, const WorldView& view, bool water)
{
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
	// The sea uses one repeat per 1024-unit tile, as in the converted exterior. One persistent patch (8x8 tiles in
	// cell-local coordinates) is drawn per visible unloaded cell with a translation model matrix; only its single water
	// colour changes with the hour, so no sea vertices are expanded or rewritten each frame.
	alignas(64) static GuVertex s_seaPatch[kSeaTilesPerSide * kSeaTilesPerSide * 4];
	alignas(64) static unsigned short s_seaIndices[kSeaTilesPerSide * kSeaTilesPerSide * 6];
	static bool s_seaPatchReady;
	static std::uint32_t s_seaPatchColor = 0xFFFFFFFFu;
	// (the old path passed the sampled water colour through makeVertex a second time, which applied the light lift and
	// the hour tint again; keep that exact colour)
	CellBatch waterBatchForShade{};
	waterBatchForShade.flags = BATCH_BLEND | BATCH_TWO_SIDED | BATCH_SCROLL;
	std::uint32_t finalWaterColor = waterColor;
	{
		unsigned char* rgba = reinterpret_cast<unsigned char*>(&finalWaterColor);
		shadeColor(waterBatchForShade, rgba, 0.0f, 0, s_landNow);
	}
	if (water && !s_seaPatchReady)
	{
		for (unsigned int row = 0; row < kSeaTilesPerSide; ++row)
			for (unsigned int col = 0; col < kSeaTilesPerSide; ++col)
			{
				const unsigned int q = (row * kSeaTilesPerSide + col) * 4;
				const float a = col * kSeaTileUnits, b = row * kSeaTileUnits;
				s_seaPatch[q + 0] = { 0.0f, 1.0f, finalWaterColor, a, b, 0.0f };
				s_seaPatch[q + 1] = { 1.0f, 1.0f, finalWaterColor, a + kSeaTileUnits, b, 0.0f };
				s_seaPatch[q + 2] = { 1.0f, 0.0f, finalWaterColor, a + kSeaTileUnits, b + kSeaTileUnits, 0.0f };
				s_seaPatch[q + 3] = { 0.0f, 0.0f, finalWaterColor, a, b + kSeaTileUnits, 0.0f };
				const unsigned short base = static_cast<unsigned short>(q);
				const unsigned short quad[] = { base, u16(base + 1), u16(base + 2), base, u16(base + 2), u16(base + 3) };
				std::memcpy(s_seaIndices + (row * kSeaTilesPerSide + col) * 6, quad, sizeof(quad));
			}
		platformWritebackDataCache(s_seaPatch, sizeof(s_seaPatch));
		platformWritebackDataCache(s_seaIndices, sizeof(s_seaIndices));
		s_seaPatchColor = finalWaterColor;
		s_seaPatchReady = true;
	}
	else if (water && s_seaPatchColor != finalWaterColor)
	{
		for (GuVertex& v : s_seaPatch)
			v.color = finalWaterColor;
		platformWritebackDataCache(s_seaPatch, sizeof(s_seaPatch));
		s_seaPatchColor = finalWaterColor;
	}
	if (!s_distantCacheCenterValid || s_distantCacheCenterGx != centerX || s_distantCacheCenterGy != centerY)
	{
		for (DistantTerrainCache& e : s_distantCache)
			e.valid = false;
		s_distantCacheCenterGx = centerX;
		s_distantCacheCenterGy = centerY;
		s_distantCacheCenterValid = true;
	}
	int draws = 0;
	// Reject whole rows and columns before rebuilding terrain in CPU scratch.
	for (int gy = view.minCell[1]; gy <= view.maxCell[1]; ++gy)
		for (int gx = view.minCell[0]; gx <= view.maxCell[0]; ++gx)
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
				// PSP often has only two detailed cells. The checks above already excluded
				// them. Unloaded neighbours still need their land to occlude the sea.
				// Reuse the compact per-cell cache before asking objectpaging for the cell's grid
				// (the PSP reads that cell's samples from distant.bin on a miss).
				if (!distantTerrainCached(gx, gy, batch))
				{
					if (!distantTerrainBatch(gx, gy, batch) || !view.visible(batch.bmin, batch.bmax))
						continue;
				}
				else if (!view.visible(batch.bmin, batch.bmax))
					continue;
				if (!drawDistantTerrain(here, gx, gy, batch))
					return -1;
				++draws;
			}
			else
			{
				const float x = gx * kExteriorCellUnits, y = gy * kExteriorCellUnits, z = here.waterZ;
				const float lo[3] = { x, y, z }, hi[3] = { x + kExteriorCellUnits, y + kExteriorCellUnits, z };
				if (!view.visible(lo, hi))
					continue;
				batch.tex = -1;
				batch.flags = BATCH_BLEND | BATCH_TWO_SIDED | BATCH_SCROLL;
				batch.verts = s_seaPatch;
				batch.indices = s_seaIndices;
				batch.numVerts = kSeaTilesPerSide * kSeaTilesPerSide * 4;
				batch.numIndices = kSeaTilesPerSide * kSeaTilesPerSide * 6;
				const float transform[12] = { 1, 0, 0, x, 0, 1, 0, y, 0, 0, 1, z };
				std::uint32_t since = profNow();
				pspReserveDrawList(1024);
				setTexture(waterTexture, batch);
				if (!s_waterFrameNow)
					setTexTransform(1.0f, 1.0f, pspUV::scrollOffset(s_worldTime, 0.04f), 0.0f);
				setDrawState(batch, false);
				setModelMatrix(transform);
				sceGuDepthOffset(4);
				std::memcpy(batch.bmin, lo, sizeof(lo));
				std::memcpy(batch.bmax, hi, sizeof(hi));
				if (classifyBatch(batch, nullptr) == pspGuard::View::Check)
					drawGuarded(kFloatFormat, s_seaPatch, batch.indices, batch.numIndices, transform);
				else
					drawIndexed(kFloatFormat, s_seaPatch, batch.indices, batch.numIndices);
				sceGuDepthOffset(0);
				setModelIdentity();
				profAdd(PSP_RP_STATE, since);
				++draws;
				continue;
			}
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
// PSP actor meshes from the libraries are stored in the GE's own 24-byte layout with the V flipped and the baked light
// applied (animation.cpp readBatchBuffers), so they draw straight from their linear buffers with a per-mesh model matrix
// instead of expanding every vertex every frame. Blended / fading ones queue for depth sorting and expand here.
struct GeActorVertex
{
	float u, v;
	std::uint32_t color;
	float x, y, z;
};
static_assert(sizeof(GeActorVertex) == 24, "PSP GE actor vertex layout");

bool drawGeActorMesh(const ActorMesh& mesh, const float transform[12], const PlatformTexture* texture,
	bool writeBlendDepth)
{
	if (!mesh.verts || !mesh.indices || mesh.numIndices < 3 || mesh.numVerts == 0)
		return true;
	if (mesh.numVerts > 65536)
		return false;
	CellBatch batch{};
	batch.tex = mesh.tex;
	batch.flags = mesh.flags & (BATCH_BLEND | BATCH_TEST | BATCH_TWO_SIDED | BATCH_CLAMP | BATCH_ADDITIVE);
	batch.alphaRef = mesh.alphaRef;
	batch.numVerts = mesh.numVerts;
	batch.numIndices = mesh.numIndices;
	batch.verts = mesh.verts;
	batch.indices = mesh.indices;
	batch.stride = 24;
#if MWPSP_DEBUG_BATCH_COLORS
	texture = nullptr;
#endif
	std::uint32_t since = profNow();
	pspReserveDrawList(1024);
	setTexture(texture, batch);
	setDrawState(batch, writeBlendDepth);
	setModelMatrix(transform);
	drawIndexed(kFloatFormat, batch.verts, batch.indices, batch.numIndices);
	profAdd(PSP_RP_STATE, since);
	return true;
}

bool drawGeMeshExpanded(const Cell& cell, const CellBatch& batch, const float* transform, float alpha,
	const PlatformTexture* texture, bool writeBlendDepth)
{
	(void)cell;
	if (!batch.verts || !batch.indices || batch.numIndices < 3 || batch.numVerts == 0)
		return true;
	if (batch.numVerts > 65536)
		return false;
	const size_t vertexBytes = static_cast<size_t>(batch.numVerts) * sizeof(GuVertex);
	if (vertexBytes > kFrameGeometryBytes)
		return false;
	size_t vertexOffset = alignGeometry(s_frameGeometryUsed, 64);
	std::uint32_t since = profNow();
	if (vertexOffset + vertexBytes > kFrameGeometryBytes)
	{
		if (s_mapNoFlush)
			return true;
		pspFlushDrawList();
		if (s_staticGeometryEnd + vertexBytes > kFrameGeometryBytes)
		{
			invalidateCellCaches();
			s_staticGeometryEnd = 0;
		}
		vertexOffset = s_staticGeometryEnd;
	}
	GuVertex* out = reinterpret_cast<GuVertex*>(s_frameGeometry + vertexOffset);
	const unsigned char* src = static_cast<const unsigned char*>(batch.verts);
	for (unsigned int v = 0; v < batch.numVerts; ++v)
	{
		GeActorVertex in;
		std::memcpy(&in, src + v * 24, sizeof(in));
		out[v].u = in.u;
		out[v].v = in.v;
		out[v].color = in.color;
		if (alpha < 0.999f)
		{
			unsigned char* rgba = reinterpret_cast<unsigned char*>(&out[v].color);
			rgba[3] = static_cast<unsigned char>(rgba[3] * alpha);
		}
		if (transform)
		{
			const float p[3] = { in.x, in.y, in.z };
			float world[3];
			transformPoint(transform, p, world);
			out[v].x = world[0]; out[v].y = world[1]; out[v].z = world[2];
		}
		else
		{
			out[v].x = in.x; out[v].y = in.y; out[v].z = in.z;
		}
		out[v].x -= s_eye.x;
		out[v].y -= s_eye.y;
		out[v].z -= s_eye.z;
	}
	platformWritebackDataCache(out, vertexBytes);
	s_frameGeometryUsed = vertexOffset + vertexBytes;
	profAdd(PSP_RP_EXPAND, since);
#if MWPSP_DEBUG_BATCH_COLORS
	texture = nullptr;
#endif
	pspReserveDrawList(1024);
	setTexture(texture, batch);
	setDrawState(batch, writeBlendDepth);
	setModelIdentity();
	drawIndexed(kFloatFormat, out, batch.indices, batch.numIndices);
	profAdd(PSP_RP_STATE, since);
	return true;
}

bool deferGeActorMesh(const Cell& cell, const ActorMesh& mesh, const float transform[12], float alpha,
	const PlatformTexture* texture, const float center[3], const RenderCamera& camera, bool writeBlendDepth)
{
	if (!mesh.verts || !mesh.indices || mesh.numIndices < 3 || mesh.numVerts == 0)
		return true;
	if (s_transparentCount >= kMaxTransparentDraws)
	{
		// (dropping a blended draw is better than aborting the whole frame; the queue holds all of a town's foliage)
		if (!s_transparentOverflowLogged)
		{
			logf("psp renderer: transparent draw queue exceeded %u entries", kMaxTransparentDraws);
			s_transparentOverflowLogged = true;
		}
		return true;
	}
	TransparentDraw& item = s_transparent[s_transparentCount++];
	item.cell = &cell;
	item.batch = CellBatch{};
	item.batch.tex = mesh.tex;
	item.batch.flags = mesh.flags & (BATCH_BLEND | BATCH_TEST | BATCH_TWO_SIDED | BATCH_CLAMP | BATCH_ADDITIVE);
	if (alpha < 0.999f)
		item.batch.flags |= BATCH_BLEND;
	item.batch.alphaRef = mesh.alphaRef;
	item.batch.numVerts = mesh.numVerts;
	item.batch.numIndices = mesh.numIndices;
	item.batch.verts = mesh.verts;
	item.batch.indices = mesh.indices;
	item.batch.stride = 24;
	item.hasTransform = true;
	std::memcpy(item.transform, transform, sizeof(item.transform));
	item.colors = nullptr;
	item.alpha = alpha;
	item.hasTint = false;
	item.tint[0] = item.tint[1] = item.tint[2] = 1.0f;
	item.texture = texture;
	item.useTexture = true;
	item.isSprite = false;
	item.flipV = false;
	item.writeBlendDepth = writeBlendDepth;
	item.depth = transparentDepth(center, camera);
	item.uvOffsetU = 0.0f;
	item.uvOffsetV = 0.0f;
	item.cacheSlot = -1;
	item.geLayout = true;
	return true;
}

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
		if (item.geLayout)
		{
			if (!drawGeMeshExpanded(*item.cell, item.batch, item.hasTransform ? item.transform : nullptr,
				item.alpha, item.useTexture ? item.texture : nullptr, item.writeBlendDepth))
				return false;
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


const PlatformTexture* causticTexture(u32 glow)
{
	if (!glow)
		return nullptr;
	if (s_causticFrames.empty())
	{
		if (!s_causticTried)
			s_causticWanted = true;
		return nullptr;
	}
	const int count = static_cast<int>(s_causticFrames.size());
	int frame = static_cast<int>(s_worldTime * 20.0f) % count;
	if (frame < 0)
		frame += count;
	return &s_causticFrames[frame];
}

u32 causticPackedColour(u32 glow)
{
	// glow is 0xRRGGBB; GE color bytes are RGBA little-endian (A in the high byte)
	const u32 r = (glow >> 16) & 255, g = (glow >> 8) & 255, b = glow & 255;
	return 0xFF000000u | (b << 16) | (g << 8) | r;
}

bool beginShimmerVertices(u32 count, GuVertex*& out)
{
	const size_t vertexBytes = static_cast<size_t>(count) * sizeof(GuVertex);
	if (vertexBytes > kFrameGeometryBytes)
		return false;
	size_t vertexOffset = alignGeometry(s_frameGeometryUsed, 64);
	if (vertexOffset + vertexBytes > kFrameGeometryBytes)
	{
		if (s_mapNoFlush)
			return false;
		pspFlushDrawList();
		if (s_staticGeometryEnd + vertexBytes > kFrameGeometryBytes)
		{
			invalidateCellCaches();
			s_staticGeometryEnd = 0;
		}
		vertexOffset = s_staticGeometryEnd;
	}
	out = reinterpret_cast<GuVertex*>(s_frameGeometry + vertexOffset);
	s_frameGeometryUsed = vertexOffset + vertexBytes;
	return true;
}

bool drawShimmerState(GuVertex* out, size_t vertexBytes, const u16* indices, u32 numIndices, bool twoSided,
	bool worldPass)
{
	if (!out || !indices || numIndices < 3)
		return true;
	const PlatformTexture* tex = causticTexture(1);
	if (!tex)
	{
		// 3DS fallback when caustic frames are absent: pulse the enchantment colour flat over the lit item.
		const float pulse = 0.30f + 0.12f * std::sin(s_worldTime * 4.0f);
		const unsigned char alpha = static_cast<unsigned char>(std::max(0.0f, std::min(1.0f, pulse)) * 255.0f);
		const u32 count = static_cast<u32>(vertexBytes / sizeof(GuVertex));
		for (u32 i = 0; i < count; ++i)
			reinterpret_cast<unsigned char*>(&out[i].color)[3] = alpha;
	}
	platformWritebackDataCache(out, vertexBytes);
	CellBatch sb{};
	sb.tex = -1;
	sb.flags = static_cast<u8>(BATCH_BLEND | BATCH_ADDITIVE | BATCH_DECAL | (twoSided ? BATCH_TWO_SIDED : 0));
	sb.numVerts = static_cast<u32>(vertexBytes / sizeof(GuVertex));
	sb.numIndices = numIndices;
	sb.verts = out;
	sb.indices = const_cast<u16*>(indices);
	sb.stride = 24;
	sb.uvScale[0] = sb.uvScale[1] = 1.0f;
#if defined(MWPSP_PROFILE)
	static bool loggedShimmer;
	if (!loggedShimmer)
	{
		loggedShimmer = true;
		if (tex)
			logf("shimmer: enchanted caustic pass (%u verts, %u indices, frame %d/%d)", (unsigned)sb.numVerts,
				(unsigned)numIndices, static_cast<int>(s_worldTime * 20.0f) % static_cast<int>(s_causticFrames.size()),
				(int)s_causticFrames.size());
		else
			logf("shimmer: flat pulse fallback (%u verts, %u indices; caustic frames absent)",
				(unsigned)sb.numVerts, (unsigned)numIndices);
	}
#endif
	pspReserveDrawList(1024);
	setTexture(tex, sb);
	setDrawState(sb, false);
	setModelIdentity();
	if (worldPass && s_worldPass)
		drawGuarded(kFloatFormat, out, indices, numIndices, nullptr);
	else
		drawIndexed(kFloatFormat, out, indices, numIndices);
	return true;
}

bool drawShimmerCellRange(const Cell& cell, const CellBatch& batch, const u16* indices, u32 numIndices, u32 glow)
{
	(void)cell;
	if (!glow || !indices || numIndices < 3 || !batch.verts)
		return true;
	if (batch.stride != CELL_VERTEX_SIZE_PACKED)
		return true;                // shared/legacy layouts keep their plain shader-colour path
	GuVertex* out = nullptr;
	if (!beginShimmerVertices(batch.numVerts, out))
		return true;
	const u32 color = causticPackedColour(glow);
	const unsigned char* src = static_cast<const unsigned char*>(batch.verts);
	for (u32 i = 0; i < batch.numVerts; ++i)
	{
		const unsigned char* v = src + static_cast<size_t>(i) * batch.stride;
		std::int16_t pos[4] = {}, uv[2] = {};
		std::memcpy(pos, v, sizeof(pos));
		std::memcpy(uv, v + 8, sizeof(uv));
		GuVertex& o = out[i];
		o.x = batch.posOffset[0] + pos[0] * batch.posScale[0] - s_eye.x;
		o.y = batch.posOffset[1] + pos[1] * batch.posScale[1] - s_eye.y;
		o.z = batch.posOffset[2] + pos[2] * batch.posScale[2] - s_eye.z;
		o.u = uv[0] * batch.uvScale[0] * 2.0f;
		o.v = (1.0f - uv[1] * batch.uvScale[1]) * 2.0f;
		o.color = color;
	}
	return drawShimmerState(out, static_cast<size_t>(batch.numVerts) * sizeof(GuVertex), indices, numIndices,
		(batch.flags & BATCH_TWO_SIDED) != 0, true);
}

bool drawShimmerActorMesh(const Cell& cell, const ActorMesh& mesh, const float transform[12], u32 glow,
	bool worldPass)
{
	(void)cell;
	if (!glow || !mesh.verts || !mesh.indices || mesh.numIndices < 3 || mesh.numVerts == 0)
		return true;
	if (mesh.numVerts > 65536)
		return false;
	GuVertex* out = nullptr;
	if (!beginShimmerVertices(mesh.numVerts, out))
		return true;
	const u32 color = causticPackedColour(glow);
	const unsigned char* src = static_cast<const unsigned char*>(mesh.verts);
	for (u32 i = 0; i < mesh.numVerts; ++i)
	{
		GuVertex& o = out[i];
		if (mesh.geLayout)
		{
			GeActorVertex in;
			std::memcpy(&in, src + static_cast<size_t>(i) * 24, sizeof(in));
			float world[3];
			const float local[3] = { in.x, in.y, in.z };
			transformPoint(transform, local, world);
			o.x = world[0] - s_eye.x;
			o.y = world[1] - s_eye.y;
			o.z = world[2] - s_eye.z;
			o.u = in.u * 2.0f;
			o.v = in.v * 2.0f;
		}
		else
		{
			const float* in = reinterpret_cast<const float*>(src + static_cast<size_t>(i) * 24);
			float world[3];
			transformPoint(transform, in, world);
			o.x = world[0] - s_eye.x;
			o.y = world[1] - s_eye.y;
			o.z = world[2] - s_eye.z;
			o.u = in[3] * 2.0f;
			o.v = (1.0f - in[4]) * 2.0f;
		}
		o.color = color;
	}
	return drawShimmerState(out, static_cast<size_t>(mesh.numVerts) * sizeof(GuVertex), mesh.indices, mesh.numIndices,
		(mesh.flags & BATCH_TWO_SIDED) != 0, worldPass);
}

bool drawShimmerPackedTransformed(const CellBatch& batch, const float transform[12], u32 glow)
{
	if (!glow || !batch.verts || !batch.indices || batch.numIndices < 3 || batch.numVerts == 0)
		return true;
	if (batch.stride != CELL_VERTEX_SIZE_PACKED)
		return true;
	GuVertex* out = nullptr;
	if (!beginShimmerVertices(batch.numVerts, out))
		return true;
	const u32 color = causticPackedColour(glow);
	const unsigned char* src = static_cast<const unsigned char*>(batch.verts);
	for (u32 i = 0; i < batch.numVerts; ++i)
	{
		const unsigned char* v = src + static_cast<size_t>(i) * batch.stride;
		std::int16_t pos[4] = {}, uv[2] = {};
		std::memcpy(pos, v, sizeof(pos));
		std::memcpy(uv, v + 8, sizeof(uv));
		const float local[3] = {
			batch.posOffset[0] + pos[0] * batch.posScale[0],
			batch.posOffset[1] + pos[1] * batch.posScale[1],
			batch.posOffset[2] + pos[2] * batch.posScale[2]
		};
		float world[3];
		transformPoint(transform, local, world);
		GuVertex& o = out[i];
		o.x = world[0] - s_eye.x;
		o.y = world[1] - s_eye.y;
		o.z = world[2] - s_eye.z;
		o.u = uv[0] * batch.uvScale[0] * 2.0f;
		o.v = (1.0f - uv[1] * batch.uvScale[1]) * 2.0f;
		o.color = color;
	}
	return drawShimmerState(out, static_cast<size_t>(batch.numVerts) * sizeof(GuVertex), batch.indices,
		batch.numIndices, (batch.flags & BATCH_TWO_SIDED) != 0, true);
}

#if defined(MWPSP_PROFILE)
unsigned s_pspPieceMeshTints;
#endif

void dynamicActorTint(const Actor& a, float out[3])
{
	for (int k = 0; k < 3; ++k)
	{
		const float all = a.tint[k];
		const float lamp = a.lamp[k] < a.tint[k] ? a.lamp[k] : a.tint[k];
		const float held = a.heldLight[k] * 128.0f;
		const float now = a.lampSplit ? a.lampNow[k] : lamp;
		out[k] = all > 0.0f ? (s_landNow[k] * (all - lamp) + now + held) / all
			: s_landNow[k] + (now + held) / 64.0f;
		if (a.dressed)
			out[k] *= (all > 0.0f ? all / 64.0f : 1.0f) * kPieceLight;
	}
}

// Updates world library actors' GE vertex colours from their base colours: day/night actorTint, the nearby lamps and
// other people's torches (Session::updateLights), Night Eye and the player's carried light. Runs at 15 Hz (same cadence
// as the shared lamp computation); direct actor meshes keep their GE-layout positions/UVs untouched.
void updateActorLighting(World& world)
{
	static unsigned tick;
	if ((tick++ & 3) != 0)
		return;
	const bool hasCarried = s_carriedRadius > 0.0f
		&& (s_carriedRgb[0] > 0.0f || s_carriedRgb[1] > 0.0f || s_carriedRgb[2] > 0.0f);
	const float carriedR2 = s_carriedRadius * s_carriedRadius;
	unsigned relitMeshes = 0, relitVerts = 0;
	for (LoadedCell* loaded : world.loaded)
	{
		if (!loaded)
			continue;
		for (Actor& actor : loaded->actors.actors)
		{
			float tint[3];
			dynamicActorTint(actor, tint);
			const float ax = actor.place[3] - s_carriedPos[0];
			const float ay = actor.place[7] - s_carriedPos[1];
			const float az = actor.place[11] - s_carriedPos[2];
			const float nearRange = s_carriedRadius + 220.0f;
			const bool carryNow = hasCarried && ax * ax + ay * ay + az * az < nearRange * nearRange;
			bool tintChanged = std::fabs(actor.pspAmbient - s_ambientAdd) > 0.005f;
			for (int k = 0; k < 3; ++k)
				if (std::fabs(actor.pspTint[k] - tint[k]) > 0.004f)
					tintChanged = true;
			bool carryChanged = carryNow != actor.pspCarryApplied;
			if (carryNow)
			{
				const float dx = s_carriedPos[0] - actor.pspCarryPos[0], dy = s_carriedPos[1] - actor.pspCarryPos[1];
				const float dz = s_carriedPos[2] - actor.pspCarryPos[2];
				if (dx * dx + dy * dy + dz * dz > 64.0f || std::fabs(s_carriedRadius - actor.pspCarryRadius) > 0.5f
					|| std::fabs(s_carriedRgb[0] - actor.pspCarryRgb[0]) > 0.01f
					|| std::fabs(s_carriedRgb[1] - actor.pspCarryRgb[1]) > 0.01f
					|| std::fabs(s_carriedRgb[2] - actor.pspCarryRgb[2]) > 0.01f)
					carryChanged = true;
			}
			if (!tintChanged && !carryChanged)
				continue;
			for (ActorMesh& mesh : actor.meshes)
			{
				if (!mesh.geLayout || mesh.gpuSkin || !mesh.baseColors || !mesh.verts || mesh.numVerts == 0)
					continue;
				float transform[12];
				if (carryNow)
					actorMeshMatrix(actor, mesh, transform);
				unsigned char* raw = static_cast<unsigned char*>(mesh.verts);
				bool changed = false;
				for (u32 i = 0; i < mesh.numVerts; ++i)
				{
					const u16 base = mesh.baseColors[i];
					float r = ((base >> 11) & 0x1F) * (255.0f / 31.0f) * tint[0] + s_ambientAdd * 255.0f;
					float g = ((base >> 5) & 0x3F) * (255.0f / 63.0f) * tint[1] + s_ambientAdd * 255.0f;
					float bl = (base & 0x1F) * (255.0f / 31.0f) * tint[2] + s_ambientAdd * 255.0f;
					if (carryNow)
					{
						float local[3];
						std::memcpy(local, raw + static_cast<size_t>(i) * 24 + 12, sizeof(local));
						float worldPos[3];
						transformPoint(transform, local, worldPos);
						const float dx = worldPos[0] - s_carriedPos[0];
						const float dy = worldPos[1] - s_carriedPos[1];
						const float dz = worldPos[2] - s_carriedPos[2];
						const float d2 = dx * dx + dy * dy + dz * dz;
						if (d2 < carriedR2)
						{
							const float f = 1.0f - d2 / carriedR2;
							r += s_carriedRgb[0] * f * 255.0f;
							g += s_carriedRgb[1] * f * 255.0f;
							bl += s_carriedRgb[2] * f * 255.0f;
						}
					}
					unsigned char* out = raw + static_cast<size_t>(i) * 24 + 8;
					const unsigned char nr = static_cast<unsigned char>(std::max(0.0f, std::min(255.0f, r)));
					const unsigned char ng = static_cast<unsigned char>(std::max(0.0f, std::min(255.0f, g)));
					const unsigned char nb = static_cast<unsigned char>(std::max(0.0f, std::min(255.0f, bl)));
					if (out[0] != nr || out[1] != ng || out[2] != nb)
					{
						out[0] = nr; out[1] = ng; out[2] = nb;
						changed = true;
					}
				}
				if (changed)
				{
					platformWritebackDataCache(mesh.verts, static_cast<size_t>(mesh.numVerts) * 24);
					++relitMeshes;
					relitVerts += mesh.numVerts;
				}
			}
			for (int k = 0; k < 3; ++k)
				actor.pspTint[k] = tint[k];
			actor.pspAmbient = s_ambientAdd;
			actor.pspCarryApplied = carryNow;
			if (carryNow)
			{
				for (int k = 0; k < 3; ++k)
				{
					actor.pspCarryPos[k] = s_carriedPos[k];
					actor.pspCarryRgb[k] = s_carriedRgb[k];
				}
				actor.pspCarryRadius = s_carriedRadius;
			}
		}
	}
#if defined(MWPSP_PROFILE)
	static bool loggedActorLighting;
	if (!loggedActorLighting && relitMeshes)
	{
		loggedActorLighting = true;
		logf("light: actors relit %u meshes, %u verts (tint/ambient/carried)", relitMeshes, relitVerts);
	}
	static bool loggedPieceLighting;
	if (!loggedPieceLighting && s_pspPieceMeshTints)
	{
		loggedPieceLighting = true;
		logf("light: piece meshes tinted %u (dressed/player pieces, per-frame expansion)", s_pspPieceMeshTints);
	}
#endif
}

const PlatformTexture* effectTexture(Session& session, int effect, bool overrideTexture, const PlatformTexture* own);

bool drawFpPieceItems(Session& session, World& world, const Cell& textureCell, const FpPiece& piece,
	const float transform[12], u32 glow, const RenderCamera* camera = nullptr, float time = 0.0f, bool loop = false,
	float flight = -1.0f, float speed = 0.0f, const float dir[3] = nullptr, int boltEffect = -1)
{
	(void)world;
	for (const ActorMesh& mesh : piece.meshes)
	{
		if (!mesh.sprites.empty())
		{
			// A bolt's '#pfx' piece sheds particles where it has been (3DS effectmanager projectile draw): each emission
			// record is born again every cycle and stays behind as the bolt leaves.
			if (flight < 0.0f || !camera || (mesh.tex < 0 && mesh.fx == false) || mesh.tex < 0
				|| static_cast<size_t>(mesh.tex) >= piece.textures.size())
				continue;
			const float cycle = piece.length > 0.0f ? piece.length : 1.0f;
			const PlatformTexture* texture = effectTexture(session, boltEffect, mesh.fx, piece.textures[mesh.tex]);
			const float right[3] = { std::cos(camera->yaw), -std::sin(camera->yaw), 0.0f };
			const float up[3] = { std::sin(camera->yaw) * std::sin(camera->pitch),
				std::cos(camera->yaw) * std::sin(camera->pitch), std::cos(camera->pitch) };
			const float signs[4][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } };
			for (size_t r = 0; r + 9 <= mesh.sprites.size() && s_spriteCount < kMaxParticleSprites; r += 9)
			{
				const float* rec = &mesh.sprites[r];
				if (rec[0] < 0.0f || rec[0] > flight)
					continue;
				const int kMax = static_cast<int>((flight - rec[0]) / cycle);
				for (int k = kMax; k >= 0 && s_spriteCount < kMaxParticleSprites; --k)
				{
					const float a = flight - rec[0] - k * cycle;
					if (a >= rec[7])
						break;
					if (a < 0.0f)
						continue;
					if (rec[7] <= 0.0f)
						continue;
					float local[3];
					for (int c = 0; c < 3; ++c)
						local[c] = rec[1 + c] + rec[4 + c] * a + 0.5f * mesh.spriteAccel[c] * a * a;
					float center[3];
					transformPoint(transform, local, center);
					if (speed > 0.0f && dir)
						for (int c = 0; c < 3; ++c)
							center[c] -= dir[c] * speed * a;
					float half = rec[8];
					if (mesh.spriteGrow > 0.0f && a < mesh.spriteGrow)
						half *= a / mesh.spriteGrow;
					if (mesh.spriteFade > 0.0f && rec[7] - a < mesh.spriteFade)
						half *= (rec[7] - a) / mesh.spriteFade;
					if (half <= 0.001f)
						continue;
					std::uint32_t color = mesh.spriteKeyC.empty() ? 0xFFFFFFFFu : mesh.spriteKeyC[0];
					const float f = a / rec[7];
					for (size_t q = 0; q + 1 < mesh.spriteKeyT.size() && q + 1 < mesh.spriteKeyC.size(); ++q)
						if (f >= mesh.spriteKeyT[q])
						{
							const float t0 = mesh.spriteKeyT[q], t1 = mesh.spriteKeyT[q + 1];
							const float w = t1 > t0 ? std::min(1.0f, (f - t0) / (t1 - t0)) : 1.0f;
							color = 0;
							for (int ch = 0; ch < 4; ++ch)
							{
								const float a0 = (mesh.spriteKeyC[q] >> (8 * ch)) & 255;
								const float a1 = (mesh.spriteKeyC[q + 1] >> (8 * ch)) & 255;
								color |= static_cast<std::uint32_t>(a0 + (a1 - a0) * w) << (8 * ch);
							}
						}
					const unsigned int qi = s_spriteCount++, v = qi * 4, ix = qi * 6;
					for (int c = 0; c < 4; ++c)
					{
						SpriteSource& out = s_spriteVertices[v + c];
						out.u = (c == 1 || c == 2) ? 1.0f : 0.0f;
						out.v = (c >= 2) ? 1.0f : 0.0f;
						out.color = color;
						out.x = center[0] + half * (right[0] * signs[c][0] + up[0] * signs[c][1]);
						out.y = center[1] + half * (right[1] * signs[c][0] + up[1] * signs[c][1]);
						out.z = center[2] + half * (right[2] * signs[c][0] + up[2] * signs[c][1]);
					}
					const unsigned short inds[6] = { static_cast<unsigned short>(v), static_cast<unsigned short>(v + 1),
						static_cast<unsigned short>(v + 2), static_cast<unsigned short>(v),
						static_cast<unsigned short>(v + 2), static_cast<unsigned short>(v + 3) };
					std::memcpy(&s_spriteIndices[ix], inds, sizeof(inds));
					CellBatch sprite{};
					sprite.tex = mesh.tex;
					sprite.flags = BATCH_BLEND | BATCH_TEST | BATCH_TWO_SIDED | BATCH_CLAMP | (mesh.flags & BATCH_ADDITIVE);
					sprite.numVerts = 4;
					sprite.numIndices = 6;
					sprite.verts = &s_spriteVertices[v];
					sprite.indices = &s_spriteIndices[ix];
					sprite.stride = 24;
					sprite.uvScale[0] = sprite.uvScale[1] = 1.0f;
					if (!drawOrDefer(textureCell, sprite, *camera, center, nullptr, nullptr, 1.0f, nullptr, texture, true,
						0.0f, 0.0f, true))
						return false;
				}
			}
			continue;
		}
		if (!mesh.verts || !mesh.indices || mesh.numIndices < 3 || mesh.numVerts == 0 || mesh.numVerts > 65536)
			continue;
		const PlatformTexture* texture = mesh.tex >= 0 && static_cast<size_t>(mesh.tex) < piece.textures.size()
			? piece.textures[mesh.tex] : nullptr;
		float localTransform[12];
		const float* useTransform = transform;
		if (camera && (!mesh.track.empty() || mesh.billboard))
		{
			if (!pspEffectRender::trackMatrix(mesh.track.data(), mesh.track.size() / 12, mesh.radius,
				mesh.billboard, transform, time, camera->yaw, camera->pitch, localTransform))
				continue;
			useTransform = localTransform;
		}
		float alpha = 1.0f, uvU = 0.0f, uvV = 0.0f;
		if (!mesh.alphaTrack.empty())
		{
			const size_t count = mesh.alphaTrack.size();
			alpha = mesh.alphaTrack[pspEffectRender::frame(time, kVfxFps, count, loop)];
		}
		if (!mesh.uvTrack.empty())
		{
			const size_t count = mesh.uvTrack.size() / 2;
			const size_t frame = pspEffectRender::frame(time, kVfxFps, count, loop);
			uvU = mesh.uvTrack[frame * 2];
			uvV = -mesh.uvTrack[frame * 2 + 1];
		}
		if (mesh.flipFrames && mesh.flipCols && mesh.flipRows)
		{
			const int frame = static_cast<int>(pspEffectRender::frame(time, mesh.flipFps, mesh.flipFrames, loop));
			uvU = static_cast<float>(frame % mesh.flipCols) / mesh.flipCols;
			uvV = -static_cast<float>(frame / mesh.flipCols) / mesh.flipRows;
		}
		void* verts = mesh.verts;
		if (!mesh.pathFrames.empty())
			verts = mesh.pathFrames[pspEffectRender::frame(time, mesh.pathFps, mesh.pathFrames.size(), false)];
		CellBatch batch{};
		batch.tex = mesh.tex;
		batch.flags = mesh.flags & (BATCH_BLEND | BATCH_TEST | BATCH_TWO_SIDED | BATCH_CLAMP | BATCH_ADDITIVE);
		batch.alphaRef = mesh.alphaRef;
		batch.numVerts = mesh.numVerts;
		batch.numIndices = mesh.numIndices;
		batch.verts = verts;
		batch.indices = mesh.indices;
		batch.stride = 24;
		batch.uvScale[0] = batch.uvScale[1] = 1.0f;
		if (alpha < 0.999f)
			batch.flags |= BATCH_BLEND;
		if (!drawBatch(textureCell, batch, useTransform, nullptr, alpha, nullptr, texture, true, uvU, uvV,
			false, -1, false))
			return false;
		if (glow && !(mesh.flags & BATCH_BLEND))
			if (!drawShimmerActorMesh(textureCell, mesh, useTransform, glow, true))
				return false;
	}
	return true;
}

// Additive camera-facing glow quad for a spell projectile or bolt whose model is missing (3DS effectmanager's glow).
bool drawProjectileGlow(const Cell& textureCell, const RenderCamera& camera, const float pos[3], u32 glow,
	float half, unsigned int alpha)
{
	if (!(half > 0.0f) || !alpha || s_projectileGlowCount >= kMaxProjectileGlows)
		return true;
	const unsigned int quad = s_projectileGlowCount++;
	const float cr = static_cast<float>(glow & 0xFFu);
	const float cg = static_cast<float>((glow >> 8) & 0xFFu);
	const float cb = static_cast<float>((glow >> 16) & 0xFFu);
	const unsigned int color = static_cast<unsigned int>(std::min(255.0f, cr + 48.0f))
		| (static_cast<unsigned int>(std::min(255.0f, cg + 48.0f)) << 8)
		| (static_cast<unsigned int>(std::min(255.0f, cb + 48.0f)) << 16)
		| (alpha << 24);
	const float right[3] = { std::cos(camera.yaw), -std::sin(camera.yaw), 0.0f };
	const float up[3] = { std::sin(camera.yaw) * std::sin(camera.pitch),
		std::cos(camera.yaw) * std::sin(camera.pitch), std::cos(camera.pitch) };
	const float signs[4][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } };
	SpriteSource* out = &s_projectileGlowVertices[quad * 4];
	for (int c = 0; c < 4; ++c)
	{
		out[c].x = pos[0] + half * (right[0] * signs[c][0] + up[0] * signs[c][1]);
		out[c].y = pos[1] + half * (right[1] * signs[c][0] + up[1] * signs[c][1]);
		out[c].z = pos[2] + half * (right[2] * signs[c][0] + up[2] * signs[c][1]);
		out[c].u = 0.0f; out[c].v = 0.0f; out[c].color = color;
	}
	const unsigned short base = static_cast<unsigned short>(quad * 4);
	const unsigned short inds[6] = { base, static_cast<unsigned short>(base + 1), static_cast<unsigned short>(base + 2),
		base, static_cast<unsigned short>(base + 2), static_cast<unsigned short>(base + 3) };
	std::memcpy(&s_projectileGlowIndices[quad * 6], inds, sizeof(inds));
	CellBatch batch{};
	batch.tex = -1;
	batch.flags = BATCH_BLEND | BATCH_ADDITIVE | BATCH_TWO_SIDED;
	batch.numVerts = 4;
	batch.numIndices = 6;
	batch.verts = out;
	batch.indices = &s_projectileGlowIndices[quad * 6];
	batch.stride = 24;
	batch.uvScale[0] = batch.uvScale[1] = 1.0f;
#if defined(MWPSP_PROFILE)
	static bool loggedGlow;
	if (!loggedGlow)
	{
		loggedGlow = true;
		logf("projectile: additive glow fallback (0x%08X)", (unsigned)glow);
	}
#endif
	return drawOrDefer(textureCell, batch, camera, pos, nullptr, nullptr, 1.0f, nullptr, nullptr, false,
		0.0f, 0.0f, false, false, -1, false);
}

// Dropped items and in-flight projectiles (3DS effectmanager.cpp): first-person item pieces placed in the world.
bool drawDroppedAndProjectiles(Session& session, World& world, const RenderCamera& camera)
{
	if (!session.vm.ready)
		return true;
	const Cell& textureCell = world.here();
	for (int i : world.spawned)
	{
		if (i < 0 || static_cast<size_t>(i) >= world.refs.size())
			continue;
		const Ref& r = world.refs[i];
		if (!r.dropped || !r.visible() || r.cell < 0 || static_cast<size_t>(r.cell) >= world.cells.size()
			|| !world.cells[r.cell].live)
			continue;
		const float dx = r.pos[0] - camera.pos[0], dy = r.pos[1] - camera.pos[1];
		if (dx * dx + dy * dy > 3000.0f * 3000.0f)
			continue;
		const FpItem* item = world.game.firstPersonItem(world.game.modelId(std::string(r.idLower.c_str())));
		if (!item)
			continue;
		FpPiece* piece = session.vm.piece(world, std::string(item->model.c_str()));
		if (!piece)
			continue;
		float off[3];
		dropDrawOffset(*piece, off);
		const float ca = std::cos(r.rot[2]), sa = std::sin(r.rot[2]);
		const float rz[12] = { ca, sa, 0.0f, 0.0f, -sa, ca, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f };
		const float ox = off[0] * rz[0] + off[1] * rz[4];
		const float oy = off[0] * rz[1] + off[1] * rz[5];
		const float transform[12] = {
			rz[0], rz[1], rz[2], r.pos[0] + ox,
			rz[4], rz[5], rz[6], r.pos[1] + oy,
			rz[8], rz[9], rz[10], r.pos[2] + off[2]
		};
		const u32 glow = world.game.enchantGlow(std::string(r.idLower.c_str()));
		if (!drawFpPieceItems(session, world, textureCell, *piece, transform, glow))
			return false;
	}
	for (const Projectile& p : session.projectiles)
	{
		const float dx = p.pos[0] - camera.pos[0], dy = p.pos[1] - camera.pos[1], dz = p.pos[2] - camera.pos[2];
		if (dx * dx + dy * dy + dz * dz > 4096.0f * 4096.0f)
			continue;
		FpPiece* piece = nullptr;
		u32 glow = 0;
		if (!p.bolt.empty())
		{
			piece = session.vm.piece(world, p.bolt);
		}
		else if (!p.item.empty())
		{
			const FpItem* item = world.game.firstPersonItem(world.game.modelId(p.item));
			if (item)
				piece = session.vm.piece(world, std::string(item->model.c_str()));
			glow = world.game.enchantGlow(p.item);
		}
		const float l2 = p.vel[0] * p.vel[0] + p.vel[1] * p.vel[1] + p.vel[2] * p.vel[2];
		if (l2 < 1e-4f)
			continue;
		const float inv = 1.0f / std::sqrt(l2);
		const float fx = p.vel[0] * inv, fy = p.vel[1] * inv, fz = p.vel[2] * inv;
		const bool spellBolt = !p.bolt.empty() || !p.spell.empty();
		if (!piece)
		{
			// Spell bolts without a model (or a failed piece load): additive glow orb + short tail.
			if (!p.glow)
				continue;
			for (int k = 0; k < 3; ++k)
			{
				const float pos[3] = { p.pos[0] - fx * (k * 12.0f), p.pos[1] - fy * (k * 12.0f),
					p.pos[2] - fz * (k * 12.0f) };
				if (!drawProjectileGlow(textureCell, camera, pos, p.glow, k == 0 ? 12.0f : k == 1 ? 8.0f : 5.0f,
					k == 0 ? 220u : k == 1 ? 130u : 70u))
					return false;
			}
			continue;
		}
		// local +Y follows the velocity; build an orthonormal basis (row-vector transform: rows are world axes)
		float right[3];
		if (std::fabs(fz) > 0.99f)
		{
			right[0] = 1.0f; right[1] = 0.0f; right[2] = 0.0f;
		}
		else
		{
			right[0] = fy; right[1] = -fx; right[2] = 0.0f;
			const float rl = std::sqrt(right[0] * right[0] + right[1] * right[1]);
			right[0] /= rl; right[1] /= rl;
		}
		const float upx = right[1] * fz - right[2] * fy;
		const float upy = right[2] * fx - right[0] * fz;
		const float upz = right[0] * fy - right[1] * fx;
		const float transform[12] = {
			right[0], right[1], right[2], p.pos[0],
			fx, fy, fz, p.pos[1],
			upx, upy, upz, p.pos[2]
		};
		const float age = spellBolt && piece->length > 0.0f
			? std::fmod(std::max(0.0f, 3.0f - p.life), piece->length) : 0.0f;
		const float flight = spellBolt ? std::max(0.0f, 3.0f - p.life) : -1.0f;
		const float dir[3] = { fx, fy, fz };
#if defined(MWPSP_PROFILE)
		static bool loggedBoltFx;
		if (spellBolt && !loggedBoltFx)
		{
			loggedBoltFx = true;
			logf("projectile: modelled bolt fx/age %.2f (%s)", (double)age, p.bolt.c_str());
		}
#endif
		if (!drawFpPieceItems(session, world, textureCell, *piece, transform, glow, &camera, age, true, flight,
			spellBolt ? std::sqrt(l2) : 0.0f, dir, p.boltEffect))
			return false;
		if (p.glow)
		{
			for (int k = 1; k <= 2; ++k)
			{
				const float pos[3] = { p.pos[0] - fx * (k * 12.0f), p.pos[1] - fy * (k * 12.0f),
					p.pos[2] - fz * (k * 12.0f) };
				if (!drawProjectileGlow(textureCell, camera, pos, p.glow, k == 1 ? 7.0f : 4.5f,
					k == 1 ? 120u : 65u))
					return false;
			}
		}
	}
	return true;
}

bool drawGlowRefShimmers(World& world)
{
	for (LoadedCell* loaded : world.loaded)
	{
		if (!loaded)
			continue;
		for (const auto& glowRef : loaded->glowRefs)
		{
			const int refIndex = glowRef.first;
			const u32 glow = glowRef.second;
			if (!glow || refIndex < 0 || static_cast<size_t>(refIndex) >= world.refs.size())
				continue;
			const Ref& ref = world.refs[refIndex];
			if (!ref.visible())
				continue;
			for (const RefRange& range : ref.ranges)
			{
				if (range.batch < 0 || static_cast<size_t>(range.batch) >= loaded->cell.batches.size()
					|| range.count < 3)
					continue;
				const CellBatch& batch = loaded->cell.batches[range.batch];
				if (!batch.indices || range.first + range.count > batch.numIndices)
					continue;
				if (!drawShimmerCellRange(loaded->cell, batch, batch.indices + range.first, range.count, glow))
					return false;
			}
		}
	}
	return true;
}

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
	float actorDistance = g_profile.actorViewLimit > 0.0f ? g_profile.actorViewLimit : 4000.0f;
	if (world.current >= 0 && world.here().fogEnd > 0.0f)
		actorDistance = std::min(actorDistance, world.here().fogEnd * view.fogScale);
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
			const bool far = dx * dx + dy * dy
				> (1800.0f * g_profile.actorDetailScale) * (1800.0f * g_profile.actorDetailScale);
			if (!actor.deformed || actor.skinSerial != actor.poseSerial || actor.frozen)
			{
				std::uint32_t since = profNow();
				actorDeform(loaded->actors, actor);
				profAdd(PSP_RP_DEFORM, since);
				actor.deformed = true;
			}
			float pieceTint[3];
			dynamicActorTint(actor, pieceTint);
			for (ActorMesh& mesh : actor.meshes)
			{
				if (((mesh.flags & ACTOR_MESH_WEAPON) && !actor.showWeapon) || !actorMeshShown(actor, mesh))
					continue;
				// The inherited renderer drops meshes under 60 triangles past the detail distance (rings, belts, hair)
				if (far && mesh.numIndices < 60 * 3)
					continue;
				float transform[12];
				actorMeshMatrix(actor, mesh, transform);
				const float alpha = actor.alpha * actorMeshFade(actor, mesh);
				const float center[3] = { transform[3], transform[7], transform[11] };
#if defined(PSP)
				if (mesh.geLayout)
				{
					const PlatformTexture* texture = mesh.tex >= 0
						&& static_cast<size_t>(mesh.tex) < loaded->cell.textures.size()
						? loaded->cell.textures[mesh.tex] : nullptr;
					const bool writeDepth = mesh.zwrite && alpha >= 0.999f;
					if (alpha >= 0.999f && !(mesh.flags & BATCH_BLEND))
					{
						if (!drawGeActorMesh(mesh, transform, texture, writeDepth))
							return false;
						if (mesh.glow && alpha >= 0.999f && !(mesh.flags & BATCH_BLEND))
							if (!drawShimmerActorMesh(loaded->cell, mesh, transform, mesh.glow, true))
								return false;
					}
					else if (!deferGeActorMesh(loaded->cell, mesh, transform, alpha, texture, center, camera, writeDepth))
						return false;
					continue;
				}
#endif
				CellBatch batch{};
				batch.tex = mesh.tex;
				batch.flags = mesh.flags & (BATCH_BLEND | BATCH_TEST | BATCH_TWO_SIDED | BATCH_CLAMP | BATCH_ADDITIVE);
				batch.alphaRef = mesh.alphaRef;
				batch.numVerts = mesh.numVerts;
				batch.numIndices = mesh.numIndices;
				batch.verts = mesh.verts;
				batch.indices = mesh.indices;
				batch.stride = 24;
				if (alpha < 0.999f)
					batch.flags |= BATCH_BLEND;
				if (!drawOrDefer(loaded->cell, batch, camera, center, transform, nullptr, alpha,
					pieceTint, nullptr, false, 0.0f, 0.0f, false, false, -1, mesh.zwrite && alpha >= 0.999f))
					return false;
#if defined(MWPSP_PROFILE)
				++s_pspPieceMeshTints;
#endif
#if defined(PSP)
				if (mesh.glow && alpha >= 0.999f && !(mesh.flags & BATCH_BLEND))
					if (!drawShimmerActorMesh(loaded->cell, mesh, transform, mesh.glow, true))
						return false;
#endif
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
		float pieceTint[3];
		dynamicActorTint(actor, pieceTint);
		for (ActorMesh& mesh : actor.meshes)
		{
			if (((mesh.flags & ACTOR_MESH_WEAPON) && !actor.showWeapon) || !actorMeshShown(actor, mesh))
				continue;
			float transform[12];
			actorMeshMatrix(actor, mesh, transform);
			const float alpha = actor.alpha * actorMeshFade(actor, mesh);
			const float center[3] = { transform[3], transform[7], transform[11] };
			const PlatformTexture* texture = mesh.tex >= 0 && static_cast<size_t>(mesh.tex) < playerBody->textures.size()
				? playerBody->textures[mesh.tex] : nullptr;
#if defined(PSP)
			if (mesh.geLayout)
			{
				const bool writeDepth = mesh.zwrite && alpha >= 0.999f;
				if (alpha >= 0.999f && !(mesh.flags & BATCH_BLEND))
				{
					if (!drawGeActorMesh(mesh, transform, texture, writeDepth))
						return false;
					if (mesh.glow && alpha >= 0.999f)
						if (!drawShimmerActorMesh(textureCell, mesh, transform, mesh.glow, true))
							return false;
				}
				else if (!deferGeActorMesh(textureCell, mesh, transform, alpha, texture, center, camera, writeDepth))
					return false;
				continue;
			}
#endif
			CellBatch batch{};
			batch.tex = mesh.tex;
			batch.flags = mesh.flags & (BATCH_BLEND | BATCH_TEST | BATCH_TWO_SIDED | BATCH_CLAMP | BATCH_ADDITIVE);
			batch.alphaRef = mesh.alphaRef;
			batch.numVerts = mesh.numVerts;
			batch.numIndices = mesh.numIndices;
			batch.verts = mesh.verts;
			batch.indices = mesh.indices;
			batch.stride = 24;
			if (alpha < 0.999f)
				batch.flags |= BATCH_BLEND;
			if (!drawOrDefer(textureCell, batch, camera, center, transform, nullptr, alpha, pieceTint,
				texture, true, 0.0f, 0.0f, false, false, -1, mesh.zwrite && alpha >= 0.999f))
				return false;
#if defined(MWPSP_PROFILE)
			++s_pspPieceMeshTints;
#endif
#if defined(PSP)
			if (mesh.glow && alpha >= 0.999f && !(mesh.flags & BATCH_BLEND))
				if (!drawShimmerActorMesh(textureCell, mesh, transform, mesh.glow, true))
					return false;
#endif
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
		for (DoorMesh& door : loaded->cell.doors)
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
			if (door.glow == ~0u)
				door.glow = ref.obj && !ref.obj->ench.empty() ? world.game.enchantGlow(ref.idLower) : 0;
			const DoorCache* dcache = nullptr;
			for (const DoorCache& dc : s_doorCaches)
				if (dc.door == &door)
				{
					dcache = &dc;
					break;
				}
			if (dcache)
			{
				float model[12];
				multiply34(transform, dcache->model, model);
				bool matrixSet = false;
				for (unsigned int i = 0; i < door.batches.size(); ++i)
				{
					const CellBatch& batch = door.batches[i];
					const CachedBatch* entry = nullptr;
					if (i < dcache->batches.size() && dcache->batches[i].verts && batch.stride == CELL_VERTEX_SIZE_PACKED
						&& dcache->batches[i].verts == batch.verts)
						entry = &dcache->batches[i];
					if (entry)
					{
						const auto visibility = classifyBatch(batch, transform);
						if (visibility == pspGuard::View::Outside)
							continue;
						if (!matrixSet)
						{
							pspReserveDrawList(256);
							setModelMatrix(model);
							matrixSet = true;
						}
						const PlatformTexture* texture = resolveBatchTexture(loaded->cell, batch, nullptr, false);
						const bool check = visibility == pspGuard::View::Check;
						drawCompactBatch(batch, *entry, texture, false, check ? model : nullptr);
					}
					else
					{
						if (matrixSet)
						{
							pspReserveDrawList(256);
							setModelIdentity();
							matrixSet = false;
						}
						const float objectCenter[3] = { (batch.bmin[0] + batch.bmax[0]) * 0.5f,
							(batch.bmin[1] + batch.bmax[1]) * 0.5f, (batch.bmin[2] + batch.bmax[2]) * 0.5f };
						float center[3];
						transformPoint(transform, objectCenter, center);
						if (!drawOrDefer(loaded->cell, batch, camera, center, transform, nullptr, 1.0f, s_landNow))
							return false;
					}
				}
				if (matrixSet)
				{
					pspReserveDrawList(256);
					setModelIdentity();
				}
				if (door.glow)
					for (const CellBatch& batch : door.batches)
						if (!drawShimmerPackedTransformed(batch, transform, door.glow))
							return false;
				continue;
			}
			for (const CellBatch& batch : door.batches)
			{
				const float objectCenter[3] = { (batch.bmin[0] + batch.bmax[0]) * 0.5f,
					(batch.bmin[1] + batch.bmax[1]) * 0.5f, (batch.bmin[2] + batch.bmax[2]) * 0.5f };
				float center[3];
				transformPoint(transform, objectCenter, center);
				if (!drawOrDefer(loaded->cell, batch, camera, center, transform, nullptr, 1.0f, s_landNow))
					return false;
			}
			if (door.glow)
				for (const CellBatch& batch : door.batches)
					if (!drawShimmerPackedTransformed(batch, transform, door.glow))
						return false;
		}
	}
	return true;
}

#if !MWPSP_NO_SKY
struct SkyLocalBillboard
{
	float dir[3], size, axisU[3], axisV[3];
	bool fixed = false, additive = false, afterClouds = false;
	std::uint32_t rgba = 0;
	int slot = 0;
	const char* texName = nullptr;
};
struct SkyFrameState
{
	SkyLocalBillboard bodies[8];
	int count = 0;
	float starAlpha = 0.0f;
	const char* starsName = nullptr;
	const char* cloudNow = nullptr;
	const char* cloudNext = nullptr;
	float cloudBlend = 0.0f;
};

std::uint32_t skyPackColour(int r, int g, int b, float a)
{
	auto source = [](int value) {
		if (value <= 0) return 0;
		if (value >= 255) return 255;
		const float v = value / 255.0f;
		return static_cast<int>(v * v * 255.0f + 0.5f);
	};
	const int aa = static_cast<int>(fminf(1.0f, fmaxf(0.0f, a)) * 255.0f + 0.5f);
	return static_cast<std::uint32_t>(source(r)) | (static_cast<std::uint32_t>(source(g)) << 8)
		| (static_cast<std::uint32_t>(source(b)) << 16) | (static_cast<std::uint32_t>(aa) << 24);
}

const PlatformTexture* skyTexture(World& world, int slot, const char* name, bool used[SKY_TEX_COUNT])
{
	if (slot < 0 || slot >= SKY_TEX_COUNT)
		return nullptr;
	used[slot] = true;
	if (!name || !*name)
		return nullptr;
	SkyTextureSlot& entry = s_skyTex[slot];
	if (entry.name == name && entry.tried)
		return entry.ok ? &entry.tex : nullptr;
	if (entry.ok)
		deferredTexDelete(&entry.tex);
	entry = SkyTextureSlot{};
	entry.name = name;
	entry.tried = true;
	const std::string root = world.dataDir ? world.dataDir : "";
	bool ok = texImportPacked(&entry.tex, root.c_str(), name);
	if (!ok)
	{
		const std::string path = shardedPath(root, "tex", name);
		ok = texImportFile(&entry.tex, path.c_str());
	}
	entry.ok = ok;
	logf("sky: texture %s %s", name, ok ? "loaded" : "unavailable (layer skipped)");
	return ok ? &entry.tex : nullptr;
}

void releaseUnusedSkyTextures(const bool used[SKY_TEX_COUNT])
{
	for (int i = 0; i < SKY_TEX_COUNT; ++i)
	{
		if (used[i])
			continue;
		SkyTextureSlot& entry = s_skyTex[i];
		if (!entry.ok && !entry.tried)
			continue;
		if (entry.ok)
			deferredTexDelete(&entry.tex);
		entry = SkyTextureSlot{};
	}
}

// The same sun / moon / star layout as the 3DS reference (source/mwrender/sky.cpp Session::updateSky): Morrowind's
// fixed sun line, moon rise increments/phases (full on the first day, 3 days each), fade angles, weather glare view,
// star fade and weather cloud pictures. Pure math; the billboards are drawn by drawSky below.
void computeSkyState(World& w, SkyFrameState& out)
{
	out = SkyFrameState{};
	if (w.current < 0 || !w.cells[w.current].underSky())
		return;
	const SkyBodiesDef& sky = w.game.skyBodies;
	const GameDate d = w.date();
	const float h = d.hour;
	const int nWeather = static_cast<int>(w.game.weatherTypes.size());
	const int weatherNow = nWeather > 0 ? std::max(0, std::min(w.weatherNow, nWeather - 1)) : 0;
	const float clear = weatherNow <= 1 ? 1.0f : weatherNow <= 3 ? 0.35f : 0.1f;
	auto add = [&](const SkyLocalBillboard& b) {
		if (out.count < 8)
			out.bodies[out.count++] = b;
	};
	const WeatherClock& wc = w.game.weatherClock;
	const float dayLength = fmaxf(1.0f, wc.sunset + wc.sunsetDur - wc.sunrise);
	const float st = (h - wc.sunrise) / dayLength;
	if (st > 0.0f && st < 1.0f)
	{
		SkyLocalBillboard sun{};
		const float orbit = 1.0f - 2.0f * st;
		const float len = sqrtf(160000.0f * orbit * orbit + 75.0f * 75.0f + 100.0f * 100.0f);
		sun.dir[0] = 400.0f * orbit / len;
		sun.dir[1] = -75.0f / len;
		sun.dir[2] = 100.0f / len;
		sun.size = 0.5f * 450.0f * 2.7f;
		const float edge = fminf(1.0f, fminf(st, 1.0f - st) * 20.0f);
		sun.rgba = skyPackColour(255, 255, 255, clear * fmaxf(0.0f, edge));
		sun.slot = SKY_TEX_SUN;
		sun.texName = sky.sun.c_str();
		add(sun);
		SkyLocalBillboard glare = sun;
		glare.size = sun.size * 2.6f;
		glare.slot = SKY_TEX_GLARE;
		glare.texName = sky.glare.c_str();
		glare.afterClouds = true;
		add(glare);
	}
	const float glareView = w.sunVisibility();
	for (int m = 0; m < 2; ++m)
	{
		const MoonDef& md = sky.moons[m];
		const float speed = fmaxf(md.speed, 180.0f / 23.0f / 15.0f);
		const float inc = fmodf(md.dailyIncrement, 24.0f);
		auto rotation = [&](float hours) { return 15.0f * speed * hours; };
		auto riseHour = [&](int days) {
			if (inc == 0.0f)
				return 0.0f;
			const float offset = (24.0f - fabsf(24.0f / inc)) * floorf((days + 16) / 24.0f);
			return inc + fmodf((days - 1 + 16 - offset) * inc, 24.0f);
		};
		auto angleAt = [&](int days, float hour) {
			const float riseToday = riseHour(days);
			float a = 0.0f;
			if (hour < riseToday)
			{
				const float riseYesterday = riseToday - inc;
				if (riseYesterday < 24.0f)
				{
					const float early = md.fadeEndAngle - md.earlyFadeAngle;
					const float cycle = riseYesterday + early / rotation(1.0f) > 24.0f ? inc : 0.0f;
					const float yesterday = rotation(24.0f - (riseYesterday + cycle));
					if (yesterday < 180.0f)
						a = rotation(hour) + yesterday;
				}
			}
			else
				a = rotation(hour - riseToday);
			return a >= 180.0f ? 0.0f : a;
		};
		auto shadowAlpha = [&](float a) {
			const float a1 = md.fadeEndAngle - md.earlyFadeAngle, e2 = 180.0f - md.fadeEndAngle;
			const float a2 = e2 + md.earlyFadeAngle;
			if (a >= a1 && a < md.fadeEndAngle)
				return (a - a1) / fmaxf(0.01f, md.earlyFadeAngle);
			if (a >= md.fadeEndAngle && a < e2)
				return 1.0f;
			if (a >= e2 && a < a2)
				return (a2 - a) / fmaxf(0.01f, md.earlyFadeAngle);
			return 0.0f;
		};
		auto hourAlpha = [&](float hour) {
			const float outEnd = md.fadeOutFinish - 0.0167f;
			if (hour >= md.fadeOutStart && hour < outEnd)
				return (outEnd - hour) / fmaxf(0.01f, outEnd - md.fadeOutStart);
			if (hour >= outEnd && hour < md.fadeInStart)
				return 0.0f;
			if (hour >= md.fadeInStart && hour < md.fadeInFinish)
				return (hour - md.fadeInStart) / fmaxf(0.01f, md.fadeInFinish - md.fadeInStart);
			return 1.0f;
		};
		const int day = d.daysPassed;
		const float angle = angleAt(day, h);
		float phaseHour = 0.0f;
		if (hourAlpha(0.0f) > 0.0f && shadowAlpha(angleAt(day, 0.0f)) > 0.0f)
			phaseHour = (180.0f - md.fadeEndAngle + md.earlyFadeAngle - angleAt(day, 0.0f)) / rotation(1.0f)
				+ fmaxf(inc, 0.0f);
		const int phase = h < phaseHour ? (day / 3) % 8 : ((day + 1) / 3) % 8;
		const float fade = md.fadeStartAngle - md.fadeEndAngle;
		float textured = 0.0f;
		if (angle >= md.fadeEndAngle && angle < md.fadeStartAngle)
			textured = (angle - md.fadeEndAngle) / fmaxf(0.01f, fade);
		else if (angle >= md.fadeStartAngle && angle < 180.0f - md.fadeStartAngle)
			textured = 1.0f;
		else if (angle >= 180.0f - md.fadeStartAngle && angle < 180.0f - md.fadeEndAngle)
			textured = (180.0f - md.fadeEndAngle - angle) / fmaxf(0.01f, fade);
		const float a = angle * 0.0174533f, z = md.axisOffset * 0.0174533f;
		float moonDir[3] = { -sinf(z) * cosf(a), cosf(z) * cosf(a), sinf(a) };
		const float alpha = glareView * hourAlpha(h) * shadowAlpha(angle);
		if (alpha <= 0.01f)
			continue;
		int tint[3];
		for (int k = 0; k < 3; ++k)
			tint[k] = m == 1 && w.moonRed ? sky.scriptColor[k] : 255;
		SkyLocalBillboard mb{};
		for (int k = 0; k < 3; ++k)
			mb.dir[k] = moonDir[k];
		mb.fixed = true;
		mb.axisU[0] = cosf(z); mb.axisU[1] = sinf(z); mb.axisU[2] = 0.0f;
		mb.axisV[0] = -sinf(z) * sinf(a); mb.axisV[1] = cosf(z) * sinf(a); mb.axisV[2] = -cosf(a);
		mb.size = 0.5f * 450.0f * md.size / 125.0f * 2.7f;
		if (!sky.circle[m].empty())
		{
			int c[3] = {};
			for (int k = 0; k < 3; ++k)
				c[k] = static_cast<int>(fminf(1.0f, fmaxf(0.0f, w.weatherColour(0, k))) * 255.0f);
			SkyLocalBillboard disk = mb;
			disk.rgba = skyPackColour(c[0], c[1], c[2], alpha);
			disk.slot = m == 0 ? SKY_TEX_CIRCLE_M : SKY_TEX_CIRCLE_S;
			disk.texName = sky.circle[m].c_str();
			add(disk);
		}
		SkyLocalBillboard pic = mb;
		const int litR = static_cast<int>(fminf(255.0f, textured * tint[0]));
		const int litG = static_cast<int>(fminf(255.0f, textured * tint[1]));
		const int litB = static_cast<int>(fminf(255.0f, textured * tint[2]));
		pic.rgba = skyPackColour(litR, litG, litB, alpha);
		pic.additive = true;
		pic.slot = m == 0 ? SKY_TEX_MASSER : SKY_TEX_SECUNDA;
		const int phaseIndex = std::max(0, std::min(phase, 7));
		pic.texName = (m == 0 ? sky.masser[phaseIndex] : sky.secunda[phaseIndex]).c_str();
		add(pic);
	}
	float night = 0.0f;
	const float startH = sky.sunset + 1.0f, endH = sky.sunrise - 2.0f;
	if (h >= startH)
		night = fminf(1.0f, (h - startH) / 2.0f);
	else if (h <= endH)
		night = 1.0f;
	else if (h < endH + 2.0f)
		night = 1.0f - (h - endH) / 2.0f;
	out.starAlpha = night * clear;
	out.starsName = sky.stars.c_str();
	if (nWeather > 0)
	{
		const int now = weatherNow;
		const int next = std::max(0, std::min(w.weatherNext, nWeather - 1));
		out.cloudNow = w.game.weatherTypes[now].clouds.c_str();
		if (w.weatherNext != w.weatherNow && !w.game.weatherTypes[next].clouds.empty())
		{
			out.cloudNext = w.game.weatherTypes[next].clouds.c_str();
			out.cloudBlend = w.weatherBlend;
		}
	}
}

bool drawSky(const Cell& cell, World& world, const RenderCamera& camera)
{
	if (cell.sky.empty() || world.underWater(camera.pos[2]))
		return true;
	sceGuDisable(GU_DEPTH_TEST);
	const float centered[12] = { 1, 0, 0, camera.pos[0], 0, 1, 0, camera.pos[1], 0, 0, 1, camera.pos[2] };
	const bool layered = cell.sky.size() >= 2 && cell.sky[1].tex < 0 && (cell.sky[1].flags & BATCH_BLEND);
	bool used[SKY_TEX_COUNT] = {};
	if (!layered)
	{
		for (size_t i = 0; i < cell.sky.size(); ++i)
		{
			float tint[3] = { 1.0f, 1.0f, 1.0f };
			const float* tintPtr = nullptr;
			if (world.game.hasWeather && i >= 2)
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
	// Opaque fog/horizon dome and the sky-coloured overhead dome.
	for (size_t i = 0; i < 2 && i < cell.sky.size(); ++i)
	{
		float tint[3] = { 1.0f, 1.0f, 1.0f };
		const float* tintPtr = nullptr;
		if (world.game.hasWeather)
		{
			const int channel = i == 0 ? 1 : 0;
			for (int c = 0; c < 3; ++c)
				tint[c] = world.weatherColour(channel, c);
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
	SkyFrameState state;
	computeSkyState(world, state);
	// Stars dome, tiled 4 times around.
	if (state.starAlpha > 0.01f && state.starsName && *state.starsName)
	{
		const PlatformTexture* tex = skyTexture(world, SKY_TEX_STARS, state.starsName, used);
		if (tex)
		{
			const int seg = 12, rings = 5;
			static const float elev[rings] = { 0, 15, 35, 60, 90 };
			for (int r = 0; r < rings; ++r)
				for (int i = 0; i <= seg; ++i)
				{
					const float e = elev[r] * 0.0174533f, a = 6.2831853f * i / seg;
					PrecipVertex& v = s_precipVerts[r * (seg + 1) + i];
					v.x = cosf(e) * sinf(a) * 2800.0f;
					v.y = cosf(e) * cosf(a) * 2800.0f;
					v.z = sinf(e) * 2800.0f;
					v.u = i * 4.0f / seg;
					v.v = r * 1.5f / (rings - 1);
					v.color = skyPackColour(255, 255, 255, state.starAlpha);
				}
			int nIdx = 0;
			for (int r = 0; r < rings - 1; ++r)
				for (int i = 0; i < seg; ++i)
				{
					const unsigned short v = static_cast<unsigned short>(r * (seg + 1) + i);
					const unsigned short u = static_cast<unsigned short>(v + seg + 1);
					s_precipIndices[nIdx++] = v;
					s_precipIndices[nIdx++] = static_cast<unsigned short>(v + 1);
					s_precipIndices[nIdx++] = static_cast<unsigned short>(u + 1);
					s_precipIndices[nIdx++] = v;
					s_precipIndices[nIdx++] = static_cast<unsigned short>(u + 1);
					s_precipIndices[nIdx++] = u;
				}
			CellBatch b{};
			b.tex = -1;
			b.flags = static_cast<u8>(BATCH_BLEND | BATCH_ADDITIVE | BATCH_TWO_SIDED);
			b.numVerts = static_cast<u32>(rings * (seg + 1));
			b.numIndices = static_cast<u32>(nIdx);
			b.verts = s_precipVerts;
			b.indices = s_precipIndices;
			b.stride = 24;
			b.uvScale[0] = b.uvScale[1] = 1.0f;
			s_noDepthWrite = true;
			const bool ok = drawBatch(cell, b, centered, nullptr, 1.0f, nullptr, tex, true, 0.0f, 0.0f,
				false, -1, false);
			s_noDepthWrite = false;
			if (!ok)
			{
				releaseUnusedSkyTextures(used);
				sceGuEnable(GU_DEPTH_TEST);
				return false;
			}
		}
	}
	const float right[3] = { s_view.right.x, s_view.right.y, s_view.right.z };
	const float up[3] = { s_view.up.x, s_view.up.y, s_view.up.z };
	auto drawBodies = [&](bool afterClouds) -> bool {
		for (int bi = 0; bi < state.count; ++bi)
		{
			const SkyLocalBillboard& sb = state.bodies[bi];
			if (sb.afterClouds != afterClouds || !sb.texName || !*sb.texName)
				continue;
			const PlatformTexture* tex = skyTexture(world, sb.slot, sb.texName, used);
			if (!tex)
				continue;
			const float* ax = sb.fixed ? sb.axisU : right;
			const float* ay = sb.fixed ? sb.axisV : up;
			static const float corner[4][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } };
			static const float uv[4][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
			for (int i = 0; i < 4; ++i)
			{
				PrecipVertex& v = s_precipVerts[i];
				v.x = sb.dir[0] * 2700.0f + (ax[0] * corner[i][0] + ay[0] * corner[i][1]) * sb.size;
				v.y = sb.dir[1] * 2700.0f + (ax[1] * corner[i][0] + ay[1] * corner[i][1]) * sb.size;
				v.z = sb.dir[2] * 2700.0f + (ax[2] * corner[i][0] + ay[2] * corner[i][1]) * sb.size;
				v.u = uv[i][0];
				v.v = uv[i][1];
				v.color = sb.rgba;
			}
			s_precipIndices[0] = 0; s_precipIndices[1] = 1; s_precipIndices[2] = 2;
			s_precipIndices[3] = 0; s_precipIndices[4] = 2; s_precipIndices[5] = 3;
			CellBatch b{};
			b.tex = -1;
			b.flags = static_cast<u8>(BATCH_BLEND | BATCH_TWO_SIDED | BATCH_CLAMP
				| (sb.additive ? BATCH_ADDITIVE : 0));
			b.numVerts = 4;
			b.numIndices = 6;
			b.verts = s_precipVerts;
			b.indices = s_precipIndices;
			b.stride = 24;
			b.uvScale[0] = b.uvScale[1] = 1.0f;
			s_noDepthWrite = true;
			const bool ok = drawBatch(cell, b, centered, nullptr, 1.0f, nullptr, tex, true, 0.0f, 0.0f,
				false, -1, false);
			s_noDepthWrite = false;
			if (!ok)
				return false;
		}
		return true;
	};
	if (!drawBodies(false))
	{
		releaseUnusedSkyTextures(used);
		sceGuEnable(GU_DEPTH_TEST);
		return false;
	}
	// Dynamic cloud layer on the converted cloud dome (sky batch 2), blended between the current and next weather.
	if (cell.sky.size() >= 3)
	{
		const CellBatch& cb = cell.sky[2];
		float tint[3] = { 1.0f, 1.0f, 1.0f };
		const float* tintPtr = nullptr;
		if (world.game.hasWeather)
		{
			for (int c = 0; c < 3; ++c)
				tint[c] = world.weatherColour(1, c) + 0.13f;
			tintPtr = tint;
		}
		const PlatformTexture* nowTex = state.cloudNow && *state.cloudNow
			? skyTexture(world, SKY_TEX_CLOUD0, state.cloudNow, used) : nullptr;
		const PlatformTexture* nextTex = state.cloudNext && *state.cloudNext && state.cloudBlend > 0.01f
			? skyTexture(world, SKY_TEX_CLOUD1, state.cloudNext, used) : nullptr;
		if (nowTex)
		{
			s_noDepthWrite = true;
			bool ok = true;
			if (nextTex && state.cloudBlend > 0.01f)
			{
				const float blend = std::max(0.0f, std::min(1.0f, state.cloudBlend));
				ok = drawBatch(cell, cb, centered, nullptr, 1.0f - blend, tintPtr, nowTex, true, 0.0f, 0.0f,
					false, -1, false);
				if (ok)
					ok = drawBatch(cell, cb, centered, nullptr, blend, tintPtr, nextTex, true, 0.0f, 0.0f,
						false, -1, false);
			}
			else
				ok = drawBatch(cell, cb, centered, nullptr, 1.0f, tintPtr, nowTex, true, 0.0f, 0.0f,
					false, -1, false);
			s_noDepthWrite = false;
			if (!ok)
			{
				releaseUnusedSkyTextures(used);
				sceGuEnable(GU_DEPTH_TEST);
				return false;
			}
		}
		else
		{
			s_noDepthWrite = true;
			const bool ok = drawBatch(cell, cb, centered, nullptr, 1.0f, tintPtr);
			s_noDepthWrite = false;
			if (!ok)
			{
				releaseUnusedSkyTextures(used);
				sceGuEnable(GU_DEPTH_TEST);
				return false;
			}
		}
	}
	if (!drawBodies(true))
	{
		releaseUnusedSkyTextures(used);
		sceGuEnable(GU_DEPTH_TEST);
		return false;
	}
	releaseUnusedSkyTextures(used);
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


// ---- Rain, ash and snow in the world (OpenMW's SkyManager / 3DS sky.cpp) ----
// Each kind is a set of particles in a box around the eye, each moving on its own and wrapping to the box's far side.
// The PSP profile keeps the same boxes, densities, wind/storm rules, fall speeds, far-rain sheet and splashes as the
// 3DS reference, but builds each texture group into one bounded scratch batch which drawBatch expands into the frame
// arena. No per-frame heap allocation and no extra GE state beyond the shared blend/depth/texture path.
namespace
{
enum { PRECIP_RAIN, PRECIP_FLAKES, PRECIP_DUST, PRECIP_LAYERS };
constexpr int kPrecipMax[PRECIP_LAYERS] = { 450, 240, 24 };
const float kPrecipBox[PRECIP_LAYERS][3] = { { 420, 420, 380 }, { 600, 600, 450 }, { 1100, 1100, 400 } };
const float kPrecipLift[PRECIP_LAYERS] = { 40, 100, 120 };
const int kPrecipRingSides = 16, kPrecipRings = 2;
const float kPrecipRingRadius[kPrecipRings] = { 900.0f, 450.0f };
const int kPrecipRingRepeats[kPrecipRings] = { 32, 16 };
const float kPrecipRingRows[kPrecipRings][3] = { { -60.0f, 40.0f, 140.0f }, { -60.0f, 30.0f, 130.0f } };
const float kPrecipRingStrength[kPrecipRings] = { 0.45f, 0.7f };
const int kPrecipSplashes = 40;
const float kPrecipSplashLife = 0.35f;

constexpr int kPrecipParticles = kPrecipMax[0] + kPrecipMax[1] + kPrecipMax[2];
constexpr int kPrecipPosBase[PRECIP_LAYERS] = { 0, kPrecipMax[0] * 3, (kPrecipMax[0] + kPrecipMax[1]) * 3 };
constexpr int kPrecipPaceBase[PRECIP_LAYERS] = { 0, kPrecipMax[0], kPrecipMax[0] + kPrecipMax[1] };
struct PrecipLayerState { bool seeded = false; };
struct PrecipSplash { float pos[3]; float age; };
PrecipLayerState s_precipLayers[PRECIP_LAYERS];
float s_precipPos[kPrecipParticles * 3];
float s_precipPace[kPrecipParticles];
PrecipSplash s_precipSplash[kPrecipSplashes];
float s_splashDue;
bool s_splashInit;
float s_precipClock;
std::uint32_t s_precipSeed = 12345u;
int s_precipLoggedWeather = -2;

bool loadWeatherTexture(int texId)
{
	if (texId < 0 || texId >= WT_COUNT)
		return false;
	if (s_weatherTexOk[texId])
		return true;
	if (s_weatherTexTried[texId])
		return false;
	s_weatherTexTried[texId] = true;
	const std::string path = s_weatherDataDir + kWeatherTexNames[texId] + ".ptx";
	PlatformTexture& texture = s_weatherTex[texId];
	texture = PlatformTexture{};
	s_weatherTexOk[texId] = texImportFile(&texture, path.c_str());
	if (s_weatherTexOk[texId])
		logf("weather: %s texture loaded", kWeatherTexNames[texId]);
	else
		logf("weather: %s texture unavailable (skipping its particles)", kWeatherTexNames[texId]);
	return s_weatherTexOk[texId];
}

float precipRand()
{
	s_precipSeed = s_precipSeed * 1664525u + 1013904223u;
	return (s_precipSeed >> 8) / 16777216.0f;
}

// drawBatch's shadeColor gamma-lifts RGB bytes through s_lightLut before drawing. Precip colours are authored in
// display space like the 3DS renderer's, so pass the inverse value through the lift; alpha is untouched. Snow's
// own light tint is then applied by drawBatch just as setTint does on the 3DS.
std::uint32_t precipColour(int r, int g, int b, float a)
{
	auto source = [](int value) {
		if (value <= 0) return 0;
		if (value >= 255) return 255;
		const float v = value / 255.0f;
		return static_cast<int>(v * v * 255.0f + 0.5f);
	};
	const int sr = source(r), sg = source(g), sb = source(b);
	const int aa = static_cast<int>(fminf(1.0f, fmaxf(0.0f, a)) * 255.0f + 0.5f);
	return static_cast<std::uint32_t>(sr) | (static_cast<std::uint32_t>(sg) << 8)
		| (static_cast<std::uint32_t>(sb) << 16) | (static_cast<std::uint32_t>(aa) << 24);
}

void precipQuad(PrecipVertex* out, const float c[3], const float a[3], const float b[3],
	std::uint32_t color, bool thin)
{
	static const float corner[4][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } };
	for (int i = 0; i < 4; ++i)
	{
		out[i].x = c[0] + a[0] * corner[i][0] + b[0] * corner[i][1];
		out[i].y = c[1] + a[1] * corner[i][0] + b[1] * corner[i][1];
		out[i].z = c[2] + a[2] * corner[i][0] + b[2] * corner[i][1];
		out[i].u = thin ? 0.5f : corner[i][0] * 0.5f + 0.5f;
		out[i].v = corner[i][1] * 0.5f + 0.5f;
		out[i].color = color;
	}
}

// Build the quad index list and draw one texture group through the common bounded batch path. Returns -1 only when
// the frame arena/display list could not accept it; a missing converted texture skips its group with one log line.
int drawPrecipGroup(const Cell& cell, int quads, int texId, bool repeat, const float* tint)
{
	if (quads <= 0)
		return 0;
	if (quads > static_cast<int>(kPrecipQuadsPerDraw))
		quads = static_cast<int>(kPrecipQuadsPerDraw);
	if (!loadWeatherTexture(texId) || !s_weatherTex[texId].data)
		return 0;
	for (int q = 0; q < quads; ++q)
	{
		const unsigned short v = static_cast<unsigned short>(q * 4);
		s_precipIndices[q * 6 + 0] = v;
		s_precipIndices[q * 6 + 1] = static_cast<unsigned short>(v + 1);
		s_precipIndices[q * 6 + 2] = static_cast<unsigned short>(v + 2);
		s_precipIndices[q * 6 + 3] = v;
		s_precipIndices[q * 6 + 4] = static_cast<unsigned short>(v + 2);
		s_precipIndices[q * 6 + 5] = static_cast<unsigned short>(v + 3);
	}
	CellBatch batch{};
	batch.tex = -1;
	batch.flags = static_cast<u8>(BATCH_BLEND | BATCH_TWO_SIDED | (repeat ? 0 : BATCH_CLAMP));
	batch.alphaRef = 0;
	batch.numVerts = static_cast<u32>(quads) * 4;
	batch.numIndices = static_cast<u32>(quads) * 6;
	batch.verts = s_precipVerts;
	batch.indices = s_precipIndices;
	batch.stride = 24;
	batch.uvScale[0] = batch.uvScale[1] = 1.0f;
	if (!drawBatch(cell, batch, nullptr, nullptr, 1.0f, tint, &s_weatherTex[texId], true, 0.0f, 0.0f,
		false, -1, false))
		return -1;
	return 1;
}

int drawPrecipitation(const Cell& cell, World& world, Session& session, const RenderCamera& camera)
{
	const float dt = session.precipDt;
	session.precipDt = 0.0f;
	if (world.current < 0 || !cell.underSky() || world.game.weatherTypes.empty())
		return 0;
	if (cell.hasWater() && camera.pos[2] < cell.waterZ)
		return 0;
	const int typeCount = static_cast<int>(world.game.weatherTypes.size());
	const int nextWeather = std::max(0, std::min(world.weatherNext, typeCount - 1));
	const int nowWeather = std::max(0, std::min(world.weatherNow, typeCount - 1));
	float threshold = world.game.weatherTypes[nextWeather].rainThreshold;
	threshold = threshold > 0.0f ? threshold : 0.5f;
	auto amount = [&](int kind) {
		if (world.weatherNow == world.weatherNext)
			return world.weatherNow == kind ? 1.0f : 0.0f;
		const float out = std::max(0.0f, 1.0f - world.weatherBlend / threshold);
		const float in = std::max(0.0f, (world.weatherBlend - threshold) / (1.0f - threshold));
		return (world.weatherNow == kind ? out : 0.0f) + (world.weatherNext == kind ? in : 0.0f);
	};
	// A thunderstorm's Max Raindrops 650 against the rain's 450 (OpenMW's weather values).
	const float rain = amount(WEATHER_RAIN) * (450.0f / 650.0f) + amount(WEATHER_THUNDER);
	const float ash = amount(WEATHER_ASH), blight = amount(WEATHER_BLIGHT);
	const float snow = amount(WEATHER_SNOW), blizzard = amount(WEATHER_BLIZZARD);
	const bool active = rain >= 0.02f || ash + blight >= 0.02f || snow + blizzard >= 0.02f;
	if (!active)
	{
		s_precipLoggedWeather = -1;
		return 0;
	}
	if (s_precipLoggedWeather != nowWeather)
	{
		s_precipLoggedWeather = nowWeather;
		logf("weather: precipitation %s (rain %.2f ash %.2f blight %.2f snow %.2f blizzard %.2f)",
			world.game.weatherTypes[nowWeather].name.c_str(), (double)rain, (double)ash, (double)blight,
			(double)snow, (double)blizzard);
	}
	// stormDirection: wind for the storm weather, bearing in world XY; flakes/dust are blown along it.
	float wind[2];
	world.stormDirection(world.weatherShown(), camera.pos, wind);
	const bool snowy = snow + blizzard > ash + blight;
	const float ashy = ash + blight;
	const float snowAll = fmaxf(0.001f, snow + blizzard), bz = blizzard / snowAll;
	float flakeVel[3] = { wind[0] * 360.0f, wind[1] * 360.0f, -220.0f };
	if (snowy)
	{
		flakeVel[0] = wind[0] * (8.0f + 242.0f * bz);
		flakeVel[1] = wind[1] * (8.0f + 242.0f * bz);
		flakeVel[2] = -57.5f - 92.5f * bz;
	}
	const bool blizzardDust = blizzard > ashy;
	const float dustVel[3] = { wind[0] * (blizzardDust ? 300.0f : 225.0f),
		wind[1] * (blizzardDust ? 300.0f : 225.0f), blizzardDust ? -40.0f : 40.0f };
	const float vel[PRECIP_LAYERS][3] = { { 0, 0, -575.0f },
		{ flakeVel[0], flakeVel[1], flakeVel[2] }, { dustVel[0], dustVel[1], dustVel[2] } };
	const int flakes = snowy
		? static_cast<int>(std::min(g_profile.snowFlakes, kPrecipMax[PRECIP_FLAKES]) * fminf(1.0f, snow + blizzard))
		: static_cast<int>(kPrecipMax[PRECIP_FLAKES] * fminf(1.0f, ashy));
	const int want[PRECIP_LAYERS] = { static_cast<int>(kPrecipMax[PRECIP_RAIN] * fminf(1.0f, rain)), flakes,
		static_cast<int>(kPrecipMax[PRECIP_DUST] * fminf(1.0f, fmaxf(ashy, blizzard))) };
	const float sy = std::sin(camera.yaw), cy = std::cos(camera.yaw);
	const float sp = std::sin(camera.pitch), cp = std::cos(camera.pitch);
	const float right[3] = { cy, -sy, 0.0f };
	const float up[3] = { -sy * sp, -cy * sp, cp };
	const float forward[3] = { sy * cp, cy * cp, sp };
	const float eye[3] = { camera.pos[0], camera.pos[1], camera.pos[2] };
	int draws = 0;
	// The far rain's rings, drawn first (behind the streaks), the farther first: bands round the horizon, faded at
	// both ends. The farther one leaves while frame time is high (same threshold as sky.cpp).
	if (rain >= 0.02f && g_profile.rainExtras && loadWeatherTexture(WT_SHEET))
	{
		if (session.frameCost > 33.4f)
			session.farRainOff = true;
		else if (session.frameCost > 0.0f && session.frameCost < 30.0f)
			session.farRainOff = false;
		s_precipClock = fmodf(s_precipClock + dt, 600.0f);
		for (int r = 0; r < kPrecipRings; ++r)
		{
			const float rad = kPrecipRingRadius[r];
			if (rad > 600.0f && session.farRainOff)
				continue;
			const float across = 2.0f * 3.14159265f * rad / kPrecipRingRepeats[r], tall = across * 2.0f;
			const float slide = s_precipClock * 575.0f / tall + r * 0.37f;
			const float* rowZ = kPrecipRingRows[r];
			static const float rowA[3] = { 0.0f, 1.0f, 0.0f };
			const float strength = fminf(1.0f, rain) * kPrecipRingStrength[r];
			for (int k = 0; k < kPrecipRingSides; ++k)
				for (int h = 0; h < 2; ++h)
				{
					PrecipVertex* f = &s_precipVerts[(k * 2 + h) * 4];
					for (int i = 0; i < 4; ++i)
					{
						const int side = k + (i == 1 || i == 2), row = h + (i >= 2);
						const float ang = side * 2.0f * 3.14159265f / kPrecipRingSides;
						PrecipVertex& p = f[i];
						p.x = eye[0] + sinf(ang) * rad;
						p.y = eye[1] + cosf(ang) * rad;
						p.z = eye[2] + rowZ[row];
						p.u = static_cast<float>(side) * kPrecipRingRepeats[r] / kPrecipRingSides;
						p.v = (rowZ[row] - rowZ[0]) / tall + slide;
						p.color = precipColour(210, 220, 235, rowA[row] * strength);
					}
				}
			const int n = drawPrecipGroup(cell, kPrecipRingSides * 2, WT_SHEET, true, nullptr);
			if (n < 0) return -1;
			draws += n;
		}
	}
	for (int L = 0; L < PRECIP_LAYERS; ++L)
	{
		PrecipLayerState& P = s_precipLayers[L];
		const float* box = kPrecipBox[L];
		const float c[3] = { eye[0], eye[1], eye[2] + kPrecipLift[L] };
		float* pos = s_precipPos + kPrecipPosBase[L];
		float* pace = s_precipPace + kPrecipPaceBase[L];
		if (!P.seeded)
		{
			for (int i = 0; i < kPrecipMax[L]; ++i)
			{
				for (int k = 0; k < 3; ++k)
					pos[i * 3 + k] = c[k] + (precipRand() - 0.5f) * box[k];
				pace[i] = 0.75f + precipRand() * 0.5f;
			}
			P.seeded = true;
		}
		const int n = std::min(want[L], kPrecipMax[L]);
		if (n <= 0)
			continue;
		for (int i = 0; i < n; ++i)
			for (int k = 0; k < 3; ++k)
			{
				float q = pos[i * 3 + k] + vel[L][k] * pace[i] * dt - c[k];
				const float half = box[k] * 0.5f;
				if (q > half || q < -half)
					q -= box[k] * floorf(q / box[k] + 0.5f);
				pos[i * 3 + k] = c[k] + q;
			}
		const int tex = L == PRECIP_RAIN ? WT_RAIN : L == PRECIP_FLAKES ? (snowy ? WT_SNOW : WT_FLAKE)
			: blizzardDust ? WT_BLIZZARD : blight > ash ? WT_BLIGHT : WT_ASH;
		const float vlen = sqrtf(vel[L][0] * vel[L][0] + vel[L][1] * vel[L][1] + vel[L][2] * vel[L][2]);
		const float axis[3] = { vel[L][0] / vlen, vel[L][1] / vlen, vel[L][2] / vlen };
		float snowLight[3];
		const float* tint = nullptr;
		if (snowy && (L == PRECIP_FLAKES))
		{
			for (int k = 0; k < 3; ++k)
				snowLight[k] = fminf(1.0f, 0.3f + world.weatherColour(2, k) + 0.5f * world.weatherColour(3, k));
			tint = snowLight;
		}
		for (int start = 0; start < n; start += static_cast<int>(kPrecipQuadsPerDraw))
		{
			const int count = std::min(static_cast<int>(kPrecipQuadsPerDraw), n - start);
			for (int j = 0; j < count; ++j)
			{
				const int i = start + j;
				const float* p = pos + i * 3;
				const float e[3] = { p[0] - eye[0], p[1] - eye[1], p[2] - eye[2] };
				const float d = sqrtf(e[0] * e[0] + e[1] * e[1] + e[2] * e[2]);
				const float edge = fmaxf(fabsf(p[0] - c[0]) / box[0], fabsf(p[1] - c[1]) / box[1]) * 2.0f;
				float fade = fminf(1.0f, (1.0f - edge) * 4.0f);
				PrecipVertex* out = &s_precipVerts[j * 4];
				if (L == PRECIP_DUST)
				{
					const float a = fade * fminf(1.0f, fmaxf(0.0f, (d - 150.0f) / 250.0f)) * (blizzardDust ? 0.5f : 1.0f);
					const float half = 200.0f;
					const float ar[3] = { right[0] * half, right[1] * half, right[2] * half };
					const float au[3] = { up[0] * half, up[1] * half, up[2] * half };
					precipQuad(out, p, ar, au, precipColour(255, 255, 255, a), false);
				}
				else if (snowy && L == PRECIP_FLAKES)
				{
					const float a = fade * fminf(1.0f, fmaxf(0.0f, (d - 40.0f) / 60.0f));
					const float half = 30.0f;
					const float ar[3] = { right[0] * half, right[1] * half, right[2] * half };
					const float au[3] = { up[0] * half, up[1] * half, up[2] * half };
					precipQuad(out, p, ar, au, precipColour(255, 255, 255, a), false);
				}
				else
				{
					float sdir[3] = { axis[1] * e[2] - axis[2] * e[1], axis[2] * e[0] - axis[0] * e[2],
						axis[0] * e[1] - axis[1] * e[0] };
					float sl2 = sqrtf(sdir[0] * sdir[0] + sdir[1] * sdir[1] + sdir[2] * sdir[2]);
					if (sl2 < 1e-3f)
					{
						sdir[0] = right[0]; sdir[1] = right[1]; sdir[2] = right[2];
						sl2 = 1.0f;
					}
					const float width = L == PRECIP_RAIN ? fmaxf(0.05f, d * 0.0028f)
						: fminf(2.25f, fmaxf(0.4f, d * 0.0075f));
					const float len = L == PRECIP_RAIN ? 15.0f * pace[i] : width * 1.6f;
					if (L == PRECIP_RAIN)
						fade *= fminf(1.0f, (d - 8.0f) / 50.0f) * (0.55f + 0.45f * ((i * 37) % 11) / 10.0f);
					else
						fade *= fminf(1.0f, fmaxf(0.0f, (d - 20.0f) / 80.0f));
					const float sa[3] = { sdir[0] / sl2 * width, sdir[1] / sl2 * width, sdir[2] / sl2 * width };
					const float la[3] = { axis[0] * len, axis[1] * len, axis[2] * len };
					const std::uint32_t col = L == PRECIP_RAIN ? precipColour(210, 220, 235, fade)
						: precipColour(255, 255, 255, fade);
					precipQuad(out, p, sa, la, col, L == PRECIP_RAIN);
				}
			}
			const int d = drawPrecipGroup(cell, count, tex, false, tint);
			if (d < 0) return -1;
			draws += d;
		}
	}
	// Splashes where drops land: new ones in view, 30 to 180 out, on the floor found there (or the water surface).
	if (rain >= 0.02f && g_profile.rainExtras && loadWeatherTexture(WT_SPLASH))
	{
		if (!s_splashInit)
		{
			for (auto& sp : s_precipSplash)
				sp.age = kPrecipSplashLife;
			s_splashInit = true;
		}
		const float fwd = atan2f(forward[0], forward[1]);
		const float splashDt = fminf(dt, 0.1f);
		s_splashDue += splashDt * 70.0f * fminf(1.0f, rain);
		for (; s_splashDue >= 1.0f; s_splashDue -= 1.0f)
		{
			PrecipSplash* sp = nullptr;
			for (auto& c : s_precipSplash)
				if (c.age >= kPrecipSplashLife) { sp = &c; break; }
			if (!sp)
				break;
			const float ang = fwd + (precipRand() - 0.5f) * 1.8f, dist = 30.0f + precipRand() * 150.0f;
			const float x = eye[0] + sinf(ang) * dist, y = eye[1] + cosf(ang) * dist;
			float floorZ = -1e9f;
			for (LoadedCell* l : world.loaded)
			{
				float z;
				if (l && collisionReaches(l->cell.collision, x, y, 0.0f)
					&& collisionFloor(l->cell.collision, x, y, eye[2] + 200.0f, eye[2] - 600.0f, &z) && z > floorZ)
					floorZ = z;
			}
			if (cell.hasWater() && cell.waterZ > floorZ)
				floorZ = cell.waterZ;
			if (floorZ < -1e8f)
				continue;
			sp->pos[0] = x; sp->pos[1] = y; sp->pos[2] = floorZ + 1.0f; sp->age = 0.0f;
		}
		int n = 0;
		for (auto& sp : s_precipSplash)
		{
			if (sp.age >= kPrecipSplashLife || n >= static_cast<int>(kPrecipQuadsPerDraw))
				continue;
			sp.age += splashDt;
			const float f = fminf(1.0f, sp.age / kPrecipSplashLife), half = 3.0f + 11.0f * f;
			const float ax[3] = { half, 0, 0 }, ay[3] = { 0, half, 0 };
			precipQuad(&s_precipVerts[n * 4], sp.pos, ax, ay, precipColour(230, 236, 245, 1.0f - f * f), false);
			++n;
		}
		if (n > 0)
		{
			const int d = drawPrecipGroup(cell, n, WT_SPLASH, false, nullptr);
			if (d < 0) return -1;
			draws += d;
		}
	}
	return draws;
}
}

void setupFog(const Cell& cell, const World* world, const RenderCamera& camera, float farPlane, float fogScale)
{
	sceGuDisable(GU_FOG);
	const bool underwater = world && world->underWater(camera.pos[2]);
	if (cell.fogEnd <= 0.0f && !underwater)
		return;
	float end = cell.fogEnd > 0.0f ? std::min(cell.fogEnd * fogScale, farPlane) : farPlane;
	float start = std::min(cell.fogStart * fogScale, end);
	const bool weather = world && world->game.hasWeather && cell.underSky();
	if (weather && world->weatherFogStart() > -1.5f)
		start = std::min(end, 7168.0f * fogScale) * world->weatherFogStart();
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


bool batchIntersectsSphere(const CellBatch& batch, const float pos[3], float radius)
{
	if (!(radius > 0.0f))
		return false;
	const float r2 = radius * radius;
	float d2 = 0.0f;
	for (int k = 0; k < 3; ++k)
	{
		const float p = std::max(batch.bmin[k], std::min(pos[k], batch.bmax[k]));
		const float d = pos[k] - p;
		d2 += d * d;
	}
	return d2 <= r2;
}

// Carried light and Night Eye update cached vertex colours without rebuilding positions/UVs. Only batches whose bounds
// touch the current or previous light sphere are recomputed; the rest of the static cache is untouched. Base colours
// come from the retained source vertices every time, so vertices leaving the radius are restored exactly.
int applyCarriedLightToCache(World* world)
{
	int touchedBatches = 0, touchedDoorBatches = 0;
	if (!s_cacheLightValid || s_cellCacheCount == 0)
		return 0;
	const bool current = s_carriedRadius > 0.0f
		&& (s_carriedRgb[0] > 0.0f || s_carriedRgb[1] > 0.0f || s_carriedRgb[2] > 0.0f);
	if (!current && !s_dynPrevValid)
		return 0;
	for (unsigned int c = 0; c < s_cellCacheCount; ++c)
	{
		CellCache& cc = s_cellCaches[c];
		const Cell& cell = *cc.cell;
		const int interiorFloor = (cell.flags & CELL_INTERIOR) && !(cell.flags & CELL_SKY)
			? kPspInteriorMinVertexLight : 0;
		for (size_t i = 0; i < cc.batches.size(); ++i)
		{
			CachedBatch& ce = cc.batches[i];
			if (!ce.cached || i >= cell.batches.size())
				continue;
			const CellBatch& batch = cell.batches[i];
			if (batch.stride != CELL_VERTEX_SIZE_PACKED || batch.numVerts == 0)
				continue;
			const bool touch = (current && batchIntersectsSphere(batch, s_carriedPos, s_carriedRadius))
				|| (s_dynPrevValid && batchIntersectsSphere(batch, s_dynPrevPos, s_dynPrevRadius));
			if (!touch)
				continue;
			++touchedBatches;
			CompactVertex* cv = reinterpret_cast<CompactVertex*>(s_frameGeometry + ce.vertexOffset);
			const unsigned char* meta = &cc.meta[ce.metaOffset];
			bool changed = false;
			const bool haveNow = current;
			const float nowR2 = s_carriedRadius * s_carriedRadius;
			const float prevR2 = s_dynPrevRadius * s_dynPrevRadius;
			for (u32 v = 0; v < batch.numVerts; ++v)
			{
				// Compact cache positions are quantised around the cell box; only vertices inside the current or last
				// applied light sphere need relighting (big terrain batches otherwise cost thousands of vertices).
				const float wx = cc.offset[0] + cv[v].x * cc.scale[0];
				const float wy = cc.offset[1] + cv[v].y * cc.scale[1];
				const float wz = cc.offset[2] + cv[v].z * cc.scale[2];
				bool inside = false;
				if (haveNow)
				{
					const float dx = wx - s_carriedPos[0], dy = wy - s_carriedPos[1], dz = wz - s_carriedPos[2];
					inside = dx * dx + dy * dy + dz * dz < nowR2;
				}
				if (!inside && s_dynPrevValid && s_dynPrevRadius > 0.0f)
				{
					const float dx = wx - s_dynPrevPos[0], dy = wy - s_dynPrevPos[1], dz = wz - s_dynPrevPos[2];
					inside = dx * dx + dy * dy + dz * dz < prevR2;
				}
				if (!inside)
					continue;
				unsigned char rgba[4] = { meta[v * 5 + 0], meta[v * 5 + 1], meta[v * 5 + 2], meta[v * 5 + 3] };
				const float lampBrightness = meta[v * 5 + 4] * (1.0f / 255.0f);
				shadeColor(batch, rgba, lampBrightness, interiorFloor, s_landNow);
				addCarriedLight(rgba, wx, wy, wz);
				const u16 packed = packColor4444(rgba);
				if (cv[v].color != packed)
				{
					cv[v].color = packed;
					changed = true;
				}
			}
			if (changed)
				platformWritebackDataCache(cv, static_cast<size_t>(batch.numVerts) * sizeof(CompactVertex));
		}
	}
	// Swinging doors are cached separately (object-space boxes with the ref transform composed per frame). Relight
	// their vertices in world space too so a carried light reaches nearby doors; the retained door batch is the base.
	if (world)
		for (DoorCache& dc : s_doorCaches)
		{
			const DoorMesh* door = dc.door;
			if (!door || door->ref < 0 || static_cast<size_t>(door->ref) >= world->refs.size())
				continue;
			const Ref& ref = world->refs[door->ref];
			// coarse sphere test around the door's placement before touching its compact vertices
			auto nearSphere = [&](const float pos[3], float radius) {
				if (!(radius > 0.0f))
					return false;
				const float dx = ref.pos[0] - pos[0], dy = ref.pos[1] - pos[1], dz = ref.pos[2] - pos[2];
				const float reach = radius + 512.0f;
				return dx * dx + dy * dy + dz * dz <= reach * reach;
			};
			if (!nearSphere(s_carriedPos, s_carriedRadius)
				&& !(s_dynPrevValid && nearSphere(s_dynPrevPos, s_dynPrevRadius)))
				continue;
			float transform[12];
			doorTransform(ref, transform);
			for (size_t i = 0; i < dc.batches.size() && i < door->batches.size(); ++i)
			{
				CachedBatch& ce = dc.batches[i];
				const CellBatch& batch = door->batches[i];
				if (!ce.verts || ce.vertexOffset == 0 || !batch.verts || batch.stride != CELL_VERTEX_SIZE_PACKED
					|| batch.numVerts == 0)
					continue;
				CompactVertex* cv = reinterpret_cast<CompactVertex*>(s_frameGeometry + ce.vertexOffset);
				const unsigned char* src = static_cast<const unsigned char*>(batch.verts);
				const bool haveNow = current;
				const float nowR2 = s_carriedRadius * s_carriedRadius;
				const float prevR2 = s_dynPrevRadius * s_dynPrevRadius;
				bool touched = false, changed = false;
				for (u32 v = 0; v < batch.numVerts; ++v)
				{
					const unsigned char* p = src + static_cast<size_t>(v) * batch.stride;
					std::int16_t pos[4] = {};
					std::memcpy(pos, p, sizeof(pos));
					const float local[3] = {
						batch.posOffset[0] + pos[0] * batch.posScale[0],
						batch.posOffset[1] + pos[1] * batch.posScale[1],
						batch.posOffset[2] + pos[2] * batch.posScale[2]
					};
					float worldPos[3];
					transformPoint(transform, local, worldPos);
					bool inside = false;
					if (haveNow)
					{
						const float dx = worldPos[0] - s_carriedPos[0], dy = worldPos[1] - s_carriedPos[1];
						const float dz = worldPos[2] - s_carriedPos[2];
						inside = dx * dx + dy * dy + dz * dz < nowR2;
					}
					if (!inside && s_dynPrevValid && s_dynPrevRadius > 0.0f)
					{
						const float dx = worldPos[0] - s_dynPrevPos[0], dy = worldPos[1] - s_dynPrevPos[1];
						const float dz = worldPos[2] - s_dynPrevPos[2];
						inside = dx * dx + dy * dy + dz * dz < prevR2;
					}
					if (!inside)
						continue;
					unsigned char rgba[4];
					std::memcpy(rgba, p + 12, 4);
					const float lampBrightness = pos[3] * (1.0f / 16383.0f);
					shadeColor(batch, rgba, lampBrightness, dc.interiorFloor, s_landNow);
					addCarriedLight(rgba, worldPos[0], worldPos[1], worldPos[2]);
					const u16 packed = packColor4444(rgba);
					if (cv[v].color != packed)
					{
						cv[v].color = packed;
						changed = true;
					}
					touched = true;
				}
				if (touched)
				{
					++touchedBatches;
					++touchedDoorBatches;
				}
				if (changed)
					platformWritebackDataCache(cv, static_cast<size_t>(batch.numVerts) * sizeof(CompactVertex));
			}
		}
#if defined(MWPSP_PROFILE)
	static int loggedDoorBatches = -1;
	if (touchedDoorBatches != loggedDoorBatches)
	{
		loggedDoorBatches = touchedDoorBatches;
		if (touchedDoorBatches)
			logf("light: relit %d cached door batches", touchedDoorBatches);
	}
#endif
	return touchedBatches;
}
}

unsigned char pspLiftLightByte(unsigned char value)
{
	if (!s_lightLutReady)
		buildLightLut();
	return s_lightLut[value];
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
	s_interiorFloor = (cell.flags & CELL_INTERIOR) && !skyCell ? kPspInteriorMinVertexLight : 0;
	if (world && cell.underSky() && world->game.hasWeather)
	{
		world->sunSide(s_sideNow);
		float skyTint[3], fogTint[3];
		world->daylight(s_landNow, skyTint, fogTint);
	}
	// Night Eye (shared engine.cpp) and the player's equipped light (shared lightmanager.cpp): applied per vertex in
	// the baked/expanded colour path; dynamic carried light updates only cached batches near its sphere.
	s_ambientAdd = session ? 0.7f * std::min(1.0f, session->w.effectTotal(43) / 100.0f) : 0.0f;
	s_carriedRadius = 0.0f;
	s_carriedRgb[0] = s_carriedRgb[1] = s_carriedRgb[2] = 0.0f;
	s_carriedPos[0] = s_carriedPos[1] = s_carriedPos[2] = 0.0f;
	if (session)
	{
		for (const InventoryItem& item : session->w.inventory)
			if (item.equipped)
			{
				const Object* object = session->w.game.object(item);
				if (object && object->recType == REC_LIGH && object->lightRadius > 0)
				{
					s_carriedRadius = static_cast<float>(object->lightRadius);
					for (int k = 0; k < 3; ++k)
						s_carriedRgb[k] = object->lightColor[k] / 255.0f * 0.8f;
					const float yaw = session->w.player.yaw;
					s_carriedPos[0] = session->w.player.feet[0] + std::sin(yaw) * 20.0f;
					s_carriedPos[1] = session->w.player.feet[1] + std::cos(yaw) * 20.0f;
					s_carriedPos[2] = session->w.player.feet[2] + 100.0f;
					break;
				}
			}
	}
	const bool ambientChanged = std::fabs(s_ambientAdd - s_cachedAmbient) > 0.005f;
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
	if (ambientChanged)
		relight = true;
	// Cache the current cell and, outdoors, its streamed neighbours (up to kMaxCachedCells, current first).
	const Cell* cacheCells[kMaxCachedCells];
	unsigned int cacheCellCount = 0;
	cacheCells[cacheCellCount++] = &cell;
	if (world && !(cell.flags & CELL_INTERIOR))
		for (const LoadedCell* loaded : world->loaded)
		{
			if (!loaded || &loaded->cell == &cell || (loaded->cell.flags & CELL_INTERIOR)
				|| cacheCellCount >= kMaxCachedCells)
				continue;
			bool duplicate = false;
			for (unsigned int k = 0; k < cacheCellCount; ++k)
				if (cacheCells[k] == &loaded->cell)
				{
					duplicate = true;
					break;
				}
			if (!duplicate)
				cacheCells[cacheCellCount++] = &loaded->cell;
		}
	bool cacheChanged = cacheCellCount != s_cellCacheCount;
	if (!cacheChanged)
		for (unsigned int k = 0; k < cacheCellCount; ++k)
		{
			bool found = false;
			for (unsigned int i = 0; i < s_cellCacheCount; ++i)
				if (s_cellCaches[i].cell == cacheCells[k] && s_cellCaches[i].serial == cacheCells[k]->renderSerial)
				{
					found = true;
					break;
				}
			if (!found)
			{
				cacheChanged = true;
				break;
			}
		}
	const bool cacheRebuilt = cacheChanged || relight || !s_cacheLightValid || s_doorsDirty;
	if (cacheRebuilt)
		updateStaticCaches(cacheCells, cacheCellCount, relight || !s_cacheLightValid);
	const bool carriedActive = s_carriedRadius > 0.0f
		&& (s_carriedRgb[0] > 0.0f || s_carriedRgb[1] > 0.0f || s_carriedRgb[2] > 0.0f);
	bool lightMoved = carriedActive != s_dynPrevValid;
	if (carriedActive && s_dynPrevValid)
	{
		const float dx = s_carriedPos[0] - s_dynPrevPos[0], dy = s_carriedPos[1] - s_dynPrevPos[1];
		const float dz = s_carriedPos[2] - s_dynPrevPos[2];
		lightMoved = lightMoved || dx * dx + dy * dy + dz * dz > 64.0f
			|| std::fabs(s_carriedRadius - s_dynPrevRadius) > 0.5f
			|| std::fabs(s_carriedRgb[0] - s_dynPrevRgb[0]) > 0.01f
			|| std::fabs(s_carriedRgb[1] - s_dynPrevRgb[1]) > 0.01f
			|| std::fabs(s_carriedRgb[2] - s_dynPrevRgb[2]) > 0.01f;
	}
	int litBatches = 0;
	if (cacheRebuilt || lightMoved)
	{
		litBatches = applyCarriedLightToCache(world);
#if defined(MWPSP_PROFILE)
		static bool loggedCarried;
		if (carriedActive && !loggedCarried)
		{
			loggedCarried = true;
			logf("light: carried radius %.0f rgb %.2f %.2f %.2f at %.0f %.0f %.0f; %d cached batches relit",
				(double)s_carriedRadius, (double)s_carriedRgb[0], (double)s_carriedRgb[1], (double)s_carriedRgb[2],
				(double)s_carriedPos[0], (double)s_carriedPos[1], (double)s_carriedPos[2], litBatches);
		}
		if (!carriedActive)
			loggedCarried = false;
		if (s_ambientAdd > 0.0f)
		{
			static bool loggedAmbient;
			if (!loggedAmbient)
			{
				loggedAmbient = true;
				logf("light: Night Eye ambient add %.2f", (double)s_ambientAdd);
			}
		}
#endif
		s_dynPrevValid = carriedActive;
		if (carriedActive)
			for (int k = 0; k < 3; ++k)
			{
				s_dynPrevPos[k] = s_carriedPos[k];
				s_dynPrevRgb[k] = s_carriedRgb[k];
			}
		s_dynPrevRadius = carriedActive ? s_carriedRadius : 0.0f;
	}
	else
		(void)litBatches;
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
	s_projectileGlowCount = 0;
	s_eye = { camera.pos[0], camera.pos[1], camera.pos[2] };
	s_view.setup(camera.yaw, camera.pitch, std::tan(fovDegrees * (GU_PI / 360.0f)), nearPlane);
	s_worldPass = true;
	float fogScale = 1.0f;
	if (session && world && cell.underSky())
	{
		const float view = session->viewNow();
		fogScale = (view > 0.05f ? view : 1.0f) * world->weatherFogScale();
	}
	const WorldView view(camera, farPlane, fogScale);
	ScePspFVector3 eye = {};
	ScePspFVector3 target = { s_view.forward.x, s_view.forward.y, s_view.forward.z };
	ScePspFVector3 up = { 0.0f, 0.0f, 1.0f };
	sceGumMatrixMode(GU_PROJECTION);
	sceGumLoadIdentity();
	sceGumPerspective(fovDegrees, 480.0f / 272.0f, nearPlane, farPlane);
	sceGumMatrixMode(GU_VIEW);
	sceGumLoadIdentity();
	sceGumLookAt(&eye, &target, &up);
	sceGumMatrixMode(GU_MODEL);
	sceGumLoadIdentity();
	// Push the projection/view/identity model matrices to the GE once; the draw paths below set GU_MODEL with
	// sceGuSetMatrix (cell quantisation, actor meshes) and draw with sceGuDrawArray, so GUM must not overwrite them.
	sceGumUpdateMatrix();
	invalidateGuState();
	sceGuDepthOffset(0);
	sceGuDepthRange(65535, 0);
	sceGuEnable(GU_DEPTH_TEST);
	sceGuDepthFunc(GU_GEQUAL);
	// Keep GE near clipping enabled for ordinary runs and the sky.
	sceGuEnable(GU_CLIP_PLANES);
	sceGuEnable(GU_SCISSOR_TEST);
	sceGuScissor(0, 0, 480, 272);
	sceGuDisable(GU_FOG);
	std::uint32_t since = profNow();
#if !MWPSP_NO_SKY
	if (world && world->current >= 0 && !drawSky(cell, *world, camera))
		return -1;
#endif
	setupFog(cell, world, camera, farPlane, fogScale);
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
	g_pspProfilePass = PSP_PASS_CELL;
	int draws = drawCellGeometry(cell, view, world, false);
	if (draws < 0)
		return -1;
	profAdd(PSP_RP_CELL, since);
	if (exterior)
		for (const LoadedCell* loaded : world->loaded)
		{
			if (!loaded || &loaded->cell == &cell || (loaded->cell.flags & CELL_INTERIOR))
				continue;
			g_pspProfilePass = PSP_PASS_NEIGHBOR;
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
	g_pspProfilePass = PSP_PASS_DISTANT;
	const int distantDraws = exterior ? drawExteriorFallback(cell, *world, view, false) : 0;
#endif
	if (distantDraws < 0)
		return -1;
	draws += distantDraws;
	profAdd(PSP_RP_SHARED, since);

	if (world)
		updateActorLighting(*world);
	g_pspProfilePass = PSP_PASS_ACTORS;
	if (world && !drawActors(*world, camera, view, playerBody))
		return -1;
	profAdd(PSP_RP_ACTORS, since);
	const float worldFogLimit = cell.fogEnd > 0.0f ? cell.fogEnd * fogScale + 512.0f : 7168.0f;
	g_pspProfilePass = PSP_PASS_DOORS;
	if (world && !drawDoors(*world, camera, std::min(7168.0f, worldFogLimit)))
		return -1;
	profAdd(PSP_RP_DOORS, since);
	if (session && world && !drawDroppedAndProjectiles(*session, *world, camera))
		return -1;
	if (world && !drawGlowRefShimmers(*world))
		return -1;
	g_pspProfilePass = PSP_PASS_EFFECTS;
	if (session && !drawEffectMeshes(cell, *session, camera))
		return -1;
	profAdd(PSP_RP_EFFECTS, since);
	// Draw terrain overlays in package order after opaque depth is complete. Terrain overlays are coplanar with the
	// base layer's triangles; the GE's 16-bit depth interpolation can round them apart by a step on hardware (the
	// PSP z-buffer is 16 bits), so bias decals 2 depth units toward the eye while they draw (the inherited renderer
	// only needs GEQUAL; this keeps the same pixels passing as the camera moves).
#if !MWPSP_NO_DECALS
	sceGuDepthOffset(2);
#endif
#if MWPSP_NO_DECALS
	const int decals = 0;
#else
	g_pspProfilePass = PSP_PASS_DECALS;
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
#if !MWPSP_NO_DECALS
	sceGuDepthOffset(0);
#endif
	g_pspProfilePass = PSP_PASS_SEA;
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
	g_pspProfilePass = PSP_PASS_TRANSPARENT;
	if (!drawTransparentQueue())
		return -1;
#endif
	if (world && session && cell.underSky())
	{
		g_pspProfilePass = PSP_PASS_TRANSPARENT;
		const int weatherDraws = drawPrecipitation(cell, *world, *session, camera);
		if (weatherDraws < 0)
			return -1;
		draws += weatherDraws;
	}
	profAdd(PSP_RP_TRANSPARENT, since);
	pspReserveDrawList(256);
	setModelIdentity();
	sceGuDisable(GU_ALPHA_TEST);
	sceGuDisable(GU_BLEND);
	sceGuDisable(GU_CULL_FACE);
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_FOG);
	sceGuDepthMask(GU_FALSE);
	sceGuEnable(GU_CLIP_PLANES);
	invalidateGuState();
	s_worldPass = false;
	g_pspProfilePass = PSP_PASS_OTHER;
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
	sceGuDepthMask(GU_FALSE);
	sceGuClearDepth(0);
	sceGuClear(GU_DEPTH_BUFFER_BIT);
	sceGuDepthRange(65535, 0);
	sceGuDepthFunc(GU_GREATER);
	// The arms sit just below the world camera's 60-degree vertical view (their first vertices about 32-39 units from
	// the eye). The 3DS gives the first-person rig its own focus; the GE gets its own, wider first-person projection.
	sceGumMatrixMode(GU_PROJECTION);
	sceGumLoadIdentity();
	sceGumPerspective(75.0f, 480.0f / 272.0f, 1.0f, 7168.0f);
	sceGumMatrixMode(GU_MODEL);
	sceGumUpdateMatrix();
	invalidateGuState();
	int draws = 0;
	const Cell& textureCell = world.here();
	float pieceTint[3];
	dynamicActorTint(actor, pieceTint);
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
		if (!drawBatch(textureCell, batch, transform, nullptr, alpha, pieceTint, texture, true,
			0.0f, 0.0f, false, -1, mesh.zwrite && alpha >= 0.999f))
			return -1;
#if defined(MWPSP_PROFILE)
		++s_pspPieceMeshTints;
#endif
#if defined(PSP)
		if (mesh.glow && alpha >= 0.999f && !(mesh.flags & BATCH_BLEND))
			if (!drawShimmerActorMesh(textureCell, mesh, transform, mesh.glow, false))
				return -1;
#endif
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
	sceGumUpdateMatrix();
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
	invalidateGuState();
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
	struct MapPassGuard
	{
		Point savedEye = s_eye;
		MapPassGuard() { s_mapNoFlush = true; s_eye = {}; }
		~MapPassGuard() { s_mapNoFlush = false; s_eye = savedEye; }
	};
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
	sceGuDepthMask(GU_FALSE);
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
	sceGumUpdateMatrix();
	invalidateGuState();
	const bool cull = vw < 480;
	const float x0 = centerX - extent * 0.5f, x1 = centerX + extent * 0.5f;
	const float y0 = centerY - mapHeight * 0.5f, y1 = centerY + mapHeight * 0.5f;
	const Cell& here = world.here();
	int draws = 0;
	// Draw every loaded cell here: outdoors the minimap's view can straddle a cell border (the neighbour's half used to
	// be dark); interiors load only themselves. The current cell is drawn last so it sits on top at equal depth.
	auto drawMapCell = [&](const Cell& cell) -> bool {
		const CellCache* cache = findCellCache(cell);
		bool matrixSet = false;
		for (std::size_t i = 0; i < cell.batches.size(); ++i)
		{
			const CellBatch& batch = cell.batches[i];
			if (cull && (batch.bmax[0] < x0 || batch.bmin[0] > x1 || batch.bmax[1] < y0 || batch.bmin[1] > y1))
				continue;
			const CachedBatch* entry = cachedBatchFor(cache, i, batch);
			if (entry)
			{
				if (!matrixSet)
				{
					pspReserveDrawList(256);
					setModelMatrix(cache->model);
					matrixSet = true;
				}
				const PlatformTexture* texture = resolveBatchTexture(cell, batch, nullptr, false);
				drawCompactBatch(batch, *entry, texture, false, cache->model);
			}
			else
			{
				if (matrixSet)
				{
					pspReserveDrawList(256);
					setModelIdentity();
					matrixSet = false;
				}
				if (!drawBatch(cell, batch, nullptr, nullptr, 1.0f, nullptr, nullptr, false, 0.0f, 0.0f, false, -1))
					return false;
			}
			if ((batch.verts || entry) && batch.indices && batch.numIndices >= 3)
				++draws;
		}
		if (matrixSet)
		{
			pspReserveDrawList(256);
			setModelIdentity();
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
					return false;
				if (batch.verts && batch.indices && batch.numIndices >= 3)
					++draws;
			}
		}
		return true;
	};
	for (const LoadedCell* loaded : world.loaded)
	{
		if (!loaded || &loaded->cell == &here || (loaded->cell.flags & CELL_INTERIOR))
			continue;
		if (!drawMapCell(loaded->cell))
			return -1;
	}
	if (!drawMapCell(here))
		return -1;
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
	sceGumUpdateMatrix();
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
	invalidateGuState();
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
	sceGuDepthMask(GU_FALSE);
	sceGuClearColor(clearColor);
	sceGuClearDepth(0);
	sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
	// The local map renderer clears the depth buffer again and restores the 480x272 viewport, scissor and matrices.
	// (the caller flushed the scene list first: the dynamic arena can be reused from the cached static geometry on)
	s_frameGeometryUsed = s_staticGeometryEnd;
	const int draws = pspRenderLocalMapRect(world, centerX, centerY, extent, topZ, depth, 0, 0,
		kPspMinimapCacheSize, kPspMinimapCacheSize);
	sceGuDrawBufferList(GU_PSM_8888, restoreDrawBuffer, 512);
	return draws;
}

int pspRenderLocalMap(World& world, float centerX, float centerY, float extent, float topZ, float depth)
{
	return pspRenderLocalMapRect(world, centerX, centerY, extent, topZ, depth, 0, 0, 480, 272);
}

// Public hooks called by the cell loader (mwrender/objects.cpp, mwworld/scene.cpp).
void pspCellGeometryPrecache(Cell& cell)
{
	precacheCellGeometryInternal(cell);
}

void pspCellGeometryForget(const Cell* cell)
{
	forgetCellGeometryInternal(cell);
}
