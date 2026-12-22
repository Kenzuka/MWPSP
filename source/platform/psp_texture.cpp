#include "platform/linear.hpp"

#include <pspgu.h>
#include <pspkernel.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <malloc.h>

#include "platform/ptx1_format.hpp"
#include "platform/psp_texture_pack.hpp"
#include "platform/mutex.hpp"

#include <algorithm>
#include <vector>

namespace
{
constexpr std::size_t kPackHeaderBytes = 16, kPackEntryBytes = 16;
struct PackEntry
{
	std::uint64_t hash;
	std::uint32_t offset;
	std::uint32_t size;
};
PlatformMutex s_packLock("MWPSP texture pack");
std::FILE* s_packFile = nullptr;
std::vector<PackEntry> s_packEntries;
bool s_packTried = false;

bool openTexturePack(const char* dataDir);
bool lookupTexturePack(const char* dataDir, const char* name, PackEntry* out);
// The GE samples a swizzled texture as 16-byte chunks in 8-row blocks. A linear texture in main RAM is valid but
// very slow on hardware (the 512x256 title logo took 18.4 ms for one full-screen quad on a PSP-3000; PSPSDK: "Textures
// may reside in main RAM, but it has a huge speed-penalty. Swizzle textures to get maximum speed"). The layout is the
// PSPSDK blit sample's swizzle_fast: 16-byte blocks, 8 rows per block, blocks row-major. In place needs a scratch copy.
bool swizzlePixels(void* data, unsigned int widthBytes, unsigned int height)
{
	if (!data || widthBytes < 16 || height < 8 || (widthBytes & 15u) || (height & 7u))
		return false;
	const unsigned int imageBytes = widthBytes * height;
	unsigned char* temp = static_cast<unsigned char*>(std::malloc(imageBytes));
	if (!temp)
		return false;
	const unsigned int widthBlocks = widthBytes / 16;
	const unsigned int heightBlocks = height / 8;
	const unsigned char* srcData = static_cast<const unsigned char*>(data);
	unsigned char* dst = temp;
	for (unsigned int by = 0; by < heightBlocks; ++by)
	{
		const unsigned char* ysrc = srcData + by * widthBytes * 8;
		for (unsigned int bx = 0; bx < widthBlocks; ++bx)
		{
			const unsigned char* src = ysrc + bx * 16;
			for (unsigned int row = 0; row < 8; ++row)
			{
				std::memcpy(dst, src, 16);
				dst += 16;
				src += widthBytes;
			}
		}
	}
	std::memcpy(data, temp, imageBytes);
	std::free(temp);
	return true;
}

void setTexture(PlatformTexture* texture, unsigned int format, unsigned int width, unsigned int height,
	unsigned int stride, unsigned int payload, void* data)
{
	bool swizzled = false;
	if (format == ptx1::kIndexed8)
		swizzled = swizzlePixels(data, stride, height);              // 1 byte per texel
	else
		swizzled = swizzlePixels(data, stride * 2, height);          // 2 bytes per texel
	sceKernelDcacheWritebackRange(data, payload);
	*texture = {};
	texture->data = data;
	texture->width = static_cast<std::uint16_t>(width);
	texture->height = static_cast<std::uint16_t>(height);
	texture->stride = static_cast<std::uint16_t>(stride);
	if (format == ptx1::kIndexed8)
	{
		texture->format = GU_PSM_T8;
		// (the palette follows the indices, 16-byte aligned: the GE loads its CLUT from there)
		texture->palette = static_cast<unsigned char*>(data) + ptx1::paletteOffset(stride, height);
	}
	else
		texture->format = static_cast<std::uint8_t>(format == ptx1::kRgb565 ? GU_PSM_5650 : GU_PSM_4444);
	texture->ownsData = true;
	texture->swizzled = swizzled;
}

bool allocateTexture(PlatformTexture* texture, unsigned int format, unsigned int width, unsigned int height,
	unsigned int stride, unsigned int payload, const void* pixels)
{
	void* data = memalign(16, payload);
	if (!data)
		return false;
	std::memcpy(data, pixels, payload);
	setTexture(texture, format, width, height, stride, payload, data);
	return true;
}
bool openTexturePack(const char* dataDir)
{
	if (s_packTried)
		return s_packFile != nullptr;
	s_packTried = true;
	if (!dataDir || !*dataDir)
		return false;
	char path[512];
	std::snprintf(path, sizeof(path), "%s/tex.pak", dataDir);
	std::FILE* file = std::fopen(path, "rb");
	if (!file)
		return false;
	unsigned char header[kPackHeaderBytes];
	if (std::fread(header, 1, sizeof(header), file) != sizeof(header)
		|| std::memcmp(header, "MWPK", 4) != 0 || ptx1::read32(header + 4) != kPspTexturePackVersion)
	{
		std::fclose(file);
		return false;
	}
	const unsigned int count = ptx1::read32(header + 8);
	if (!count || count > 200000)
	{
		std::fclose(file);
		return false;
	}
	if (std::fseek(file, 0, SEEK_END) != 0)
	{
		std::fclose(file);
		return false;
	}
	const long end = std::ftell(file);
	const std::uint64_t tableEnd = kPackHeaderBytes + static_cast<std::uint64_t>(count) * kPackEntryBytes;
	if (end < 0 || static_cast<std::uint64_t>(end) < tableEnd
		|| std::fseek(file, kPackHeaderBytes, SEEK_SET) != 0)
	{
		std::fclose(file);
		return false;
	}
	std::vector<PackEntry> entries(count);
	unsigned char entryBytes[kPackEntryBytes];
	std::uint64_t previous = 0;
	for (unsigned int i = 0; i < count; ++i)
	{
		if (std::fread(entryBytes, 1, sizeof(entryBytes), file) != sizeof(entryBytes))
		{
			std::fclose(file);
			return false;
		}
		PackEntry& e = entries[i];
		e.hash = static_cast<std::uint64_t>(ptx1::read32(entryBytes))
			| (static_cast<std::uint64_t>(ptx1::read32(entryBytes + 4)) << 32);
		e.offset = ptx1::read32(entryBytes + 8);
		e.size = ptx1::read32(entryBytes + 12);
		if (i && e.hash <= previous)
		{
			std::fclose(file);
			return false;
		}
		if (e.size < ptx1::kHeaderBytes || e.offset < tableEnd
			|| static_cast<std::uint64_t>(e.offset) + e.size > static_cast<std::uint64_t>(end))
		{
			std::fclose(file);
			return false;
		}
		previous = e.hash;
	}
	s_packFile = file;
	s_packEntries.swap(entries);
	std::setvbuf(s_packFile, nullptr, _IOFBF, 64 * 1024);
	return true;
}

bool lookupTexturePack(const char* dataDir, const char* name, PackEntry* out)
{
	if (!name || !*name || !openTexturePack(dataDir))
		return false;
	const std::uint64_t hash = pspTexturePackHash(name);
	std::size_t lo = 0, hi = s_packEntries.size();
	while (lo < hi)
	{
		const std::size_t mid = lo + (hi - lo) / 2;
		if (s_packEntries[mid].hash < hash)
			lo = mid + 1;
		else
			hi = mid;
	}
	if (lo >= s_packEntries.size() || s_packEntries[lo].hash != hash)
		return false;
	if (out)
		*out = s_packEntries[lo];
	return true;
}
}

bool texImportPacked(PlatformTexture* texture, const char* dataDir, const char* name)
{
	if (!texture || !dataDir || !name)
		return false;
	s_packLock.lock();
	PackEntry entry{};
	bool ok = false;
	if (lookupTexturePack(dataDir, name, &entry)
		&& std::fseek(s_packFile, static_cast<long>(entry.offset), SEEK_SET) == 0)
	{
		unsigned char headerBytes[ptx1::kHeaderBytes];
		ptx1::Header header;
		if (std::fread(headerBytes, 1, sizeof(headerBytes), s_packFile) == sizeof(headerBytes)
			&& ptx1::decodeHeader(headerBytes, sizeof(headerBytes), header)
			&& entry.size == ptx1::kHeaderBytes + header.payload)
		{
			void* pixels = memalign(16, header.payload);
			if (pixels)
			{
				if (std::fseek(s_packFile, static_cast<long>(entry.offset + ptx1::kHeaderBytes), SEEK_SET) == 0
					&& std::fread(pixels, 1, header.payload, s_packFile) == header.payload)
				{
					setTexture(texture, header.format, header.width, header.height, header.stride,
						header.payload, pixels);
					ok = true;
				}
				else
					std::free(pixels);
			}
		}
	}
	s_packLock.unlock();
	return ok;
}

bool texPackedSize(size_t* payloadBytes, const char* dataDir, const char* name)
{
	if (!payloadBytes || !dataDir || !name)
		return false;
	s_packLock.lock();
	PackEntry entry{};
	const bool ok = lookupTexturePack(dataDir, name, &entry) && entry.size >= ptx1::kHeaderBytes;
	if (ok)
		*payloadBytes = entry.size - ptx1::kHeaderBytes;
	s_packLock.unlock();
	return ok;
}

void pspTexturePackRelease()
{
	s_packLock.lock();
	if (s_packFile)
		std::fclose(s_packFile);
	s_packFile = nullptr;
	// The first size lookup can allocate the index inside a cell scope. Release its
	// capacity now so it cannot split the cell arena until the next pack is opened.
	std::vector<PackEntry>().swap(s_packEntries);
	s_packTried = false;
	s_packLock.unlock();
}

bool texImportMemory(PlatformTexture* texture, const void* bytes, size_t size)
{
	if (!texture || !bytes || size < ptx1::kHeaderBytes)
		return false;
	const unsigned char* data = static_cast<const unsigned char*>(bytes);
	ptx1::Header header;
	if (!ptx1::decodeHeader(data, size, header)
		|| size != ptx1::kHeaderBytes + static_cast<size_t>(header.payload))
		return false;
	return allocateTexture(texture, header.format, header.width, header.height, header.stride,
		header.payload, data + ptx1::kHeaderBytes);
}

bool texImportFile(PlatformTexture* texture, const char* path)
{
	if (!texture || !path)
		return false;
	FILE* file = std::fopen(path, "rb");
	if (!file)
		return false;
	unsigned char bytes[ptx1::kHeaderBytes];
	ptx1::Header header;
	if (std::fread(bytes, 1, sizeof(bytes), file) != sizeof(bytes)
		|| !ptx1::decodeHeader(bytes, sizeof(bytes), header))
	{
		std::fclose(file);
		return false;
	}
	void* pixels = memalign(16, header.payload);
	if (!pixels)
	{
		std::fclose(file);
		return false;
	}
	const bool readOk = std::fread(pixels, 1, header.payload, file) == header.payload && std::fgetc(file) == EOF;
	std::fclose(file);
	if (!readOk)
	{
		std::free(pixels);
		return false;
	}
	setTexture(texture, header.format, header.width, header.height, header.stride, header.payload, pixels);
	return true;
}
