#include "mwbase/session.hpp"

#include <cmath>
#include <algorithm>
#include <cstdio>
#include <cstdlib>

#include "components/debug/log.hpp"

bool Session::isCompanion(int ref)
{
	if (ref < 0 || ref >= static_cast<int>(w.refs.size()))
		return false;
	const int script = w.refs[ref].script;
	if (script < 0 || script >= static_cast<int>(w.scripts.size()))
		return false;
	const float* value = w.scripts[script].local("companion");
	return value && static_cast<int>(*value) != 0;
}

void Session::pickUp(int ref)
{
	if (ref < 0 || ref >= static_cast<int>(w.refs.size()))
		return;
	Ref& target = w.refs[ref];
	const char* sound = "Item Misc Up";
	if (target.type == "BOOK") sound = "Item Book Up";
	else if (target.type == "ALCH") sound = "Item Potion Up";
	else if (target.type == "INGR") sound = "Item Ingredient Up";
	else if (target.type == "WEAP") sound = "Item Weapon Shortblade Up";
	else if (target.type == "CLOT") sound = "Item Clothes Up";
	else if (target.type == "ARMO") sound = "Item Armor Medium Up";
	else if (target.type == "LOCK") sound = "Item Lockpick Up";
	else if (target.type == "PROB") sound = "Item Probe Up";
	else if (target.type == "REPA") sound = "Item Repair Up";
	else if (target.type == "APPA") sound = "Item Apparatus Up";
	else if (target.idLower.rfind("gold_", 0) == 0) sound = "Item Gold Up";
	logf("pickup: %s x%d ref %d owned %d", target.id.c_str(), target.count > 0 ? target.count : 1, ref,
		w.ownedByOther(ref) ? 1 : 0);
	playSound(-1, sound);
	if (w.ownedByOther(ref))
		takeOwned(ref, target.id, target.count > 0 ? target.count : 1);
	w.pickUp(ref);
	logf("pickup: complete %s ref %d carried %d", target.id.c_str(), ref, w.itemCount(target.id));
	logFlush();
}

bool Session::enemiesNear()
{
	bool found = false;
	w.forLoadedRefs([&](int i) {
		const Ref& ref = w.refs[i];
		found |= ref.ai == AI_COMBAT && !ref.dead && ref.visible() && w.distanceToPlayer(i) < 3000.0f;
	});
	return found;
}

void Session::goToJail()
{
	const int days = std::max(1, w.bounty / 100);
	w.pcInJail = 2;
	w.gameHour += 24.0f * days;
	if (w.corprusSince >= 0.0f)
		w.corprusSince += 24.0f * days;
	rechargeItems(24.0f * days * 3600.0f / w.timescale());
	w.bounty = 0;
	w.crimePaid();
	w.globals["pccrimelevel"] = 0.0f;
	w.confiscateStolen();
	for (int day = 0; day < days; ++day)
	{
		const int skill = std::rand() % 27;
		if (skill == 18 || skill == 19)
			++w.stats.skillBonus[skill];
		else if (w.stats.skills[skill] > 0)
			--w.stats.skillBonus[skill];
	}
	w.recomputeStats();
	fade = 1.0f;
	char message[160];
	const char* format = w.game.gmst(days == 1 ? "snotifymessage42" : "snotifymessage43",
		days == 1 ? "You have been released after %d day." : "You have been released after %d days.").c_str();
	std::snprintf(message, sizeof(message), format, days);
	notify(message);

	const float* origin = w.cells[w.current].interior ? w.lastOutside : w.player.feet;
	const GameData::PrisonMarker* nearest = nullptr;
	int cell = -1;
	float bestDistance = 1.0e30f;
	for (const auto& marker : w.game.prisonMarkers)
	{
		const float dx = marker.pos[0] - origin[0], dy = marker.pos[1] - origin[1];
		const float distance = dx * dx + dy * dy;
		const int candidate = w.gridCell(static_cast<int>(std::floor(marker.pos[0] / 8192.0f)),
			static_cast<int>(std::floor(marker.pos[1] / 8192.0f)));
		if (distance < bestDistance && candidate >= 0)
		{
			bestDistance = distance;
			nearest = &marker;
			cell = candidate;
		}
	}
	if (nearest)
		teleportPlayer(cell, nearest->pos, 0.0f);
	logf("jail: %d days, released outside %s", days, nearest ? nearest->cell.c_str() : "nowhere (stays in place)");
}
