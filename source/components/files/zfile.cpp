#ifndef _GNU_SOURCE
#define _GNU_SOURCE        // newlib: fopencookie
#endif
#include "components/files/zfile.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <map>
#include <zlib.h>

#include "components/debug/log.hpp"
#include "components/misc/types.hpp"
#include "platform/memstat.hpp"
#include "platform/mutex.hpp"

char* zreadAll(const char* path, size_t* sizeOut)
{
	if (sizeOut)
		*sizeOut = 0;
	FILE* f = fopen(path, "rb");
	if (!f)
		return nullptr;
	if (fseek(f, 0, SEEK_END) != 0)
	{
		fclose(f);
		return nullptr;
	}
	long fileSize = ftell(f);
	if (fileSize < 0 || static_cast<uint64_t>(fileSize) >= std::numeric_limits<size_t>::max()
		|| fseek(f, 0, SEEK_SET) != 0)
	{
		fclose(f);
		return nullptr;
	}
	char header[8] = {};
	const size_t headerBytes = fread(header, 1, sizeof(header), f);
	if (headerBytes != sizeof(header) || memcmp(header, "MWZ1", 4) != 0)
	{
		if (fseek(f, 0, SEEK_SET) != 0)
		{
			fclose(f);
			return nullptr;
		}
		const size_t rawSize = static_cast<size_t>(fileSize);
		char* raw = (char*)malloc(rawSize + 1);
		if (!raw)
		{
			g_memoryLow = true;
			fclose(f);
			return nullptr;
		}
		const size_t got = fread(raw, 1, rawSize, f);
		fclose(f);
		if (got != rawSize)
		{
			free(raw);
			return nullptr;
		}
		raw[rawSize] = 0;
		if (sizeOut)
			*sizeOut = rawSize;
		return raw;
	}
	u32 size = 0;
	memcpy(&size, header + 4, sizeof(size));
	if (static_cast<uint64_t>(size) + 1 > std::numeric_limits<size_t>::max())
	{
		fclose(f);
		return nullptr;
	}
	char* out = (char*)malloc(static_cast<size_t>(size) + 1);
	if (!out)
	{
		g_memoryLow = true;
		fclose(f);
		return nullptr;
	}
	z_stream z = {};
	int rc = inflateInit(&z);
	const bool initialized = rc == Z_OK;
	unsigned char input[16 * 1024];
	unsigned char overflow = 0;
	size_t produced = 0;
	bool tooMuchOutput = false;
	bool retriedReserve = false;
	while (initialized && rc == Z_OK)
	{
		if (z.avail_in == 0)
		{
			const size_t got = fread(input, 1, sizeof(input), f);
			if (got == 0)
			{
				rc = Z_DATA_ERROR;
				break;
			}
			z.next_in = input;
			z.avail_in = static_cast<uInt>(got);
		}
		const bool full = produced == size;
		const uInt outputCapacity = full ? 1 : static_cast<uInt>(std::min<size_t>(size - produced,
			std::numeric_limits<uInt>::max()));
		z.next_out = full ? &overflow : reinterpret_cast<Bytef*>(out + produced);
		z.avail_out = outputCapacity;
		const uInt inputBefore = z.avail_in;
		rc = inflate(&z, Z_NO_FLUSH);
		if (rc == Z_MEM_ERROR && !retriedReserve)
		{
			retriedReserve = true;
			logf("zfile: %s: inflate out of memory at %lu of %lu bytes, spending reserve and retrying", path,
				(unsigned long)produced, (unsigned long)size);
			if (memoryReserveSpend())
				rc = inflate(&z, Z_NO_FLUSH);
		}
		const size_t written = outputCapacity - z.avail_out;
		if (full)
			tooMuchOutput = tooMuchOutput || written != 0;
		else
			produced += written;
		if (tooMuchOutput)
		{
			rc = Z_DATA_ERROR;
			break;
		}
		if (rc == Z_OK && written == 0 && z.avail_in == inputBefore)
		{
			rc = Z_DATA_ERROR;
			break;
		}
		if (rc != Z_OK && rc != Z_STREAM_END)
			break;
	}
	if (initialized)
		inflateEnd(&z);
	fclose(f);
	if (rc != Z_STREAM_END || produced != size)
	{
		logf("zfile: %s: inflate failed (%d), produced %lu of %lu bytes", path, rc,
			(unsigned long)produced, (unsigned long)size);
		if (rc == Z_MEM_ERROR)
			g_memoryLow = true;
		free(out);
		return nullptr;
	}
	out[size] = 0;
	if (sizeOut)
		*sizeOut = size;
	return out;
}

// fmemopen doesn't own its buffer: remember which buffer belongs to which stream
static std::map<FILE*, char*> s_buffers;
static PlatformMutex s_lock{ "MWPSP file streams" };

#if defined(__3DS__) || defined(PSP)
// On PSP/3DS a compressed file is inflated as it is read: a stream holds zlib's state and a small input buffer
// (~60 KB) instead of the whole inflated file. A 3 MB cell file inflated whole needed 3 MB in one block next to the
// compressed copy at the busiest moment (a cell arriving), which a fragmented heap couldn't give. Readers only read
// forward (fseek ahead is a skip)
namespace
{
#ifdef __LARGE64_FILES
typedef _off64_t ZOff;
#else
typedef off_t ZOff;
#endif

struct ZStream
{
	FILE* raw;
	z_stream z;
	u32 size, pos;            // inflated size, bytes handed out
	bool end;
	bool error;
	bool reserveTried;
	unsigned char in[4 * 1024];
};

volatile int s_streams = 0;

static bool zstreamValidateEnd(ZStream* s)
{
	unsigned char extra = 0;
	while (!s->end && !s->error)
	{
		if (s->z.avail_in == 0)
		{
			const size_t got = fread(s->in, 1, sizeof(s->in), s->raw);
			if (got == 0)
			{
				logf("zfile: compressed stream ended without zlib terminator at %lu of %lu bytes",
					(unsigned long)s->pos, (unsigned long)s->size);
				s->error = true;
				break;
			}
			s->z.next_in = s->in;
			s->z.avail_in = static_cast<uInt>(got);
		}
		s->z.next_out = &extra;
		s->z.avail_out = 1;
		const uInt inputBefore = s->z.avail_in;
		int rc = inflate(&s->z, Z_NO_FLUSH);
		if (rc == Z_MEM_ERROR && !s->reserveTried)
		{
			s->reserveTried = true;
			logf("zfile: compressed stream terminator out of memory at %lu, spending reserve and retrying",
				(unsigned long)s->pos);
			if (memoryReserveSpend())
				rc = inflate(&s->z, Z_NO_FLUSH);
		}
		if (s->z.avail_out == 0)
		{
			logf("zfile: compressed stream exceeds declared size %lu", (unsigned long)s->size);
			s->error = true;
		}
		else if (rc == Z_STREAM_END)
			s->end = true;
		else if (rc != Z_OK || s->z.avail_in == inputBefore)
		{
			logf("zfile: invalid compressed stream terminator (%d) at %lu", rc, (unsigned long)s->pos);
			if (rc == Z_MEM_ERROR)
				g_memoryLow = true;
			s->error = true;
		}
	}
	return s->end && !s->error;
}

ssize_t zstreamRead(void* cookie, char* buf, size_t n)
{
	ZStream* s = (ZStream*)cookie;
	if (s->error)
		return -1;
	if (n == 0)
		return 0;
	if (s->pos >= s->size)
		return zstreamValidateEnd(s) ? 0 : -1;
	const size_t available = s->size - s->pos;
	if (n > available)
		n = available;
	if (n > std::numeric_limits<uInt>::max())
		n = std::numeric_limits<uInt>::max();
	s->z.next_out = (Bytef*)buf;
	s->z.avail_out = static_cast<uInt>(n);
	while (s->z.avail_out > 0)
	{
		if (s->z.avail_in == 0)
		{
			size_t got = fread(s->in, 1, sizeof(s->in), s->raw);
			if (got == 0)
			{
				logf("zfile: compressed stream ended early at %lu of %lu bytes", (unsigned long)s->pos,
					(unsigned long)s->size);
				s->error = true;
				break;
			}
			s->z.next_in = s->in;
			s->z.avail_in = got;
		}
		int rc = inflate(&s->z, Z_NO_FLUSH);
		if (rc == Z_MEM_ERROR && !s->reserveTried)
		{
			s->reserveTried = true;
			logf("zfile: compressed stream out of memory at %lu of %lu bytes, spending reserve and retrying",
				(unsigned long)s->pos, (unsigned long)s->size);
			if (memoryReserveSpend())
				rc = inflate(&s->z, Z_NO_FLUSH);
		}
		if (rc == Z_STREAM_END)
		{
			s->end = true;
			break;
		}
		if (rc != Z_OK)
		{
			logf("zfile: inflate failed (%d) at %lu", rc, (unsigned long)s->pos);
			if (rc == Z_MEM_ERROR)
				g_memoryLow = true;
			s->error = true;
			break;
		}
	}
	size_t done = n - s->z.avail_out;
	s->pos += done;
	if (s->end && s->pos < s->size)
	{
		logf("zfile: compressed stream produced %lu of %lu declared bytes", (unsigned long)s->pos,
			(unsigned long)s->size);
		s->error = true;
		return -1;
	}
	if (s->pos == s->size && !s->end && !zstreamValidateEnd(s))
		return -1;
	return done;
}

int zstreamSeek(void* cookie, ZOff* off, int whence)
{
	ZStream* s = (ZStream*)cookie;
	ZOff base = 0;
	if (whence == SEEK_CUR) base = (ZOff)s->pos;
	else if (whence == SEEK_END) base = (ZOff)s->size;
	else if (whence != SEEK_SET) return -1;
	if ((*off > 0 && base > std::numeric_limits<ZOff>::max() - *off)
		|| (*off < 0 && base < std::numeric_limits<ZOff>::min() - *off)) return -1;
	ZOff target = base + *off;
	if (target < (ZOff)s->pos || target > (ZOff)s->size)
		return -1;                // (never needed: the readers go forward only)
	char skip[256];
	while ((ZOff)s->pos < target)
	{
		size_t want = target - s->pos < (ZOff)sizeof(skip) ? (size_t)(target - s->pos) : sizeof(skip);
		if (zstreamRead(s, skip, want) <= 0)
			return -1;
	}
	*off = s->pos;
	return 0;
}

int zstreamClose(void* cookie)
{
	ZStream* s = (ZStream*)cookie;
	inflateEnd(&s->z);
	fclose(s->raw);
	free(s);
	s_lock.lock();
	s_streams--;
	s_lock.unlock();
	return 0;
}
}
#endif

FILE* zopen(const char* path)
{
	return zopen(path, nullptr);
}

FILE* zopen(const char* path, size_t* inflatedSize)
{
	if (inflatedSize)
		*inflatedSize = 0;
#if defined(__3DS__) || defined(PSP)
	{
		FILE* raw = fopen(path, "rb");
		if (!raw)
			return nullptr;
		if (fseek(raw, 0, SEEK_END) != 0)
		{
			fclose(raw);
			return nullptr;
		}
		long rawSize = ftell(raw);
		if (rawSize < 0 || fseek(raw, 0, SEEK_SET) != 0)
		{
			fclose(raw);
			return nullptr;
		}
		char head[8];
		if (fread(head, 1, 8, raw) == 8 && memcmp(head, "MWZ1", 4) == 0)
		{
			ZStream* s = (ZStream*)malloc(sizeof(ZStream));
			if (!s)
			{
				fclose(raw);
				return nullptr;
			}
			memset(&s->z, 0, sizeof(s->z));
			s->raw = raw;
			memcpy(&s->size, head + 4, 4);
			if (inflatedSize)
				*inflatedSize = s->size;
			s->pos = 0;
			s->end = false;
			s->error = false;
			s->reserveTried = false;
			if (inflateInit(&s->z) != Z_OK)
			{
				fclose(raw);
				free(s);
				return nullptr;
			}
			s_lock.lock();
			s_streams++;
			s_lock.unlock();
			cookie_io_functions_t io = { zstreamRead, nullptr, zstreamSeek, zstreamClose };
			FILE* f = fopencookie(s, "rb", io);
			if (!f)
			{
				zstreamClose(s);
				return nullptr;
			}
			// Unbuffered: stdio's buffer would read ahead of what the caller has, and its fseek then asks this stream
			// to go back (a cookie stream gets no in-buffer seek), which it can't
			setvbuf(f, nullptr, _IONBF, 0);
			return f;
		}
		// stored as it is: the file itself
		if (fseek(raw, 0, SEEK_SET) != 0)
		{
			fclose(raw);
			return nullptr;
		}
		if (inflatedSize)
			*inflatedSize = static_cast<size_t>(rawSize);
		return raw;
	}
#endif

	size_t size = 0;
	char* data = zreadAll(path, &size);
	if (!data)
		return nullptr;
	if (inflatedSize)
		*inflatedSize = size;
	FILE* f = fmemopen(data, size ? size : 1, "rb");
	if (!f)
	{
		free(data);
		return nullptr;
	}
	s_lock.lock();
	s_buffers[f] = data;
	s_lock.unlock();
	return f;
}

void zclose(FILE* f)
{
	if (!f)
		return;
	fclose(f);
	s_lock.lock();
	auto it = s_buffers.find(f);
	if (it != s_buffers.end())
	{
		free(it->second);
		s_buffers.erase(it);
	}
	s_lock.unlock();
}

// Debug: streams opened with zopen and not yet closed
int zOpenCount()
{
	s_lock.lock();
	int n = (int)s_buffers.size();
#if defined(__3DS__) || defined(PSP)
	n += s_streams;
#endif
	s_lock.unlock();
	return n;
}
