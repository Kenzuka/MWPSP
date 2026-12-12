#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "components/debug/log.hpp"
#include "mwbase/session.hpp"
#include "mwdialogue/dialoguemanagerimp.hpp"

// Morrowind's persuasion (OpenMW's getPersuasionDispositionChange): ratings from Speechcraft / Mercantile,
// Personality, Luck, reputation and level, the player's against the NPC's, scaled by how far their disposition is
// from 50. The result is a temporary change (gone at Goodbye) and a permanent one; Intimidate and Taunt also
// move Fight and Flee, a bribe costs its gold only when it works, and the NPC keeps it
void Session::persuade(int kind)
{
	Ref& npc = w.refs[dlg.ref];
	if (npc.actor < 0)
		return;
	const ActorDef& def = w.game.actors[npc.actor];
	auto g = [&](const char* name, float fb) { return w.game.gmstf(name, fb); };
	int disp = w.disposition(dlg.ref);     // what they feel now
	float t = persuadeChance(dlg.ref, kind);              // (mwmechanics/formulas.cpp)
	float minChange = g("iperminchange", 5.0f), dieMult = g("fperdierollmult", 0.15f), tempMult = g("fpertempmult", 1.0f);
	int roll = persuadeRoll >= 0 ? persuadeRoll : rand() % 100;
	bool ok = roll <= t;
	float x = 0.0f, y = 0.0f;
	int fight = npc.fight >= 0 ? npc.fight : def.fight;
	int flee = npc.flee >= 0 ? npc.flee : def.flee;
	if (kind == 0)
	{
		float c = floorf(dieMult * (t - roll));
		x = ok ? fmaxf(minChange, c) : c;
	}
	else if (kind == 1)
	{
		float r = roll != (int)t ? floorf(t - roll) : 1.0f;
		if (ok)
		{
			float s = floorf(r * dieMult * tempMult);
			flee = std::max(0, std::min(100, flee + (int)fmaxf(minChange, s)));
			fight = std::max(0, std::min(100, fight + (int)fminf(-minChange, -s)));
		}
		float c = -fabsf(floorf(r * dieMult));
		if (ok)
		{
			if (fabsf(c) < minChange)
				y = x = minChange;
			else
			{
				x = -floorf(c * tempMult);
				y = c;
			}
		}
		else
		{
			x = floorf(c * tempMult);
			y = c;
		}
	}
	else if (kind == 2)
	{
		float c = fabsf(floorf(t - roll));
		if (ok)
		{
			float s = c * dieMult * tempMult;
			flee = std::max(0, std::min(100, flee + std::min(-(int)minChange, (int)-s)));
			fight = std::max(0, std::min(100, fight + std::max((int)minChange, (int)s)));
		}
		x = floorf(-c * dieMult);
		if (ok && fabsf(x) < minChange)
			x = -minChange;
	}
	else
	{
		float c = floorf((t - roll) * dieMult);
		x = ok ? fmaxf(minChange, c) : c;
		static const int bribe[3] = { 10, 100, 1000 };
		if (ok)
		{
			w.removeItem("gold_001", bribe[kind - 3]);
			npc.gold += bribe[kind - 3];
		}
	}
	int temp = (int)(kind == 1 ? x : x * tempMult);
	temp = std::max(-disp, std::min(100 - disp, temp));
	int perm = kind == 1 ? (ok ? -(int)(temp / tempMult) : (int)y) : (int)(temp / tempMult);
	npc.fight = fight;
	npc.flee = flee;
	dialoguePersuaded(dlg, w, temp, perm);
	useSkill(25, ok ? 0 : 1);             // Speechcraft: a success, or (less) a failure
	logf("persuade: %d on %s, roll %d, %s, disposition %d -> %d (temp %d, perm %d), fight %d", kind, npc.id.c_str(), roll,
		ok ? "success" : "fail", disp, w.disposition(dlg.ref), temp, perm, fight);
	static const char* topics[6][2] = { { "Admire Fail", "Admire Success" }, { "Intimidate Fail", "Intimidate Success" },
		{ "Taunt Fail", "Taunt Success" }, { "Bribe Fail", "Bribe Success" }, { "Bribe Fail", "Bribe Success" },
		{ "Bribe Fail", "Bribe Success" } };
	dialogueReact(dlg, w, *this, topics[kind][ok]);
	wordsRevision = -1;
	screen = SCR_DIALOGUE;
}
