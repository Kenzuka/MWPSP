#pragma once

#include <cstddef>
#include <cstdint>

namespace ptx1
{
constexpr std::size_t kHeaderBytes = 20;
constexpr unsigned int kVersion = 3;
constexpr unsigned int kRgb565 = 1;
constexpr unsigned int kRgba4444 = 2;
// 8-bit indices with a 256-entry palette at the end of the payload (palette bytes: 256 RGBA8888, R in the low byte, as
// the GE's GU_PSM_8888 CLUT wants them). Half the memory of a 16-bit texture at the same size, which is what an exterior
// needs: one Seyda Neen cell's textures are 11 MB at 16 bits and two cells cannot fit on a PSP (tools/convert/palettize.py).
constexpr unsigned int kIndexed8 = 3;
constexpr unsigned int kPaletteBytes = 256 * 4;
constexpr unsigned int kMaxSide = 512;

// Where an indexed texture's palette starts: the indices, then the palette on a 16-byte boundary
constexpr unsigned int paletteOffset(unsigned int stride, unsigned int height)
{
	return (stride * height + 15u) & ~15u;
}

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
	if ((decoded.format != kRgb565 && decoded.format != kRgba4444 && decoded.format != kIndexed8)
		|| decoded.width > kMaxSide || decoded.height > kMaxSide
		|| !powerOfTwo(decoded.width) || !powerOfTwo(decoded.height)
		|| decoded.stride < decoded.width || decoded.stride > kMaxSide)
		return false;
	if (decoded.format == kIndexed8)
	{
		if (decoded.payload != paletteOffset(decoded.stride, decoded.height) + kPaletteBytes)
			return false;
	}
	else if (decoded.payload != decoded.stride * decoded.height * 2)
		return false;

	out = decoded;
	return true;
}
}
