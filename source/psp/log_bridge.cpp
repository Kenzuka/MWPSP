#include "components/debug/log.hpp"

#include <cstdio>
#include <set>
#include <string>

#include "platform/mutex.hpp"

extern "C"
{
#include "psp/log.h"
}

void logf(const char* format, ...)
{
	va_list args;
	va_start(args, format);
	pspLogVf(format, args);
	va_end(args);
}

void logFlush()
{
	pspLogFlush();
}

void monitorOnce(const char* key, const char* format, ...)
{
	static PlatformMutex lock("MWPSP one-time diagnostics");
	static std::set<std::string> reported;
	if (!key)
		return;
	lock.lock();
	const bool first = reported.size() < 4000 && reported.insert(key).second;
	lock.unlock();
	if (!first)
		return;
	char message[400];
	va_list args;
	va_start(args, format);
	std::vsnprintf(message, sizeof(message), format, args);
	va_end(args);
	logf("monitor: %s", message);
}
