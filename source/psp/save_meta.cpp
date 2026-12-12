#include "mwstate/savemeta.hpp"

#include "components/debug/log.hpp"

void writeSaveMeta(const char* savePath, const std::string& name, const std::string& place, int level,
	std::uint64_t timeMs)
{
	if (!writeSaveMetaFile(savePath, name, place, level, timeMs, 0))
		logf("save: metadata write failed for %s", savePath ? savePath : "(null)");
}
