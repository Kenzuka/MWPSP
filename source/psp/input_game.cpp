#include "psp/input_game.h"

#include <pspctrl.h>

#include <algorithm>

PlayerInput pspGameplayReadInput(PspGameplayInputState *state, const PspInputSnapshot *pad,
	float dt, int menu_open, const PspGameplayInputOptions *options)
{
	PlayerInput input = {};
	const float step = std::max(0.0f, std::min(dt, 0.1f));
	const bool cross_held = (pad->held & PSP_CTRL_CROSS) != 0;
	const bool cross_pressed = (pad->pressed & PSP_CTRL_CROSS) != 0;
	const bool cross_released = (pad->released & PSP_CTRL_CROSS) != 0;
	const bool quick_chord = !menu_open && (pad->held & PSP_CTRL_LTRIGGER) != 0;
	static const unsigned quick_buttons[4] = { PSP_CTRL_UP, PSP_CTRL_RIGHT, PSP_CTRL_DOWN, PSP_CTRL_LEFT };
	if (quick_chord)
		for (int k = 0; k < 4; ++k)
			if (pad->pressed & quick_buttons[k])
				input.quick = k;
	if (cross_held)
		state->cross_held_seconds += step;
	if (menu_open)
		input.activate = cross_pressed;
	else
		input.activate = cross_released && state->cross_held_seconds < 0.25f;
	if (!cross_held)
		state->cross_held_seconds = 0.0f;

	const float turn = options->turn_scale;
	const float look = options->look_scale;
	if (quick_chord)
	{
		// L + D-pad selects quick keys; the chord does not also move or look.
	}
	else if (cross_held && !menu_open)
	{
		input.lookX += pad->stick_x * look;
		input.lookY += pad->stick_y * look;
	}
	else
	{
		input.lookX += pad->stick_x * turn;
		input.moveY = pad->stick_y;
	}
	if (pad->held & PSP_CTRL_LEFT)
		input.moveX -= 1.0f;
	if (pad->held & PSP_CTRL_RIGHT)
		input.moveX += 1.0f;
	if (pad->held & PSP_CTRL_UP)
		input.lookY += look;
	if (pad->held & PSP_CTRL_DOWN)
		input.lookY -= look;
	if (options->invert_y)
		input.lookY = -input.lookY;

	const bool circle_held = (pad->held & PSP_CTRL_CIRCLE) != 0;
	if (circle_held)
		state->circle_held_seconds += step;
	if ((pad->released & PSP_CTRL_CIRCLE) != 0)
	{
		if (state->circle_held_seconds >= 0.5f)
			input.openMenus = true;
		else if (!menu_open)
			state->sneak_on = !state->sneak_on;
		state->circle_held_seconds = 0.0f;
	}
	input.sneak = state->sneak_on != 0;
	input.attack = (pad->held & PSP_CTRL_RTRIGGER) != 0;
	input.cast = (pad->pressed & PSP_CTRL_LTRIGGER) != 0 && !quick_chord;
	input.readyToggle = (pad->pressed & PSP_CTRL_SQUARE) != 0;
	input.jump = (pad->pressed & PSP_CTRL_TRIANGLE) != 0;
	input.togglePov = (pad->pressed & PSP_CTRL_SELECT) != 0;
	input.povHeld = (pad->held & PSP_CTRL_SELECT) != 0;
	return input;
}
