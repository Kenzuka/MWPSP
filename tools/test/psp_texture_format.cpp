#include "platform/ptx1_format.hpp"

#include <cstdio>
#include <cstring>

namespace
{
void write16(unsigned char* bytes, unsigned int offset, unsigned int value)
{
	bytes[offset] = static_cast<unsigned char>(value);
	bytes[offset + 1] = static_cast<unsigned char>(value >> 8);
}

void write32(unsigned char* bytes, unsigned int offset, unsigned int value)
{
	for (unsigned int i = 0; i < 4; ++i)
		bytes[offset + i] = static_cast<unsigned char>(value >> (i * 8));
}

void makeHeader(unsigned char* bytes, unsigned int format, unsigned int width, unsigned int height,
	unsigned int stride, unsigned int payload)
{
	std::memset(bytes, 0, ptx1::kHeaderBytes);
	std::memcpy(bytes, "PTX1", 4);
	write16(bytes, 4, ptx1::kVersion);
	bytes[6] = static_cast<unsigned char>(format);
	write16(bytes, 8, width);
	write16(bytes, 10, height);
	write16(bytes, 12, stride);
	write32(bytes, 16, payload);
}

bool require(bool condition, const char* message)
{
	if (!condition)
		std::fprintf(stderr, "FAIL: %s\n", message);
	return condition;
}

bool rejected(const unsigned char* bytes, std::size_t size)
{
	ptx1::Header header;
	return !ptx1::decodeHeader(bytes, size, header);
}
}

int main()
{
	unsigned char bytes[ptx1::kHeaderBytes];
	ptx1::Header header;
	bool ok = true;

	makeHeader(bytes, ptx1::kRgb565, 2, 2, 2, 8);
	ok &= require(ptx1::decodeHeader(bytes, sizeof(bytes), header), "accept valid little-endian RGB565 header");
	ok &= require(header.format == ptx1::kRgb565 && header.width == 2 && header.height == 2
		&& header.stride == 2 && header.payload == 8, "decode RGB565 dimensions, stride and payload");

	makeHeader(bytes, ptx1::kRgba4444, 2, 1, 4, 8);
	ok &= require(ptx1::decodeHeader(bytes, sizeof(bytes), header), "accept padded RGBA4444 row stride");
	ok &= require(header.format == ptx1::kRgba4444 && header.stride == 4 && header.payload == 8,
		"decode alpha format and padded row length");

	makeHeader(bytes, ptx1::kRgb565, 2, 2, 2, 8);
	ok &= require(rejected(bytes, sizeof(bytes) - 1), "reject a truncated header");
	bytes[0] = 'X';
	ok &= require(rejected(bytes, sizeof(bytes)), "reject bad magic");
	makeHeader(bytes, ptx1::kRgb565, 2, 2, 2, 8);
	write16(bytes, 4, 1);
	ok &= require(rejected(bytes, sizeof(bytes)), "reject unsupported version");
	makeHeader(bytes, ptx1::kRgb565, 2, 2, 2, 8);
	bytes[7] = 1;
	ok &= require(rejected(bytes, sizeof(bytes)), "reject nonzero flags");
	makeHeader(bytes, ptx1::kRgb565, 2, 2, 2, 8);
	write16(bytes, 14, 1);
	ok &= require(rejected(bytes, sizeof(bytes)), "reject nonzero reserved field");
	makeHeader(bytes, 3, 2, 2, 2, 8);
	ok &= require(rejected(bytes, sizeof(bytes)), "reject unsupported pixel format");
	makeHeader(bytes, ptx1::kRgb565, 3, 2, 3, 12);
	ok &= require(rejected(bytes, sizeof(bytes)), "reject non-power-of-two width");
	makeHeader(bytes, ptx1::kRgb565, 0, 2, 1, 4);
	ok &= require(rejected(bytes, sizeof(bytes)), "reject zero dimensions");
	makeHeader(bytes, ptx1::kRgb565, 1024, 1, 1024, 2048);
	ok &= require(rejected(bytes, sizeof(bytes)), "reject dimensions beyond PSP GE limit");
	makeHeader(bytes, ptx1::kRgb565, 4, 2, 2, 8);
	ok &= require(rejected(bytes, sizeof(bytes)), "reject stride narrower than texture width");
	makeHeader(bytes, ptx1::kRgb565, 2, 2, 2, 7);
	ok &= require(rejected(bytes, sizeof(bytes)), "reject incorrect pixel payload length");

	if (ok)
		std::puts("PASS: PSP PTX1 header validation");
	return ok ? 0 : 1;
}
