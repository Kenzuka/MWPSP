#include "platform/cardfile.hpp"

#include <pspiofilemgr.h>

#include <algorithm>
#include <string>

#include "components/debug/log.hpp"
#include "platform/mutex.hpp"

namespace
{
constexpr int kCardSlots = 2;
struct CardSlot
{
	SceUID fd = -1;
	std::string path;
	std::uint64_t lastUse = 0;
};
CardSlot s_slots[kCardSlots];
std::uint64_t s_clock = 0;
unsigned int s_openFailures = 0;
PlatformMutex s_lock("MWPSP card file cache");

int findOrOpen(const std::string& path)
{
	for (int i = 0; i < kCardSlots; ++i)
		if (s_slots[i].fd >= 0 && s_slots[i].path == path)
		{
			s_slots[i].lastUse = ++s_clock;
			return i;
		}
	// An empty slot first, else the least recently used one.
	int victim = 0;
	for (int i = 0; i < kCardSlots; ++i)
	{
		if (s_slots[i].fd < 0)
		{
			victim = i;
			break;
		}
		if (s_slots[i].lastUse < s_slots[victim].lastUse)
			victim = i;
	}
	if (s_slots[victim].fd >= 0)
	{
		sceIoClose(s_slots[victim].fd);
		s_slots[victim].fd = -1;
		s_slots[victim].path.clear();
	}
	auto openPath = [&]() {
		SceUID fd = sceIoOpen(path.c_str(), PSP_O_RDONLY, 0);
		if (static_cast<unsigned>(fd) == 0x8002032cU)
		{
			// SCE_KERNEL_ERROR_NOCWD: a freshly created thread (or an emulator thread whose cwd was not inherited)
			// has no I/O current directory; set its device root from the absolute path and retry.
			const std::size_t colon = path.find(':');
			if (colon != std::string::npos)
			{
				const std::string root = path.substr(0, colon + 1) + "/";
				if (sceIoChdir(root.c_str()) == 0)
					fd = sceIoOpen(path.c_str(), PSP_O_RDONLY, 0);
			}
		}
		return fd;
	};
	SceUID fd = openPath();
	if (fd < 0)
	{
		// The table may be held by a transient read elsewhere in the process (cell zopen / save): drop the other
		// cached handle and retry once before reporting the open failure.
		for (int i = 0; i < kCardSlots; ++i)
			if (i != victim && s_slots[i].fd >= 0)
			{
				sceIoClose(s_slots[i].fd);
				s_slots[i].fd = -1;
				s_slots[i].path.clear();
			}
		fd = openPath();
	}
	if (fd < 0)
	{
		++s_openFailures;
		if (s_openFailures <= 8)
			logf("card: open failed for %s: 0x%08x (failures %u)", path.c_str(), (unsigned)fd, s_openFailures);
		return -1;
	}
	s_slots[victim].fd = fd;
	s_slots[victim].path = path;
	s_slots[victim].lastUse = ++s_clock;
	return victim;
}

std::size_t readLocked(const char* path, std::uint64_t offset, void* out, std::size_t maxSize)
{
	if (!path || !*path || (!out && maxSize) || !maxSize)
		return 0;
	if (offset > static_cast<std::uint64_t>(0x7FFFFFFFFFFFFFFFULL))
		return 0;
	const int slot = findOrOpen(path);
	if (slot < 0)
		return 0;
	const SceOff seeked = sceIoLseek(s_slots[slot].fd, static_cast<SceOff>(offset), PSP_SEEK_SET);
	if (seeked != static_cast<SceOff>(offset))
		return 0;
	std::size_t got = 0;
	unsigned char* dst = static_cast<unsigned char*>(out);
	while (got < maxSize)
	{
		const int want = static_cast<int>(std::min<std::size_t>(maxSize - got, 1u << 20));
		const int n = sceIoRead(s_slots[slot].fd, dst + got, static_cast<SceSize>(want));
		if (n <= 0)
			break;
		got += static_cast<std::size_t>(n);
	}
	return got;
}
}

bool cardFileReadAt(const char* path, std::uint64_t offset, void* out, std::size_t size)
{
	s_lock.lock();
	const std::size_t got = readLocked(path, offset, out, size);
	s_lock.unlock();
	return got == size;
}

std::size_t cardFileReadPartial(const char* path, std::uint64_t offset, void* out, std::size_t maxSize)
{
	s_lock.lock();
	const std::size_t got = readLocked(path, offset, out, maxSize);
	s_lock.unlock();
	return got;
}

void cardFilesCloseAll()
{
	s_lock.lock();
	for (int i = 0; i < kCardSlots; ++i)
	{
		if (s_slots[i].fd >= 0)
			sceIoClose(s_slots[i].fd);
		s_slots[i] = CardSlot{};
	}
	s_lock.unlock();
}

unsigned int cardFileCacheFailures()
{
	s_lock.lock();
	const unsigned int failures = s_openFailures;
	s_lock.unlock();
	return failures;
}
