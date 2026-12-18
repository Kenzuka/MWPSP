#ifndef MWPSP_LOG_H
#define MWPSP_LOG_H

#include <stdarg.h>

#ifdef __cplusplus
extern "C" {
#endif

int pspLogInit(void);
int pspLogHealthy(void);
// Push what has been written to the card (the main loop calls this once a second, not each line).
int pspLogFlush(void);
void pspLogClose(void);
void pspLogEnableCrash(void);
void pspLogVf(const char *format, va_list args);
void pspLogf(const char *format, ...);

#ifdef __cplusplus
}
#endif

#endif
