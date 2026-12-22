#include "platform/record_cache.hpp"

namespace
{
std::string lowerAscii(const std::string& s)
{
	std::string out(s);
	for (char& c : out)
		if (c >= 'A' && c <= 'Z')
			c = static_cast<char>(c - 'A' + 'a');
	return out;
}

std::size_t entryBytes(const std::string& key, const std::string& json)
{
	return key.size() + json.size() + sizeof(std::size_t) * 2 + sizeof(uint32_t) + sizeof(uint64_t);
}
}

void RecordCache::clear()
{
	entries_.clear();
	bytes_ = 0;
	evictions_ = 0;
	misses_ = 0;
	loads_ = 0;
	tick_ = 0;
	store_.close();
	maxBytes_ = 0;
}

bool RecordCache::open(const std::string& path, std::size_t maxBytes)
{
	clear();
	if (!store_.open(path))
		return false;
	maxBytes_ = maxBytes;
	return true;
}

bool RecordCache::evictOne()
{
	auto victim = entries_.end();
	for (auto it = entries_.begin(); it != entries_.end(); ++it)
	{
		if (it->second.pins != 0)
			continue;
		if (victim == entries_.end() || it->second.tick < victim->second.tick)
			victim = it;
	}
	if (victim == entries_.end())
		return false;
	bytes_ -= victim->second.bytes;
	entries_.erase(victim);
	++evictions_;
	return true;
}

bool RecordCache::load(const std::string& id, bool pinIt)
{
	const std::string key = lowerAscii(id);
	auto it = entries_.find(key);
	if (it != entries_.end())
	{
		if (pinIt)
			++it->second.pins;
		it->second.tick = ++tick_;
		return true;
	}
	++misses_;
	std::string json;
	if (!store_.read(key, json))
		return false;
	++loads_;
	const std::size_t need = entryBytes(key, json);
	if (need > maxBytes_ || (json.size() > 0x7fffffff))
		return false;
	while (bytes_ + need > maxBytes_)
		if (!evictOne())
			return false;
	Entry e;
	e.json = std::move(json);
	e.bytes = need;
	e.pins = pinIt ? 1 : 0;
	e.tick = ++tick_;
	bytes_ += need;
	entries_.emplace(key, std::move(e));
	return true;
}

const std::string* RecordCache::get(const std::string& id)
{
	if (!load(id, false))
		return nullptr;
	return &entries_[lowerAscii(id)].json;
}

bool RecordCache::pin(const std::string& id)
{
	return load(id, true);
}

void RecordCache::unpin(const std::string& id)
{
	auto it = entries_.find(lowerAscii(id));
	if (it != entries_.end() && it->second.pins > 0)
		--it->second.pins;
}
