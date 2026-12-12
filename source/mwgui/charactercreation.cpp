// Character creation: the name
#include <algorithm>
#include <array>
#include <functional>
#include <sys/stat.h>
#if !defined(PSP)
#include <tex3ds.h>
#include <citro2d.h>
#include "components/debug/debuglog.hpp"
#else
#include "psp/log.h"
#endif
#include "mwbase/session.hpp"

#include <cmath>
#include <cstdlib>
#include <cstring>

#include <malloc.h>

void Session::setName(const std::string& name)
{
	w.stats.name = name.empty() ? "Stranger" : name;
	wantName = false;
#if defined(PSP)
	pspLogf("chargen: name %s", w.stats.name.c_str());
#else
	logf("chargen: name %s", w.stats.name.c_str());
#endif
}
