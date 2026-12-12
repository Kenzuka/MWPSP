#pragma once

// The cell allocator needs only a stable identity for the calling thread.
#if defined(__PSP__)
#include <pspthreadman.h>

using CellArenaThread = SceUID;

inline CellArenaThread cellArenaCurrentThread()
{
	return sceKernelGetThreadId();
}

#else
#include <3ds.h>

using CellArenaThread = Thread;

inline CellArenaThread cellArenaCurrentThread()
{
	return threadGetCurrent();
}

#endif
