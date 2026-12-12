#pragma once

#include <cstdint>

#if defined(PSP)
#include <pspthreadman.h>
#include <psprtc.h>
#else
#include <3ds.h>
#endif

inline std::uint64_t platformMonotonicMicroseconds()
{
#if defined(PSP)
	return static_cast<std::uint64_t>(sceKernelGetSystemTimeWide());
#else
	return static_cast<std::uint64_t>(svcGetSystemTick()) * 1000000 / SYSCLOCK_ARM11;
#endif
}

// Monotonic elapsed time in milliseconds. Use this for durations and retry deadlines,
// not for calendar time.
inline std::uint64_t platformMonotonicMilliseconds()
{
	return platformMonotonicMicroseconds() / 1000;
}

// Calendar time in the format used by the inherited save metadata (milliseconds since 1900-01-01).
// Keep this separate from monotonic elapsed time: PSP kernel time has no calendar epoch.
inline std::uint64_t platformWallClockMilliseconds()
{
#if defined(PSP)
	ScePspDateTime date;
	time_t unixSeconds = 0;
	if (sceRtcGetCurrentClockLocalTime(&date) < 0 || sceRtcGetTime_t(&date, &unixSeconds) < 0 || unixSeconds < 0)
		return 0;
	return (static_cast<std::uint64_t>(unixSeconds) + 2208988800ULL) * 1000ULL;
#else
	return static_cast<std::uint64_t>(osGetTime());
#endif
}
