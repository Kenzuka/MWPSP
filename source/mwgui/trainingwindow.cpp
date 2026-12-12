// Training a skill at an NPC
#include <cmath>
#include <cstdio>
#include <cstring>
#include "components/debug/debuglog.hpp"
#include "mwgui/windowmanagerimp.hpp"
#include "mwbase/session.hpp"

// Trainers teach their three best skills, one point at a time: fTrainingMod x the current
// level, at their barter price; two hours pass
void Session::drawTraining()
{
	const Ref& r = w.refs[barterRef];
	const ActorDef& def = w.game.actors[r.actor];
	PlayerStats& s = w.stats;
	int gold = w.itemCount("gold_001");
	header(w.game.gmst("strain", "Training") + " - " + def.name, "Gold: " + std::to_string(gold));
	int best[3];
	trainerSkills(best);
	std::vector<std::string> rows;
	int prices[3];
	for (int j = 0; j < 3; j++)
	{
		prices[j] = trainPrice(best[j]);
		rows.push_back(skillName(w, best[j]) + " " + std::to_string(s.skills[best[j]]) + " -> "
			+ std::to_string(s.skills[best[j]] + 1) + "   " + std::to_string(prices[j]) + "g");
	}
	uiList(list2, 4, 24, 312, 176, rows, 0.5f, true);
	int sel = list2.selected < 3 ? list2.selected : -1;
	int b = buttonRow({ "Train", w.game.gmst("sdone", "Done") }, focus);
	if (b == 0 && sel >= 0)
		trainSkill(best[sel]);
	else if (b == 1 || (uiIn().down & KEY_B))
	{
		barterRef = -1;
		screen = SCR_DIALOGUE;
	}
}
