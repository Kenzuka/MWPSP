#include "platform/record_store.hpp"

#include <cstdio>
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
	const unsigned int payloadOffset = 20 + [&] {
		unsigned int n = 0;
		for (auto& r : records) n += 4 + (unsigned int)r.first.size() + 20;
		return n;
	}();
	for (auto& r : records)
	{
		std::string raw = r.second;
		uLongf bound = compressBound((uLong)raw.size());
		std::vector<unsigned char> blob(bound);
		uLongf clen = bound;
		if (compress2(blob.data(), &clen, reinterpret_cast<const Bytef*>(raw.data()), (uLong)raw.size(), 6) != Z_OK)
			std::abort();
		blob.resize(clen);
		pu32(index, (unsigned int)r.first.size());
		index.insert(index.end(), r.first.begin(), r.first.end());
		pu32(index, payloadOffset + (unsigned int)payload.size());
		pu32(index, (unsigned int)blob.size());
		uLong crc = crc32(0L, Z_NULL, 0);
		crc = crc32(crc, blob.data(), (uInt)blob.size());
		pu32(index, (unsigned int)crc);
		pu32(index, (unsigned int)raw.size());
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

int main(int argc, char** argv)
{
	if (argc == 3)
	{
		RecordStore s;
		std::string out;
		if (!s.open(argv[1]) || !s.read(argv[2], out))
			return 1;
		std::fwrite(out.data(), 1, out.size(), stdout);
		return 0;
	}

	char dir[] = "/tmp/mwpsp-record-store-XXXXXX";
	if (!mkdtemp(dir)) return 1;
	const std::string path = std::string(dir) + "/records.mwrs";
	writeStore(path, {
		{"arrille", "{\"id\":\"arrille\",\"name\":\"Arrille\"}"},
		{"Iron_Dagger", "{\"id\":\"Iron_Dagger\",\"name\":\"Iron Dagger\"}"},
		{"misc_lw_platter", "{\"id\":\"misc_lw_platter\",\"name\":\"Limeware Platter\"}"},
	});
	RecordStore s;
	CHECK(s.open(path));
	CHECK(s.count() == 3);
	CHECK(s.contains("Iron_Dagger") && s.contains("misc_lw_platter") && !s.contains("missing"));
	std::string out;
	CHECK(s.read("iron_dagger", out) && out == "{\"id\":\"Iron_Dagger\",\"name\":\"Iron Dagger\"}");
	CHECK(s.read("MISC_LW_PLATTER", out) && out.find("Limeware") != std::string::npos);
	CHECK(!s.read("missing", out));
	RecordStore moved(std::move(s));
	CHECK(!s.isOpen());
	CHECK(moved.isOpen() && moved.count() == 3 && moved.read("arrille", out));
	RecordStore assigned;
	assigned = std::move(moved);
	CHECK(!moved.isOpen() && assigned.read("iron_dagger", out));
	assigned.close();
	s.open(path);
	s.close();
	CHECK(!s.open(std::string(dir) + "/absent.mwrs"));
	// Truncated file rejected.
	FILE* f = std::fopen(path.c_str(), "rb");
	std::vector<unsigned char> bytes;
	if (f)
	{
		std::fseek(f, 0, SEEK_END);
		long n = std::ftell(f);
		std::fseek(f, 0, SEEK_SET);
		bytes.resize((size_t)n);
		if (std::fread(bytes.data(), 1, bytes.size(), f) != bytes.size()) std::abort();
		std::fclose(f);
	}
	const std::string truncated = std::string(dir) + "/short.mwrs";
	f = std::fopen(truncated.c_str(), "wb");
	if (f) { std::fwrite(bytes.data(), 1, bytes.size() - 3, f); std::fclose(f); }
	CHECK(!s.open(truncated));
	// Corrupt payload checksum rejected.
	RecordStore good;
	CHECK(good.open(path));
	// Flip one payload byte in-place.
	bytes.back() ^= 0xFF;
	f = std::fopen(path.c_str(), "wb");
	if (f) { std::fwrite(bytes.data(), 1, bytes.size(), f); std::fclose(f); }
	RecordStore bad;
	CHECK(bad.open(path));
	CHECK(!bad.read("arrille", out) || !bad.read("misc_lw_platter", out));
	// Duplicate/unsorted index rejected.
	const std::string unsorted = std::string(dir) + "/unsorted.mwrs";
	writeStore(unsorted, {{"zeta", "{}"}, {"alpha", "{}"}});
	RecordStore u;
	CHECK(!u.open(unsorted));
	std::remove(path.c_str()); std::remove(truncated.c_str()); std::remove(unsorted.c_str()); rmdir(dir);
	if (failures == 0)
		std::puts("PASS: PSP record store reader");
	return failures != 0;
}
