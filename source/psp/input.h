#ifndef MWPSP_INPUT_H
#define MWPSP_INPUT_H

#include <stdint.h>

typedef struct
{
	uint32_t held;
	uint32_t pressed;
	uint32_t released;
	float stick_x;
	float stick_y;
} PspInputSnapshot;

#ifdef __cplusplus
extern "C" {
#endif

// Set the radial dead zone in normalized units (0..1). Returns 0 for an invalid value.
int pspInputInit(float dead_zone);

// Update the radial dead zone without resetting button edge state.
int pspInputSetDeadZone(float dead_zone);

// Samples the PSP pad and derives button edges relative to the preceding sample.
void pspInputSample(PspInputSnapshot *snapshot);

#ifdef __cplusplus
}
#endif

#endif
