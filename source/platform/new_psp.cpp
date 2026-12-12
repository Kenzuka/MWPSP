// The PSP's `new`: a cell's read takes its blocks from the cells' arena while a CellScope is open, as the 3DS does
// (platform/cellarena.hpp), and a `new` that cannot be satisfied returns nullptr after saying so once - never waits.
// The inherited allocator (components/debug/debuglog.cpp) loops until the 3DS frees memory back; with no second core
// giving memory back on demand, that loop is a hang, and a hang is worse than a load that fails where it can be seen.
#include <cstddef>
#include <cstdlib>
#include <malloc.h>
#include <new>

#include "platform/cellarena.hpp"
#include "platform/memstat.hpp"

extern "C"
{
#include "psp/log.h"
}

namespace
{
bool s_namedOutOfMemory;

void noteOutOfMemory(size_t bytes)
{
	if (s_namedOutOfMemory)
		return;
	s_namedOutOfMemory = true;
	pspLogf("memory: no block of %u KB (largest free %u KB, %u KB in use): `new` returns null",
		static_cast<unsigned>(bytes / 1024), static_cast<unsigned>(heapLargestBlock() / 1024),
		static_cast<unsigned>(mallinfo().uordblks / 1024));
}

void* allocate(size_t bytes)
{
	if (!bytes)
		bytes = 1;
	// (a cell's read: the cells' arena while it has room; it all goes when the cell goes)
	if (void* p = cellScopeAlloc(bytes))
		return p;
	if (void* p = std::malloc(bytes))
		return p;
	// (the heap full: the arenas' spare room before the reserve)
	if (void* p = arenaOverflowAlloc(bytes))
		return p;
	// (the reserve is set aside for exactly this, and spent once)
	if (memoryReserveSpend())
		if (void* p = std::malloc(bytes))
			return p;
	noteOutOfMemory(bytes);
	return nullptr;
}
}

void* operator new(size_t bytes)
{
	return allocate(bytes);
}

void* operator new[](size_t bytes)
{
	return allocate(bytes);
}

void* operator new(size_t bytes, const std::nothrow_t&) noexcept
{
	return allocate(bytes);
}

void* operator new[](size_t bytes, const std::nothrow_t&) noexcept
{
	return allocate(bytes);
}

// A block goes back to whichever arena holds it, else to the heap
void operator delete(void* p) noexcept
{
	if (p && !arenaRelease(p))
		std::free(p);
}

void operator delete[](void* p) noexcept
{
	operator delete(p);
}

void operator delete(void* p, size_t) noexcept
{
	operator delete(p);
}

void operator delete[](void* p, size_t) noexcept
{
	operator delete(p);
}

void operator delete(void* p, const std::nothrow_t&) noexcept
{
	operator delete(p);
}

void operator delete[](void* p, const std::nothrow_t&) noexcept
{
	operator delete(p);
}
