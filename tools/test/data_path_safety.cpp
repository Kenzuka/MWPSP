#include "components/files/datapath.hpp"

#include <cstdio>

namespace
{
bool require(bool condition, const char* message)
{
	if (!condition)
		std::fprintf(stderr, "FAIL: %s\n", message);
	return condition;
}
}

int main()
{
	bool ok = true;
	ok &= require(shardedPath("root", "tex", "stone.dds").find("root/tex/") == 0,
		"retain ordinary sharded asset paths");
	ok &= require(shardedPath("root", "tex", "../../outside.dds").empty(),
		"reject traversal in texture names");
	ok &= require(shardedPath("root", "../tex", "stone.dds").empty(),
		"reject traversal in asset folder");
	ok &= require(cellPath("root", "Seyda Neen", ".cel") == "root/cells/Seyda Neen.cel",
		"retain ordinary cell names");
	ok &= require(cellPath("root", "../outside", ".cel").empty(),
		"reject traversal in cell stems");
	ok &= require(cellPath("root", "cell", "../save.json").empty(),
		"reject unrecognized cell extensions");
	if (ok)
		std::puts("PASS: converted asset paths stay inside their data directories");
	return ok ? 0 : 1;
}
