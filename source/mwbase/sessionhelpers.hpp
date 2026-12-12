#pragma once

// What mwbase/session.cpp and the activation code share
#include <algorithm>
#include <array>
#include <functional>
#include <string>

#if defined(PSP)
#include "platform/time.hpp"
#else
#include <3ds.h>
#endif

#include <cmath>
#include <cstdlib>
#include <cstring>

#include <malloc.h>

#include "mwbase/session.hpp"

static const float kReach = 192.0f;          // iMaxActivateDist

// Select the class produced by the inherited class questionnaire. Keep this
// rule shared by the desktop UI and native platform frontends.
static inline std::string generatedClass(const int* n)
{
	int combat = n[0], magic = n[1], stealth = n[2];
	if (combat > 7) return "Warrior";
	if (magic > 7) return "Mage";
	if (stealth > 7) return "Thief";
	switch (combat)
	{
	case 4: return "Rogue";
	case 5: return stealth == 3 ? "Scout" : "Archer";
	case 6: return stealth == 1 ? "Barbarian" : stealth == 3 ? "Crusader" : "Knight";
	case 7: return "Warrior";
	}
	switch (magic)
	{
	case 4: return "Spellsword";
	case 5: return "Witchhunter";
	case 6: return combat == 2 ? "Sorcerer" : combat == 3 ? "Healer" : "Battlemage";
	case 7: return "Mage";
	}
	switch (stealth)
	{
	case 3: return magic == 3 ? "Bard" : "Warrior";
	case 5: return magic == 3 ? "Monk" : "Pilgrim";
	case 6: return magic == 1 ? "Agent" : magic == 3 ? "Assassin" : "Acrobat";
	case 7: return "Thief";
	}
	return "Warrior";
}

// update's time by part (the profile line each second): from since to now into g_profParts[part]
static inline u64 profTick()
{
#if defined(PSP)
	return platformMonotonicMicroseconds();
#else
	return svcGetSystemTick();
#endif
}

static inline void profAdd(int part, u64& since)
{
	u64 now = profTick();
#if defined(PSP)
	g_profParts[part] += (now - since) / 1000.0f;
#else
	g_profParts[part] += (now - since) * 1000.0f / SYSCLOCK_ARM11;
#endif
	since = now;
}

// ... into PROF_OTHER and the part of it this was (PROF_O_*)
static inline void profAddOther(int part, u64& since)
{
	u64 now = profTick();
#if defined(PSP)
	float ms = (now - since) / 1000.0f;
#else
	float ms = (now - since) * 1000.0f / SYSCLOCK_ARM11;
#endif
	g_profParts[PROF_OTHER] += ms;
	g_profParts[part] += ms;
	since = now;
}

// ... into a part of a longer span without moving that span's start (the sounds' parts inside PROF_SOUND)
static inline void profAddPart(int part, u64 since)
{
	u64 now = profTick();
#if defined(PSP)
	g_profParts[part] += (now - since) / 1000.0f;
#else
	g_profParts[part] += (now - since) * 1000.0f / SYSCLOCK_ARM11;
#endif
}
