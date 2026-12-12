#include "platform/paths.hpp"

std::string platformCachePath(const char* filename)
{
#if defined(__PSP__)
	return std::string("ms0:/PSP/GAME/MWPSP/") + filename;
#else
	return std::string("sdmc:/3ds/mw3ds/") + filename;
#endif
}
