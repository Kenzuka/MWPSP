#include "platform/asset_manifest.hpp"

#include <cstdio>
#include <cstring>
#include <string>

#include "components/debug/log.hpp"
#include "extern/cjson/cJSON.h"

namespace
{
bool manifestInteger(const cJSON* root, const char* key, double expected)
{
	const cJSON* value = cJSON_GetObjectItemCaseSensitive(root, key);
	return cJSON_IsNumber(value) && value->valuedouble == expected;
}

bool recordStoreName(const cJSON* root, const char* key)
{
	const cJSON* value = cJSON_GetObjectItemCaseSensitive(root, key);
	if (!cJSON_IsString(value) || !value->valuestring)
		return false;
	const char* name = value->valuestring;
	const size_t length = std::strlen(name);
	const char* suffix = ".mwrs";
	const size_t suffixLength = std::strlen(suffix);
	if (length <= suffixLength || length > 127 || std::strcmp(name + length - suffixLength, suffix) != 0)
		return false;
	for (size_t i = 0; i < length; ++i)
		if (name[i] == '/' || name[i] == '\\' || name[i] == '\0')
			return false;
	if (std::strstr(name, ".."))
		return false;
	return true;
}

const char* recordStoreNameValue(const cJSON* root, const char* key)
{
	const cJSON* value = cJSON_GetObjectItemCaseSensitive(root, key);
	return cJSON_IsString(value) && value->valuestring ? value->valuestring : "";
}

// Optional P0-A record_store block (ADR 0001). Missing block = legacy JSON loading, still valid.
bool recordStoreManifestValid(const cJSON* root)
{
	const cJSON* block = cJSON_GetObjectItemCaseSensitive(root, "record_store");
	if (!block)
		return true;
	if (!cJSON_IsObject(block))
		return false;
	const cJSON* profile = cJSON_GetObjectItemCaseSensitive(block, "profile");
	if (!manifestInteger(block, "version", 1.0)
		|| !cJSON_IsString(profile) || std::strcmp(profile->valuestring, "psp") != 0
		|| !recordStoreName(block, "objects") || !recordStoreName(block, "actors"))
		return false;
	const cJSON* objects = cJSON_GetObjectItemCaseSensitive(block, "objects");
	const cJSON* actors = cJSON_GetObjectItemCaseSensitive(block, "actors");
	if (std::strcmp(objects->valuestring, actors->valuestring) == 0)
		return false;
	const cJSON* fp = cJSON_GetObjectItemCaseSensitive(block, "firstperson_items");
	if (fp && (!recordStoreName(block, "firstperson_items")
		|| std::strcmp(fp->valuestring, objects->valuestring) == 0
		|| std::strcmp(fp->valuestring, actors->valuestring) == 0))
		return false;
	const cJSON* ench = cJSON_GetObjectItemCaseSensitive(block, "enchantments");
	if (ench && (!recordStoreName(block, "enchantments")
		|| std::strcmp(ench->valuestring, objects->valuestring) == 0
		|| std::strcmp(ench->valuestring, actors->valuestring) == 0
		|| (fp && std::strcmp(ench->valuestring, fp->valuestring) == 0)))
		return false;
	const cJSON* lvl = cJSON_GetObjectItemCaseSensitive(block, "leveled");
	if (lvl && (!recordStoreName(block, "leveled")
		|| std::strcmp(lvl->valuestring, objects->valuestring) == 0
		|| std::strcmp(lvl->valuestring, actors->valuestring) == 0
		|| (fp && std::strcmp(lvl->valuestring, fp->valuestring) == 0)
		|| (ench && std::strcmp(lvl->valuestring, ench->valuestring) == 0)))
		return false;
	return true;
}
}

namespace
{
cJSON* readManifest(const char* dataDir, std::string& path, bool logErrors)
{
	path = std::string(dataDir ? dataDir : "") + "/manifest.json";
	FILE* file = std::fopen(path.c_str(), "rb");
	if (!file)
	{
		if (logErrors)
			logf("world: missing PSP asset manifest %s", path.c_str());
		return nullptr;
	}
	char bytes[513];
	const size_t size = std::fread(bytes, 1, sizeof(bytes) - 1, file);
	const int trailing = std::fgetc(file);
	const bool readOk = !std::ferror(file) && trailing == EOF;
	std::fclose(file);
	if (!readOk || size == 0)
	{
		if (logErrors)
			logf("world: invalid PSP asset manifest length %s", path.c_str());
		return nullptr;
	}
	bytes[size] = 0;
	const char* parseEnd = nullptr;
	cJSON* root = cJSON_ParseWithOpts(bytes, &parseEnd, 0);
	if (!root)
	{
		if (logErrors)
			logf("world: PSP asset manifest JSON error %s", path.c_str());
		return nullptr;
	}
	while (parseEnd && (*parseEnd == ' ' || *parseEnd == '\t' || *parseEnd == '\r' || *parseEnd == '\n'))
		++parseEnd;
	if (!parseEnd || *parseEnd != 0)
	{
		cJSON_Delete(root);
		if (logErrors)
			logf("world: incompatible PSP asset manifest %s", path.c_str());
		return nullptr;
	}
	return root;
}
}

bool pspRecordStoreConfig(const char* dataDir, std::string& objectsPath, std::string& actorsPath,
	std::string& fpItemsPath, std::string& enchantmentsPath, std::string& leveledPath)
{
	std::string manifestPath;
	cJSON* root = readManifest(dataDir, manifestPath, false);
	if (!root)
		return false;
	bool ok = recordStoreManifestValid(root);
	const cJSON* block = cJSON_GetObjectItemCaseSensitive(root, "record_store");
	if (ok && block)
	{
		const std::string base = std::string(dataDir ? dataDir : "") + "/";
		objectsPath = base + recordStoreNameValue(block, "objects");
		actorsPath = base + recordStoreNameValue(block, "actors");
		const cJSON* fp = cJSON_GetObjectItemCaseSensitive(block, "firstperson_items");
		fpItemsPath = fp ? base + recordStoreNameValue(block, "firstperson_items") : std::string();
		const cJSON* ench = cJSON_GetObjectItemCaseSensitive(block, "enchantments");
		enchantmentsPath = ench ? base + recordStoreNameValue(block, "enchantments") : std::string();
		const cJSON* lvl = cJSON_GetObjectItemCaseSensitive(block, "leveled");
		leveledPath = lvl ? base + recordStoreNameValue(block, "leveled") : std::string();
	}
	else
		ok = false;
	cJSON_Delete(root);
	return ok;
}

bool pspAssetManifestValid(const char* dataDir)
{
	std::string path;
	cJSON* root = readManifest(dataDir, path, true);
	if (!root)
		return false;
	const cJSON* cellVersions = cJSON_GetObjectItemCaseSensitive(root, "cell_versions");
	const bool cellVersionsValid = cJSON_IsArray(cellVersions) && cJSON_GetArraySize(cellVersions) == 2;
	const cJSON* cellVersion0 = cellVersionsValid ? cJSON_GetArrayItem(cellVersions, 0) : nullptr;
	const cJSON* cellVersion1 = cellVersionsValid ? cJSON_GetArrayItem(cellVersions, 1) : nullptr;
	const cJSON* maxTextureEdge = cJSON_GetObjectItemCaseSensitive(root, "max_texture_edge");
	const cJSON* magic = cJSON_GetObjectItemCaseSensitive(root, "magic");
	const cJSON* profile = cJSON_GetObjectItemCaseSensitive(root, "profile");
	const cJSON* cellFormat = cJSON_GetObjectItemCaseSensitive(root, "cell_format");
	const cJSON* textureFormat = cJSON_GetObjectItemCaseSensitive(root, "texture_format");
	const cJSON* audioFormat = cJSON_GetObjectItemCaseSensitive(root, "audio_format");
	const bool valid = cJSON_IsString(magic) && std::strcmp(magic->valuestring, "MWPSP") == 0
		&& manifestInteger(root, "manifest_version", 1.0)
		&& cJSON_IsString(profile) && std::strcmp(profile->valuestring, "psp") == 0
		&& cJSON_IsString(cellFormat) && std::strcmp(cellFormat->valuestring, "MWC1") == 0
		&& cellVersionsValid
		&& cJSON_IsNumber(cellVersion0) && cellVersion0->valuedouble == 10.0
		&& cJSON_IsNumber(cellVersion1) && cellVersion1->valuedouble == 11.0
		&& cJSON_IsString(textureFormat) && std::strcmp(textureFormat->valuestring, "PTX1") == 0
		&& manifestInteger(root, "texture_version", 3.0)
		&& cJSON_IsNumber(maxTextureEdge) && maxTextureEdge->valuedouble >= 1.0
		&& maxTextureEdge->valuedouble <= 512.0
		&& maxTextureEdge->valuedouble == static_cast<int>(maxTextureEdge->valuedouble)
		&& cJSON_IsString(audioFormat) && std::strcmp(audioFormat->valuestring, "SND1-PCM16") == 0
		&& recordStoreManifestValid(root);
	cJSON_Delete(root);
	if (!valid)
		logf("world: incompatible PSP asset manifest %s", path.c_str());
	return valid;
}
