#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// Finish the current segment and wait for the GE before reusing its storage.
void pspFlushDrawList(void);
void pspReserveDrawList(size_t bytes);

#ifdef __cplusplus
}
#endif
