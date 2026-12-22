#include "platform/record_cache.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unistd.h>
#include <vector>

#include <zlib.h>

static int failures;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); ++failures; } } while (0)

static void pu32(std::vector<unsigned char>& b, unsigned int v)
{
	for (int i = 0; i < 4; ++i) b.push_back(static_cast<unsigned char>(v >> (i * 8)));
}

static void writeStore(const std::string& path, const std::vector<std::pair<std::string, std::string>>& records)
{
	std::vector<unsigned char> index, payload;
	unsigned int indexBytes = 0;
	for (auto& r : records) indexBytes += 4 + (unsigned int)r.first.size() + 20;
	const unsigned int payloadOffset = 20 + indexBytes;
	for (auto& r : records)
	{
		uLongf bound = compressBound((uLong)r.second.size());
		std::vector<unsigned char> blob(bound);
		uLongf clen = bound;
		if (compress2(blob.data(), &clen, reinterpret_cast<const Bytef*>(r.second.data()), (uLong)r.second.size(), 6) != Z_OK)
			std::abort();
		blob.resize(clen);
		pu32(index, (unsigned int)r.first.size());
		index.insert(index.end(), r.first.begin(), r.first.end());
		pu32(index, payloadOffset + (unsigned int)payload.size());
		pu32(index, (unsigned int)blob.size());
		uLong crc = crc32(0L, Z_NULL, 0);
		crc = crc32(crc, blob.data(), (uInt)blob.size());
		pu32(index, (unsigned int)crc);
		pu32(index, (unsigned int)r.second.size());
		pu32(index, 0);
		payload.insert(payload.end(), blob.begin(), blob.end());
	}
	std::vector<unsigned char> data;
	data.insert(data.end(), {'M', 'W', 'R', 'S'});
	pu32(data, 1); pu32(data, (unsigned int)records.size()); pu32(data, 20); pu32(data, payloadOffset);
	data.insert(data.end(), index.begin(), index.end());
	data.insert(data.end(), payload.begin(), payload.end());
	FILE* f = std::fopen(path.c_str(), "wb");
	if (!f) std::abort();
	if (std::fwrite(data.data(), 1, data.size(), f) != data.size()) std::abort();
	std::fclose(f);
}

int main()
{
	char dir[] = "/tmp/mwpsp-record-cache-XXXXXX";
	if (!mkdtemp(dir)) return 1;
	const std::string path = std::string(dir) + "/records.mwrs";
	writeStore(path, {
		{"a", "{\"name\":\"AaAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA\"}"},
		{"b", "{\"name\":\"BbBBBBBBBBBBBBBBBBBBBBBBBBBBBB\"}"},
		{"c", "{\"name\":\"CcCCCCCCCCCCCCCCCCCCCCCCCCCCCC\"}"},
	});
	RecordCache cache;
	// Each entry is ~50 bytes; room for two entries only.
	CHECK(cache.open(path, 160));
	const std::string* a = cache.get("A");
	CHECK(a != nullptr && a->find("Aa") != std::string::npos);
	CHECK(cache.get("b") != nullptr);
	CHECK(cache.size() == 2);
	CHECK(cache.pin("a"));
	CHECK(cache.get("c") != nullptr);       // evicts b (LRU unpinned), keeps pinned a
	CHECK(cache.size() == 2);
	CHECK(cache.get("a") != nullptr && cache.get("a")->find("Aa") != std::string::npos);
	CHECK(cache.get("b") != nullptr);       // b reloads, evicts c (a pinned)
	CHECK(cache.evictions() >= 2);
	// Pin both entries; loading a third must fail without evicting pinned records.
	CHECK(cache.pin("b"));
	CHECK(cache.get("c") == nullptr);
	CHECK(cache.size() == 2);
	cache.unpin("a");
	CHECK(cache.get("c") != nullptr);       // now evicts unpinned a
	CHECK(cache.get("a") != nullptr);       // a reloads, evicting unpinned c; b stays pinned
	CHECK(cache.size() == 2);
	// Clear/unopen.
	cache.clear();
	CHECK(cache.size() == 0 && cache.bytes() == 0);
	CHECK(!cache.get("a"));
	CHECK(!cache.open(std::string(dir) + "/absent.mwrs", 100));
	std::remove(path.c_str()); rmdir(dir);
	if (failures == 0)
		std::puts("PASS: PSP record cache pinning and eviction");
	return failures != 0;
}
