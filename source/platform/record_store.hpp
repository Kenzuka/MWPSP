#pragma once

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

// Standalone reader for the proposed P0-A random-access record store ("MWRS" v1; tools/convert/recordstore.py).
// Not wired into GameData/World yet: this is the runtime-side format prototype with bounds/checksum validation.
// One instance is not thread-safe; callers must serialize access (or give each worker its own).
class RecordStore
{
public:
	bool open(const std::string& path);
	void close();
	bool isOpen() const { return file_ != nullptr; }
	std::size_t count() const { return entries_.size(); }

	// Case-insensitive id lookup. Returns the decompressed JSON/bytes (validated against raw length and CRC32).
	bool read(const std::string& id, std::string& out) const;

private:
	struct Entry
	{
		std::string id;
		std::string lower;
		uint32_t offset = 0;
		uint32_t length = 0;
		uint32_t crc = 0;
		uint32_t rawLength = 0;
	};
	FILE* file_ = nullptr;
	std::vector<Entry> entries_;
	uint32_t payloadOffset_ = 0;
	uint64_t fileSize_ = 0;
};
