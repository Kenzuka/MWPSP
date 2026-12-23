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
	// (`goto x y`: steer the pad toward that point instead of holding fixed inputs; `face x y`: turn to it, not walk)
	int goto_step;
	int face_step;
	int talk_step;
	int topic_step;         // (`topic <name>`: choose a dialogue topic in the open dialogue)
	int journal_step;       // (`journal <quest>`: log the current quest stage for the test driving the run)
	int choice_step;        // (`choice <value>`: pick a dialogue choice by its script value)
	int choice_value;
	int persuade_step;      // (`persuade <kind>`: 0 admire, 1 intimidate, 2 taunt, 3..5 bribe)
	int persuade_kind;
	int equip_step;         // (`equip <id>`: equip a carried item)
	int global_step;        // (`global <name>`: log a world global)
	int setjournal_step;    // (`setjournal <quest>:<index>`: set a quest stage)
	int setjournal_index;
	char target[64];        // (`goto npc <id>` / `face npc <id>`: resolved from the live actor each frame)
	float goto_x, goto_y;
} Step;

static Step s_steps[MAX_STEPS];
static int s_step_count;
static int s_index;
static bool s_running;
static bool s_finished;
static uint32_t s_start;
static uint32_t s_last;
// (a `goto` that stops moving is against something: turn aside and go on for a moment, then head for the point again)
static float s_goto_last_x, s_goto_last_y;
static int s_goto_last_index = -1;
static int s_goto_stuck;
static int s_goto_detour;
static int s_goto_detour_dir = 1;
static float s_goto_best;
// (a shut door stops a walk like a wall does: press Use once - a tap, so the game reads it as Use - then go on)
static int s_goto_tap;
static int s_goto_tapped;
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
		Step step = { 400000, 0, 0.0f, 0.0f, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, { 0 }, 0.0f, 0.0f };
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
			if (strcmp(token, "goto") == 0 || strcmp(token, "face") == 0)
			{
				char *end = NULL;
				step.goto_step = 1;
				step.face_step = strcmp(token, "face") == 0;   // (a turn only: the pad's look stick, no move)
				step.duration_us = step.face_step ? 6000000 : 12000000;   // (a cap: the step ends when it is done)
				has_length = true;
				has_stick = true;
				step.goto_x = strtof(cursor, &end);
				if (end != cursor)
					cursor = end;
				step.goto_y = strtof(cursor, &end);
				if (end != cursor)
					cursor = end;
				// (`npc <id>`: the point is the person's live position, asked for every frame)
				{
					char *scan = cursor;
					while (*scan == ' ' || *scan == '\t')
						++scan;
					if (strncmp(scan, "npc", 3) == 0 && (scan[3] == ' ' || scan[3] == '\t'))
					{
						scan += 4;
						int n = 0;
						while (*scan && *scan != '\r' && *scan != '\n' && n < (int)sizeof(step.target) - 1)
							step.target[n++] = *scan++;
						while (n > 0 && (step.target[n - 1] == ' ' || step.target[n - 1] == '\t'))
							--n;
						step.target[n] = 0;
						cursor = scan;
					}
				}
				continue;
			}
			if (strcmp(token, "choice") == 0)
			{
				char *end = NULL;
				long value = strtol(cursor, &end, 10);
				if (end != cursor)
				{
					step.choice_step = 1;
					step.choice_value = (int)value;
					cursor = end;
				}
				step.duration_us = 400000;
				has_length = true;
				continue;
			}
			if (strcmp(token, "persuade") == 0)
			{
				char *end = NULL;
				long kind = strtol(cursor, &end, 10);
				if (end != cursor)
				{
					step.persuade_step = 1;
					step.persuade_kind = (int)kind;
					cursor = end;
				}
				step.duration_us = 400000;
				has_length = true;
				continue;
			}
			if (strcmp(token, "talk") == 0 || strcmp(token, "topic") == 0 || strcmp(token, "journal") == 0
				|| strcmp(token, "setjournal") == 0 || strcmp(token, "equip") == 0 || strcmp(token, "global") == 0)
			{
				// (`talk <id>`: Use on that person, wherever they stand; `topic <name>`: pick a topic in the open
				// dialogue; `journal <quest>`: log the current quest stage; `setjournal <quest>:<index>`, `equip <id>`,
				// `global <name>`: dev harness helpers, not player input). The rest of the line is the id/name, spaces
				// kept.
				const bool topic = strcmp(token, "topic") == 0;
				const bool journal = strcmp(token, "journal") == 0;
				const bool setjournal = strcmp(token, "setjournal") == 0;
				const bool equip = strcmp(token, "equip") == 0;
				const bool global = strcmp(token, "global") == 0;
				char *scan = cursor;
				while (*scan == ' ' || *scan == '\t')
					++scan;
				int n = 0;
				while (*scan && *scan != '\r' && *scan != '\n' && n < (int)sizeof(step.target) - 1)
					step.target[n++] = *scan++;
				while (n > 0 && (step.target[n - 1] == ' ' || step.target[n - 1] == '\t'))
					--n;
				step.target[n] = 0;
				if (setjournal && n > 0)
				{
					char *colon = strchr(step.target, ':');
					if (colon)
					{
						*colon = 0;
						step.setjournal_index = atoi(colon + 1);
						step.setjournal_step = step.target[0] != 0;
					}
				}
				else if (journal)
					step.journal_step = n > 0;
				else if (topic)
					step.topic_step = n > 0;
				else if (equip)
					step.equip_step = n > 0;
				else if (global)
					step.global_step = n > 0;
				else
					step.talk_step = n > 0;
				step.duration_us = 400000;
				has_length = true;
				cursor = scan;
				continue;
			}
			// (one frame: a button the game must see as a tap - its Use action ignores a hold of a quarter second or more)
			if (strcmp(token, "tap") == 0)
			{
				// (a tenth of a second: one frame at the harness's 100 ms clamp, and still a tap to the game, whose Use
				// action wants the button back within a quarter. It is CROSS that goes down: a `tap` that held nothing
				// read as a step that did nothing, and a Use test waited out its run for a tap never sent)
				step.duration_us = 100000;
				step.held |= PSP_CTRL_CROSS;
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
	bool gotoMove = false;
	if (!s_finished && step->goto_step)
	{
		// A point to walk to: turn toward it with the look stick, and run with L (the gameplay movement layout's
		// forward button) once roughly facing it.
		// The game's forward direction is (sin yaw, cos yaw) in world units.
		float px, py, yaw;
		if (!pspAutoInputPose(&px, &py, &yaw))
		{
			stick_x = stick_y = 0.0f;
		}
		else
		{
			float gx = step->goto_x, gy = step->goto_y;
			bool resolved = true;
			if (step->target[0])
			{
				float tx, ty;
				resolved = pspAutoInputTarget(step->target, &tx, &ty) != 0;
				gx = resolved ? tx : px;
				gy = resolved ? ty : py;
			}
			const float dx = gx - px, dy = gy - py;
			const float distance = sqrtf(dx * dx + dy * dy);
			if (!resolved)
			{
				// (the person's cell is not read yet: stand and wait for them, not "arrived at 0,0")
				stick_x = stick_y = 0.0f;
			}
			else
			// (a door that moved the player to another cell leaves this point behind: the step is over, not a wall ahead)
			if (s_goto_last_index == s_index && distance > s_goto_best + 2000.0f)
			{
				pspLogf("autoinput: left the area (%.0f %.0f, %.0f units from %.0f %.0f): step done", px, py, distance, gx, gy);
				s_until = s_elapsed;
				stick_x = stick_y = 0.0f;
			}
			else if (distance < 30.0f)
			{
				// Arrived: end this step now (the next one, usually a tap, takes over)
				pspLogf("autoinput: arrived %.0f %.0f (was %.0f units away)", px, py, distance);
				s_until = s_elapsed;
				stick_x = stick_y = 0.0f;
			}
			else if (step->face_step)
			{
				// Turn where the point lies and stop there: the aim a tap needs, which a walk's last leg only approximates
				const float kPi = 3.14159265f;
				float turn = atan2f(dx, dy) - yaw;
				while (turn > kPi) turn -= 2.0f * kPi;
				while (turn < -kPi) turn += 2.0f * kPi;
				stick_x = turn * 2.0f;
				if (stick_x > 1.0f) stick_x = 1.0f;
				if (stick_x < -1.0f) stick_x = -1.0f;
				stick_y = 0.0f;
				if (fabsf(turn) < 0.03f)
				{
					s_until = s_elapsed;
					stick_x = 0.0f;
					pspLogf("autoinput: facing %.0f %.0f (was %.3f off)", gx, gy, turn);
				}
			}
			else
			{
				if (s_goto_last_index != s_index)
				{
					s_goto_last_index = s_index;
					s_goto_last_x = px;
					s_goto_last_y = py;
					s_goto_stuck = 0;
					s_goto_detour = 0;
					s_goto_best = distance;
					s_goto_tapped = 0;
				}
				// (a frame that moved the feet less than a unit with the move stick pushed is a frame against furniture,
				// an NPC or a rock: walk along it for a dozen frames, one side then the other, and try again)
				const float moved = sqrtf((px - s_goto_last_x) * (px - s_goto_last_x)
					+ (py - s_goto_last_y) * (py - s_goto_last_y));
				s_goto_last_x = px;
				s_goto_last_y = py;
				if (s_goto_detour > 0)
				{
					// (slide along at about forty-five degrees, not straight at the wall and not at the target)
					--s_goto_detour;
					const float kPi = 3.14159265f;
					float aside = atan2f(dx, dy) + (float)s_goto_detour_dir * 0.8f;
					float turnAside = aside - yaw;
					while (turnAside > kPi) turnAside -= 2.0f * kPi;
					while (turnAside < -kPi) turnAside += 2.0f * kPi;
					stick_x = turnAside * 2.0f;
					if (stick_x > 1.0f) stick_x = 1.0f;
					if (stick_x < -1.0f) stick_x = -1.0f;
					gotoMove = turnAside > -0.35f && turnAside < 0.35f;
					stick_y = 0.0f;
				}
				else if (moved < 0.5f)
				{
					if (++s_goto_stuck > 2)
					{
						s_goto_stuck = 0;
						if (!s_goto_tapped)
						{
							// (whatever is in the way might be a door: one Use tap, then walk on once it has swung)
							s_goto_tapped = 1;
							s_goto_tap = 1;
						}
						else
						{
							s_goto_detour = 8;
							// (the side that got closer last time is the one to keep; the other only when it did not)
							if (distance > s_goto_best - 50.0f)
								s_goto_detour_dir = -s_goto_detour_dir;
							else
								s_goto_best = distance;
							pspLogf("autoinput: detour at %.0f %.0f toward %.0f %.0f", px, py, gx, gy);
						}
					}
				}
				else
				{
					s_goto_stuck = 0;
					s_goto_tapped = 0;
				}
				if (s_goto_detour <= 0)
				{
					const float kPi = 3.14159265f;
					float bearing = atan2f(dx, dy);      // (the game's yaw: 0 is +y, a quarter turn is +x)
					float turn = bearing - yaw;
					while (turn > kPi) turn -= 2.0f * kPi;
					while (turn < -kPi) turn += 2.0f * kPi;
					stick_x = turn * 2.0f;
					if (stick_x > 1.0f) stick_x = 1.0f;
					if (stick_x < -1.0f) stick_x = -1.0f;
					gotoMove = turn > -0.20f && turn < 0.20f;
					stick_y = 0.0f;
				}
			}
		}
	}
	{
		// (once a second: what the steer saw, so a walk that will not start can be told from a stick that never moved)
		static uint32_t diag_at;
		if (step->goto_step && now_us - diag_at > 1000000u)
		{
			diag_at = now_us;
			float px, py, yaw;
			if (pspAutoInputPose(&px, &py, &yaw))
			{
				float gx = step->goto_x, gy = step->goto_y;
				if (step->target[0])
				{
					float tx, ty;
					if (!pspAutoInputTarget(step->target, &tx, &ty))
					{
						gx = px;
						gy = py;
					}
					else
					{
						gx = tx;
						gy = ty;
					}
				}
				const float dx = gx - px, dy = gy - py;
				const float bearing = atan2f(dx, dy);
				float turn = bearing - yaw;
				while (turn > 3.14159265f) turn -= 6.2831853f;
				while (turn < -3.14159265f) turn += 6.2831853f;
				pspLogf("autoinput: goto %.0f %.0f from %.0f %.0f yaw %.3f bearing %.3f turn %.3f stick %.2f %.2f",
					gx, gy, px, py, yaw, bearing, turn, stick_x, stick_y);
			}
		}
	}
	{
		static int talked = -1;
		if (step->talk_step && !s_finished && talked != s_index)
		{
			talked = s_index;
			pspAutoInputTalk(step->target);
			pspLogf("autoinput: talk to %s", step->target);
		}
		if (!step->talk_step && talked == s_index)
			talked = -1;
	}
	{
		static int topiced = -1;
		if (step->topic_step && !s_finished && topiced != s_index)
		{
			topiced = s_index;
			pspAutoInputTopic(step->target);
			pspLogf("autoinput: topic %s", step->target);
		}
		if (!step->topic_step && topiced == s_index)
			topiced = -1;
	}
	{
		static int journaled = -1;
		if (step->journal_step && !s_finished && journaled != s_index)
		{
			journaled = s_index;
			pspAutoInputJournal(step->target);
		}
		if (!step->journal_step && journaled == s_index)
			journaled = -1;
	}
	{
		static int chosen = -1;
		if (step->choice_step && !s_finished && chosen != s_index)
		{
			chosen = s_index;
			pspAutoInputChoice(step->choice_value);
		}
		if (!step->choice_step && chosen == s_index)
			chosen = -1;
	}
	{
		static int persuaded = -1;
		if (step->persuade_step && !s_finished && persuaded != s_index)
		{
			persuaded = s_index;
			pspAutoInputPersuade(step->persuade_kind);
		}
		if (!step->persuade_step && persuaded == s_index)
			persuaded = -1;
	}
	{
		static int equipped = -1;
		if (step->equip_step && !s_finished && equipped != s_index)
		{
			equipped = s_index;
			pspAutoInputEquip(step->target);
		}
		if (!step->equip_step && equipped == s_index)
			equipped = -1;
	}
	{
		static int globaled = -1;
		if (step->global_step && !s_finished && globaled != s_index)
		{
			globaled = s_index;
			pspAutoInputGlobal(step->target);
		}
		if (!step->global_step && globaled == s_index)
			globaled = -1;
	}
	{
		static int journalSet = -1;
		if (step->setjournal_step && !s_finished && journalSet != s_index)
		{
			journalSet = s_index;
			pspAutoInputSetJournal(step->target, step->setjournal_index);
		}
		if (!step->setjournal_step && journalSet == s_index)
			journalSet = -1;
	}
	unsigned int held = s_finished ? 0 : step->held;
	if (gotoMove)
		held |= PSP_CTRL_LTRIGGER;
	if (s_goto_tap)
	{
		held |= PSP_CTRL_CROSS;
		--s_goto_tap;
	}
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
