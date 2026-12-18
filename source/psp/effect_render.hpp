#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>

namespace pspEffectRender
{
inline size_t frame(float time, float fps, size_t count, bool loop)
{
	if (count <= 1 || !std::isfinite(time) || !std::isfinite(fps) || time <= 0.0f || fps <= 0.0f)
		return 0;
	const float value = time * fps;
	if (loop)
	{
		// Finite operands can still overflow. Never cast fmod(inf, count)
		// to an array index, and skip the remainder during the first cycle.
		if (!std::isfinite(value))
			return 0;
		const float period = static_cast<float>(count);
		return static_cast<size_t>(value < period ? value : std::fmod(value, period));
	}
	return value >= static_cast<float>(count - 1) ? count - 1 : static_cast<size_t>(value);
}

inline void multiply34(const float a[12], const float b[12], float out[12])
{
	float result[12];
	for (int row = 0; row < 3; ++row)
	{
		for (int col = 0; col < 3; ++col)
			result[row * 4 + col] = a[row * 4] * b[col] + a[row * 4 + 1] * b[4 + col]
				+ a[row * 4 + 2] * b[8 + col];
		result[row * 4 + 3] = a[row * 4] * b[3] + a[row * 4 + 1] * b[7]
			+ a[row * 4 + 2] * b[11] + a[row * 4 + 3];
	}
	std::memcpy(out, result, sizeof(result));
}

inline bool trackMatrix(const float* track, size_t frames, float radius, bool billboard,
	const float base[12], float time, float yaw, float pitch, float out[12])
{
	if (frames == 0)
	{
		std::memcpy(out, base, 12 * sizeof(float));
		return true;
	}
	if (!track || !std::isfinite(time) || !std::isfinite(yaw) || !std::isfinite(pitch))
		return false;
	const float position = std::max(0.0f, time) * 20.0f;
	const size_t a = position >= static_cast<float>(frames - 1) ? frames - 1 : static_cast<size_t>(position);
	const size_t b = std::min(frames - 1, a + 1);
	const float blend = a == b ? 0.0f : position - static_cast<float>(a);
	float local[12];
	for (int i = 0; i < 12; ++i)
		local[i] = track[a * 12 + i] + (track[b * 12 + i] - track[a * 12 + i]) * blend;
	multiply34(base, local, out);
	const float scale = std::sqrt(out[0] * out[0] + out[4] * out[4] + out[8] * out[8]);
	if (scale * radius < 0.25f)
		return false;
	if (!billboard)
		return true;
	const float cy = std::cos(yaw), sy = std::sin(yaw);
	const float cp = std::cos(pitch), sp = std::sin(pitch);
	const float right[3] = { cy, -sy, 0.0f };
	const float up[3] = { -sy * sp, -cy * sp, cp };
	const float back[3] = { -sy * cp, -cy * cp, -sp };
	for (int row = 0; row < 3; ++row)
	{
		out[row * 4] = right[row] * scale;
		out[row * 4 + 1] = up[row] * scale;
		out[row * 4 + 2] = back[row] * scale;
	}
	return true;
}
}
