#pragma once

// What the PSP GE renderer spends a frame on, in milliseconds (summed by the parts below and logged once a second by
// pspCellRuntimeLogProfile). The CPU cost of a draw is recorded here; the GE runs the recorded list later, and main.c's
// "GE" line is its sync. PSP_RP_EXPAND and PSP_RP_STATE are parts of every drawBatch, so they are counted again inside
// PSP_RP_CELL, PSP_RP_SHARED, PSP_RP_ACTORS, PSP_RP_DOORS, PSP_RP_EFFECTS and PSP_RP_TRANSPARENT.
//
// The counters are always collected (a handful of clock reads a frame); the per-second lines that report them, and the
// run's state line with them, are only written when the build asks for them (MWPSP_PROFILE=1): they are a few kilobytes
// a second, and the boot log holds 64.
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
	PSP_RP_COUNT
};

extern float g_pspRenderProfile[PSP_RP_COUNT];
