#ifndef MWPSP_AUTOINPUT_H
#define MWPSP_AUTOINPUT_H

#include <stdint.h>

#include "input.h"

#ifdef __cplusplus
extern "C" {
#endif

// Scripted pad input for reproducible verification runs. Only compiled in when the build sets MWPSP_AUTOINPUT=1; a
// released EBOOT has no path to it at all. Returns 1 when a script was read, 0 when the file is missing or unusable.
int pspAutoInputLoad(const char *path);

// Replaces a sampled snapshot with the step due at this point of the run, keeping the button edges the runtime expects
// (pressed on the step's first frame, released on the one after its last). Returns 1 while a script drives the pad.
int pspAutoInputApply(PspInputSnapshot *snapshot, uint32_t now_us);

// 1 once every step has run: the run is over and the caller can close the emulator.
int pspAutoInputFinished(void);

// The step now driving the pad (-1 before the script starts) and the buttons it holds: the run's own log prints these.
int pspAutoInputStep(void);
unsigned int pspAutoInputHeld(void);

// What a `goto` step steers by: the player's feet and facing. The runtime provides it (cell_runtime.cpp); 0 when no
// world is loaded yet, and the harness then holds the pad still.
int pspAutoInputPose(float *x, float *y, float *yaw);
// A live actor's position by id (the harness aims at where a person stands now, not where the ESM placed them)
int pspAutoInputTarget(const char *id, float *x, float *y);
// The Use action on a named reference (the harness's way into a dialogue without a lucky aim)
int pspAutoInputTalk(const char *id);
int pspAutoInputTopic(const char *topic);
// Log the current stage of one quest (the harness's `journal <quest>` step; mirrors testdrive EXPECT:journal)
int pspAutoInputJournal(const char *quest);
// Pick one dialogue choice by script value (the harness's `choice <value>` step; mirrors testdrive CHOICE:value)
int pspAutoInputChoice(int value);
// Run one persuasion action in the open dialogue (0 admire, 1 intimidate, 2 taunt, 3..5 bribe 10/100/1000)
int pspAutoInputPersuade(int kind);
// Equip a carried inventory item by id, and log one world global (verification helpers)
int pspAutoInputEquip(const char *id);
int pspAutoInputGlobal(const char *name);
// Set a quest journal stage (verification helper: mirrors testdrive JOURNAL:<quest>:<index>)
int pspAutoInputSetJournal(const char *quest, int index);

#ifdef __cplusplus
}
#endif

#endif
