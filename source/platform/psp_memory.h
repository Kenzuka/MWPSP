#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// Bytes currently free in the PSP process's C heap, as reported by newlib mallinfo.
size_t pspHeapFreeBytes(void);

// Approximate largest successful malloc request, measured by allocate/free probes.
// The probe can grow the C heap and perturb allocator state.
size_t pspHeapLargestAllocatableBlock(void);

#ifdef __cplusplus
}
#endif
