#include "platform/linear.hpp"
#include "platform/ptx1_format.hpp"

#include <pspgu.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unistd.h>
#include <vector>

unsigned int g_testCacheWritebacks = 0;
unsigned int g_testCacheWritebackBytes = 0;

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

std::vector<unsigned char> textureBytes()
{
	std::vector<unsigned char> bytes(ptx1::kHeaderBytes + 8, 0);
	std::memcpy(bytes.data(), "PTX1", 4);
	write16(bytes.data(), 4, ptx1::kVersion);
	bytes[6] = ptx1::kRgb565;
	write16(bytes.data(), 8, 2);
	write16(bytes.data(), 10, 2);
	write16(bytes.data(), 12, 2);
	write32(bytes.data(), 16, 8);
	for (unsigned int i = 0; i < 8; ++i)
		bytes[ptx1::kHeaderBytes + i] = static_cast<unsigned char>(i + 1);
	return bytes;
}

bool require(bool condition, const char* message)
{
	if (!condition)
		std::fprintf(stderr, "FAIL: %s\n", message);
	return condition;
}

bool writeFile(const char* path, const unsigned char* bytes, size_t size)
{
	FILE* file = std::fopen(path, "wb");
	if (!file)
		return false;
	const bool written = std::fwrite(bytes, 1, size, file) == size;
	const bool closed = std::fclose(file) == 0;
	const bool ok = written && closed;
	return ok;
}
}

int main()
{
	bool ok = true;
	const std::vector<unsigned char> bytes = textureBytes();
	PlatformTexture texture{};
	ok &= require(texImportMemory(&texture, bytes.data(), bytes.size()), "load valid PTX1 memory");
	if (texture.data)
	{
		ok &= require(texture.width == 2 && texture.height == 2 && texture.stride == 2,
			"memory loader sets dimensions and stride");
		ok &= require(texture.format == GU_PSM_5650 && texture.ownsData,
			"memory loader maps RGB565 format and owns its copy");
		ok &= require(reinterpret_cast<uintptr_t>(texture.data) % 16 == 0,
			"memory loader returns 16-byte aligned texture data");
		ok &= require(std::memcmp(texture.data, bytes.data() + ptx1::kHeaderBytes, 8) == 0,
			"memory loader copies the exact pixel payload");
		std::free(texture.data);
	}
	ok &= require(g_testCacheWritebacks == 1 && g_testCacheWritebackBytes == 8,
		"memory loader writes back the complete GE payload");

	std::vector<unsigned char> alphaBytes = bytes;
	alphaBytes[6] = ptx1::kRgba4444;
	texture = {};
	ok &= require(texImportMemory(&texture, alphaBytes.data(), alphaBytes.size()),
		"memory loader imports RGBA4444");
	ok &= require(texture.format == GU_PSM_4444, "memory loader maps RGBA4444 format");
	std::free(texture.data);
	ok &= require(g_testCacheWritebacks == 2, "alpha texture payload is written back");

	texture = {};
	ok &= require(!texImportMemory(&texture, bytes.data(), bytes.size() - 1),
		"memory loader rejects truncated pixels");
	ok &= require(texture.data == nullptr, "failed memory import leaves destination empty");
	ok &= require(!texImportMemory(nullptr, bytes.data(), bytes.size()), "memory loader rejects null destination");

	char path[] = "/tmp/mwpsp-ptx1-XXXXXX";
	const int fd = mkstemp(path);
	if (fd < 0)
		return 1;
	close(fd);
	ok &= require(writeFile(path, bytes.data(), bytes.size()), "write PTX1 file fixture");
	texture = {};
	ok &= require(texImportFile(&texture, path), "file loader imports valid PTX1 file");
	if (texture.data)
	{
		ok &= require(texture.width == 2 && texture.height == 2 && texture.stride == 2,
			"file loader sets dimensions and stride");
		ok &= require(texture.format == GU_PSM_5650 && texture.ownsData,
			"file loader maps RGB565 format and owns its pixels");
		ok &= require(std::memcmp(texture.data, bytes.data() + ptx1::kHeaderBytes, 8) == 0,
			"file loader reads the exact pixel payload");
		std::free(texture.data);
	}
	ok &= require(g_testCacheWritebacks == 3 && g_testCacheWritebackBytes == 8,
		"file loader writes back the complete GE payload");

	ok &= require(writeFile(path, alphaBytes.data(), alphaBytes.size()), "write RGBA4444 PTX1 fixture");
	texture = {};
	ok &= require(texImportFile(&texture, path), "file loader imports RGBA4444");
	ok &= require(texture.format == GU_PSM_4444, "file loader maps RGBA4444 format");
	std::free(texture.data);
	ok &= require(g_testCacheWritebacks == 4, "file alpha payload is written back");

	ok &= require(writeFile(path, bytes.data(), bytes.size() - 1), "write truncated PTX1 fixture");
	texture = {};
	ok &= require(!texImportFile(&texture, path), "file loader rejects truncated pixels");
	ok &= require(texture.data == nullptr, "failed file import leaves destination empty");

	std::vector<unsigned char> trailingBytes = bytes;
	trailingBytes.push_back(0);
	ok &= require(writeFile(path, trailingBytes.data(), trailingBytes.size()), "write trailing-byte PTX1 fixture");
	ok &= require(!texImportFile(&texture, path), "file loader rejects trailing bytes");

	// An 8-bit indexed texture: indices, then a 256-entry RGBA8888 palette on a 16-byte boundary
	const unsigned int paletteAt = ptx1::paletteOffset(2, 2);
	std::vector<unsigned char> indexed(ptx1::kHeaderBytes + paletteAt + ptx1::kPaletteBytes, 0);
	std::memcpy(indexed.data(), "PTX1", 4);
	write16(indexed.data(), 4, ptx1::kVersion);
	indexed[6] = ptx1::kIndexed8;
	write16(indexed.data(), 8, 2);
	write16(indexed.data(), 10, 2);
	write16(indexed.data(), 12, 2);
	write32(indexed.data(), 16, paletteAt + ptx1::kPaletteBytes);
	for (unsigned int i = 0; i < 4; ++i)
		indexed[ptx1::kHeaderBytes + i] = static_cast<unsigned char>(i);
	indexed[ptx1::kHeaderBytes + paletteAt] = 0xF0;        // (the palette's first entry, R in the low byte)
	texture = {};
	ok &= require(texImportMemory(&texture, indexed.data(), indexed.size()), "memory loader imports indexed8");
	ok &= require(texture.format == GU_PSM_T8, "memory loader maps indexed8 to GU_PSM_T8");
	ok &= require(texture.palette == static_cast<unsigned char*>(texture.data) + paletteAt,
		"memory loader points at the palette after the indices");
	if (texture.palette)
		ok &= require(*static_cast<unsigned char*>(texture.palette) == 0xF0, "indexed8 palette is kept as read");
	std::free(texture.data);

	std::vector<unsigned char> wrongPalette = indexed;
	write32(wrongPalette.data(), 16, paletteAt + ptx1::kPaletteBytes + 4);
	texture = {};
	ok &= require(!texImportMemory(&texture, wrongPalette.data(), wrongPalette.size()),
		"indexed8 rejects a payload that is not indices plus a 256-entry palette");

	std::remove(path);
	if (ok)
		std::puts("PASS: PSP PTX1 memory and file import");
	return ok ? 0 : 1;
}
