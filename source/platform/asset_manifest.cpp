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
}

bool pspAssetManifestValid(const char* dataDir)
{
	const std::string path = std::string(dataDir ? dataDir : "") + "/manifest.json";
	FILE* file = std::fopen(path.c_str(), "rb");
	if (!file)
	{
		logf("world: missing PSP asset manifest %s", path.c_str());
		return false;
	}
	char bytes[513];
	const size_t size = std::fread(bytes, 1, sizeof(bytes) - 1, file);
	const int trailing = std::fgetc(file);
	const bool readOk = !std::ferror(file) && trailing == EOF;
	std::fclose(file);
	if (!readOk || size == 0)
	{
		logf("world: invalid PSP asset manifest length %s", path.c_str());
		return false;
	}
	bytes[size] = 0;
	const char* parseEnd = nullptr;
	cJSON* root = cJSON_ParseWithOpts(bytes, &parseEnd, 0);
	if (!root)
	{
		logf("world: PSP asset manifest JSON error %s", path.c_str());
		return false;
	}
	while (parseEnd && (*parseEnd == ' ' || *parseEnd == '\t' || *parseEnd == '\r' || *parseEnd == '\n'))
		++parseEnd;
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
	const bool valid = parseEnd && *parseEnd == 0
		&& cJSON_IsString(magic) && std::strcmp(magic->valuestring, "MWPSP") == 0
		&& manifestInteger(root, "manifest_version", 1.0)
		&& cJSON_IsString(profile) && std::strcmp(profile->valuestring, "psp") == 0
		&& cJSON_IsString(cellFormat) && std::strcmp(cellFormat->valuestring, "MWC1") == 0
		&& cellVersionsValid
		&& cJSON_IsNumber(cellVersion0) && cellVersion0->valuedouble == 10.0
		&& cJSON_IsNumber(cellVersion1) && cellVersion1->valuedouble == 11.0
		&& cJSON_IsString(textureFormat) && std::strcmp(textureFormat->valuestring, "PTX1") == 0
		&& manifestInteger(root, "texture_version", 1.0)
		&& cJSON_IsNumber(maxTextureEdge) && maxTextureEdge->valuedouble >= 1.0
		&& maxTextureEdge->valuedouble <= 512.0
		&& maxTextureEdge->valuedouble == static_cast<int>(maxTextureEdge->valuedouble)
		&& cJSON_IsString(audioFormat) && std::strcmp(audioFormat->valuestring, "SND1-PCM16") == 0;
	cJSON_Delete(root);
	if (!valid)
		logf("world: incompatible PSP asset manifest %s", path.c_str());
	return valid;
}
