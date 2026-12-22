#pragma once

#if defined(PSP)
#include "mwworld/worldimp.hpp"
#include "platform/render_types.hpp"

struct PlayerBody;
struct Session;
struct ViewModel;

// Morrowind's animated water surface: the frames the package carries (art/water/waterNN.ptx), read once before the first
// cell is loaded so they have room. A scrolling batch textured with the water picture draws with the frame due now.
void pspRendererLoadWaterFrames(const char* dataDir);
void pspRendererFreeWaterFrames();
void pspRendererLoadCausticFrames(const char* dataDir);
bool pspRendererCausticWanted();
void pspRendererFreeCausticFrames();
// Weather particle art (rain, ash, snow, dust clouds, rain sheet, splash): read once before the first cell.
void pspRendererLoadWeatherTextures(const char* dataDir);
void pspRendererFreeWeatherTextures();
void pspRendererFreeSkyTextures();

// Draws the sky, visible loaded scenery, actors, doors and effects. Exterior
// gaps use the converted distant height grid and a sea surface. Terrain decals
// keep their package order and blended meshes use a bounded depth-sorted queue.
int pspRenderCellBatches(const Cell& cell, const RenderCamera& camera, float fovDegrees,
	float nearPlane, float farPlane, World* world = nullptr, PlayerBody* playerBody = nullptr,
	Session* session = nullptr);

// Draw the shared animated first-person hands and equipped meshes in the active GU view.
int pspRenderViewModel(ViewModel& viewModel, World& world, const RenderCamera& camera);

// Render the loaded current cell from above into the active GU list. `extent` is the horizontal world width;
// the view keeps the same world-units-per-pixel scale vertically.
int pspRenderLocalMap(World& world, float centerX, float centerY, float extent, float topZ, float depth);
int pspRenderLocalMapRect(World& world, float centerX, float centerY, float extent, float topZ, float depth,
	int x, int y, int width, int height);
// The HUD minimap's cached local map: a 128x128 RGBA4444 render target in the free VRAM after the depth buffer (2 MB
// VRAM holds the two 512x272 framebuffers and the 512x272 depth buffer up to 0x154000; the cache uses 32 KB more).
// The cell is rendered top-down into it once per anchor/cell instead of every frame; the caller reads the pixels back
// into a main-RAM texture the HUD samples.
constexpr uintptr_t kPspMinimapCacheVramOffset = 0x00154000u;
constexpr int kPspMinimapCacheSize = 128;
int pspRenderLocalMapCache(World& world, float centerX, float centerY, float extent, float topZ, float depth,
	void* restoreDrawBuffer, unsigned int clearColor);
#endif
