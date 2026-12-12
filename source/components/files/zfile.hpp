#pragma once

#include <cstddef>
#include <cstdio>

class BoundedFileReader
{
	FILE* m_file;
	size_t m_remaining;

public:
	BoundedFileReader(FILE* file, size_t size) : m_file(file), m_remaining(size) {}
	size_t remaining() const { return m_remaining; }
	bool read(void* output, size_t bytes)
	{
		if (bytes > m_remaining)
			return false;
		if (bytes == 0)
			return true;
		const size_t got = std::fread(output, 1, bytes, m_file);
		m_remaining -= got;
		return got == bytes;
	}
	bool skip(size_t bytes)
	{
		unsigned char scratch[256];
		while (bytes)
		{
			const size_t chunk = bytes < sizeof(scratch) ? bytes : sizeof(scratch);
			if (!read(scratch, chunk))
				return false;
			bytes -= chunk;
		}
		return true;
	}
};

// Data files may be zlib-compressed by the converter: 'MWZ1', u32 original size, zlib stream.
// These helpers read either form transparently.

// Whole file (inflated if needed), NUL-terminated; free() it. nullptr if missing or corrupt.
char* zreadAll(const char* path, size_t* size = nullptr);

// A read-only stream over the file's (inflated) contents; close with zclose.
FILE* zopen(const char* path);
FILE* zopen(const char* path, size_t* inflatedSize);
void zclose(FILE* f);
int zOpenCount();                              // debug: zopen streams still open
