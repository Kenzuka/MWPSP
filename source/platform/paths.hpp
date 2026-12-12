#pragma once

#include <string>

// Writable, regenerable runtime caches. Game assets remain in the configured
// read-only data root; these files may be discarded and rebuilt.
std::string platformCachePath(const char* filename);
