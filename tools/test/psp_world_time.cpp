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
}

int main()
{
	bool ok = true;

	// Malformed inputs collapse to 0.
	ok &= require(pspUV::sanitizeWorldTime(std::numeric_limits<float>::quiet_NaN()) == 0.0f,
		"NaN must sanitize to 0");
	ok &= require(pspUV::sanitizeWorldTime(std::numeric_limits<float>::infinity()) == 0.0f,
		"+Inf must sanitize to 0");
	ok &= require(pspUV::sanitizeWorldTime(-std::numeric_limits<float>::infinity()) == 0.0f,
		"-Inf must sanitize to 0");
	ok &= require(pspUV::sanitizeWorldTime(-1.0f) == 0.0f, "negative time must sanitize to 0");
	ok &= require(pspUV::sanitizeWorldTime(-0.0f) == 0.0f, "-0 must sanitize to 0");

	// Normal values pass through untouched.
	ok &= require(pspUV::sanitizeWorldTime(0.0f) == 0.0f, "zero must pass through");
	ok &= require(pspUV::sanitizeWorldTime(12.5f) == 12.5f, "normal time must pass through");
	ok &= require(pspUV::sanitizeWorldTime(2.0e6f + 3.0f) == 2.0e6f + 3.0f,
		"long valid sessions must retain their time");
	{
		const float large = 1.0e30f;
		ok &= require(pspUV::sanitizeWorldTime(large) == large,
			"large finite times must be preserved");
	}

	// Every result is finite and non-negative, and sanitizing is idempotent.
	for (float t = -5.0f; t <= 5.0f; t += 0.25f)
	{
		const float once = pspUV::sanitizeWorldTime(t);
		const float twice = pspUV::sanitizeWorldTime(once);
		ok &= require(std::isfinite(once) && once >= 0.0f, "sanitized value must be finite and >= 0");
		ok &= require(twice == once, "sanitization must be idempotent");
	}

	if (ok)
		std::printf("psp_world_time: PASS\n");
	return ok ? 0 : 1;
}
