#include "psp/input_game.h"

#include <pspctrl.h>

#include <algorithm>

// Movement layout (reworked):
//   Analog nub: look / turn camera
//   L shoulder: move forward     R shoulder: move backward
//   D-pad: quick keys 0..3 (Up, Right, Down, Left) during play; normal navigation in menus
//   Use/Attack tap: activate/use; hold (>= 0.25 s): attack (weapon) / release to strike (default Cross)
//   Cast tap: cast selected spell / use readied spell; hold (>= 0.5 s): toggle sneak (default Circle)
//   Ready: ready / put away weapon; Jump: jump; POV tap/hold: first/third person + orbit (defaults Square,
//   Triangle, Select). These five buttons are remappable in Options > Controls and persisted as bind*=
PlayerInput pspGameplayReadInput(PspGameplayInputState *state, const PspInputSnapshot *pad,
	float dt, int menu_open, const PspGameplayInputOptions *options)
{
	PlayerInput input = {};
	const float step = std::max(0.0f, std::min(dt, 0.1f));
	const float look = options->look_scale;
	const bool l_held = (pad->held & PSP_CTRL_LTRIGGER) != 0;
	const bool r_held = (pad->held & PSP_CTRL_RTRIGGER) != 0;
	const unsigned useMask = options->use_button ? options->use_button : static_cast<unsigned>(PSP_CTRL_CROSS);
	const unsigned castMask = options->cast_button ? options->cast_button : static_cast<unsigned>(PSP_CTRL_CIRCLE);
	const unsigned readyMask = options->ready_button ? options->ready_button : static_cast<unsigned>(PSP_CTRL_SQUARE);
	const unsigned jumpMask = options->jump_button ? options->jump_button : static_cast<unsigned>(PSP_CTRL_TRIANGLE);
	const unsigned povMask = options->pov_button ? options->pov_button : static_cast<unsigned>(PSP_CTRL_SELECT);
	const bool use_held = (pad->held & useMask) != 0;
	const bool use_pressed = (pad->pressed & useMask) != 0;
	const bool use_released = (pad->released & useMask) != 0;
	const bool cast_held = (pad->held & castMask) != 0;
	const bool cast_released = (pad->released & castMask) != 0;

	// D-pad is free of movement/look now: it fires the four quick keys directly during play. In menus and
	// screens the frontend consumes the D-pad before these actions are used.
	if (!menu_open)
	{
		static const unsigned quick_buttons[4] = { PSP_CTRL_UP, PSP_CTRL_RIGHT, PSP_CTRL_DOWN, PSP_CTRL_LEFT };
		for (int k = 0; k < 4; ++k)
			if (pad->pressed & quick_buttons[k])
				input.quick = k;
	}

	// Cross: short tap activates/uses; holding starts an attack windup. The 0.25 s threshold keeps a door or
	// item activation from swinging the weapon, while a held Cross still charges/releases a blow.
	if (use_held)
		state->cross_held_seconds += step;
	if (menu_open)
		input.activate = use_pressed;
	else
		input.activate = use_released && state->cross_held_seconds < 0.25f;
	if (use_held && !menu_open && state->cross_held_seconds >= 0.25f)
		input.attack = true;
	if (!use_held)
		state->cross_held_seconds = 0.0f;

	// Analog nub always looks/turns the camera. L/R shoulders walk forward/back.
	input.lookX += pad->stick_x * look;
	input.lookY += pad->stick_y * look;
	if (l_held)
		input.moveY += 1.0f;
	if (r_held)
		input.moveY -= 1.0f;
	if (options->invert_y)
		input.lookY = -input.lookY;

	// Circle: tap casts the selected spell; holding it toggles sneak. (START always opens the game menu.)
	if (cast_held)
		state->circle_held_seconds += step;
	if (cast_released)
	{
		if (!menu_open)
		{
			if (state->circle_held_seconds >= 0.5f)
			{
				state->sneak_on = !state->sneak_on;
				input.sneak = state->sneak_on != 0;
			}
			else
				input.cast = true;
		}
		state->circle_held_seconds = 0.0f;
	}
	if (!cast_held && state->circle_held_seconds > 0.0f && !cast_released)
		state->circle_held_seconds = 0.0f;
	input.sneak = state->sneak_on != 0;

	input.readyToggle = (pad->pressed & readyMask) != 0;
	input.jump = (pad->pressed & jumpMask) != 0;
	input.togglePov = (pad->pressed & povMask) != 0;
	input.povHeld = (pad->held & povMask) != 0;
	return input;
}
