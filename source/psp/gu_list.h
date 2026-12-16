#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// Finish the current segment and wait for the GE before reusing its storage.
void pspFlushDrawList(void);
void pspReserveDrawList(size_t bytes);
// The draw target the GE draws the next frame into (restored after an off-screen render).
void *pspCurrentDrawBuffer(void);

#ifdef __cplusplus
}
#endif
