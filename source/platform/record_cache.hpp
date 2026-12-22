#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>

#include "platform/record_store.hpp"

// Bounded in-memory cache over RecordStore (P0-A prototype, not wired into GameData/World yet). Records are loaded
// on demand, tracked by byte budget, and evicted LRU only when unpinned; pin/unpin are by id (callers must not retain
// pointers across cache mutations).
class RecordCache
{
public:
	bool open(const std::string& path, std::size_t maxBytes);
	void clear();
	const std::string* get(const std::string& id);
	bool pin(const std::string& id);
	void unpin(const std::string& id);
	std::size_t bytes() const { return bytes_; }
	std::size_t maxBytes() const { return maxBytes_; }
	std::size_t size() const { return entries_.size(); }
	std::size_t evictions() const { return evictions_; }
	std::size_t misses() const { return misses_; }
	std::size_t loads() const { return loads_; }

private:
	struct Entry
	{
		std::string json;
		std::size_t bytes = 0;
		uint32_t pins = 0;
		uint64_t tick = 0;
	};
	bool load(const std::string& id, bool pinIt);
	bool evictOne();
	RecordStore store_;
	std::unordered_map<std::string, Entry> entries_;
	std::size_t maxBytes_ = 0;
	std::size_t bytes_ = 0;
	std::size_t evictions_ = 0;
	std::size_t misses_ = 0;
	std::size_t loads_ = 0;
	uint64_t tick_ = 0;
};
