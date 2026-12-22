#include "platform/record_store.hpp"

#if defined(PSP)
#include "platform/cardfile.hpp"
#endif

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

char lowerChar(unsigned char c)
{
	return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : static_cast<char>(c);
}
}

RecordStore::~RecordStore()
{
	close();
}

RecordStore::RecordStore(RecordStore&& other) noexcept
{
	*this = std::move(other);
}

RecordStore& RecordStore::operator=(RecordStore&& other) noexcept
{
	if (this != &other)
	{
		close();
		file_ = other.file_;
		other.file_ = nullptr;
		path_ = std::move(other.path_);
		open_ = other.open_;
		other.open_ = false;
		index_ = std::move(other.index_);
		entries_ = std::move(other.entries_);
		payloadOffset_ = other.payloadOffset_;
		fileSize_ = other.fileSize_;
		other.payloadOffset_ = 0;
		other.fileSize_ = 0;
	}
	return *this;
}

void RecordStore::close()
{
	if (file_)
		std::fclose(file_);
	file_ = nullptr;
	path_.clear();
	open_ = false;
	entries_.clear();
	index_.clear();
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
	// Keep only the concatenated ids (24 bytes less per entry than the on-disk index, whose metadata is copied into
	// Entry): the compact runtime index is what lets a full-island store stay well under a megabyte.
	std::vector<unsigned char> idBytes;
	idBytes.reserve(indexBytes / 2);
	std::size_t pos = 0;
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
		e.idOffset = static_cast<uint32_t>(idBytes.size());
		e.idLength = idLen;
		// validate the index is strictly sorted by lowercase id
		if (i > 0)
		{
			const Entry& prev = entries.back();
			const uint32_t n = prev.idLength < idLen ? prev.idLength : idLen;
			int cmp = 0;
			for (uint32_t k = 0; k < n && cmp == 0; ++k)
			{
				const char a = lowerChar(idBytes[prev.idOffset + k]);
				const char b = lowerChar(index[pos + k]);
				cmp = a < b ? -1 : a > b ? 1 : 0;
			}
			if (cmp == 0)
				cmp = prev.idLength < idLen ? -1 : prev.idLength > idLen ? 1 : 0;
			if (cmp >= 0)
			{
				std::fclose(f);
				return false;
			}
		}
		idBytes.insert(idBytes.end(), index.begin() + pos, index.begin() + pos + idLen);
		pos += idLen;
		e.offset = readU32(index.data() + pos);
		e.length = readU32(index.data() + pos + 4);
		e.crc = readU32(index.data() + pos + 8);
		e.rawLength = readU32(index.data() + pos + 12);
		const uint32_t reserved = readU32(index.data() + pos + 16);
		pos += 20;
		if (reserved != 0 || e.rawLength > (16u << 20) || e.offset < payloadOffset
			|| static_cast<uint64_t>(e.offset) + e.length > static_cast<uint64_t>(end))
		{
			std::fclose(f);
			return false;
		}
		entries.push_back(e);
	}
	if (pos != index.size())
	{
		std::fclose(f);
		return false;
	}
#if defined(PSP)
	std::fclose(f);
	file_ = nullptr;
	path_ = path;
#else
	file_ = f;
#endif
	open_ = true;
	index_ = std::move(idBytes);
	entries_ = std::move(entries);
	payloadOffset_ = payloadOffset;
	fileSize_ = static_cast<uint64_t>(end);
	return true;
}

int RecordStore::compareLower(uint32_t index, const std::string& lowerKey) const
{
	const Entry& e = entries_[index];
	const std::size_t n = e.idLength < lowerKey.size() ? e.idLength : lowerKey.size();
	const unsigned char* id = index_.data() + e.idOffset;
	for (std::size_t k = 0; k < n; ++k)
	{
		const char a = lowerChar(id[k]);
		const char b = lowerKey[k];
		if (a != b)
			return a < b ? -1 : 1;
	}
	return e.idLength < lowerKey.size() ? -1 : e.idLength > lowerKey.size() ? 1 : 0;
}

bool RecordStore::contains(const std::string& id) const
{
	if (!open_)
		return false;
	const std::string key = lowerAscii(id);
	std::size_t lo = 0, hi = entries_.size();
	while (lo < hi)
	{
		const std::size_t mid = lo + (hi - lo) / 2;
		if (compareLower(static_cast<uint32_t>(mid), key) < 0)
			lo = mid + 1;
		else
			hi = mid;
	}
	return lo < entries_.size() && compareLower(static_cast<uint32_t>(lo), key) == 0;
}

bool RecordStore::read(const std::string& id, std::string& out) const
{
	if (!open_)
		return false;
	const std::string key = lowerAscii(id);
	std::size_t lo = 0, hi = entries_.size();
	while (lo < hi)
	{
		const std::size_t mid = lo + (hi - lo) / 2;
		if (compareLower(static_cast<uint32_t>(mid), key) < 0)
			lo = mid + 1;
		else
			hi = mid;
	}
	if (lo >= entries_.size() || compareLower(static_cast<uint32_t>(lo), key) != 0)
		return false;
	const Entry& e = entries_[lo];
	if (e.offset < payloadOffset_ || static_cast<uint64_t>(e.offset) + e.length > fileSize_ || e.length > (16u << 20))
		return false;
	std::vector<unsigned char> blob(e.length);
#if defined(PSP)
	if (!cardFileReadAt(path_.c_str(), e.offset, blob.data(), blob.size()))
		return false;
#else
	if (e.offset > static_cast<uint32_t>(std::numeric_limits<long>::max()))
		return false;
	if (std::fseek(file_, static_cast<long>(e.offset), SEEK_SET) != 0)
		return false;
	if (!readExact(file_, blob.data(), blob.size()))
		return false;
#endif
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
