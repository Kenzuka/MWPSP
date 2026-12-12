#include "mwstate/savemeta.hpp"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <unistd.h>

namespace
{
bool writeFile(const std::string& path, const std::string& contents)
{
	std::ofstream file(path.c_str(), std::ios::binary);
	file << contents;
	return file.good();
}

std::string readFile(const std::string& path)
{
	std::ifstream file(path.c_str(), std::ios::binary);
	return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

bool require(bool condition, const char* message)
{
	if (!condition)
		std::fprintf(stderr, "FAIL: %s\n", message);
	return condition;
}
}

int main()
{
	char directory[] = "/tmp/mwpsp-save-replace-XXXXXX";
	if (!mkdtemp(directory))
		return 1;
	const std::string path = std::string(directory) + "/save.json";
	const std::string temporary = path + ".tmp";
	const std::string backup = path + ".bak";
	bool ok = true;

	ok &= require(writeFile(backup, "last-valid"), "create interrupted-replacement backup");
	ok &= require(recoverPspSaveBackup(path.c_str()), "recover backup when primary is missing");
	ok &= require(readFile(path) == "last-valid", "recovered file retains previous save bytes");

	ok &= require(writeFile(temporary, "new-save"), "write completed temporary save");
	ok &= require(commitPspSaveFile(temporary.c_str(), path.c_str()), "commit completed replacement");
	ok &= require(readFile(path) == "new-save", "replacement contains new save bytes");

	const std::string missing = path + ".missing";
	ok &= require(!commitPspSaveFile(missing.c_str(), path.c_str()), "report failed replacement");
	ok &= require(readFile(path) == "new-save", "failed replacement preserves previous save bytes");

	std::remove(path.c_str());
	std::remove(temporary.c_str());
	std::remove(backup.c_str());
	rmdir(directory);
	if (ok)
		std::puts("PASS: PSP save replacement and backup recovery");
	return ok ? 0 : 1;
}
