#pragma once

// Host-test stub for the PSP lightweight mutex used by psp_texture.cpp's cache locks.
typedef struct SceLwMutexWorkarea
{
	int placeholder;
} SceLwMutexWorkarea;

#define PSP_LW_MUTEX_ATTR_THFIFO 0

inline int sceKernelCreateLwMutex(SceLwMutexWorkarea*, const char*, unsigned int, int, void*)
{
	return 0;
}

inline int sceKernelLockLwMutex(SceLwMutexWorkarea*, int, unsigned int*)
{
	return 0;
}

inline int sceKernelTryLockLwMutex(SceLwMutexWorkarea*, int)
{
	return 0;
}

inline int sceKernelUnlockLwMutex(SceLwMutexWorkarea*, int)
{
	return 0;
}
