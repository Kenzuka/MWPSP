#pragma once

extern unsigned int g_testCacheWritebacks;
extern unsigned int g_testCacheWritebackBytes;

inline void sceKernelDcacheWritebackRange(const void*, unsigned int bytes)
{
	++g_testCacheWritebacks;
	g_testCacheWritebackBytes = bytes;
}
