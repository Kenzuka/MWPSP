#pragma once

#include <cstddef>

#if defined(PSP)
#include <psputils.h>
inline void platformWritebackDataCache(const void* address, std::size_t bytes)
{
	if (bytes)
		sceKernelDcacheWritebackRange(address, static_cast<unsigned int>(bytes));
}
#else
#include <3ds.h>
inline void platformWritebackDataCache(const void* address, std::size_t bytes)
{
	if (bytes)
		GSPGPU_FlushDataCache(const_cast<void*>(address), static_cast<u32>(bytes));
}
#endif
