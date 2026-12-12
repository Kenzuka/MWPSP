#pragma once

#include <cstddef>
#include <cstdint>

namespace ptx1
{
constexpr std::size_t kHeaderBytes = 20;
constexpr unsigned int kVersion = 2;
constexpr unsigned int kRgb565 = 1;
constexpr unsigned int kRgba4444 = 2;
constexpr unsigned int kMaxSide = 512;

struct Header
{
	unsigned int format = 0;
	unsigned int width = 0;
	unsigned int height = 0;
	unsigned int stride = 0;
	unsigned int payload = 0;
};

inline unsigned int read16(const unsigned char* p)
{
	return static_cast<unsigned int>(p[0]) | (static_cast<unsigned int>(p[1]) << 8);
}

inline unsigned int read32(const unsigned char* p)
{
	return static_cast<unsigned int>(p[0]) | (static_cast<unsigned int>(p[1]) << 8)
		| (static_cast<unsigned int>(p[2]) << 16) | (static_cast<unsigned int>(p[3]) << 24);
}

inline bool powerOfTwo(unsigned int n)
{
	return n && !(n & (n - 1));
}

inline bool decodeHeader(const unsigned char* bytes, std::size_t size, Header& out)
{
	if (!bytes || size < kHeaderBytes || bytes[0] != 'P' || bytes[1] != 'T' || bytes[2] != 'X' || bytes[3] != '1'
		|| read16(bytes + 4) != kVersion || bytes[7] != 0 || read16(bytes + 14) != 0)
		return false;

	Header decoded;
	decoded.format = bytes[6];
	decoded.width = read16(bytes + 8);
	decoded.height = read16(bytes + 10);
	decoded.stride = read16(bytes + 12);
	decoded.payload = read32(bytes + 16);
	if ((decoded.format != kRgb565 && decoded.format != kRgba4444)
		|| decoded.width > kMaxSide || decoded.height > kMaxSide
		|| !powerOfTwo(decoded.width) || !powerOfTwo(decoded.height)
		|| decoded.stride < decoded.width || decoded.stride > kMaxSide
		|| decoded.payload != decoded.stride * decoded.height * 2)
		return false;

	out = decoded;
	return true;
}
}
