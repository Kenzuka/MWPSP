#include "platform/linear.hpp"

#include <pspgu.h>
#include <pspsdk.h>

#include <malloc.h>
#include <cstdlib>

#include "platform/mutex.hpp"
#include "platform/memstat.hpp"

namespace
{
constexpr unsigned int kPendingLimit = 4096;
PlatformMutex s_pendingLock("MWPSP deferred GPU frees");
PlatformMutex s_linearAllocLock("MWPSP linear heap");
void* s_pending[kPendingLimit] = {};
unsigned int s_pendingCount = 0;

void drainPending()
{
	void* pending[kPendingLimit];
	s_pendingLock.lock();
	const unsigned int count = s_pendingCount;
	for (unsigned int i = 0; i < count; ++i)
		pending[i] = s_pending[i];
	s_pendingCount = 0;
	s_pendingLock.unlock();
	s_linearAllocLock.lock();
	for (unsigned int i = 0; i < count; ++i)
		std::free(pending[i]);
	s_linearAllocLock.unlock();
}
}

void* lockedLinearAlloc(size_t size)
{
	if (size == 0)
		return nullptr;
	s_linearAllocLock.lock();
	void* p = memalign(64, size);
	s_linearAllocLock.unlock();
	if (!p)
		memoryReserveSpend();
	return p;
}

void lockedLinearFree(void* p)
{
	if (!p)
		return;
	s_pendingLock.lock();
	if (s_pendingCount < kPendingLimit)
		s_pending[s_pendingCount++] = p;
	else
	{
		s_pendingLock.unlock();
		sceGuSync(0, 0);
		std::free(p);
		return;
	}
	s_pendingLock.unlock();
}

bool linearReclaim()
{
	sceGuSync(0, 0);
	s_pendingLock.lock();
	const bool hadPending = s_pendingCount != 0;
	s_pendingLock.unlock();
	drainPending();
	return hadPending;
}

void linearRetire()
{
	sceGuSync(0, 0);
	drainPending();
}

size_t linearSpaceFree()
{
	return heapLargestBlock();
}

void deferredTexDelete(PlatformTexture* texture)
{
	if (!texture)
		return;
	if (texture->ownsData)
		lockedLinearFree(texture->data);
	*texture = {};
}
