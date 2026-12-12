#include "mwstate/savemeta.hpp"

#include <cstdio>
#include <inttypes.h>
#if defined(PSP)
#include <sys/stat.h>
#endif

#if defined(PSP)
bool recoverPspSaveBackup(const char* savePath)
{
	if (!savePath || !*savePath)
		return false;
	struct stat status;
	if (stat(savePath, &status) == 0)
		return true;
	const std::string backup = std::string(savePath) + ".bak";
	if (stat(backup.c_str(), &status) != 0)
		return false;
	return rename(backup.c_str(), savePath) == 0;
}

bool commitPspSaveFile(const char* temporaryPath, const char* savePath)
{
	if (!temporaryPath || !*temporaryPath || !savePath || !*savePath)
		return false;
	recoverPspSaveBackup(savePath);
	// POSIX-like filesystems replace atomically. PSP FAT may reject the rename when
	// the destination exists, so retain the old file under a recoverable sidecar.
	if (rename(temporaryPath, savePath) == 0)
		return true;
	struct stat status;
	if (stat(savePath, &status) != 0)
		return false;
	const std::string backup = std::string(savePath) + ".bak";
	if (stat(backup.c_str(), &status) == 0 && remove(backup.c_str()) != 0)
		return false;
	if (rename(savePath, backup.c_str()) != 0)
		return false;
	if (rename(temporaryPath, savePath) == 0)
	{
		remove(backup.c_str());
		return true;
	}
	// Keep the previous save recoverable even if restoring its original name fails.
	if (rename(backup.c_str(), savePath) != 0)
		return false;
	return false;
}
#endif

bool writeSaveMetaFile(const char* savePath, const std::string& name, const std::string& place,
	int level, std::uint64_t timeMs, std::uint32_t order)
{
	if (!savePath || !*savePath)
		return false;
	const std::string metaPath = std::string(savePath) + ".meta";
	FILE* file = std::fopen(metaPath.c_str(), "w");
	if (!file)
		return false;
	const int result = std::fprintf(file, "%s\t%s\t%d\t%" PRIu64 "\t%" PRIu32 "\n",
		name.c_str(), place.c_str(), level, timeMs, order);
	const bool flushed = result >= 0 && std::fflush(file) == 0;
	const bool closed = std::fclose(file) == 0;
	return flushed && closed;
}
