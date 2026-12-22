#include <pspctrl.h>
#include <pspdebug.h>
#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <pspkernel.h>
#include <pspmodulemgr.h>
#include <pspiofilemgr.h>
#include <psppower.h>
#include <pspmoduleinfo.h>
#include <psptypes.h>
#include <psputils.h>
#include <pspthreadman.h>
#include <pspgum.h>

#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdio.h>
#include <malloc.h>

#include "gu_list.h"
#include "input.h"
#include "log.h"
#include "../platform/psp_memory.h"

#if defined(MWPSP_AUTOINPUT)
#include "autoinput.h"
#endif

extern void platformThreadInit(void);
extern int pspRenderCellSmoke(float angle);
extern int pspCellRuntimeInit(const char *data_root, const char *cell_file);
extern int pspCellRuntimeUpdate(const PspInputSnapshot *pad, float dt);
extern int pspCellRuntimeDraw(void);
extern int pspCellRuntimeLoadingPending(void);
extern int pspCellRuntimeDrawLoadingSplash(void);
extern void pspCellRuntimeBeginLoad(void);
extern int pspCellRuntimeWantsQuit(void);
extern void pspCellRuntimeLogProfile(unsigned int frames);
extern void pspCellRuntimeShutdown(void);
extern void pspCellRuntimeRetire(void);
extern void pspCellRuntimeAdaptView(float workMs, float frameMs);

#ifndef MWPSP_DATA_ROOT
#define MWPSP_DATA_ROOT "ms0:/PSP/GAME/MWPSP/data"
#endif
#ifndef MWPSP_START_CELL
#define MWPSP_START_CELL "imperial_prison_ship"
#endif

PSP_MODULE_INFO("MWPSP", 0, 0, 1);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

#define PSP_SCREEN_WIDTH 480
#define PSP_SCREEN_HEIGHT 272
#define PSP_BUFFER_STRIDE 512
static unsigned int __attribute__((aligned(16))) gu_list[16384];
static volatile int exit_requested;
static void *gu_framebuffer;
static void *gu_displaybuffer;
static void *gu_depthbuffer;
// The buffer the GE draws the next frame into (sceGuSwapBuffers returns the new draw buffer after each swap). The
// minimap cache render switches the draw target and needs to restore this one.
static void *active_draw_buffer;

#if defined(MWPSP_CAPTURE_FRAME)
// A capture build draws a scripted route first: capture the framebuffer after a fixed time, not a frame count, because
// the emulator's frame rate and the view model's load both vary. 12 s is past the office load, the hands and the menus.
#ifndef MWPSP_CAPTURE_MS
#define MWPSP_CAPTURE_MS 8000
#endif
#endif

unsigned long long g_pspDrawListFlushes;

void pspFlushDrawList(void)
{
	++g_pspDrawListFlushes;
	sceGuFinish();
	sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
	sceGuStart(GU_DIRECT, gu_list);
}

void *pspCurrentDrawBuffer(void)
{
	return active_draw_buffer;
}

void pspReserveDrawList(size_t bytes)
{
	// Reserve room for the draw, subsequent state-only commands and list termination.
	if ((size_t)sceGuCheckList() + bytes + 1024 > sizeof(gu_list))
		pspFlushDrawList();
}
#if defined(MWPSP_CAPTURE_FRAME)
static void capture_frame_once(void)
{
	void *framebuffer_address = NULL;
	int stride = 0;
	int pixel_format = -1;
	if (sceDisplayGetFrameBuf(&framebuffer_address, &stride, &pixel_format, PSP_DISPLAY_SETBUF_IMMEDIATE) < 0
		|| !framebuffer_address || stride < PSP_SCREEN_WIDTH || pixel_format != PSP_DISPLAY_PIXEL_FORMAT_8888)
	{
		pspLogf("frame capture skipped: unsupported display buffer stride %d format %d", stride, pixel_format);
		return;
	}
	pspLogf("frame capture buffers: display=%p stride=%d format=%d active-draw=%p",
		framebuffer_address, stride, pixel_format, active_draw_buffer);
	const char *capture_path = "host0:/mwpsp-frame.ppm";
	FILE *out = fopen(capture_path, "wb");
	if (!out)
	{
		pspLogf("frame capture failed to open %s", capture_path);
		return;
	}
	FILE *alternate = fopen("host0:/mwpsp-frame-alt.ppm", "wb");
	if (alternate)
		fprintf(alternate, "P6\n%d %d\n255\n", PSP_SCREEN_WIDTH, PSP_SCREEN_HEIGHT);
	fprintf(out, "P6\n%d %d\n255\n", PSP_SCREEN_WIDTH, PSP_SCREEN_HEIGHT);
	unsigned char row[PSP_SCREEN_WIDTH * 3];
	const volatile uint32_t *pixels = (const volatile uint32_t *)framebuffer_address;
	const uintptr_t framebuffer0 = 0x04000000U + (uintptr_t)gu_framebuffer;
	const uintptr_t framebuffer1 = 0x04000000U + (uintptr_t)gu_displaybuffer;
	const uintptr_t alternate_address = (uintptr_t)framebuffer_address == framebuffer0
		? framebuffer1 : framebuffer0;
	sceKernelDcacheInvalidateRange((void *)framebuffer_address,
		(unsigned int)(stride * PSP_SCREEN_HEIGHT * sizeof(uint32_t)));
	sceKernelDcacheInvalidateRange((void *)alternate_address,
		(unsigned int)(PSP_BUFFER_STRIDE * PSP_SCREEN_HEIGHT * sizeof(uint32_t)));
	const volatile uint32_t *other = (const volatile uint32_t *)alternate_address;
	for (int y = 0; y < PSP_SCREEN_HEIGHT; ++y)
	{
		for (int x = 0; x < PSP_SCREEN_WIDTH; ++x)
		{
			const uint32_t pixel = pixels[y * stride + x];
			row[x * 3] = (unsigned char)pixel;
			row[x * 3 + 1] = (unsigned char)(pixel >> 8);
			row[x * 3 + 2] = (unsigned char)(pixel >> 16);
		}
		if (fwrite(row, 1, sizeof(row), out) != sizeof(row))
		{
			fclose(out);
			pspLogf("frame capture failed while writing scanline %d", y);
			return;
		}
		if (alternate)
		{
			for (int x = 0; x < PSP_SCREEN_WIDTH; ++x)
			{
				const uint32_t pixel = other[y * stride + x];
				row[x * 3] = (unsigned char)pixel;
				row[x * 3 + 1] = (unsigned char)(pixel >> 8);
				row[x * 3 + 2] = (unsigned char)(pixel >> 16);
			}
			fwrite(row, 1, sizeof(row), alternate);
		}
	}
	const int alt_close = alternate ? fclose(alternate) : 0;
	if (fclose(out) != 0 || alt_close != 0)
		pspLogf("frame capture failed to close %s", capture_path);
	else
	pspLogf("frame capture saved %s (%d x %d)", capture_path, PSP_SCREEN_WIDTH, PSP_SCREEN_HEIGHT);
}
#endif

static unsigned int probe_user_partition_block(void)
{
	static const unsigned int sizes[] = {
		32u << 20, 16u << 20, 8u << 20, 4u << 20, 1u << 20, 512u << 10, 256u << 10, 64u << 10};
	for (unsigned int i = 0; i < sizeof(sizes) / sizeof(sizes[0]); ++i)
	{
		SceUID block = sceKernelAllocPartitionMemory(PSP_MEMORY_PARTITION_USER, "MWPSP heap probe", PSP_SMEM_Low, sizes[i], NULL);
		if (block >= 0)
		{
			sceKernelFreePartitionMemory(block);
			pspLogf("user-partition allocation %lu KiB succeeded", (unsigned long)(sizes[i] / 1024));
			return sizes[i];
		}
		pspLogf("user-partition allocation %lu KiB failed: 0x%08lx",
			(unsigned long)(sizes[i] / 1024), (unsigned long)block);
	}
	return 0;
}

// The Memory Stick allows only ~9 simultaneous open files (SCE_KERNEL_ERROR_MFILE) once a log is open; PPSSPP
// allows ~60. Record the actual limit on this firmware/card before the game opens its persistent reads.
static void probe_open_files(void)
{
	static const char *path = MWPSP_DATA_ROOT "/manifest.json";
	SceUID fds[32];
	int opened = 0;
	int lastError = 0;
	while (opened < (int)(sizeof(fds) / sizeof(fds[0])))
	{
		SceUID fd = sceIoOpen(path, PSP_O_RDONLY, 0);
		if (fd < 0)
		{
			lastError = fd;
			break;
		}
		fds[opened++] = fd;
	}
	for (int i = 0; i < opened; ++i)
		sceIoClose(fds[i]);
	pspLogf("open-file probe %s: opened %d more, next error 0x%08x", path, opened, (unsigned)lastError);
}

static int exit_callback(int arg1, int arg2, void *common)
{
	(void)arg1;
	(void)arg2;
	(void)common;
	exit_requested = 1;
	return 0;
}

static int callback_thread(SceSize args, void *argp)
{
	(void)args;
	(void)argp;
	int callback = sceKernelCreateCallback("MWPSP exit", exit_callback, NULL);
	if (callback >= 0)
		sceKernelRegisterExitCallback(callback);
	sceKernelSleepThreadCB();
	return 0;
}

static void setup_callbacks(void)
{
	int thread = sceKernelCreateThread("MWPSP callbacks", callback_thread, 0x11, 0x1000, 0, NULL);
	if (thread >= 0)
		sceKernelStartThread(thread, 0, NULL);
}

static int initialize_graphics(void)
{
	gu_framebuffer = (void *)(uintptr_t)0x00000000U;
	gu_displaybuffer = (void *)(uintptr_t)0x00088000U;
	gu_depthbuffer = (void *)(uintptr_t)0x00110000U;
	if (sceGuInit() < 0)
		return 0;

	sceGuStart(GU_DIRECT, gu_list);
	sceGuDrawBuffer(GU_PSM_8888, gu_framebuffer, PSP_BUFFER_STRIDE);
	active_draw_buffer = gu_framebuffer;
	sceGuDispBuffer(PSP_SCREEN_WIDTH, PSP_SCREEN_HEIGHT, gu_displaybuffer, PSP_BUFFER_STRIDE);
	sceGuDepthBuffer(gu_depthbuffer, PSP_BUFFER_STRIDE);
	sceGuOffset(2048 - (PSP_SCREEN_WIDTH / 2), 2048 - (PSP_SCREEN_HEIGHT / 2));
	sceGuViewport(2048, 2048, PSP_SCREEN_WIDTH, PSP_SCREEN_HEIGHT);
	sceGuScissor(0, 0, PSP_SCREEN_WIDTH, PSP_SCREEN_HEIGHT);
	sceGuEnable(GU_SCISSOR_TEST);
	sceGuAmbientColor(0xFFFFFFFF);
	sceGuClearColor(0xFF000000);
	sceGuClearDepth(0);
	sceGuDepthMask(GU_FALSE);
	sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
	sceGuFinish();
	sceGuSync(0, 0);
	sceDisplayWaitVblankStart();
	sceGuDisplay(GU_TRUE);
	return 1;
}

int main(void)
{
	PspInputSnapshot input = { 0 };
	uint32_t last_report = sceKernelGetSystemTimeLow();
	uint32_t previous_frame = last_report;
	uint32_t frames = 0;
	uint32_t frame_total_us = 0, update_total_us = 0, draw_total_us = 0;
	uint32_t sync_total_us = 0, vblank_total_us = 0;
	uint32_t frame_max_us = 0, update_max_us = 0, draw_max_us = 0;
	uint32_t sync_max_us = 0, vblank_max_us = 0;
	int log_warning_shown = 0;
#if defined(MWPSP_CAPTURE_FRAME)
	int frame_captured = 0;
	uint32_t capture_start = 0;
#endif

	platformThreadInit();
	setup_callbacks();
	const int log_ready = pspLogInit();
	pspLogf("MWPSP bootstrap start; build %s %s", __DATE__, __TIME__);
	if (log_ready)
		probe_open_files();
	{
		SceKernelThreadInfo ti;
		memset(&ti, 0, sizeof(ti));
		ti.size = sizeof(ti);
		const int32_t ts = sceKernelReferThreadStatus(0, &ti) >= 0 ? ti.stackSize : 0;
		pspLogf("main thread stack total %d KB free %d KB", (int)(ts / 1024), sceKernelGetThreadStackFreeSize(0) / 1024);
	}
	const int firmware = sceKernelDevkitVersion();
	int cpu_clock = scePowerGetCpuClockFrequencyInt();
	int bus_clock = scePowerGetBusClockFrequencyInt();
	pspLogf("firmware 0x%08lx, CPU %d MHz, bus %d MHz",
		(unsigned long)firmware, cpu_clock, bus_clock);
	// The firmware starts user applications at 222/111 MHz. PPSSPP runs at host speed and never showed this; on a
	// real PSP the audio mixer and the renderer share 222 MHz and the frame rate collapses. Ask for 333/333/166 and
	// log what we actually got (CFW allows it; the setting is recorded in the boot log).
	{
		const int clock_result = scePowerSetClockFrequency(333, 333, 166);
		cpu_clock = scePowerGetCpuClockFrequencyInt();
		bus_clock = scePowerGetBusClockFrequencyInt();
		pspLogf("clock request 333/333/166 returned %d; running CPU %d MHz, bus %d MHz",
			clock_result, cpu_clock, bus_clock);
	}
	pspLogf("kernel free memory total %lu KiB, largest %lu KiB",
		(unsigned long)(sceKernelTotalFreeMemSize() / 1024),
		(unsigned long)(sceKernelMaxFreeMemSize() / 1024));
	pspLogf("largest allocatable user-partition block %lu KiB",
		(unsigned long)(probe_user_partition_block() / 1024));
	if (!pspInputInit(0.18f))
	{
		pspLogf("input initialization failed");
#if !defined(MWPSP_CAPTURE_FRAME)
		pspDebugScreenInit();
		pspDebugScreenPrintf("invalid input dead zone\n");
#endif
		sceKernelDelayThread(2000000);
		pspLogClose();
		sceKernelExitGame();
		return 1;
	}
#if !defined(MWPSP_CAPTURE_FRAME)
	pspDebugScreenInit();
	pspDebugScreenPrintf("MWPSP native bootstrap\n");
	pspDebugScreenPrintf("PSP GU cell-batch renderer / controller / heap probe\n");
	pspDebugScreenPrintf("firmware 0x%08lx, CPU %d MHz, bus %d MHz\n",
		(unsigned long)firmware, cpu_clock, bus_clock);
	if (!log_ready)
		pspDebugScreenPrintf("persistent log unavailable: %s\n", "ms0:/PSP/GAME/MWPSP/logs/boot.log");
#endif
	const unsigned int free_user = (unsigned int)pspHeapFreeBytes();
	const struct mallinfo heap = mallinfo();
	const unsigned int largest_block = (unsigned int)pspHeapLargestAllocatableBlock();
	pspLogf("free user memory %lu KiB, largest malloc block %lu KiB",
		(unsigned long)(free_user / 1024), (unsigned long)(largest_block / 1024));
	if (largest_block < (28u << 20))
		pspLogf("memory: 64 MB mode not granted (largest malloc block %lu KiB): enable the custom firmware's "
			"extra-memory / 64 MB setting; running in the 24 MB fallback", (unsigned long)(largest_block / 1024));
	pspLogf("newlib heap: arena %lu KiB, used %lu KiB, free %lu KiB",
		(unsigned long)(heap.arena / 1024), (unsigned long)(heap.uordblks / 1024),
		(unsigned long)(heap.fordblks / 1024));

	if (!initialize_graphics())
	{
#if !defined(MWPSP_CAPTURE_FRAME)
		pspDebugScreenInit();
		pspDebugScreenPrintf("GU initialization failed\n");
#endif
		pspLogf("GE initialization failed");
		sceKernelDelayThread(2000000);
		pspLogClose();
		sceKernelExitGame();
		return 1;
	}
	const int runtime_status = pspCellRuntimeInit(MWPSP_DATA_ROOT, MWPSP_START_CELL);
	const int cell_ready = runtime_status > 0;
	const int menu_ready = runtime_status == 2;
	if (cell_ready)
	{
		if (menu_ready)
			pspLogf("PSP original main menu ready for %s; no cell loaded yet", MWPSP_DATA_ROOT);
		else
			pspLogf("loaded converted cell %s/%s", MWPSP_DATA_ROOT, MWPSP_START_CELL);
		const struct mallinfo runtime_heap = mallinfo();
		const unsigned int runtime_largest = (unsigned int)pspHeapLargestAllocatableBlock();
		pspLogf("post-start newlib heap: arena %lu KiB, used %lu KiB, free %lu KiB, largest block %lu KiB",
			(unsigned long)(runtime_heap.arena / 1024), (unsigned long)(runtime_heap.uordblks / 1024),
			(unsigned long)(runtime_heap.fordblks / 1024), (unsigned long)(runtime_largest / 1024));
	}
	else if (runtime_status == 0)
		pspLogf("PSP asset manifest absent at %s/manifest.json; drawing synthetic renderer fixture", MWPSP_DATA_ROOT);
	else
		pspLogf("PSP runtime initialization failed for package %s; refusing smoke fallback", MWPSP_DATA_ROOT);
#if !defined(MWPSP_CAPTURE_FRAME)
	pspDebugScreenSetXY(0, 6);
	if (menu_ready)
		pspDebugScreenPrintf("main menu: %s\n", MWPSP_START_CELL);
	else if (cell_ready)
		pspDebugScreenPrintf("converted cell: %s\n", MWPSP_START_CELL);
	else if (runtime_status == 0)
		pspDebugScreenPrintf("asset manifest absent; using renderer smoke fixture\n");
	else
	{
		pspDebugScreenPrintf("PSP runtime startup failed; check boot.log\n");
	}
#endif
	if (runtime_status < 0)
	{
		sceKernelDelayThread(2000000);
	}
#if defined(MWPSP_AUTOINPUT)
	pspAutoInputLoad("host0:/mwpsp-input.txt");
#endif

	while (!exit_requested && runtime_status >= 0)
	{
		uint32_t now = sceKernelGetSystemTimeLow();
#if defined(MWPSP_CAPTURE_FRAME)
		if (!capture_start)
			capture_start = now;
#endif
		const uint32_t frame_start = now;
		const uint32_t frame_delta = (uint32_t)(now - previous_frame);
		previous_frame = now;
		pspInputSample(&input);
#if defined(MWPSP_AUTOINPUT)
		pspAutoInputApply(&input, now);
		if (pspAutoInputFinished())
			break;
#endif
		if ((input.pressed & PSP_CTRL_START) && !cell_ready)
			break;
		float frame_seconds = (float)frame_delta / 1000000.0f;
		if (frame_seconds > 0.1f)
			frame_seconds = 0.1f;
		uint32_t update_us_this = 0;
		if (cell_ready)
		{
			const uint32_t update_start = sceKernelGetSystemTimeLow();
			if (!pspCellRuntimeUpdate(&input, frame_seconds))
			{
				pspLogf("PSP Session update failed; exiting runtime loop");
				break;
			}
			const uint32_t update_us = (uint32_t)(sceKernelGetSystemTimeLow() - update_start);
			update_us_this = update_us;
			update_total_us += update_us;
			if (update_us > update_max_us) update_max_us = update_us;
			if (pspCellRuntimeWantsQuit())
				break;
		}

		// A New/Load request is drawn as the original loading splash first; the synchronous load runs after the
		// splash frame has been presented, so the picture stays up while the world is read.
		const int load_pending = cell_ready && pspCellRuntimeLoadingPending();
		const uint32_t draw_start = sceKernelGetSystemTimeLow();
		// The GE reads geometry, indices and textures from main memory through its own path, not the CPU D-cache.
		// Cell and actor index buffers are written by the CPU (zlib inflate/fread) and the sprite buffers every frame;
		// the per-draw vertex flush stays, and this one writeback per frame covers every CPU-written GE input.
		// PPSSPP has no D-cache and never showed the difference.
		sceKernelDcacheWritebackAll();
		sceGuStart(GU_DIRECT, gu_list);
		sceGuClearColor(0xFF000000);
		sceGuClearDepth(0);
		// The depth clear must have Z writes enabled (GU_FALSE; GU_TRUE masks writes off). Set it explicitly rather
		// than inheriting the state a previous pass left.
		sceGuDepthMask(GU_FALSE);
		sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);

		const int draws = load_pending
			? pspCellRuntimeDrawLoadingSplash()
			: cell_ready
				? pspCellRuntimeDraw()
				: pspRenderCellSmoke((float)(now / 120000U) * (GU_PI / 180.0f));
		if (draws < 0)
		{
			sceGuFinish();
			sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
			pspLogf("PSP cell renderer failed; stopping runtime");
#if !defined(MWPSP_CAPTURE_FRAME)
			pspDebugScreenSetXY(0, 7);
			pspDebugScreenPrintf("PSP cell renderer failed\n");
#endif
			break;
		}
		const uint32_t draw_us = (uint32_t)(sceKernelGetSystemTimeLow() - draw_start);
		draw_total_us += draw_us;
		if (draw_us > draw_max_us) draw_max_us = draw_us;
		const uint32_t sync_start = sceKernelGetSystemTimeLow();
		sceGuFinish();
		sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
		const uint32_t sync_us = (uint32_t)(sceKernelGetSystemTimeLow() - sync_start);
		sync_total_us += sync_us;
		if (sync_us > sync_max_us) sync_max_us = sync_us;
		// GE finished this frame's list: pending linear frees (piece/texture changes) are now safe to return.
		pspCellRuntimeRetire();
		const uint32_t vblank_start = sceKernelGetSystemTimeLow();
#if !defined(MWPSP_NO_VBLANK_WAIT)
		sceDisplayWaitVblankStart();
#endif
		void *next_draw_buffer = sceGuSwapBuffers();
		active_draw_buffer = next_draw_buffer;
		const uint32_t vblank_us = (uint32_t)(sceKernelGetSystemTimeLow() - vblank_start);
		vblank_total_us += vblank_us;
		if (load_pending)
			pspCellRuntimeBeginLoad();
		if (vblank_us > vblank_max_us) vblank_max_us = vblank_us;
#if defined(MWPSP_CAPTURE_FRAME)
		if (!frame_captured && now - capture_start >= MWPSP_CAPTURE_MS * 1000U)
		{
			sceDisplayWaitVblankStart();
			capture_frame_once();
			frame_captured = 1;
		}
#endif
		frames++;

		now = sceKernelGetSystemTimeLow();
		const uint32_t frame_us = (uint32_t)(now - frame_start);
		frame_total_us += frame_us;
		if (frame_us > frame_max_us) frame_max_us = frame_us;
		if (cell_ready)
			pspCellRuntimeAdaptView((update_us_this + draw_us + sync_us) / 1000.0f, frame_us / 1000.0f);
		if ((uint32_t)(now - last_report) >= 1000000U)
		{
#if !defined(MWPSP_CAPTURE_FRAME)
			pspDebugScreenSetXY(0, 4);
			pspDebugScreenPrintf("held:%08lx down:%08lx up:%08lx\n",
				(unsigned long)input.held, (unsigned long)input.pressed, (unsigned long)input.released);
			pspDebugScreenPrintf("nub: %+.2f,%+.2f   frames/s: %lu\n", input.stick_x, input.stick_y,
				(unsigned long)frames);
				pspDebugScreenPrintf("persistent log stopped: size limit or storage write/sync failure\n");
#endif
			pspLogf("frames/s %lu; buttons held=%08lx down=%08lx up=%08lx; nub=%+.2f,%+.2f",
				(unsigned long)frames, (unsigned long)input.held, (unsigned long)input.pressed,
				(unsigned long)input.released, input.stick_x, input.stick_y);
#if defined(MWPSP_AUTOINPUT)
			pspLogf("autoinput: step %d", pspAutoInputStep());
#endif
			if (frames > 0)
				pspLogf("frame ms avg/max: total %.2f/%.2f update %.2f/%.2f draw %.2f/%.2f GE %.2f/%.2f vblank %.2f/%.2f",
					frame_total_us / (float)frames / 1000.0f, frame_max_us / 1000.0f,
					update_total_us / (float)frames / 1000.0f, update_max_us / 1000.0f,
					draw_total_us / (float)frames / 1000.0f, draw_max_us / 1000.0f,
					sync_total_us / (float)frames / 1000.0f, sync_max_us / 1000.0f,
					vblank_total_us / (float)frames / 1000.0f, vblank_max_us / 1000.0f);
			if (cell_ready)
				pspCellRuntimeLogProfile(frames);
			pspLogf("stack: main thread free %d KB", sceKernelGetThreadStackFreeSize(0) / 1024);
			pspLogFlush();
			if (log_ready && !log_warning_shown && !pspLogHealthy())
			{
#if !defined(MWPSP_CAPTURE_FRAME)
				pspDebugScreenPrintf("persistent log stopped: size limit or storage write/sync failure\n");
#endif
				log_warning_shown = 1;
			}
			frames = 0;
			frame_total_us = update_total_us = draw_total_us = 0;
			sync_total_us = vblank_total_us = 0;
			frame_max_us = update_max_us = draw_max_us = 0;
			sync_max_us = vblank_max_us = 0;
			last_report = now;
		}
	}

	pspCellRuntimeShutdown();
	sceGuDisplay(GU_FALSE);
	sceGuTerm();
	pspLogf("bootstrap clean exit");
	pspLogClose();
	sceKernelExitGame();
	return 0;
}
