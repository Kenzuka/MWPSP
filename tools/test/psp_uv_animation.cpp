#include "psp/uv_animation.hpp"

#include <cmath>
#include <cstdio>
#include <limits>

namespace
{
bool require(bool condition, const char* message)
{
	if (!condition)
		std::fprintf(stderr, "FAIL: %s\n", message);
	return condition;
}

bool near(float actual, float expected)
{
	return std::fabs(actual - expected) < 0.0001f;
}
}

int main()
{
	bool ok = true;
	ok &= require(pspUV::flipbookFrame(0.0f, 3, 20) == 0, "flipbook starts on frame zero");
	ok &= require(pspUV::flipbookFrame(0.05f, 3, 20) == 1, "flipbook advances at configured rate");
	ok &= require(pspUV::flipbookFrame(0.15f, 3, 20) == 0, "flipbook loops at the sheet period");
	ok &= require(pspUV::flipbookFrame(5.0f, 0, 20) == 0, "empty flipbook stays on frame zero");
	ok &= require(pspUV::flipbookFrame(5.0f, 3, 0) == 0, "zero-rate flipbook stays on frame zero");

	ok &= require(near(pspUV::scrollOffset(2.5f, 0.25f), 0.625f), "scroll advances in U/V repeats per second");
	ok &= require(near(pspUV::scrollOffset(5.5f, 0.25f), 0.375f), "scroll repeats at integer texture offsets");
	ok &= require(near(pspUV::scrollOffset(5.5f, -0.25f), -0.375f), "negative scroll speed preserves direction");

	const float invalid = std::numeric_limits<float>::quiet_NaN();
	ok &= require(pspUV::sanitizeWorldTime(invalid) == 0.0f, "non-finite world time is rejected");
	ok &= require(pspUV::sanitizeWorldTime(-1.0f) == 0.0f, "negative world time is rejected");
	ok &= require(pspUV::sanitizeWorldTime(2.0e6f) == 2.0e6f, "long valid sessions retain their time");
	ok &= require(pspUV::flipbookFrame(invalid, 3, 20) == 0, "non-finite flipbook time is rejected");
	ok &= require(pspUV::scrollOffset(invalid, 0.25f) == 0.0f, "non-finite scroll time is rejected");
	ok &= require(pspUV::scrollOffset(1.0f, invalid) == 0.0f, "non-finite scroll speed is rejected");
	const float longScroll = pspUV::scrollOffset(std::numeric_limits<float>::max(), 128.0f);
	ok &= require(std::isfinite(longScroll) && longScroll > -1.0f && longScroll < 1.0f,
		"large finite times produce bounded scroll offsets");
	if (ok)
		std::puts("PASS: PSP flipbook and scrolling UV animation");
	return ok ? 0 : 1;
}
