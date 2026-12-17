#pragma once

// The PSP GE's baked vertex-light rules, shared by the cell renderer's expansion/cache paths and the actor loader
// (which bakes them into the actor buffers once so library actors draw straight from memory).
#if defined(PSP)
#include <cstdint>

// Interiors: the lowest baked vertex light the GE is given (dark hull rims left whole triangles black without it).
constexpr int kPspInteriorMinVertexLight = 24;

// c^(1/2) lift (see cell_renderer.cpp): applied to the baked light before the hour's tint, side light and lamps.
unsigned char pspLiftLightByte(unsigned char value);
#endif
