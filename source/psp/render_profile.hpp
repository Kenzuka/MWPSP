#pragma once

// What the PSP GE renderer spends a frame on, in milliseconds (summed by the parts below and logged once a second by
// pspCellRuntimeLogProfile). The CPU cost of a draw is recorded here; the GE runs the recorded list later, and main.c's
// "GE" line is its sync. PSP_RP_EXPAND and PSP_RP_STATE are parts of every drawBatch, so they are counted again inside
// PSP_RP_CELL, PSP_RP_SHARED, PSP_RP_ACTORS, PSP_RP_DOORS, PSP_RP_EFFECTS and PSP_RP_TRANSPARENT.
//
// Per-draw timers and triangle counters are compiled in only for MWPSP_PROFILE builds.
enum {
	PSP_RP_SETUP,        // matrices, sky, fog
	PSP_RP_CELL,         // the cell's own batches
	PSP_RP_SHARED,       // shared-place models
	PSP_RP_EXPAND,       // (of the draws) vertices expanded + copied + cache writeback
	PSP_RP_STATE,        // (of the draws) texture/blend/depth setup and the recorded sceGumDrawArray call
	PSP_RP_ACTORS,       // actor meshes submitted (skinning is PSP_RP_DEFORM)
	PSP_RP_DEFORM,       // CPU skinning and head morphs
	PSP_RP_DOORS,
	PSP_RP_EFFECTS,
	PSP_RP_TRANSPARENT,
	PSP_RP_TAIL,         // render state put back
	PSP_RP_VIEWMODEL,
	PSP_RP_CHECKED,      // triangle counts, not timings
	PSP_RP_CLIPPED,
	PSP_RP_CULLED,
	PSP_RP_COUNT
};

extern float g_pspRenderProfile[PSP_RP_COUNT];
extern unsigned long long g_pspProfileTriangles, g_pspProfileDrawCalls;
enum { PSP_PASS_CELL, PSP_PASS_NEIGHBOR, PSP_PASS_DISTANT, PSP_PASS_ACTORS, PSP_PASS_DOORS, PSP_PASS_EFFECTS,
	PSP_PASS_DECALS, PSP_PASS_SEA, PSP_PASS_TRANSPARENT, PSP_PASS_OTHER, PSP_PASS_COUNT };
extern unsigned long long g_pspProfilePassTris[PSP_PASS_COUNT], g_pspProfilePassDraws[PSP_PASS_COUNT];
extern int g_pspProfilePass;
