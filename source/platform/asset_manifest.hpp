#pragma once

#include <string>

// Validate the bounded PSP package manifest before loading converted game data.
bool pspAssetManifestValid(const char* dataDir);

// Optional P0-A record-store paths from manifest.json (false when absent or invalid).
bool pspRecordStoreConfig(const char* dataDir, std::string& objectsPath, std::string& actorsPath,
	std::string& fpItemsPath, std::string& enchantmentsPath,
	std::string& leveledPath);
