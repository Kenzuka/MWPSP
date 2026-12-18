#include <cassert>
#include <cmath>
#include <limits>

#include "psp/effect_render.hpp"

int main()
{
	using namespace pspEffectRender;
	assert(frame(0.0f, 20.0f, 8, false) == 0);
	assert(frame(0.15f, 20.0f, 8, false) == 3);
	assert(frame(99.0f, 20.0f, 4, false) == 3);
	assert(frame(0.25f, 20.0f, 4, true) == 1);
	assert(frame(0.15f, 20.0f, 4, true) == 3);
	assert(frame(0.2f, 20.0f, 4, true) == 0);
	assert(frame(NAN, 20.0f, 4, false) == 0);
	assert(frame(std::numeric_limits<float>::max(), 20.0f, 4, false) == 3);
	assert(frame(std::numeric_limits<float>::max(), 20.0f, 4, true) < 4);

	const float identity[12] = { 1, 0, 0, 5, 0, 1, 0, 0, 0, 0, 1, 0 };
	float output[12] = {};
	assert(trackMatrix(nullptr, 0, 1.0f, false, identity, 0.0f, 0.0f, 0.0f, output));
	assert(output[3] == 5.0f && output[7] == 0.0f);

	float keys[24] = {
		1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0,
		1, 0, 0, 0, 0, 1, 0, 10, 0, 0, 1, 0
	};
	assert(trackMatrix(keys, 2, 1.0f, false, identity, 0.025f, 0.0f, 0.0f, output));
	assert(std::fabs(output[3] - 5.0f) < 0.0001f);
	assert(std::fabs(output[7] - 5.0f) < 0.0001f);

	assert(trackMatrix(keys, 2, 1.0f, true, identity, 0.0f, 0.0f, 0.0f, output));
	assert(std::fabs(output[0] - 1.0f) < 0.0001f);
	assert(std::fabs(output[5]) < 0.0001f);
	assert(std::fabs(output[6] + 1.0f) < 0.0001f);
	assert(std::fabs(output[9] - 1.0f) < 0.0001f);
	assert(!trackMatrix(keys, 2, 0.1f, false, identity, 0.0f, 0.0f, 0.0f, output));
	assert(!trackMatrix(keys, 2, 1.0f, false, identity, NAN, 0.0f, 0.0f, output));
	return 0;
}
