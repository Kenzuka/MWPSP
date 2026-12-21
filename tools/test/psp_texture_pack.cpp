// Host test for the optional packed PTX1 archive used by the PSP texture cache.
#include "platform/psp_texture_pack.hpp"
#include "platform/linear.hpp"
#include "platform/ptx1_format.hpp"

#include <pspgu.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

static int failures;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); ++failures; } } while (0)

unsigned int g_testCacheWritebacks;
unsigned int g_testCacheWritebackBytes;

static void w16(unsigned char* p, unsigned int off, unsigned int v)
{
	p[off] = static_cast<unsigned char>(v); p[off + 1] = static_cast<unsigned char>(v >> 8);
}
static void w32(unsigned char* p, unsigned int off, unsigned int v)
{
	for (int i = 0; i < 4; ++i) p[off + i] = static_cast<unsigned char>(v >> (i * 8));
}
static std::vector<unsigned char> ptx565()
{
	std::vector<unsigned char> b(ptx1::kHeaderBytes + 8, 0);
	std::memcpy(b.data(), "PTX1", 4); w16(b.data(), 4, ptx1::kVersion); b[6] = ptx1::kRgb565;
	w16(b.data(), 8, 2); w16(b.data(), 10, 2); w16(b.data(), 12, 2); w32(b.data(), 16, 8);
	for (int i = 0; i < 8; ++i) b[ptx1::kHeaderBytes + i] = static_cast<unsigned char>(i + 1);
	return b;
}
static std::vector<unsigned char> ptxIndexed()
{
	const unsigned int pal = ptx1::paletteOffset(2, 2);
	std::vector<unsigned char> b(ptx1::kHeaderBytes + pal + ptx1::kPaletteBytes, 0);
	std::memcpy(b.data(), "PTX1", 4); w16(b.data(), 4, ptx1::kVersion); b[6] = ptx1::kIndexed8;
	w16(b.data(), 8, 2); w16(b.data(), 10, 2); w16(b.data(), 12, 2); w32(b.data(), 16, pal + ptx1::kPaletteBytes);
	for (int i = 0; i < 4; ++i) b[ptx1::kHeaderBytes + i] = static_cast<unsigned char>(i);
	b[ptx1::kHeaderBytes + pal] = 0x5A;
	return b;
}
static void writeFile(const std::string& path, const void* data, size_t size)
{
	FILE* f = std::fopen(path.c_str(), "wb");
	if (f) { std::fwrite(data, 1, size, f); std::fclose(f); }
}

int main()
{
	char dirTemplate[] = "/tmp/mwpsp-texpack-XXXXXX";
	const char* dir = mkdtemp(dirTemplate);
	if (!dir) return 1;
	const std::string root = dir;
	const std::vector<unsigned char> a = ptx565(), b = ptxIndexed();
	const char* names[2] = { "tx_pack_a.ptx", "tx_pack_b.ptx" };
	const std::vector<unsigned char>* datas[2] = { &a, &b };
	struct { std::uint64_t h; const char* n; const std::vector<unsigned char>* d; } rec[2];
	for (int i = 0; i < 2; ++i) { rec[i].h = pspTexturePackHash(names[i]); rec[i].n = names[i]; rec[i].d = datas[i]; }
	if (rec[1].h < rec[0].h) std::swap(rec[0], rec[1]);
	const std::uint32_t tableEnd = 16 + 16 * 2;
	const std::uint32_t off0 = (tableEnd + 15) & ~15u;
	const std::uint32_t off1 = (off0 + static_cast<std::uint32_t>(rec[0].d->size()) + 15) & ~15u;
	const std::uint32_t total = off1 + static_cast<std::uint32_t>(rec[1].d->size());
	std::vector<unsigned char> pack(total, 0);
	std::memcpy(pack.data(), "MWPK", 4); w32(pack.data(), 4, 1); w32(pack.data(), 8, 2); w32(pack.data(), 12, 0);
	for (int i = 0; i < 2; ++i)
	{
		const std::uint32_t at = 16 + 16 * i;
		w32(pack.data(), at, static_cast<unsigned int>(rec[i].h));
		w32(pack.data(), at + 4, static_cast<unsigned int>(rec[i].h >> 32));
		w32(pack.data(), at + 8, i == 0 ? off0 : off1);
		w32(pack.data(), at + 12, static_cast<unsigned int>(rec[i].d->size()));
	}
	std::memcpy(pack.data() + off0, rec[0].d->data(), rec[0].d->size());
	std::memcpy(pack.data() + off1, rec[1].d->data(), rec[1].d->size());

	// No pack: lookup fails, file fallback is caller's job.
	PlatformTexture tex{};
	CHECK(!texImportPacked(&tex, root.c_str(), "tx_pack_a.ptx"));
	CHECK(!texPackedSize(nullptr, root.c_str(), "tx_pack_a.ptx"));

	writeFile(root + "/tex.pak", pack.data(), pack.size());
	pspTexturePackRelease();     // forget the earlier absent-pack probe
	size_t size = 0;
	CHECK(texPackedSize(&size, root.c_str(), "tx_pack_a.ptx") && size == a.size() - ptx1::kHeaderBytes);
	CHECK(texPackedSize(&size, root.c_str(), "tx_pack_b.ptx") && size == b.size() - ptx1::kHeaderBytes);
	CHECK(!texPackedSize(&size, root.c_str(), "missing.ptx"));

	texImportPacked(&tex, root.c_str(), "tx_pack_a.ptx");
	CHECK(tex.data != nullptr && tex.width == 2 && tex.height == 2 && tex.format == GU_PSM_5650 && tex.ownsData);
	if (tex.data)
	{
		CHECK(std::memcmp(tex.data, a.data() + ptx1::kHeaderBytes, 8) == 0);
		std::free(tex.data);
	}
	tex = PlatformTexture{};
	texImportPacked(&tex, root.c_str(), "tx_pack_b.ptx");
	CHECK(tex.data != nullptr && tex.format == GU_PSM_T8 && tex.palette != nullptr);
	if (tex.palette)
	{
		CHECK(*static_cast<unsigned char*>(tex.palette) == 0x5A);
		std::free(tex.data);
	}
	// A corrupt header in the pack is refused; the caller then falls back to the sharded file.
	pack[0] = 'X';
	writeFile(root + "/tex.pak", pack.data(), pack.size());
	pspTexturePackRelease();
	tex = PlatformTexture{};
	CHECK(!texImportPacked(&tex, root.c_str(), "tx_pack_a.ptx"));
	pspTexturePackRelease();
	CHECK(!texImportPacked(&tex, root.c_str(), "tx_pack_a.ptx"));  // negative result is cached until release
	if (!failures)
		std::printf("PSP texture pack: PASS\n");
	return failures != 0;
}
