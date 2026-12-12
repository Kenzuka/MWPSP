#include "components/debug/profile.hpp"

#include <cstdlib>

#include "platform/console.hpp"

int g_profCalls[PCALL_COUNT];
unsigned int g_collisionTrisVisited;

bool cadenceOn(int which)
{
	static int off = -1;
	if (off < 0)
	{
		const char* e = getenv("MW3DS_NOCADENCE");
		off = e ? atoi(e) : 0;
	}
	// The cadences that move when a person reacts (a sighting, a greeting a few frames later) are the slow CPU's: a fast
	// one keeps every frame, and the scripted questlines keep their timing. The floor walk and the monitor gate change
	// nothing a person does
	if (!g_profile.slowCpu && which != CAD_FLOOR && which != CAD_MONITOR)
		return false;
	return !(off & which);
}
