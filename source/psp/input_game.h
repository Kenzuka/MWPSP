#ifndef MWPSP_INPUT_GAME_H
#define MWPSP_INPUT_GAME_H

#include "mwinput/playerinput.hpp"
#include "psp/input.h"

typedef struct
{
	float cross_held_seconds;
	float circle_held_seconds;
	int sneak_on;
} PspGameplayInputState;

typedef struct
{
	float turn_scale;
	float look_scale;
	int invert_y;
	// PSP_CTRL_* masks for the five remappable gameplay actions; zero means the default button (keeps older
	// aggregate initialisers valid, e.g. host tests and non-frontend callers).
	unsigned int use_button;
	unsigned int cast_button;
	unsigned int ready_button;
	unsigned int jump_button;
	unsigned int pov_button;
} PspGameplayInputOptions;

// Convert one sampled PSP pad state to the engine's existing semantic actions.
// Sensitivity values are multipliers (1.0 is the inherited default).
PlayerInput pspGameplayReadInput(PspGameplayInputState *state, const PspInputSnapshot *pad,
	float dt, int menu_open, const PspGameplayInputOptions *options);

#endif
