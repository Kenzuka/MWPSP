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
void setTexture(PlatformTexture* texture, unsigned int format, unsigned int width, unsigned int height,
	unsigned int stride, unsigned int payload, void* data)
{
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
