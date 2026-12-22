#include "platform/console.hpp"

ConsoleProfile g_profile;
bool g_sysCoreThreads = false;

void consoleProfileInit(bool new3ds, size_t heapBytes)
{
	ConsoleProfile& p = g_profile;
	if (new3ds)
	{
		p.slowCpu = false;
		p.frameCap = 60;
		p.capSteps = false;
		p.viewScaleMin = 0.6f;
		p.viewScaleMax = 1.0f;
		p.keepViewIndoors = false;
		p.viewEases = true;          // (user, 2026-11-11: the New 3DS keeps the fog easing in and out)
		p.viewFloorFps = 29.0f;      // (frames past a 60 Hz refresh wait for the next: 30 ms of work showed 23-25 fps)
		p.workCap = 45.0f;
		p.actorViewLimit = 0.0f;
		p.actorDetailScale = 1.0f;
		p.detailScale = 1.0f;
		p.skinEvery[0] = 2, p.skinEvery[1] = 3, p.skinEvery[2] = 4;
		// People are posed by time, as on an Old 3DS, a step above it (user, 2026-10-27): 30 a second for the three most in
		// view, 15 for the rest near and the middle, 10 far. Counted in frames with the steps shortened below 50 fps, a
		// Balmora street at 30 fps was posed 1.8 x as often and ran slower (perf-new3ds-pose-budget)
		p.poseHz[0] = 30.0f, p.poseHz[1] = 15.0f, p.poseHz[2] = 10.0f;
		p.poseFull = 3;
		p.rgb565 = false;
		p.cmdBufScale = 8;           // room for both eyes of a busy town
		p.goldenEyeAtStart = false;
	}
	else
	{
		// A CPU a third as fast: a steady 20 fps outdoors (an even share of the screen's 60 Hz), 30 indoors (20 when a
		// room is too heavy), a shorter view outdoors, people drawn and animated less far
		p.slowCpu = true;
		p.frameCap = 30;
		p.capSteps = true;
		p.viewScaleMin = 0.3f;       // (2150 units: as far as it closes in to hold 20 fps)
		p.viewScaleMax = 0.8f;
		p.keepViewIndoors = true;
		p.viewEases = false;         // (the longest and the middle view: easing out from its shortest it sat there for minutes)
		p.viewFloorFps = 19.5f;      // (its 20 cap: a steady 20 measures 19.9 to 20.1 over a second)
		p.workCap = 70.0f;
		p.actorViewLimit = 4000.0f;
		p.actorDetailScale = 0.67f;
		p.detailScale = 0.8f;        // (the size tiers' 2500 / 5000 / 10000 as 2000 / 4000 / 8000: trial-detail-distance)
		p.skinEvery[0] = 2, p.skinEvery[1] = 4, p.skinEvery[2] = 6;
		// People are posed by time, not frames: counted in frames, a crowd that dropped the cap to 20 fps was posed
		// 10, 5 and 3 times a second and looked choppy. Near, up to 20 a second for the two most in view (the rest
		// near take the middle's 10), far 6.7; all the posing of a busy Balmora was under a millisecond of the frame
		p.poseHz[0] = 20.0f, p.poseHz[1] = 10.0f, p.poseHz[2] = 20.0f / 3.0f;
		p.poseFull = 2;
		p.rgb565 = false;            // (16-bit banded the sky and the fog; the GPU and its memory are the New 3DS's)
		p.cmdBufScale = 2;           // 1.5 MB of linear memory back: a busy town peaked at 18% of 1 MB (a second eye draws only
		                             // while it fits: Session::stereoTarget)
		p.goldenEyeAtStart = true;
	}
	p.smallHeap = heapBytes < (64u << 20);
	p.refBudget = p.smallHeap ? 5000 : 20000;
	// (the 3DS's sounds are DSP-ADPCM, a little over a quarter of the PCM16 the caps were once set for: half the bytes
	// holds nearly twice the sounds. The PSP decodes PCM16 and has 16 MB of user memory, not 22, and its exterior cells
	// were arriving with tens of KB free: 384 KB still holds a score of sounds and gives the water frames their room)
	p.soundCacheBytes = p.smallHeap ? 1u << 20 : 3u << 20;
#if defined(PSP)
	// (the 4 MiB texture cap deferred 28 of Seyda Neen's 233 textures: white buildings until the player came near.
	// The 128-texel town cell needs 4,844 KB; the heap could give 7,568 KB after geometry and actors)
	p.soundCacheBytes = 1024u << 10;  // (sea ambience 611 KB + a voice line 200-250 KB: 256 KB refused both)
#endif
	// PSP: the GE is triangle/state bound at 333 MHz and the Memory Stick is slower than the 3DS SD card. Keep the
	// inherited detail tiers and adaptive view, but start them a little shorter and shrink clutter/people sooner.
#if defined(PSP)
	p.viewScaleMin = 0.25f;
	p.viewScaleMax = 0.55f;       // longest 55% of the fog view; Auto drops to the 40% middle view under load
	p.detailScale = 0.6f;
	p.actorViewLimit = 3000.0f;
	p.actorDetailScale = 0.45f;
	p.capSteps = false;           // the PSP loop waits vblank; no extra 30/20 frame cap is applied by main.c
	// Weather precipitation is bounded (same particle caps as the New 3DS reference); rainExtras and snowFlakes are
	// enabled for PSP after the generic slowCpu assignment below. Weather art loads lazily on first precipitation.
#endif
	p.cleanAtDoors = p.smallHeap;
	p.streamWaitsForBlock = p.smallHeap;
	// (the 3DS's figure: a cell takes 1 to 3 MB of linear memory and its read's transients besides)
	p.streamMinFree = 5u << 20;
	p.cellTextureBudget = 0;          // (the 3DS's heap holds a cell's whole set)
	p.cellTextureStreaming = false;
#if defined(PSP)
	// With the file-backed distant grid and streamed record stores, two full-package Seyda Neen cells load with
	// 0 missing/0 deferred textures at a 4 MB free-block threshold; keep that headroom before starting a neighbour
	// (the provisional 4 MiB P2-G reserve after both cells is still below target and measured on hardware).
	p.streamMinFree = 4u << 20;
	// Seyda Neen's town cell is 233 textures, 5,895 KB, beside 5.7 MB of game tables: it cannot hold them all with room
	// to play. The nearest 3.5 MB stay, the rest give way to the town ahead and come back behind the player
	p.cellTextureBudget = 6144u << 10;
	// (no texture release/re-read during play: evicting and reloading textures as the player moves made whole
	// surfaces drop to vertex colour and come back (texture popping), and re-reading while the GE has textures bound
	// corrupted palettes in PPSSPP. The cell load budget keeps the nearest set resident; a cell that runs out waits
	// for room or draws its far textures in vertex colours until the next load.)
	p.cellTextureStreaming = false;
#endif
	p.spriteBudget = p.slowCpu ? 200 : 400;
	p.spriteBudgetMin = p.slowCpu ? 100 : 200;
	p.spriteBudgetMax = p.slowCpu ? 400 : 600;
	// (an Old 3DS has the streaks alone: it has the least to spare in a busy town, in 3D most of all)
	p.rainExtras = !p.slowCpu;
	// (snow as ash's flakes on a New 3DS, half on an Old one: spec/performance-tradeoffs.md)
	p.snowFlakes = p.slowCpu ? 120 : 240;
#if defined(PSP)
	// PSP runs the same bounded precipitation feature set as the New 3DS reference (streaks, flakes, dust clouds,
	// far-rain ring, landing splashes and a flake sheet); art is loaded on first use to leave room for weather loops.
	p.rainExtras = true;
	p.snowFlakes = 240;
#endif
}
