#pragma once

#include <vector>

#include "mwrender/objects.hpp"

// Distant land (tools/convert/distant.py): a coarse, pre-lit height grid of the whole island, drawn for the
// grid cells past the loaded 3 x 3 so the view reaches further. One untextured batch per cell,
// built when the camera comes near and freed when it leaves.
struct DistantCell
{
	int gx, gy;
	CellBatch batch;
	CellBatch statics;            // its big objects, simplified (numIndices 0: none)
};

bool distantLoad(const char* dataDir);        // data/distant.bin; false (nothing drawn) without it
void distantFree();
// Keep the cells within `radius` of grid cell (gx, gy) built, free the rest
void distantUpdate(int gx, int gy, int radius);
const std::vector<DistantCell>& distantCells();
u32 distantBytes();                           // linear memory its built cells hold

#if defined(PSP)
// Borrow a terrain batch until the next call. The vertices are CPU scratch, the indices remain resident.
bool distantTerrainBatch(int gx, int gy, CellBatch& batch);
#endif
