#include "input.h"

#include <pspctrl.h>

#include <math.h>

static uint32_t s_previous_buttons;
static float s_dead_zone = 0.18f;

int pspInputInit(float dead_zone)
{
	if (!(dead_zone >= 0.0f && dead_zone < 1.0f))
		return 0;

	sceCtrlSetSamplingCycle(0);
	sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
	s_previous_buttons = 0;
	s_dead_zone = dead_zone;
	return 1;
}

int pspInputSetDeadZone(float dead_zone)
{
	if (!(dead_zone >= 0.0f && dead_zone < 1.0f))
		return 0;
	s_dead_zone = dead_zone;
	return 1;
}

static float axis_value(unsigned char raw, int invert)
{
	const float centered = ((float)raw - 127.5f) / 127.5f;
	return invert ? -centered : centered;
}

static void apply_radial_dead_zone(float *x, float *y)
{
	const float magnitude = sqrtf((*x * *x) + (*y * *y));
	if (magnitude <= s_dead_zone)
	{
		*x = 0.0f;
		*y = 0.0f;
		return;
	}

	const float scaled = fminf(1.0f, (magnitude - s_dead_zone) / (1.0f - s_dead_zone));
	const float factor = scaled / magnitude;
	*x *= factor;
	*y *= factor;
}

void pspInputSample(PspInputSnapshot *snapshot)
{
	SceCtrlData pad;
	if (sceCtrlReadBufferPositive(&pad, 1) <= 0)
	{
		snapshot->held = s_previous_buttons;
		snapshot->pressed = 0;
		snapshot->released = 0;
		snapshot->stick_x = 0.0f;
		snapshot->stick_y = 0.0f;
		return;
	}

	snapshot->held = pad.Buttons;
	snapshot->pressed = snapshot->held & ~s_previous_buttons;
	snapshot->released = s_previous_buttons & ~snapshot->held;
	s_previous_buttons = snapshot->held;

	snapshot->stick_x = axis_value(pad.Lx, 0);
	snapshot->stick_y = axis_value(pad.Ly, 1);
	apply_radial_dead_zone(&snapshot->stick_x, &snapshot->stick_y);
}
