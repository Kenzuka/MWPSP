#include "mwbase/session.hpp"
#include "components/debug/log.hpp"

void Session::trainerSkills(int best[3])
{
	if (barterRef < 0 || barterRef >= static_cast<int>(w.refs.size()))
	{
		best[0] = best[1] = best[2] = -1;
		return;
	}
	const int actor = w.refs[barterRef].actor;
	if (actor < 0 || actor >= static_cast<int>(w.game.actors.size()))
	{
		best[0] = best[1] = best[2] = -1;
		return;
	}
	const ActorDef& def = w.game.actors[actor];
	best[0] = best[1] = best[2] = -1;
	for (int k = 0; k < 27; ++k)
		for (int j = 0; j < 3; ++j)
			if (best[j] < 0 || def.skills[k] > def.skills[best[j]])
			{
				for (int m = 2; m > j; --m)
					best[m] = best[m - 1];
				best[j] = k;
				break;
			}
}

int Session::trainPrice(int skill)
{
	return trainPriceFor(barterRef, skill);
}

bool Session::trainSkill(int k)
{
	if (barterRef < 0 || barterRef >= static_cast<int>(w.refs.size()))
		return false;
	const int actor = w.refs[barterRef].actor;
	if (actor < 0 || actor >= static_cast<int>(w.game.actors.size()) || k < 0 || k >= 27)
		return false;
	const ActorDef& def = w.game.actors[actor];
	const PlayerStats& s = w.stats;
	int price = trainPrice(k);
	std::string msg;
	if (w.itemCount("gold_001") < price)
		msg = "You don't have enough gold.";
	else if (baseSkill(k) >= def.skills[k])
		msg = "You are already as skilled as your trainer.";
	else if (k < static_cast<int>(w.game.skills.size()) && w.game.skills[k].attribute >= 0
		&& w.game.skills[k].attribute < 8 && baseSkill(k) >= s.attributes[w.game.skills[k].attribute])
		msg = w.game.gmst("snotifymessage17", "Your governing attribute is too low to be trained further.");
	if (!msg.empty())
	{
		notify(msg);
		logf("training: refused: %s", msg.c_str());
		return false;
	}
	if (!raiseSkill(k))
	{
		logf("training: skill %d not raised, no gold taken", k);
		return false;
	}
	w.removeItem("gold_001", price);
	w.refs[barterRef].gold += price;
	w.gameHour += 2.0f;
	rechargeItems(2.0f * 3600.0f / w.timescale());
	fade = 1.0f;
	fadeRate = 5.0f;
	logf("training: skill %d for %d gold", k, price);
	return true;
}
