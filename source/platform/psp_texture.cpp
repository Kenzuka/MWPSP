#include "platform/linear.hpp"

#include <pspgu.h>
#include <pspkernel.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <malloc.h>

#include "platform/ptx1_format.hpp"

namespace
{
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
