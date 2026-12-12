#include "mwgui/savegamedialog.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <sys/stat.h>

#include "components/debug/log.hpp"
#include "mwbase/session.hpp"
#include "mwstate/savemeta.hpp"

s64 g_saveClockShiftMs = 0;
std::string g_lastSavePath;
SaveInfo g_lastSaveInfo;
int g_saveListReads = 0;
int g_saveMetaReads = 0;

namespace
{
std::vector<SaveInfo> s_cache;
std::string s_cacheDir;
bool s_cacheValid = false;
std::uint32_t s_nextOrder = 0;

std::string filenameOf(const std::string& path)
{
	return path.substr(path.find_last_of('/') + 1);
}

std::string formatTime(std::uint64_t milliseconds)
{
	if (!milliseconds)
		return {};
	const time_t seconds = static_cast<time_t>(milliseconds / 1000 - 2208988800ULL);
	struct tm* calendar = std::gmtime(&seconds);
	if (!calendar)
		return {};
	char buffer[32];
	std::strftime(buffer, sizeof(buffer), "%d %b %Y %H:%M", calendar);
	return buffer;
}

void parseMeta(char* line, SaveInfo& info)
{
	line[std::strcspn(line, "\r\n")] = 0;
	char* fields[5] = {};
	int count = 0;
	for (char* field = line; count < 5; ++count)
	{
		fields[count] = field;
		char* tab = std::strchr(field, '\t');
		if (!tab)
		{
			++count;
			break;
		}
		*tab = 0;
		field = tab + 1;
	}
	if (count >= 2)
	{
		info.title = std::strcmp(fields[0], fields[1]) == 0 ? fields[0] : std::string(fields[0]) + " - " + fields[1];
		info.name = fields[0];
		info.place = fields[1];
	}
	if (count >= 3)
	{
		info.detail = std::string("Level ") + fields[2];
		info.level = std::atoi(fields[2]);
	}
	if (count >= 4)
		info.time = std::strtoull(fields[3], nullptr, 10);
	if (count >= 5)
		info.order = static_cast<std::uint32_t>(std::strtoul(fields[4], nullptr, 10));
}

bool readInfo(const std::string& path, SaveInfo& info)
{
	saveWriterDrain();
	recoverPspSaveBackup(path.c_str());
	struct stat status;
	if (stat(path.c_str(), &status) != 0)
		return false;
	info.path = path;
	info.title = filenameOf(path);
	++g_saveMetaReads;
	FILE* meta = std::fopen((path + ".meta").c_str(), "r");
	if (!meta)
		return true;
	char line[256] = {};
	if (std::fgets(line, sizeof(line), meta))
		parseMeta(line, info);
	std::fclose(meta);
	return true;
}

std::vector<std::string> jsonFiles(const std::string& directory)
{
	std::vector<std::string> paths;
	DIR* dir = opendir(directory.c_str());
	if (!dir)
		return paths;
	std::vector<std::string> backups;
	while (struct dirent* entry = readdir(dir))
	{
		const std::string name = entry->d_name;
		const std::string backupSuffix = ".json.bak";
		if (name.size() > backupSuffix.size()
			&& name.compare(name.size() - backupSuffix.size(), backupSuffix.size(), backupSuffix) == 0)
			backups.push_back(directory + "/" + name.substr(0, name.size() - 4));
	}
	closedir(dir);
	for (const std::string& target : backups)
		recoverPspSaveBackup(target.c_str());
	dir = opendir(directory.c_str());
	if (!dir)
		return paths;
	while (struct dirent* entry = readdir(dir))
	{
		const std::string name = entry->d_name;
		if (name.size() > 5 && name.compare(name.size() - 5, 5, ".json") == 0)
			paths.push_back(directory + "/" + name);
	}
	closedir(dir);
	return paths;
}

bool hasPath(const std::vector<SaveInfo>& list, const std::string& path)
{
	return std::any_of(list.begin(), list.end(), [&](const SaveInfo& info) { return info.path == path; });
}
}

void addSaveToList(std::vector<SaveInfo>& list)
{
	size_t position = 0;
	while (position < list.size() && list[position].autosave)
		++position;
	list.insert(list.begin() + position, g_lastSaveInfo);
}

std::vector<SaveInfo> savesList(const char* dataDir)
{
	if (!dataDir)
		return {};
	if (s_cacheValid && s_cacheDir == dataDir)
		return s_cache;
	++g_saveListReads;
	std::vector<SaveInfo> result, userSaves, bundled;
	SaveInfo info;
	if (readInfo(kAutosavePath, info))
	{
		info.autosave = true;
		info.detail = "Autosave" + (info.detail.empty() ? "" : ", " + info.detail);
		result.push_back(info);
	}
	for (const std::string& path : jsonFiles(kSaveDir))
	{
		SaveInfo save;
		if (readInfo(path, save))
			userSaves.push_back(save);
	}
	std::sort(userSaves.begin(), userSaves.end(), [](const SaveInfo& a, const SaveInfo& b) {
		return a.order != b.order ? a.order > b.order : a.time > b.time;
	});
	s_nextOrder = userSaves.empty() ? 1 : userSaves.front().order + 1;
	for (const std::string& path : jsonFiles(std::string(dataDir) + "/saves"))
	{
		SaveInfo save;
		if (readInfo(path, save))
		{
			save.bundled = true;
			save.detail = "Starting point" + (save.detail.empty() ? "" : ", " + save.detail);
			save.time = 0;
			bundled.push_back(save);
		}
	}
	for (SaveInfo& save : userSaves)
		if (save.time)
			save.detail += ", " + formatTime(save.time);
	if (!result.empty() && result.front().time)
		result.front().detail += ", " + formatTime(result.front().time);
	result.insert(result.end(), userSaves.begin(), userSaves.end());
	result.insert(result.end(), bundled.begin(), bundled.end());
	s_cache = result;
	s_cacheDir = dataDir;
	s_cacheValid = true;
	return result;
}

void forgetSavesList()
{
	s_cacheValid = false;
}

std::string saveNewPath()
{
	if (mkdir(kSaveDir, 0777) != 0)
	{
		struct stat status;
		if (stat(kSaveDir, &status) != 0 || !S_ISDIR(status.st_mode))
		{
			logf("save: cannot create PSP save directory %s", kSaveDir);
			return {};
		}
	}
	for (int index = 1; index < 1000; ++index)
	{
		char path[128];
		std::snprintf(path, sizeof(path), "%s/save_%03d.json", kSaveDir, index);
		if (s_cacheValid && hasPath(s_cache, path))
			continue;
		struct stat status;
		if (stat(path, &status) != 0)
			return path;
	}
	logf("save: no unused PSP save slot remains in %s", kSaveDir);
	return {};
}

void writeSaveMeta(const char* savePath, const std::string& name, const std::string& place, int level,
	std::uint64_t timeMs)
{
	if (!savePath || !*savePath)
		return;
	timeMs += g_saveClockShiftMs;
	const bool autosave = std::strcmp(savePath, kAutosavePath) == 0;
	if (!autosave)
	{
		g_lastSavePath = savePath;
		if (!s_nextOrder)
		{
			for (const std::string& path : jsonFiles(kSaveDir))
			{
				SaveInfo old;
				if (path != savePath && readInfo(path, old))
					s_nextOrder = std::max(s_nextOrder, old.order + 1);
			}
			if (!s_nextOrder)
				s_nextOrder = 1;
		}
		g_lastSaveInfo = SaveInfo();
		g_lastSaveInfo.path = savePath;
		g_lastSaveInfo.title = name == place ? name : name + " - " + place;
		g_lastSaveInfo.name = name;
		g_lastSaveInfo.place = place;
		g_lastSaveInfo.level = level;
		g_lastSaveInfo.time = timeMs;
		g_lastSaveInfo.order = s_nextOrder;
		g_lastSaveInfo.detail = "Level " + std::to_string(level) + ", " + formatTime(timeMs);
	}
	const std::uint32_t order = autosave ? 0 : s_nextOrder++;
	if (!writeSaveMetaFile(savePath, name, place, level, timeMs, order))
	{
		logf("save: metadata write failed for %s", savePath);
		return;
	}
	if (!s_cacheValid)
		return;
	s_cache.erase(std::remove_if(s_cache.begin(), s_cache.end(), [&](const SaveInfo& save) { return save.path == savePath; }),
		s_cache.end());
	if (autosave)
	{
		SaveInfo save;
		save.path = savePath;
		save.autosave = true;
		save.title = name == place ? name : name + " - " + place;
		save.name = name;
		save.place = place;
		save.level = level;
		save.time = timeMs;
		save.detail = "Autosave, Level " + std::to_string(level) + ", " + formatTime(timeMs);
		s_cache.insert(s_cache.begin(), save);
	}
	else
		addSaveToList(s_cache);
}
