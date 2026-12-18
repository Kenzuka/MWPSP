#include "log.h"

#include <pspiofilemgr.h>
#include <pspthreadman.h>

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define PSP_LOG_PATH "ms0:/PSP/GAME/MWPSP/logs/boot.log"
#define PSP_LOG_PREVIOUS_PATH "ms0:/PSP/GAME/MWPSP/logs/boot.previous.log"
#define PSP_LOG_DIR "ms0:/PSP/GAME/MWPSP/logs"
// (a verification build may raise this: the per-second profile report fills 64 KiB in about a minute, which cut off
// the end of a long scripted route. The bytes are Memory Stick only, not heap: the EBOOT's memory is unchanged.
// Release default is 256 KiB so a hardware crash log still has the events before the fault.)
#ifndef PSP_LOG_LIMIT_KB
#define PSP_LOG_LIMIT_KB 256
#endif
#define PSP_LOG_LIMIT (PSP_LOG_LIMIT_KB * 1024)
#define PSP_LOG_LINE 256

static SceUID s_log_fd = -1;
static unsigned int s_log_bytes;
static int s_log_disabled;
static int s_log_crash;

int pspLogHealthy(void)
{
	return s_log_fd >= 0 && !s_log_disabled;
}

int pspLogInit(void)
{
	SceIoStat st;
	memset(&st, 0, sizeof(st));
	if (sceIoGetstat(PSP_LOG_DIR, &st) < 0 && sceIoMkdir(PSP_LOG_DIR, 0777) < 0)
		return 0;

	if (sceIoGetstat(PSP_LOG_PATH, &st) >= 0)
	{
		SceIoStat previous;
		if (sceIoGetstat(PSP_LOG_PREVIOUS_PATH, &previous) >= 0
			&& sceIoRemove(PSP_LOG_PREVIOUS_PATH) < 0)
			return 0;
		if (sceIoRename(PSP_LOG_PATH, PSP_LOG_PREVIOUS_PATH) < 0)
			return 0;
	}

	s_log_fd = sceIoOpen(PSP_LOG_PATH, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0666);
	if (s_log_fd < 0)
		return 0;

	s_log_bytes = 0;
	s_log_disabled = 0;
	return 1;
}

// Crash path: allow a bounded set of lines past the normal cap (the file is closed right after).
void pspLogEnableCrash(void)
{
	if (s_log_fd >= 0)
	{
		s_log_crash = 1;
		s_log_disabled = 0;
	}
}

void pspLogClose(void)
{
	if (s_log_fd >= 0)
	{
		sceIoClose(s_log_fd);
		s_log_fd = -1;
	}
}

void pspLogVf(const char *format, va_list args)
{
	char line[PSP_LOG_LINE];
	const unsigned int tick = sceKernelGetSystemTimeLow();
	int prefix = snprintf(line, sizeof(line), "%08u ", tick);
	if (prefix < 0 || prefix >= (int)sizeof(line))
		return;

	int body = vsnprintf(line + prefix, sizeof(line) - (size_t)prefix, format, args);
	if (body < 0)
		return;

	size_t length = (size_t)prefix + (size_t)body;
	if (length >= sizeof(line) - 1)
		length = sizeof(line) - 2;
	line[length++] = '\n';

	if (s_log_fd < 0 || s_log_disabled)
		return;
	if (!s_log_crash && length > PSP_LOG_LIMIT - s_log_bytes)
	{
		// Leave a visible truncation marker when there is room for it (the next line is rejected, not overwritten).
		static const char kTruncated[] = "log: limit reached; further lines are dropped\n";
		const size_t marker = sizeof(kTruncated) - 1;
		if (s_log_fd >= 0 && !s_log_disabled && PSP_LOG_LIMIT - s_log_bytes >= marker)
		{
			sceIoWrite(s_log_fd, kTruncated, marker);
			s_log_bytes += marker;
		}
		s_log_disabled = 1;
		return;
	}

	size_t written = 0;
	while (written < length)
	{
		int n = sceIoWrite(s_log_fd, line + written, length - written);
		if (n <= 0)
		{
			s_log_disabled = 1;
			return;
		}
		written += (size_t)n;
	}
	s_log_bytes += (unsigned int)length;
}

// (the log is synced by the main loop once a second: syncing every line cost a Memory Stick write per diagnostic and
// disabled the log for the rest of the run the first time a sync failed, which hid what the game did after that)
int pspLogFlush(void)
{
	if (s_log_fd < 0 || s_log_disabled)
		return 0;
	if (sceIoSync("ms0:", 0) < 0)
	{
		s_log_disabled = 1;
		return 0;
	}
	return 1;
}

void pspLogf(const char *format, ...)
{
	va_list args;
	va_start(args, format);
	pspLogVf(format, args);
	va_end(args);
}
