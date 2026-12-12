#include <algorithm>
#include <cmath>
#include <cstdio>

#include "components/debug/debuglog.hpp"
#include "mwgui/windowmanagerimp.hpp"
#include "mwbase/session.hpp"

// Hours of rest one frame passes while the rest screen counts them off
static const int kRestFramesPerHour = 4;

// ---- Rest and wait

// (OpenMW asks the actors in the scene, MechanicsManager::getEnemiesNearby: a disabled one is out of it, whatever it was
// doing when it went)
bool Session::enemiesNear()
{
	bool enemies = false;
	w.forLoadedRefs([&](int i) {
		const Ref& r = w.refs[i];
		enemies |= r.ai == AI_COMBAT && !r.dead && r.visible() && w.distanceToPlayer(i) < 3000.0f;
	});
	return enemies;
}

// OpenMW's getRestEnabled: EnableRest has run, or character creation has finished (CharGenState -1)
bool Session::restEnabled()
{
	auto cg = w.globals.find("chargenstate");
	return (w.menusEnabled & MENU_REST) || !w.game.chargen || (cg != w.globals.end() && cg->second == -1.0f);
}

// Morrowind's refusals first (World::canRest): enemies about, in the air or in water. Where sleeping is
// illegal only waiting is offered, except in a bed.
void Session::openRest(bool bed)
{
	if (enemiesNear())
	{
		notify(w.game.gmst("snotifymessage2", "You can't rest here enemies are nearby."));
		return;
	}
	if ((!w.player.onGround && !w.player.flying) || w.player.swimming)
	{
		notify(w.game.gmst("snotifymessage1", "You can only rest on solid ground."));
		return;
	}
	restBed = bed;
	// (a werewolf only waits: OpenMW's canRest gives no sleep in wolf form, the menu says so)
	restSleep = bed || ((w.current < 0 || !w.cells[w.current].noSleep) && !w.stats.werewolf);
	restDone = -1;
	restHours = restHours < 1 ? 1 : restHours > 24 ? 24 : restHours;
	openScreen(SCR_REST);
	focus = restSleep ? 1 : 0;
}

void Session::drawRest()
{
	PlayerStats& s = w.stats;
	const UiInput& in = uiIn();
	uiCaption(w.game.gmst(restSleep ? "srest" : "swait", restSleep ? "Rest" : "Wait"), dateText());

	float cur[3] = { s.health, s.magicka, s.fatigue }, max[3] = { s.healthMax, s.magickaMax, s.fatigueMax };
	u32 colors[3] = { col::health, col::magicka, col::fatigue };
	for (int i = 0; i < 3; i++)
	{
		float y = 30 + i * 15;
		uiBar(40, y, 240, 12, max[i] > 0 ? cur[i] / max[i] : 0, colors[i]);
		char buf[32];
		snprintf(buf, sizeof(buf), "%d/%d", (int)cur[i], (int)max[i]);
		uiTextCentered(160, y + 6 - uiLineHeight(0.36f) / 2, 0.36f, col::textPressed, buf);
	}

	if (restDone >= 0)
	{
		char buf[64];
		snprintf(buf, sizeof(buf), "%s  %d / %d", restSleep ? "Resting" : "Waiting", restDone, restTotal);
		uiTextCentered(160, 96, 0.5f, col::text, buf);
		uiBar(40, 120, 240, 12, restTotal > 0 ? (float)restDone / restTotal : 1.0f, col::header);
		const bool stop = uiButton(110, 196, 100, 32, w.game.gmst("scancel", "Cancel"), true) || (in.down & KEY_B);
		restUpdate(stop);
		return;
	}

	std::string ask = restSleep ? w.game.gmst("srestmenu1", "How many hours?")
		: w.stats.werewolf ? w.game.gmst("swerewolfrestmessage", "You cannot rest in werewolf form.")
		: w.game.gmst("srestillegal", "Resting here is illegal. You'll need to find a bed.");
	std::vector<std::string> lines = uiWrap(ask, 300, 0.42f);
	for (size_t i = 0; i < lines.size() && i < 2; i++)
		uiTextCentered(160, 76 + i * uiLineHeight(0.42f), 0.42f, restSleep ? col::text : col::health, lines[i]);

	// Hours: D-pad up / down, the - and + buttons, or a tap on the bar
	if (in.down & KEY_UP) restHours++;
	if (in.down & KEY_DOWN) restHours--;
	if (uiButton(16, 104, 34, 28, "-")) restHours--;
	if (uiButton(270, 104, 34, 28, "+")) restHours++;
	if (in.touching && in.touchX >= 56 && in.touchX < 264 && in.touchY >= 100 && in.touchY < 136)
		restHours = 1 + (int)roundf((in.touchX - 60) / 200.0f * 23.0f);
	restHours = restHours < 1 ? 1 : restHours > 24 ? 24 : restHours;
	uiRect(60, 114, 200, 8, col::panel);
	uiFrame(60, 114, 200, 8);
	float knob = 60 + (restHours - 1) / 23.0f * 200.0f;
	uiRect(knob - 4, 108, 8, 20, col::header);
	uiTextCentered(160, 138, 0.5f, col::text, std::to_string(restHours) + " " + w.game.gmst("srestmenu2", "Hours"));
	if (restSleep && s.levelProgress >= levelUpTotal())
		uiTextCentered(160, 164, 0.42f, col::header, "You will level up when you wake.");

	std::vector<std::string> labels;
	if (restSleep)
		labels.push_back(w.game.gmst("suntilhealed", "Until Healed"));
	labels.push_back(w.game.gmst(restSleep ? "srest" : "swait", restSleep ? "Rest" : "Wait"));
	labels.push_back(w.game.gmst("scancel", "Cancel"));
	int b = buttonRow(labels, focus, 200, 32);
	int hours = 0;
	if (restSleep && b == 0)
		hours = hoursToHeal();
	else if (b == (int)labels.size() - 2)
		hours = restHours;
	if (hours > 0)
		startRest(hours);
	else if (b == (int)labels.size() - 1 || (in.down & KEY_B))
		closeScreen();
}
