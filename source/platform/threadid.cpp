#include "platform/threadid.hpp"

#if defined(__PSP__)
#include <pspthreadman.h>

static SceUID s_mainThread = -1;

extern "C" void platformThreadInit()
{
	s_mainThread = sceKernelGetThreadId();
}

bool platformIsMainThread()
{
	return s_mainThread >= 0 && sceKernelGetThreadId() == s_mainThread;
}
#else
#include <3ds.h>

extern "C" void platformThreadInit() {}

bool platformIsMainThread()
{
	return threadGetCurrent() == nullptr;
}
#endif
