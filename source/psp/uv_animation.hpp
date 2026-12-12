#pragma once

#include <cmath>

namespace pspUV
{
inline float sanitizeWorldTime(float time)
{
	return std::isfinite(time) && time >= 0.0f ? time : 0.0f;
}

inline unsigned int flipbookFrame(float time, unsigned int frames, float framesPerSecond)
{
	time = sanitizeWorldTime(time);
	if (!frames || !std::isfinite(framesPerSecond) || framesPerSecond <= 0.0f)
		return 0;
	const float period = static_cast<float>(frames) / framesPerSecond;
	const float phase = std::fmod(time, period);
	return static_cast<unsigned int>(phase * framesPerSecond) % frames;
}

inline float scrollOffset(float time, float speed)
{
	time = sanitizeWorldTime(time);
	if (!std::isfinite(speed) || speed == 0.0f)
		return 0.0f;
	const float period = 1.0f / std::fabs(speed);
	// For subnormal speeds the reciprocal can overflow. In that case the direct
	// product remains bounded because |speed| is below 1 / FLT_MAX.
	if (!std::isfinite(period))
		return time * speed;
	return std::fmod(time, period) * speed;
}
}
