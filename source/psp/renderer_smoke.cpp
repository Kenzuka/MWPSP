#include "psp/cell_renderer.hpp"

#include <pspkernel.h>

#include <cstdint>
#include <cstring>

#include "mwrender/objects.hpp"
#include "platform/cache.hpp"
#include "platform/linear.hpp"
#include "platform/ptx1_format.hpp"
#include "platform/render_types.hpp"

namespace
{
struct SmokeVertex
{
	float pos[3];
	float uv[2];
	std::uint8_t rgba[4];
};

alignas(64) std::uint8_t s_ptx[20 + 16 * 16 * 2];
alignas(64) const SmokeVertex s_vertices[3] = {
	{ { -1.15f, 3.0f, -0.75f }, { 0.0f, 0.0f }, { 255, 255, 255, 255 } },
	{ {  1.15f, 3.0f, -0.75f }, { 4.0f, 0.0f }, { 255, 255, 255, 255 } },
	{ {  0.00f, 3.0f,  0.90f }, { 2.0f, 4.0f }, { 255, 255, 255, 255 } },
};
alignas(64) const std::uint16_t s_indices[3] = { 0, 1, 2 };

Cell s_cell;
PlatformTexture s_texture;
bool s_ready;
bool s_failed;

void put16(unsigned int offset, std::uint16_t value)
{
	s_ptx[offset] = static_cast<std::uint8_t>(value);
	s_ptx[offset + 1] = static_cast<std::uint8_t>(value >> 8);
}

void put32(unsigned int offset, std::uint32_t value)
{
	s_ptx[offset] = static_cast<std::uint8_t>(value);
	s_ptx[offset + 1] = static_cast<std::uint8_t>(value >> 8);
	s_ptx[offset + 2] = static_cast<std::uint8_t>(value >> 16);
	s_ptx[offset + 3] = static_cast<std::uint8_t>(value >> 24);
}

bool initializeSmokeCell()
{
	std::memcpy(s_ptx, "PTX1", 4);
	put16(4, ptx1::kVersion);
	s_ptx[6] = 1; // RGB565
	s_ptx[7] = 0;
	put16(8, 16);
	put16(10, 16);
	put16(12, 16);
	put16(14, 0);
	put32(16, 16 * 16 * 2);
	for (unsigned int y = 0; y < 16; ++y)
		for (unsigned int x = 0; x < 16; ++x)
		{
			const bool yellow = ((x / 4) ^ (y / 4)) & 1;
			const std::uint16_t r = yellow ? 31 : 4;
			const std::uint16_t g = yellow ? 26 : 10;
			const std::uint16_t b = yellow ? 2 : 27;
			const std::uint16_t pixel = static_cast<std::uint16_t>((r << 11) | (g << 5) | b);
			const unsigned int offset = 20 + (y * 16 + x) * 2;
			s_ptx[offset] = static_cast<std::uint8_t>(pixel);
			s_ptx[offset + 1] = static_cast<std::uint8_t>(pixel >> 8);
		}
	platformWritebackDataCache(s_vertices, sizeof(s_vertices));
	platformWritebackDataCache(s_indices, sizeof(s_indices));
	if (!texImportMemory(&s_texture, s_ptx, sizeof(s_ptx)))
		return false;
	CellBatch batch{};
	batch.tex = 0;
	batch.flags = BATCH_TWO_SIDED;
	batch.numVerts = 3;
	batch.numIndices = 3;
	batch.verts = const_cast<SmokeVertex*>(s_vertices);
	batch.indices = const_cast<std::uint16_t*>(s_indices);
	batch.stride = sizeof(SmokeVertex);
	batch.bmin[0] = -1.15f; batch.bmax[0] = 1.15f;
	batch.bmin[1] = batch.bmax[1] = 3.0f;
	batch.bmin[2] = -0.75f; batch.bmax[2] = 0.90f;
	s_cell.textures.push_back(&s_texture);
	s_cell.batches.push_back(batch);
	return true;
}
}

extern "C" int pspRenderCellSmoke(float angle)
{
	if (!s_ready && !s_failed)
	{
		s_ready = initializeSmokeCell();
		s_failed = !s_ready;
	}
	if (s_failed)
		return -1;
	RenderCamera camera{};
	camera.yaw = angle;
	return pspRenderCellBatches(s_cell, camera, 60.0f, 0.5f, 100.0f);
}
