#pragma once

#include <cstdint>
#include <string>

// Write the one-line metadata stored beside a save. The UI may keep additional in-memory list state.
bool writeSaveMetaFile(const char* savePath, const std::string& name, const std::string& place,
	int level, std::uint64_t timeMs, std::uint32_t order);

#if defined(PSP)
// PSP FAT rename may not replace an existing file. Preserve the last valid save as `.bak`
// during replacement and restore it on startup if power was lost during the rename window.
bool recoverPspSaveBackup(const char* savePath);
bool commitPspSaveFile(const char* temporaryPath, const char* savePath);
#endif

// Update platform save-list state after a successful save.
void writeSaveMeta(const char* savePath, const std::string& name, const std::string& place, int level,
	std::uint64_t timeMs);
