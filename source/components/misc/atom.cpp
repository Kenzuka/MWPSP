#include "components/misc/atom.hpp"

#include <cstdlib>
#include <cstring>
#include <cstdint>

#include "platform/mutex.hpp"

namespace
{
// Texts are copied into blocks of this size (a longer one gets a block of its own). Big blocks on
// purpose: each is pinned for the run, and a new one is born exactly while a new area's cells parse —
// the fewer and larger they are, the fewer cuts they leave in the heap. 64 KB keeps the per-block
// tail slack small on the PSP heap.
const size_t kBlock = 64 * 1024;

PlatformMutex s_lock("MWPSP atom pool");
// Open-addressed table of interned strings (nullptr = empty slot). The strings themselves stay in the
// blocks above; a slot is only a 4-byte pointer, so this avoids the per-entry node allocation of an
// unordered_set (hundreds of KB on the 18 MB PSP heap).
const char** s_table = nullptr;
size_t s_capacity = 0, s_count = 0;
char* s_block = nullptr;
size_t s_left = 0, s_bytes = 0;

uint32_t hashString(const char* s, size_t n)
{
	uint32_t h = 2166136261u;
	for (size_t i = 0; i < n; ++i)
	{
		h ^= static_cast<unsigned char>(s[i]);
		h *= 16777619u;
	}
	return h;
}

const char* tableFind(const char* s, size_t n)
{
	if (!s_table || !s_capacity)
		return nullptr;
	size_t mask = s_capacity - 1;
	size_t at = hashString(s, n) & mask;
	for (size_t probe = 0; probe < s_capacity; ++probe)
	{
		const char* p = s_table[at];
		if (!p)
			return nullptr;
		if (strlen(p) == n && memcmp(p, s, n) == 0)
			return p;
		at = (at + 1) & mask;
	}
	return nullptr;
}

bool tableGrow()
{
	size_t next = s_capacity ? s_capacity * 2 : 16384;
	const char** fresh = (const char**)calloc(next, sizeof(const char*));
	if (!fresh)
		return false;
	size_t mask = next - 1;
	for (size_t i = 0; i < s_capacity; ++i)
	{
		const char* p = s_table[i];
		if (!p)
			continue;
		size_t n = strlen(p);
		size_t at = hashString(p, n) & mask;
		while (fresh[at])
			at = (at + 1) & mask;
		fresh[at] = p;
	}
	free(s_table);
	s_table = fresh;
	s_capacity = next;
	return true;
}

bool tableInsert(const char* p)
{
	if (!s_capacity || (s_count + 1) * 10 >= s_capacity * 7)
	{
		if (!tableGrow())
			return false;
	}
	size_t n = strlen(p);
	size_t mask = s_capacity - 1;
	size_t at = hashString(p, n) & mask;
	while (s_table[at])
	{
		if (s_table[at] == p)
			return true;
		at = (at + 1) & mask;
	}
	s_table[at] = p;
	++s_count;
	return true;
}

const char* copyIn(const char* s, size_t n)
{
	char* out;
	if (n + 1 > kBlock / 4)
		out = (char*)malloc(n + 1);
	else
	{
		if (n + 1 > s_left)
		{
			s_block = (char*)malloc(kBlock);
			s_left = s_block ? kBlock : 0;
		}
		out = s_block;
		if (out)
		{
			s_block += n + 1;
			s_left -= n + 1;
		}
	}
	if (!out)
		return "";
	memcpy(out, s, n);
	out[n] = 0;
	s_bytes += n + 1;
	return out;
}
}

const char* Atom::intern(const char* s, size_t n)
{
	if (n == 0)
		return "";
	s_lock.lock();
	const char* p = tableFind(s, n);
	if (!p)
	{
		p = copyIn(s, n);
		if (*p)
			tableInsert(p);
	}
	s_lock.unlock();
	return p;
}

const char* Atom::existing(const char* s, size_t n)
{
	if (n == 0)
		return "";
	s_lock.lock();
	const char* p = tableFind(s, n);
	s_lock.unlock();
	return p;
}

Atom Atom::stored(const std::string& s)
{
	if (s.empty())
		return Atom();
	s_lock.lock();
	const char* p = copyIn(s.data(), s.size());
	s_lock.unlock();
	return Atom(p, 0);
}

size_t Atom::poolBytes()
{
	return s_bytes;
}

size_t Atom::tableBytes()
{
	return s_capacity * sizeof(const char*);
}

size_t Atom::tableEntries()
{
	return s_count;
}

void Atom::prefill()
{
	// Called at quiet moments (the eviction timer): the next block is taken while the heap is tidy,
	// not in the middle of a cell parse where it would land between transients and pin the hole
	s_lock.lock();
	if (s_left < 4 * 1024)
	{
		char* block = (char*)malloc(kBlock);
		if (block)
		{
			s_block = block;
			s_left = kBlock;
		}
	}
	s_lock.unlock();
}
