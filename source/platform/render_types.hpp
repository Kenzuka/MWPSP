#pragma once

#include <cstdint>

#if defined(PSP)
// CPU-side resource descriptor for a PSP GE texture. The PSP renderer owns the
// allocation and pixel-format policy; shared state only carries the resource.
struct PlatformTexture
{
	void* data = nullptr;
	void* palette = nullptr;     // indexed textures: the 256 RGBA8888 entries, inside the same block as data
	std::uint16_t width = 0, height = 0, stride = 0;
	std::uint8_t format = 0, mipLevels = 0;
	bool ownsData = false;
	bool swizzled = false;       // GE swizzled layout (16-byte x 8-row blocks): linear main-RAM textures are far slower
};

struct C3D_Mtx;
struct C3D_RenderTarget;

struct RenderCamera
{
	float pos[3];
	float yaw, pitch;
};
#else
#include <citro3d.h>
using PlatformTexture = C3D_Tex;

struct RenderCamera
{
	float pos[3];
	float yaw, pitch;
};
#endif
