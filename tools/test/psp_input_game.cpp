// Host test for the PSP gameplay control mapper (source/psp/input_game.cpp).
#include <cstdio>
#include <cstring>
#include <pspctrl.h>
#include "psp/input_game.h"

static int failures;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); ++failures; } } while (0)

static PspInputSnapshot pad(unsigned held, unsigned pressed = 0, unsigned released = 0,
	float sx = 0.0f, float sy = 0.0f)
{
	PspInputSnapshot p{};
	p.held = held;
	p.pressed = pressed;
	p.released = released;
	p.stick_x = sx;
	p.stick_y = sy;
	return p;
}

static PlayerInput read(PspGameplayInputState* st, PspInputSnapshot p, float dt, int menu,
	const PspGameplayInputOptions* opt)
{
	return pspGameplayReadInput(st, &p, dt, menu, opt);
}

int main()
{
	PspGameplayInputState st{};
	const unsigned defaults[5] = { PSP_CTRL_CROSS, PSP_CTRL_CIRCLE, PSP_CTRL_SQUARE, PSP_CTRL_TRIANGLE, PSP_CTRL_SELECT };
	PspGameplayInputOptions opt{ 1.0f, 1.0f, 0, defaults[0], defaults[1], defaults[2], defaults[3], defaults[4] };
	PlayerInput in{};

	// Analog always looks; it no longer walks.
	in = read(&st, pad(0, 0, 0, 0.5f, -0.25f), 0.016f, 0, &opt);
	CHECK(in.lookX == 0.5f && in.lookY == -0.25f);
	CHECK(in.moveX == 0.0f && in.moveY == 0.0f);

	// L walks forward, R walks backward; D-pad is no longer movement/look.
	in = read(&st, pad(PSP_CTRL_LTRIGGER), 0.016f, 0, &opt);
	CHECK(in.moveY == 1.0f && in.moveX == 0.0f);
	in = read(&st, pad(PSP_CTRL_RTRIGGER), 0.016f, 0, &opt);
	CHECK(in.moveY == -1.0f);
	in = read(&st, pad(0, PSP_CTRL_UP), 0.016f, 0, &opt);
	CHECK(in.moveY == 0.0f && in.moveX == 0.0f && in.lookY == 0.0f);
	CHECK(in.quick == 0);
	in = read(&st, pad(0, PSP_CTRL_RIGHT), 0.016f, 0, &opt);
	CHECK(in.quick == 1);
	in = read(&st, pad(0, PSP_CTRL_DOWN), 0.016f, 0, &opt);
	CHECK(in.quick == 2);
	in = read(&st, pad(0, PSP_CTRL_LEFT), 0.016f, 0, &opt);
	CHECK(in.quick == 3);

	// Cross tap activates on release before 0.25 s and does not attack.
	in = read(&st, pad(PSP_CTRL_CROSS, PSP_CTRL_CROSS), 0.05f, 0, &opt);
	CHECK(!in.activate && !in.attack);
	in = read(&st, pad(0, 0, PSP_CTRL_CROSS), 0.05f, 0, &opt);
	CHECK(in.activate && !in.attack);
	// Held Cross becomes an attack after the threshold; releasing it does not activate.
	for (int i = 0; i < 6; ++i)
		in = read(&st, pad(PSP_CTRL_CROSS), 0.05f, 0, &opt);
	CHECK(in.attack && !in.activate);
	in = read(&st, pad(0, 0, PSP_CTRL_CROSS), 0.05f, 0, &opt);
	CHECK(!in.activate && !in.attack);

	// Circle short release casts; long hold toggles sneak without casting.
	in = read(&st, pad(PSP_CTRL_CIRCLE, PSP_CTRL_CIRCLE), 0.05f, 0, &opt);
	in = read(&st, pad(0, 0, PSP_CTRL_CIRCLE), 0.05f, 0, &opt);
	CHECK(in.cast && !in.sneak);
	CHECK(!st.sneak_on);
	in = read(&st, pad(PSP_CTRL_CIRCLE, PSP_CTRL_CIRCLE), 0.1f, 0, &opt);
	for (int i = 0; i < 6; ++i)
		in = read(&st, pad(PSP_CTRL_CIRCLE), 0.1f, 0, &opt);
	in = read(&st, pad(0, 0, PSP_CTRL_CIRCLE), 0.1f, 0, &opt);
	CHECK(!in.cast && in.sneak && st.sneak_on);

	// Face buttons remain: Square ready, Triangle jump, Select POV tap/hold.
	in = read(&st, pad(PSP_CTRL_SQUARE, PSP_CTRL_SQUARE), 0.016f, 0, &opt);
	CHECK(in.readyToggle);
	in = read(&st, pad(PSP_CTRL_TRIANGLE, PSP_CTRL_TRIANGLE), 0.016f, 0, &opt);
	CHECK(in.jump);
	in = read(&st, pad(PSP_CTRL_SELECT, PSP_CTRL_SELECT), 0.016f, 0, &opt);
	CHECK(in.togglePov && in.povHeld);

	// Invert Y affects only look.
	PspGameplayInputOptions inv{ 1.0f, 1.0f, 1, defaults[0], defaults[1], defaults[2], defaults[3], defaults[4] };
	in = read(&st, pad(PSP_CTRL_LTRIGGER, 0, 0, 0.0f, 0.5f), 0.016f, 0, &inv);
	CHECK(in.lookY == -0.5f && in.moveY == 1.0f);

	// Remapped action buttons: use/attack and cast/sneak swapped, ready/jump/pov moved.
	{
		PspGameplayInputOptions remap{ 1.0f, 1.0f, 0, PSP_CTRL_CIRCLE, PSP_CTRL_CROSS, PSP_CTRL_TRIANGLE,
			PSP_CTRL_SELECT, PSP_CTRL_SQUARE };
		PspGameplayInputState rs{};
		in = read(&rs, pad(PSP_CTRL_CIRCLE, PSP_CTRL_CIRCLE), 0.05f, 0, &remap);
		CHECK(!in.activate && !in.attack);
		in = read(&rs, pad(0, 0, PSP_CTRL_CIRCLE), 0.05f, 0, &remap);
		CHECK(in.activate && !in.attack);
		in = read(&rs, pad(PSP_CTRL_CROSS, PSP_CTRL_CROSS), 0.05f, 0, &remap);
		in = read(&rs, pad(0, 0, PSP_CTRL_CROSS), 0.05f, 0, &remap);
		CHECK(in.cast && !in.sneak);
		in = read(&rs, pad(PSP_CTRL_CROSS, PSP_CTRL_CROSS), 0.1f, 0, &remap);
		for (int i = 0; i < 6; ++i)
			in = read(&rs, pad(PSP_CTRL_CROSS), 0.1f, 0, &remap);
		in = read(&rs, pad(0, 0, PSP_CTRL_CROSS), 0.1f, 0, &remap);
		CHECK(in.sneak && rs.sneak_on);
		in = read(&rs, pad(PSP_CTRL_TRIANGLE, PSP_CTRL_TRIANGLE), 0.016f, 0, &remap);
		CHECK(in.readyToggle && !in.jump && !in.togglePov);
		in = read(&rs, pad(PSP_CTRL_SELECT, PSP_CTRL_SELECT), 0.016f, 0, &remap);
		CHECK(in.jump && !in.readyToggle && !in.togglePov);
		in = read(&rs, pad(PSP_CTRL_SQUARE, PSP_CTRL_SQUARE), 0.016f, 0, &remap);
		CHECK(in.togglePov && in.povHeld && !in.jump && !in.readyToggle);
	}

	// Menus consume D-pad as quick keys only when closed (quick is not set when menu_open=1).
	st = PspGameplayInputState{};
	in = read(&st, pad(0, PSP_CTRL_UP), 0.016f, 1, &opt);
	CHECK(in.quick == -1);

	if (failures == 0)
		std::printf("PSP gameplay input: PASS\n");
	return failures != 0;
}
