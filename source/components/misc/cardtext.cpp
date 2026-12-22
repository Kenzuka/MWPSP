#include "components/misc/cardtext.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <utility>
#include <vector>

#include "components/misc/atom.hpp"
#include "components/debug/log.hpp"
#include "components/misc/types.hpp"
#include "platform/mutex.hpp"
#include "platform/paths.hpp"
#if defined(PSP)
#include "platform/cardfile.hpp"
#endif

namespace
{
const std::string kPath = platformCachePath("texts.bin");
// The header: "MWTX", the format, where the texts end, the 64-bit hash of all of them. Each text after it is its
// length (4 bytes) and its bytes; a CardText is where that length starts (never 0: the header is there)
const uint32_t kVersion = 1;
const uint32_t kHeader = 24;

enum Mode { HEAP, CHECK, WRITE };

PlatformMutex s_lock{ "MWPSP cached text" };
Mode s_mode = HEAP;
bool s_loading = false, s_writeFailed = false;
uint32_t s_next = kHeader, s_fileEnd = 0;
uint64_t s_hash = 0;
uint32_t s_parseNext = 0;
uint64_t s_parseHash = 0;
FILE* s_write = nullptr;
#if !defined(PSP)
FILE* s_read = nullptr;
#endif
// (static buffers: a FILE's own would come out of the heap these texts are kept out of)
char s_writeBuf[16 * 1024];
#if !defined(PSP)
char s_readBuf[2 * 1024];
#endif
// The texts kept in the heap (no card file, or made after the load): by where they would start in the file
std::vector<std::pair<uint32_t, const char*>> s_heap;
size_t s_heapBytes = 0;
// The last few read (an open book is drawn every frame; a line is substituted, then searched for topics)
struct Recent { uint32_t off = 0; std::string text; };
Recent s_recent[4];
int s_recentNext = 0;

const uint64_t kFnvBasis = 14695981039346656037ULL, kFnvPrime = 1099511628211ULL;

void hashBytes(const void* p, size_t n)
{
	const unsigned char* b = (const unsigned char*)p;
	for (size_t i = 0; i < n; i++)
		s_hash = (s_hash ^ b[i]) * kFnvPrime;
}

void startWalk()
{
	s_next = kHeader;
	s_hash = kFnvBasis;
	s_heap.clear();
	s_heapBytes = 0;
	for (Recent& r : s_recent)
		r = Recent();
	s_writeFailed = false;
	s_loading = true;
}

// Opens the file for writing (the header comes last: a write cut short leaves a file that doesn't match)
bool openWrite()
{
	s_write = fopen(kPath.c_str(), "wb");
	if (!s_write)
		return false;
	setvbuf(s_write, s_writeBuf, _IOFBF, sizeof(s_writeBuf));
	char zero[kHeader] = {};
	if (fwrite(zero, 1, kHeader, s_write) != kHeader)
		s_writeFailed = true;
	return true;
}

// Writes the header and opens the file for reading; false if any write failed
bool finishWrite()
{
	bool ok = !s_writeFailed;
	if (ok)
	{
		uint32_t head[2] = { kVersion, s_next };
		ok = fseek(s_write, 0, SEEK_SET) == 0 && fwrite("MWTX", 1, 4, s_write) == 4 && fwrite(head, 4, 2, s_write) == 2 &&
			fwrite(&s_hash, 8, 1, s_write) == 1;
	}
	ok = fclose(s_write) == 0 && ok;
	s_write = nullptr;
	return ok;
}

bool openRead()
{
#if defined(PSP)
	char magic[4];
	uint32_t head[2];
	uint64_t hash;
	const bool read = cardFileReadAt(kPath.c_str(), 0, magic, 4)
		&& cardFileReadAt(kPath.c_str(), 4, head, sizeof(head))
		&& cardFileReadAt(kPath.c_str(), 12, &hash, sizeof(hash));
	if (!read || memcmp(magic, "MWTX", 4) != 0 || head[0] != kVersion || head[1] != s_next || hash != s_hash)
		return false;
#else
	s_read = fopen(kPath.c_str(), "rb");
	if (!s_read)
		return false;
	setvbuf(s_read, s_readBuf, _IOFBF, sizeof(s_readBuf));
	char magic[4];
	uint32_t head[2];
	uint64_t hash;
	bool ok = fread(magic, 1, 4, s_read) == 4 && memcmp(magic, "MWTX", 4) == 0 && fread(head, 4, 2, s_read) == 2 &&
		fread(&hash, 8, 1, s_read) == 1 && head[0] == kVersion && head[1] == s_next && hash == s_hash;
	if (!ok)
	{
		fclose(s_read);
		s_read = nullptr;
		return false;
	}
#endif
	s_fileEnd = s_next;
	return true;
}
}

CardText CardText::store(const std::string& s)
{
	CardText t;
	if (s.empty())
		return t;
	uint32_t n = (uint32_t)s.size();
	s_lock.lock();
	t.off_ = s_next;
	s_next += 4 + n;
	if (s_loading)
	{
		hashBytes(&n, 4);
		hashBytes(s.data(), n);
	}
	if (s_loading && s_mode == WRITE)
	{
		if (fwrite(&n, 4, 1, s_write) != 1 || fwrite(s.data(), 1, n, s_write) != n)
			s_writeFailed = true;
	}
	else if (!s_loading || s_mode == HEAP)
	{
		s_heap.push_back({ t.off_, Atom::stored(s).c_str() });
		s_heapBytes += n + 1;
	}
	s_lock.unlock();
	return t;
}

std::string CardText::str() const
{
	if (!off_)
		return std::string();
	std::string out;
	s_lock.lock();
	for (const Recent& r : s_recent)
		if (r.off == off_)
		{
			out = r.text;
			s_lock.unlock();
			return out;
		}
#if defined(PSP)
	if (off_ < s_fileEnd)
	{
		uint32_t n = 0;
		bool ok = cardFileReadAt(kPath.c_str(), off_, &n, sizeof(n)) && n <= s_fileEnd - off_;
		if (ok)
		{
			out.resize(n);
			ok = n == 0 || cardFileReadAt(kPath.c_str(), off_ + 4, &out[0], n);
		}
		if (!ok)
		{
			out.clear();
			logf("texts: cannot read the text at %lu of %s", (unsigned long)off_, kPath.c_str());
		}
		else
		{
			s_recent[s_recentNext].off = off_;
			s_recent[s_recentNext].text = out;
			s_recentNext = (s_recentNext + 1) % 4;
		}
	}
#else
	if (s_read && off_ < s_fileEnd)
	{
		uint32_t n = 0;
		bool ok = fseek(s_read, off_, SEEK_SET) == 0 && fread(&n, 4, 1, s_read) == 1 && n <= s_fileEnd - off_;
		if (ok)
		{
			out.resize(n);
			ok = fread(&out[0], 1, n, s_read) == n;
		}
		if (!ok)
		{
			out.clear();
			logf("texts: cannot read the text at %lu of %s", (unsigned long)off_, kPath.c_str());
		}
		else
		{
			s_recent[s_recentNext].off = off_;
			s_recent[s_recentNext].text = out;
			s_recentNext = (s_recentNext + 1) % 4;
		}
	}
#endif
	else
	{
		auto it = std::lower_bound(s_heap.begin(), s_heap.end(), off_,
			[](const std::pair<uint32_t, const char*>& e, uint32_t off) { return e.first < off; });
		if (it != s_heap.end() && it->first == off_)
			out = it->second;
	}
	s_lock.unlock();
	return out;
}

bool CardText::loadBegin()
{
	logf("texts: load begin acquiring lock");
#if defined(__PSP__)
	const int lockResult = s_lock.try_lock();
	if (lockResult < 0)
	{
		logf("texts: cache mutex try-lock failed: 0x%08x", (unsigned)lockResult);
		return false;
	}
#else
	s_lock.lock();
#endif
	logf("texts: load begin lock acquired");
#if defined(PSP)
	cardFilesCloseAll();
#else
	if (s_read)
		fclose(s_read);
	s_read = nullptr;
#endif
	s_fileEnd = 0;
	startWalk();
	// A file there: the parse checks it (it is written again only if the data changed). None: written as the parse goes
	logf("texts: probing cache %s", kPath.c_str());
	if (FILE* f = fopen(kPath.c_str(), "rb"))
	{
		fclose(f);
		s_mode = CHECK;
	}
	else
	{
		logf("texts: cache absent, opening it for writing");
		s_mode = openWrite() ? WRITE : HEAP;
	}
	s_lock.unlock();
	logf("texts: load begin complete");
	return true;
}

bool CardText::loadEnd()
{
	s_lock.lock();
	s_loading = false;
	s_parseNext = s_next;
	s_parseHash = s_hash;
	bool ok = true;
#if defined(PSP)
	if (s_mode == WRITE)
	{
		cardFilesCloseAll();
		ok = finishWrite() && openRead();
	}
	else if (s_mode == CHECK)
		ok = openRead();
#else
	if (s_mode == WRITE)
		ok = finishWrite() && openRead();
	else if (s_mode == CHECK)
		ok = openRead();
#endif
	s_lock.unlock();
	if (s_mode == HEAP)
		logf("texts: no cache file (%s), the texts stay in the heap", kPath.c_str());
	else if (ok)
		logf("texts: %lu KB in cache (%s)%s", (unsigned long)(s_next / 1024), kPath.c_str(), s_mode == WRITE ? ", written" : "");
	else
		logf("texts: %s doesn't match the data, writing it again", kPath.c_str());
	return ok;
}

void CardText::rewriteBegin()
{
	s_lock.lock();
#if defined(PSP)
	cardFilesCloseAll();
#endif
	bool failedBefore = s_mode == WRITE;      // (a write that failed: the heap this time)
	startWalk();
	s_mode = !failedBefore && openWrite() ? WRITE : HEAP;
	s_lock.unlock();
}

bool CardText::rewriteEnd()
{
	s_lock.lock();
	s_loading = false;
	bool same = s_next == s_parseNext && s_hash == s_parseHash;
	bool ok = true;
#if defined(PSP)
	if (s_mode == WRITE)
	{
		cardFilesCloseAll();
		ok = finishWrite() && openRead();
	}
#else
	if (s_mode == WRITE)
		ok = finishWrite() && openRead();
#endif
	s_lock.unlock();
	if (!same)
		logf("texts: the second walk didn't find the parse's texts (%lu / %lu bytes): dialogue and books will be wrong",
			(unsigned long)s_next, (unsigned long)s_parseNext);
	else if (s_mode == WRITE && ok)
		logf("texts: %lu KB written to cache (%s)", (unsigned long)(s_next / 1024), kPath.c_str());
	else if (s_mode == WRITE)
		logf("texts: cannot write %s", kPath.c_str());
	else
		logf("texts: the texts stay in the heap (%u KB)", (unsigned)(s_heapBytes / 1024));
	return ok;
}

size_t CardText::heapBytes()
{
	return s_heapBytes;
}
