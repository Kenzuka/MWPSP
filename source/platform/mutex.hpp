#pragma once

#if defined(__PSP__)
#include <pspthreadman.h>

#include <cstdlib>

class PlatformMutex
{
public:
	explicit PlatformMutex(const char* name = "MWPSP mutex")
	{
		// The initial value is the lock count: zero creates an unlocked mutex.
		if (sceKernelCreateLwMutex(&workarea_, name, PSP_LW_MUTEX_ATTR_THFIFO, 0, nullptr) < 0)
			std::abort();
	}
	PlatformMutex(const PlatformMutex&) = delete;
	PlatformMutex& operator=(const PlatformMutex&) = delete;

	void lock()
	{
		if (sceKernelLockLwMutex(&workarea_, 1, nullptr) < 0)
			std::abort();
	}
	int try_lock()
	{
		return sceKernelTryLockLwMutex(&workarea_, 1);
	}
	void unlock()
	{
		if (sceKernelUnlockLwMutex(&workarea_, 1) < 0)
			std::abort();
	}

private:
	SceLwMutexWorkarea workarea_{};
};
#else
#include <3ds.h>

class PlatformMutex
{
public:
	explicit PlatformMutex(const char* = nullptr) {}
	PlatformMutex(const PlatformMutex&) = delete;
	PlatformMutex& operator=(const PlatformMutex&) = delete;

	void lock() { LightLock_Lock(&lock_); }
	void unlock() { LightLock_Unlock(&lock_); }

private:
	LightLock lock_ = 1;
};
#endif
