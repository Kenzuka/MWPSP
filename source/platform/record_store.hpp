#pragma once

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

// Standalone reader for the proposed P0-A random-access record store ("MWRS" v1; tools/convert/recordstore.py).
// Not wired into GameData/World yet: this is the runtime-side format prototype with bounds/checksum validation.
// The index stays in its compact on-disk bytes (entry metadata is 24 bytes; no per-id std::string allocations), so a
// full-island index (9,972 objects + 2,885 actors) costs well under a megabyte rather than the resident 11 MB tables.
// One instance is not thread-safe; callers must serialize access (or give each worker its own).
class RecordStore
{
public:
	RecordStore() = default;
	~RecordStore();
	RecordStore(const RecordStore&) = delete;
	RecordStore& operator=(const RecordStore&) = delete;
	RecordStore(RecordStore&& other) noexcept;
	RecordStore& operator=(RecordStore&& other) noexcept;
	bool open(const std::string& path);
	void close();
	bool isOpen() const { return file_ != nullptr; }
	std::size_t count() const { return entries_.size(); }

	// Case-insensitive id lookup. Returns the decompressed JSON/bytes (validated against raw length and CRC32).
	bool read(const std::string& id, std::string& out) const;

private:
	struct Entry
	{
		uint32_t idOffset = 0;
		uint32_t idLength = 0;
		uint32_t offset = 0;
		uint32_t length = 0;
		uint32_t crc = 0;
		uint32_t rawLength = 0;
	};
	int compareLower(uint32_t index, const std::string& lowerKey) const;
	FILE* file_ = nullptr;
	std::vector<unsigned char> index_;
	std::vector<Entry> entries_;
	uint32_t payloadOffset_ = 0;
	uint64_t fileSize_ = 0;
};
