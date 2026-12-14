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
#endif
