#include "mwrender/objects.hpp"

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <pspgu.h>

#include "platform/linear.hpp"
#include "platform/console.hpp"
#include "platform/psp_memory.h"
#include "platform/threadid.hpp"
#include "components/debug/log.hpp"

// (console.cpp is not part of this fixture: the loader reads the profile's texture budget, 0 here = every texture)
ConsoleProfile g_profile = {};

unsigned int g_testCacheWritebacks = 0;
unsigned int g_testCacheWritebackBytes = 0;

const char* volatile g_mainAt = "test";
const char* volatile g_workerAt = "idle";

void logf(const char* format, ...)
{
	va_list args;
	va_start(args, format);
	vfprintf(stderr, format, args);
	fputc('\n', stderr);
	va_end(args);
}
void monitorOnce(const char* key, const char* format, ...)
{
	std::fprintf(stderr, "%s: ", key);
	va_list args;
	va_start(args, format);
	vfprintf(stderr, format, args);
	fputc('\n', stderr);
	va_end(args);
}

void* lockedLinearAlloc(size_t bytes) { return std::malloc(bytes); }
void lockedLinearFree(void* memory) { std::free(memory); }
bool linearReclaim() { return false; }
void linearRetire() {}
size_t linearSpaceFree() { return static_cast<size_t>(-1); }
void deferredTexDelete(PlatformTexture* texture)
{
	if (!texture)
		return;
	if (texture->ownsData)
		std::free(texture->data);
	*texture = {};
}

namespace
{
bool require(bool condition, const char* message)
{
	if (!condition)
		std::fprintf(stderr, "FAIL: %s\n", message);
	return condition;
}
}

int main(int argc, char** argv)
{
	if (argc != 3)
	{
		std::fprintf(stderr, "usage: psp_cell_load <data root> <cell stem>\n");
		return 2;
	}

	platformThreadInit();
	if (pspHeapFreeBytes() == 0)
	{
		std::fprintf(stderr, "FAIL: free C-heap query returned zero\n");
		return 1;
	}
	Cell cell;
	TextureCache cache;
	if (!cellLoad(cell, argv[1], argv[2])
		|| !cellLoadTextures(cell, argv[1], argv[2], cache, nullptr))
	{
		std::fprintf(stderr, "FAIL: cellLoad rejected %s\n", argv[2]);
		cellFree(cell, cache);
		if (cache.bytes != 0)
		{
			std::fprintf(stderr, "FAIL: rejected cell left %lu cached texture bytes\n", cache.bytes);
			return 1;
		}
		std::fprintf(stderr, "PASS: rejected cell cleanup released all cached texture bytes\n");
		return 1;
	}

	bool ok = true;
	ok &= require(cell.flags == CELL_INTERIOR, "cell flags are decoded");
	ok &= require(cell.textureNames.size() == 1 && cell.textureNames[0] == "synthetic.ptx",
		"texture names are decoded");
	ok &= require(cell.textures.size() == 1 && cell.textures[0] != nullptr,
		"texture cache imports the referenced PTX1 file");
	ok &= require(cell.textureSizes.size() == 1 && cell.textureSizes[0] == 8,
		"the texture's exact PTX payload size is measured for the cap");
	if (cell.textures.size() == 1 && cell.textures[0])
	{
		const PlatformTexture& texture = *cell.textures[0];
		ok &= require(texture.width == 2 && texture.height == 2 && texture.stride == 2,
			"cached texture dimensions and stride are decoded");
		ok &= require(texture.format == GU_PSM_5650 && texture.ownsData && cache.bytes == 8,
			"cached texture format, ownership and byte accounting are correct");
		ok &= require(g_testCacheWritebacks > 0,
			"PSP texture import requested cache writeback before GE use");
		const unsigned char expectedPixels[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
		ok &= require(std::memcmp(texture.data, expectedPixels, sizeof(expectedPixels)) == 0,
			"cached PTX1 pixel payload matches the file");
	}
	ok &= require(cell.batches.size() == 1, "one static batch is decoded");
	if (cell.batches.size() == 1)
	{
		const CellBatch& batch = cell.batches[0];
		ok &= require(batch.tex == 0 && batch.numVerts == 3 && batch.numIndices == 3,
			"batch texture and counts are decoded");
		ok &= require(batch.indices && batch.indices[0] == 0 && batch.indices[1] == 1 && batch.indices[2] == 2,
			"triangle indices are decoded");
		if (batch.verts && batch.numVerts == 3)
		{
			const s16* vertices = static_cast<const s16*>(batch.verts);
			const float x1 = batch.posOffset[0] + vertices[8] * batch.posScale[0];
			const float y2 = batch.posOffset[1] + vertices[17] * batch.posScale[1];
			ok &= require(std::fabs(x1 - 32.0f) < 0.1f && std::fabs(y2 - 32.0f) < 0.1f,
				"quantized vertex positions are decoded");
		}
	}
	ok &= require(cell.collision.tris.size() == 3, "collision triangle is decoded");
	Cell secondCell;
	const bool secondLoaded = cellLoad(secondCell, argv[1], argv[2])
		&& cellLoadTextures(secondCell, argv[1], argv[2], cache, nullptr);
	ok &= require(secondLoaded, "a second cell can acquire the cached texture");
	if (secondLoaded)
	{
		ok &= require(secondCell.textures.size() == 1 && secondCell.textures[0] == cell.textures[0],
			"cells share one cached PSP texture allocation");
		ok &= require(cache.bytes == 8, "shared texture memory is counted once");
	}
	cellFree(cell, cache);
	if (secondLoaded)
	{
		ok &= require(cache.bytes == 8, "releasing one cell keeps the shared texture resident");
		cellFree(secondCell, cache);
	}
	ok &= require(cache.bytes == 0, "last cell release reclaims cached texture accounting");

	// The per-cell cap (PSP): the synthetic texture is 8 payload bytes. An 8-byte cap keeps it; 7 defers it, even when
	// the same texture is already resident (shared handles count towards the cell's cap)
	g_profile.cellTextureBudget = 8;
	Cell capped;
	const bool cappedLoaded = cellLoad(capped, argv[1], argv[2])
		&& cellLoadTextures(capped, argv[1], argv[2], cache, nullptr);
	ok &= require(cappedLoaded && capped.textures.size() == 1 && capped.textures[0] != nullptr
		&& capped.textureDeferred == 0 && cache.bytes == 8,
		"an 8-byte cap keeps an 8-byte texture and spends it exactly");
	Cell sharedCapped;
	const bool sharedCappedLoaded = cellLoad(sharedCapped, argv[1], argv[2])
		&& cellLoadTextures(sharedCapped, argv[1], argv[2], cache, nullptr);
	ok &= require(sharedCappedLoaded && sharedCapped.textures.size() == 1 && capped.textures.size() == 1
		&& sharedCapped.textures[0] == capped.textures[0] && sharedCapped.textureDeferred == 0 && cache.bytes == 8,
		"a shared texture counts towards the cap but costs no new bytes");
	g_profile.cellTextureBudget = 7;
	Cell tight;
	const bool tightLoaded = cellLoad(tight, argv[1], argv[2])
		&& cellLoadTextures(tight, argv[1], argv[2], cache, nullptr);
	ok &= require(tightLoaded && tight.textures.size() == 1 && tight.textures[0] == nullptr
		&& tight.textureDeferred == 1,
		"a 7-byte cap defers the 8-byte texture");
	ok &= require(cache.bytes == 8, "a deferred shared texture leaves the resident one in place");
	cellFree(sharedCapped, cache);
	cellFree(capped, cache);
	cellFree(tight, cache);
	ok &= require(cache.bytes == 0, "the capped cells release their textures cleanly");
	g_profile.cellTextureBudget = 0;
	if (ok)
		std::printf("PASS: MWC1 cellLoad decoded textured triangle/collision and shared PTX1 cache lifetime\n");
	return ok ? 0 : 1;
}
