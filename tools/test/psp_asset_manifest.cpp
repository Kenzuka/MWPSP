#include "platform/asset_manifest.hpp"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <unistd.h>

void logf(const char*, ...)
{
}

namespace
{
const char kValidManifest[] =
	"{\"magic\":\"MWPSP\",\"manifest_version\":1,\"profile\":\"psp\","
	"\"cell_format\":\"MWC1\",\"cell_versions\":[10,11],"
	"\"texture_format\":\"PTX1\",\"texture_version\":3,\"max_texture_edge\":128,"
	"\"audio_format\":\"SND1-PCM16\"}\n";

bool writeManifest(const std::string& directory, const std::string& contents)
{
	std::ofstream file((directory + "/manifest.json").c_str(), std::ios::binary);
	file.write(contents.data(), contents.size());
	return file.good();
}

bool require(bool condition, const char* message)
{
	if (!condition)
		std::fprintf(stderr, "FAIL: %s\n", message);
	return condition;
}
}

int main(int argc, char** argv)
{
	if (argc == 2)
	{
		const bool valid = pspAssetManifestValid(argv[1]);
		if (valid)
			std::puts("PASS: converted PSP package manifest");
		return valid ? 0 : 1;
	}
	if (argc != 1)
		return 2;
	char directory[] = "/tmp/mwpsp-asset-manifest-XXXXXX";
	if (!mkdtemp(directory))
		return 1;
	bool ok = true;
	const std::string dir = directory;
	ok &= require(!pspAssetManifestValid(directory), "reject missing manifest");
	ok &= require(writeManifest(dir, kValidManifest), "write valid manifest");
	ok &= require(pspAssetManifestValid(directory), "accept supported PSP manifest");
	const std::string recordStore =
		"\"record_store\":{\"version\":1,\"profile\":\"psp\","
		"\"objects\":\"records_objects.mwrs\",\"actors\":\"records_actors.mwrs\","
		"\"firstperson_items\":\"records_fp_items.mwrs\","
		"\"enchantments\":\"records_enchantments.mwrs\","
		"\"leveled\":\"records_leveled.mwrs\"}";
	std::string withRecordStore = kValidManifest;
	withRecordStore.insert(withRecordStore.size() - 2, "," + recordStore);
	ok &= require(writeManifest(dir, withRecordStore), "write record-store manifest");
	ok &= require(pspAssetManifestValid(directory), "accept supported PSP record_store block");
	std::string objectPath, actorPath, fpItemsPath, enchantmentsPath, leveledPath;
	ok &= require(pspRecordStoreConfig(directory, objectPath, actorPath, fpItemsPath, enchantmentsPath, leveledPath), "read PSP record_store config");
	ok &= require(objectPath == dir + "/records_objects.mwrs" && actorPath == dir + "/records_actors.mwrs"
		&& fpItemsPath == dir + "/records_fp_items.mwrs" && enchantmentsPath == dir + "/records_enchantments.mwrs"
		&& leveledPath == dir + "/records_leveled.mwrs", "record_store config paths match manifest");
	std::string badRecordVersion = withRecordStore;
	badRecordVersion.replace(badRecordVersion.find("\"version\":1"), 11, "\"version\":2");
	ok &= require(writeManifest(dir, badRecordVersion), "write bad record-store version");
	ok &= require(!pspAssetManifestValid(directory), "reject unsupported record_store version");
	std::string badRecordPath = withRecordStore;
	badRecordPath.replace(badRecordPath.find("records_objects.mwrs"), 20, "../records_objects.mwr");
	ok &= require(writeManifest(dir, badRecordPath), "write bad record-store path");
	ok &= require(!pspAssetManifestValid(directory), "reject record_store path traversal");
	std::string sameRecordFiles = withRecordStore;
	sameRecordFiles.replace(sameRecordFiles.find("records_actors.mwrs"), 19, "records_objects.mwrs");
	ok &= require(writeManifest(dir, sameRecordFiles), "write duplicate record-store filenames");
	ok &= require(!pspAssetManifestValid(directory), "reject duplicate record_store files");
	ok &= require(writeManifest(dir, kValidManifest), "restore valid manifest");
	ok &= require(!pspRecordStoreConfig(directory, objectPath, actorPath, fpItemsPath, enchantmentsPath, leveledPath), "legacy manifest has no record_store config");
	ok &= require(writeManifest(dir, std::string(kValidManifest) + "garbage"), "write trailing garbage case");
	ok &= require(!pspAssetManifestValid(directory), "reject non-whitespace after JSON");
	std::string incompatible = kValidManifest;
	incompatible.replace(incompatible.find("\"psp\""), 5, "\"3ds\"");
	ok &= require(writeManifest(dir, incompatible), "write incompatible profile");
	ok &= require(!pspAssetManifestValid(directory), "reject non-PSP profile");
	std::string overLimit = kValidManifest;
	const std::string oldCap = "\"max_texture_edge\":128";
	overLimit.replace(overLimit.find(oldCap), oldCap.size(), "\"max_texture_edge\":513");
	ok &= require(writeManifest(dir, overLimit), "write oversized texture cap");
	ok &= require(!pspAssetManifestValid(directory), "reject texture cap over GE limit");
	ok &= require(writeManifest(dir, kValidManifest + std::string(512, ' ')), "write oversized manifest");
	ok &= require(!pspAssetManifestValid(directory), "reject manifest over 512 bytes");
	std::remove((dir + "/manifest.json").c_str());
	rmdir(directory);
	if (ok)
		std::puts("PASS: PSP asset manifest validation");
	return ok ? 0 : 1;
}
