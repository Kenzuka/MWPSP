#include "platform/record_store.hpp"

#include <cstring>
#include <limits>

#include <zlib.h>

namespace
{
bool readExact(FILE* f, void* out, std::size_t n)
{
	return n == 0 || std::fread(out, 1, n, f) == n;
}

uint32_t readU32(const unsigned char* p)
{
	return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8)
		| (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

std::string lowerAscii(const std::string& s)
{
	std::string out(s);
	for (char& c : out)
		if (c >= 'A' && c <= 'Z')
			c = static_cast<char>(c - 'A' + 'a');
	return out;
}
}

void RecordStore::close()
{
	if (file_)
		std::fclose(file_);
	file_ = nullptr;
	entries_.clear();
	payloadOffset_ = 0;
	fileSize_ = 0;
}

bool RecordStore::open(const std::string& path)
{
	close();
	FILE* f = std::fopen(path.c_str(), "rb");
	if (!f)
		return false;
	if (std::fseek(f, 0, SEEK_END) != 0)
	{
		std::fclose(f);
		return false;
	}
	const long end = std::ftell(f);
	if (end < 20 || std::fseek(f, 0, SEEK_SET) != 0)
	{
		std::fclose(f);
		return false;
	}
	unsigned char header[20];
	if (!readExact(f, header, sizeof(header)) || std::memcmp(header, "MWRS", 4) != 0)
	{
		std::fclose(f);
		return false;
	}
	const uint32_t version = readU32(header + 4);
	const uint32_t count = readU32(header + 8);
	const uint32_t indexOffset = readU32(header + 12);
	const uint32_t payloadOffset = readU32(header + 16);
	if (version != 1 || indexOffset != 20 || count > 1000000u || payloadOffset < 20
		|| static_cast<uint64_t>(payloadOffset) > static_cast<uint64_t>(end))
	{
		std::fclose(f);
		return false;
	}
	const std::size_t indexBytes = payloadOffset - 20u;
	if (indexBytes > (64u << 20))
	{
		std::fclose(f);
		return false;
	}
	std::vector<unsigned char> index(indexBytes);
	if (!readExact(f, index.data(), index.size()))
	{
		std::fclose(f);
		return false;
	}
	std::vector<Entry> entries;
	entries.reserve(count);
	std::size_t pos = 0;
	std::string lastLower;
	for (uint32_t i = 0; i < count; ++i)
	{
		if (pos + 4 > index.size())
		{
			std::fclose(f);
			return false;
		}
		const uint32_t idLen = readU32(index.data() + pos);
		pos += 4;
		if (idLen == 0 || pos + idLen + 20 > index.size())
		{
			std::fclose(f);
			return false;
		}
		Entry e;
		e.id.assign(reinterpret_cast<const char*>(index.data() + pos), idLen);
		pos += idLen;
		e.lower = lowerAscii(e.id);
		e.offset = readU32(index.data() + pos);
		e.length = readU32(index.data() + pos + 4);
		e.crc = readU32(index.data() + pos + 8);
		e.rawLength = readU32(index.data() + pos + 12);
		const uint32_t reserved = readU32(index.data() + pos + 16);
		pos += 20;
		if (reserved != 0 || e.rawLength > (16u << 20) || e.lower.empty()
			|| (i && e.lower <= lastLower) || e.offset < payloadOffset
			|| static_cast<uint64_t>(e.offset) + e.length > static_cast<uint64_t>(end))
		{
			std::fclose(f);
			return false;
		}
		lastLower = e.lower;
		entries.push_back(std::move(e));
	}
	if (pos != index.size())
	{
		std::fclose(f);
		return false;
	}
	file_ = f;
	entries_ = std::move(entries);
	payloadOffset_ = payloadOffset;
	fileSize_ = static_cast<uint64_t>(end);
	return true;
}

bool RecordStore::read(const std::string& id, std::string& out) const
{
	if (!file_)
		return false;
	const std::string key = lowerAscii(id);
	std::size_t lo = 0, hi = entries_.size();
	while (lo < hi)
	{
		const std::size_t mid = lo + (hi - lo) / 2;
		if (entries_[mid].lower < key)
			lo = mid + 1;
		else
			hi = mid;
	}
	if (lo >= entries_.size() || entries_[lo].lower != key)
		return false;
	const Entry& e = entries_[lo];
	if (e.offset < payloadOffset_ || static_cast<uint64_t>(e.offset) + e.length > fileSize_ || e.length > (16u << 20))
		return false;
	if (e.offset > static_cast<uint32_t>(std::numeric_limits<long>::max()))
		return false;
	if (std::fseek(file_, static_cast<long>(e.offset), SEEK_SET) != 0)
		return false;
	std::vector<unsigned char> blob(e.length);
	if (!readExact(file_, blob.data(), blob.size()))
		return false;
	uLong crc = crc32(0L, Z_NULL, 0);
	crc = crc32(crc, blob.data(), static_cast<uInt>(blob.size()));
	if (static_cast<uint32_t>(crc) != e.crc)
		return false;
	if (e.rawLength == 0)
	{
		out.clear();
		return true;
	}
	z_stream z{};
	z.next_in = blob.data();
	z.avail_in = static_cast<uInt>(blob.size());
	out.resize(e.rawLength);
	z.next_out = reinterpret_cast<Bytef*>(&out[0]);
	z.avail_out = e.rawLength;
	if (inflateInit(&z) != Z_OK)
		return false;
	const int rc = inflate(&z, Z_FINISH);
	const uLong produced = z.total_out;
	inflateEnd(&z);
	if (rc != Z_STREAM_END || produced != e.rawLength)
		return false;
	return true;
}
