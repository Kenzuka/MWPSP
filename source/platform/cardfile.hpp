#pragma once

#include <cstddef>
#include <cstdint>

// PSP Memory Stick open-file cache for random-access data files (texts.bin, scripts.bin, dialogue.bin, the five .mwrs
// record stores and the long ambient sound loops). The console allows only a handful of simultaneous open files
// (SCE_KERNEL_ERROR_MFILE, 0x80020320); keeping one descriptor per store overran it, so every new open (skeleton,
// music, cell) failed while PPSSPP's ~60 handles hid it. Two slots cover the sequential access patterns and reopen
// an evicted path when it is needed again. All callers are serialized by the cache's mutex; the PSP main/background
// threads never hold a cache slot across calls.
bool cardFileReadAt(const char* path, std::uint64_t offset, void* out, std::size_t size);
std::size_t cardFileReadPartial(const char* path, std::uint64_t offset, void* out, std::size_t maxSize);
void cardFilesCloseAll();
unsigned int cardFileCacheFailures();
