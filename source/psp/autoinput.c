#include "autoinput.h"

#include <pspctrl.h>

#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "log.h"

// A step is one line: an optional length in milliseconds and the buttons held for it, for example
//
//   1500 cross
//   400
//   nub 0 1
//
// The pad sees the buttons go down on the step's first frame and up on the following step's, so a script drives the same
// pressed/released edges a player's fingers do.
#define MAX_STEPS 128
#define MAX_TOKEN 16

typedef struct
{
	unsigned int duration_us;
	unsigned int held;
	float stick_x, stick_y;
	// (`goto x y`: steer the pad toward that point instead of holding fixed inputs)
	int goto_step;
	float goto_x, goto_y;
} Step;

static Step s_steps[MAX_STEPS];
static int s_step_count;
static int s_index;
static bool s_running;
static bool s_finished;
static uint32_t s_start;
static uint32_t s_last;
static uint32_t s_elapsed;
static uint32_t s_until;
static unsigned int s_previous_held;

typedef struct
{
	const char *name;
	unsigned int mask;
} ButtonName;

static const ButtonName kButtons[] = {
	{ "up", PSP_CTRL_UP }, { "down", PSP_CTRL_DOWN }, { "left", PSP_CTRL_LEFT }, { "right", PSP_CTRL_RIGHT },
	{ "cross", PSP_CTRL_CROSS }, { "circle", PSP_CTRL_CIRCLE }, { "square", PSP_CTRL_SQUARE },
	{ "triangle", PSP_CTRL_TRIANGLE }, { "start", PSP_CTRL_START }, { "select", PSP_CTRL_SELECT },
	{ "l", PSP_CTRL_LTRIGGER }, { "r", PSP_CTRL_RTRIGGER },
};

static bool parseButton(const char *token, unsigned int *mask)
{
	for (unsigned int i = 0; i < sizeof(kButtons) / sizeof(kButtons[0]); ++i)
		if (strcmp(token, kButtons[i].name) == 0)
		{
			*mask |= kButtons[i].mask;
			return true;
		}
	return false;
}

int pspAutoInputLoad(const char *path)
{
	FILE *input = fopen(path, "r");
	if (!input)
	{
		pspLogf("autoinput: no script at %s", path);
		return 0;
	}
	s_step_count = 0;
	char line[256];
	while (s_step_count < MAX_STEPS && fgets(line, (int)sizeof(line), input))
	{
		// (a step lasts 400 ms unless it gives its own length)
		Step step = { 400000, 0, 0.0f, 0.0f, 0, 0.0f, 0.0f };
		bool has_length = false;
		bool has_stick = false;
		int field = 0;
		char *cursor = line;
		while (*cursor)
		{
			while (*cursor == ' ' || *cursor == '\t' || *cursor == '\r' || *cursor == '\n')
				++cursor;
			if (!*cursor || *cursor == '#')
				break;
			char token[MAX_TOKEN];
			int length = 0;
			token[0] = 0;
			while (*cursor && *cursor != ' ' && *cursor != '\t' && *cursor != '\r' && *cursor != '\n'
				&& length < MAX_TOKEN - 1)
				token[length++] = *cursor++;
			token[length] = 0;
			if (!length)
				break;
			++field;
			if (strcmp(token, "nub") == 0)
			{
				char *end = NULL;
				has_stick = true;
				step.stick_x = strtof(cursor, &end);
				if (end != cursor)
					cursor = end;
				step.stick_y = strtof(cursor, &end);
				if (end != cursor)
					cursor = end;
				continue;
			}
			if (strcmp(token, "goto") == 0)
			{
				char *end = NULL;
				step.goto_step = 1;
				step.duration_us = 12000000;   // (a cap: the step ends when the player arrives)
				has_length = true;
				has_stick = true;
				step.goto_x = strtof(cursor, &end);
				if (end != cursor)
					cursor = end;
				step.goto_y = strtof(cursor, &end);
				if (end != cursor)
					cursor = end;
				continue;
			}
			// (one frame: a button the game must see as a tap - its Use action ignores a hold of a quarter second or more)
			if (strcmp(token, "tap") == 0)
			{
				// (a tenth of a second: one frame at the harness's 100 ms clamp, and still a tap to the game, whose Use
				// action wants the button back within a quarter)
				step.duration_us = 100000;
				has_length = true;
				continue;
			}
			if (field == 1 && !has_length && token[0] >= '0' && token[0] <= '9')
			{
				step.duration_us = (unsigned int)strtoul(token, NULL, 10) * 1000U;
				has_length = true;
				continue;
			}
			if (!parseButton(token, &step.held))
				pspLogf("autoinput: ignoring unknown token \"%s\"", token);
		}
		if (!has_length && !step.held && !has_stick)
			continue;
		s_steps[s_step_count++] = step;
	}
	fclose(input);
	if (!s_step_count)
	{
		pspLogf("autoinput: %s holds no steps", path);
		return 0;
	}
	s_index = 0;
	s_previous_held = 0;
	s_start = 0;
	s_last = 0;
	s_elapsed = 0;
	s_until = s_steps[0].duration_us;
	s_finished = false;
	s_running = true;
	pspLogf("autoinput: %d steps from %s", s_step_count, path);
	return 1;
}

int pspAutoInputApply(PspInputSnapshot *snapshot, uint32_t now_us)
{
	if (!s_running || !snapshot)
		return 0;
	if (!s_start)
	{
		s_start = now_us ? now_us : 1;
		s_last = s_start;
	}
	// (a long frame — the emulator's shader compile, a cell change — is not script time: it would otherwise skip whole
	// steps at once, and the run would press buttons the scene never saw)
	uint32_t delta = now_us - s_last;
	s_last = now_us;
	if (delta > 100000U)
		delta = 100000U;
	s_elapsed += delta;
	// (advance past every step whose time has run out)
	while (s_index + 1 < s_step_count && s_elapsed >= s_until)
	{
		++s_index;
		s_until += s_steps[s_index].duration_us;
	}
	if (s_elapsed >= s_until)
		s_finished = true;
	Step *step = &s_steps[s_index];
	float stick_x = step->stick_x, stick_y = step->stick_y;
	if (!s_finished && step->goto_step)
	{
		// A point to walk to: turn toward it with the look stick, and run with the move stick once roughly facing it.
		// The game's forward direction is (sin yaw, cos yaw) in world units.
		float px, py, yaw;
		if (!pspAutoInputPose(&px, &py, &yaw))
		{
			stick_x = stick_y = 0.0f;
		}
		else
		{
			const float dx = step->goto_x - px, dy = step->goto_y - py;
			const float distance = sqrtf(dx * dx + dy * dy);
			if (distance < 110.0f)
			{
				// Arrived: end this step now (the next one, usually a tap, takes over)
				s_until = s_elapsed;
				stick_x = stick_y = 0.0f;
			}
			else
			{
				const float kPi = 3.14159265f;
				float bearing = atan2f(dx, dy);      // (the game's yaw: 0 is +y, a quarter turn is +x)
				float turn = bearing - yaw;
				while (turn > kPi) turn -= 2.0f * kPi;
				while (turn < -kPi) turn += 2.0f * kPi;
				stick_x = turn * 2.0f;
				if (stick_x > 1.0f) stick_x = 1.0f;
				if (stick_x < -1.0f) stick_x = -1.0f;
				stick_y = (turn > -0.45f && turn < 0.45f) ? 1.0f : 0.0f;
			}
		}
	}
	const unsigned int held = s_finished ? 0 : step->held;
	snapshot->held = held;
	snapshot->pressed = held & ~s_previous_held;
	snapshot->released = s_previous_held & ~held;
	snapshot->stick_x = stick_x;
	snapshot->stick_y = stick_y;
	s_previous_held = held;
	if (s_finished)
		s_running = false;
	return 1;
}

int pspAutoInputFinished(void)
{
	return s_finished ? 1 : 0;
}

int pspAutoInputStep(void)
{
	return s_running || s_finished ? s_index : -1;
}

unsigned int pspAutoInputHeld(void)
{
	return s_previous_held;
}
