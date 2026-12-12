#include "platform/mwc1_format.hpp"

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
	ok &= require(mwc1::supportedBatchIndexCount(0), "empty batches remain supported");
	ok &= require(mwc1::supportedBatchIndexCount(1), "sub-triangle batches remain non-drawing");
	ok &= require(mwc1::supportedBatchIndexCount(2), "sub-triangle batches remain non-drawing");
	ok &= require(mwc1::supportedBatchIndexCount(3), "one triangle is valid");
	ok &= require(mwc1::supportedBatchIndexCount(6), "multiple complete triangles are valid");
	ok &= require(!mwc1::supportedBatchIndexCount(4), "trailing index is rejected");
	ok &= require(!mwc1::supportedBatchIndexCount(5), "two trailing indices are rejected");
	if (ok)
		std::printf("PASS: MWC1 triangle index count validation\n");
	return ok ? 0 : 1;
}
