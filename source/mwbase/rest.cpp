// Shared rest and wait rules used by the desktop UI and the native PSP UI.
#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "components/debug/log.hpp"
#include "mwbase/session.hpp"

int Session::hoursToHeal() const
{
	const PlayerStats& s = w.stats;
	const float hp = 0.1f * s.attributes[ATTR_ENDURANCE];
	const float mp = w.game.gmstf("frestmagicmult", 0.15f) * s.attributes[ATTR_INTELLIGENCE];
	const float hh = hp > 0.0f ? (s.healthMax - s.health) / hp : 1.0f;
	const float mh = mp > 0.0f ? (s.magickaMax - s.magicka) / mp : 1.0f;
	return static_cast<int>(ceilf(fmaxf(1.0f, fmaxf(hh, mh))));
}

// One hour passes. Sleeping restores health and magicka; both rest and wait restore fatigue and advance effects.
void Session::restHour()
{
	PlayerStats& s = w.stats;
	w.gameHour += 1.0f;
	w.syncTime();
	const int endurance = s.attributes[ATTR_ENDURANCE];
	if (restSleep)
	{
		s.health = fminf(s.healthMax, s.health + 0.1f * endurance);
		if (w.effectTotal(136) <= 0.0f)
			s.magicka = fminf(s.magickaMax, s.magicka + w.game.gmstf("frestmagicmult", 0.15f) * s.attributes[ATTR_INTELLIGENCE]);
	}
	const float perSecond = (w.game.gmstf("ffatiguereturnbase", 2.5f)
		+ w.game.gmstf("ffatiguereturnmult", 0.02f) * (1.0f - playerLoad))
		* w.game.gmstf("fendfatiguemult", 0.04f) * endurance;
	if (s.fatigue < s.fatigueMax)
		s.fatigue = fminf(s.fatigueMax, s.fatigue + 3600.0f * perSecond);
	updateEffects(3600.0f / w.timescale());
	rechargeItems(3600.0f / w.timescale());
	++restDone;
}

void Session::startRest(int hours)
{
	if (!autotest || restAutosave)
		autosave();
	restTotal = hours;
	restDone = 0;
	restFrames = 0;
	w.pcSleeping = restSleep;
	w.wakeUp = false;
	restInterruptAt = -1;
	restInterruptList.clear();
	const LevelCell* here = w.current >= 0 ? &w.cells[w.current] : nullptr;
	if (restSleep && !restBed && here && !here->interior && !here->region.empty())
	{
		auto rg = w.game.regions.find(here->region);
		if (rg != w.game.regions.end() && !rg->second.sleep.empty()
			&& 1 + rand() % hours < w.game.gmstf("fsleeprandmod", 0.25f) * hours)
		{
			restInterruptAt = std::max(1, static_cast<int>(w.game.gmstf("fsleeprestmod", 0.3f) * hours));
			restInterruptList = rg->second.sleep;
		}
	}
}

void Session::finishRest()
{
	const bool slept = restSleep && restDone > 0;
	logf("rest: %d of %d hours %s, %s", restDone, restTotal, restSleep ? "asleep" : "waiting", dateText().c_str());
	w.pcSleeping = false;
	w.wakeUp = false;
	restDone = -1;
	closeScreen();
	fade = 1.0f;
	fadeRate = 5.0f;
	if (slept && w.stats.levelProgress >= levelUpTotal())
	{
		levelPicks.clear();
		levelCursor = 0;
		openScreen(SCR_LEVELUP);
		playSound(-1, "levelUP");
	}
}

void Session::restUpdate(bool cancel)
{
	if (restDone < 0)
		return;
	if (!cancel && !w.wakeUp && ++restFrames >= 4)
	{
		restFrames = 0;
		restHour();
		if (restInterruptAt >= 0 && restDone >= restInterruptAt)
		{
			const std::string id = w.game.pickLeveled(restInterruptList, w.stats.level);
			const float fx = sinf(w.player.yaw), fy = cosf(w.player.yaw);
			const float pos[3] = { w.player.feet[0] + fx * 300.0f, w.player.feet[1] + fy * 300.0f, w.player.feet[2] + 50.0f };
			const int ref = id.empty() ? -1 : w.spawnActor(id, pos, w.player.yaw + 3.14159f);
			logf("rest: interrupted after %d hours by %s", restDone, id.c_str());
			restInterruptAt = -1;
			if (ref >= 0)
			{
				notify(w.game.gmst("ssleepinterrupt", "Your rest has been interrupted."));
				finishRest();
				return;
			}
		}
	}
	if (cancel || w.wakeUp || restDone >= restTotal)
		finishRest();
}
