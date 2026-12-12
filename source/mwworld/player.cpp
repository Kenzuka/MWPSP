// The player's race, class, birthsign and derived stats

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <malloc.h>
#include <array>
#include <functional>
#include <sys/stat.h>
#include "components/debug/log.hpp"
#include "components/debug/profile.hpp"
#include "mwbase/sessionhelpers.hpp"

float World::fatigueTerm(float fatigue, float fatigueMax) const
{
	float normalised = floorf(fatigueMax) == 0.0f ? 1.0f : fminf(1.0f, fmaxf(0.0f, fatigue / fatigueMax));
	return game.gmstf("ffatiguebase", 1.25f) - game.gmstf("ffatiguemult", 0.5f) * (1.0f - normalised);
}

float World::raceWeight(const std::string& race, bool female) const
{
	for (const RaceDef& rc : game.races)
		if (strcasecmp(rc.id.c_str(), race.c_str()) == 0)
			return rc.weight[female ? 1 : 0];
	return 1.0f;
}

float World::walkSpeedFor(int speed) const
{
	float minimum = game.gmstf("fminwalkspeed", 100.0f);
	return minimum + 0.01f * speed * (game.gmstf("fmaxwalkspeed", 200.0f) - minimum);
}

float World::runSpeedFor(int speed, int athletics) const
{
	return walkSpeedFor(speed) * (0.01f * athletics * game.gmstf("fathleticsrunbonus", 1.0f)
		+ game.gmstf("fbaserunmultiplier", 1.75f));
}

float World::jumpSpeedFor(int acrobatics, float jump, float load, bool running, float fatigue) const
{
	if (load > 1.0f)
		return 0.0f;
	float a = static_cast<float>(acrobatics), b = 0.0f;
	if (a > 50.0f)
	{
		b = a - 50.0f;
		a = 50.0f;
	}
	float mult = game.gmstf("fjumpacromultiplier", 4.0f);
	float value = game.gmstf("fjumpacrobaticsbase", 128.0f) + powf(a / 15.0f, mult) + 3.0f * b * mult + jump * 64.0f;
	value *= game.gmstf("fjumpencumbrancebase", 0.5f)
		+ game.gmstf("fjumpencumbrancemultiplier", 0.5f) * (1.0f - fminf(1.0f, load));
	if (running)
		value *= game.gmstf("fjumprunmultiplier", 1.0f);
	value *= fatigue;
	return (value + 8.96f * 69.99125f) / 3.0f;
}

World::PlayerMovementState World::preparePlayerMovement(PlayerInput& in, bool menu, bool weaponOut)
{
	if (effectTotal(45) > 0.0f)
	{
		in.moveX = in.moveY = 0.0f;
		in.jump = in.attack = in.cast = false;
	}
	if (forceSneak)
		in.sneak = true;
	player.waterWalk = effectTotal(2) > 0.0f;
	player.slowFall = effectTotal(11) > 0.0f;
	player.levitate = levitationDisabled ? 0.0f : effectTotal(10);
	player.swimBoost = effectTotal(1);

	static float packWeight = 0.0f;
	if (frame % 4 == 0 || frame < 4 || !cadenceOn(CAD_WEIGHT))
	{
		packWeight = 0.0f;
		for (auto& it : inventory)
			if (const Object* o = game.object(it))
				packWeight += o->weight * it.count;
	}
	float weight = stats.werewolf ? 0.0f : effectTotal(7) - effectTotal(8) + packWeight;
	float capacity = game.gmstf("fencumbrancestrmult", 5.0f) * stats.attributes[ATTR_STRENGTH];
	float load = capacity > 0.0f ? fmaxf(0.0f, weight) / capacity : 0.0f;
	bool over = load > 1.0f;
	player.loadSpeed = over ? 0.0f : 1.0f - game.gmstf("fencumberedmoveeffect", 0.3f) * fminf(1.0f, load);
	float effectiveLoad = fminf(1.0f, load);

	int wx = weatherNow;
	if ((wx == 6 || wx == 7 || wx == 9) && current >= 0 && cells[current].underSky()
		&& (fabsf(in.moveX) + fabsf(in.moveY)) > 0.1f)
	{
		float direction[2];
		stormDirection(wx, player.feet, direction);
		float yaw = player.yaw;
		float mx = sinf(yaw) * in.moveY + cosf(yaw) * in.moveX;
		float my = cosf(yaw) * in.moveY - sinf(yaw) * in.moveX;
		float magnitude = sqrtf(mx * mx + my * my);
		if (magnitude > 0.01f)
		{
			float alignment = fmaxf(-1.0f, fminf(1.0f, (direction[0] * mx + direction[1] * my) / magnitude));
			player.loadSpeed *= 1.0f - game.gmstf("fstromwalkmult", 0.25f) * (acosf(alignment) / 3.14159265f);
		}
	}

	const PlayerStats& st = stats;
	float speed = static_cast<float>(st.attributes[ATTR_SPEED]);
	float athletics = static_cast<float>(st.skills[8]);
	float walk = walkSpeedFor(static_cast<int>(speed));
	float run = runSpeedFor(static_cast<int>(speed), static_cast<int>(athletics)) * raceWeight(st.race, st.female);
	if (st.werewolf && !weaponOut)
		run *= game.gmstf("fwerewolfrunmult", 1.3f);
	player.runSpeed = run;
	player.flySpeed = game.gmstf("fminflyspeed", 5.0f) + 0.01f * (speed + player.levitate)
		* (game.gmstf("fmaxflyspeed", 60.0f) - game.gmstf("fminflyspeed", 5.0f));
	player.swimFactor = 0.01f * athletics * game.gmstf("fswimrunathleticsmult", 0.1f)
		+ game.gmstf("fswimrunbase", 0.5f);
	player.sneakFactor = walk * game.gmstf("fsneakspeedmultiplier", 0.75f) / fmaxf(1.0f, run);
	bool running = sqrtf(in.moveX * in.moveX + in.moveY * in.moveY) > 0.75f;
	player.airControl = fminf(1.0f, game.gmstf("fjumpmovebase", 0.5f)
		+ game.gmstf("fjumpmovemult", 0.5f) * st.skills[20] / 100.0f);
	player.jumpSpeed = jumpSpeedFor(st.skills[20], effectTotal(9), load, running, fatigueTerm(st.fatigue, st.fatigueMax));
	if (current >= 0 && !cells[current].interior)
		memcpy(lastOutside, player.feet, sizeof(lastOutside));
	if (menu || !controlsEnabled)
	{
		in.moveX = in.moveY = 0.0f;
		in.jump = false;
		if (menu)
			in.lookX = in.lookY = in.gyroYaw = in.gyroPitch = in.stylusYaw = in.stylusPitch = 0.0f;
	}
	if (!jumpingEnabled)
		in.jump = false;
	if (controlsOff & 1u)
		in.lookX = in.lookY = in.gyroYaw = in.gyroPitch = in.stylusYaw = in.stylusPitch = 0.0f;
	return { over, effectiveLoad };
}

bool World::clampPlayerToBounds(float margin)
{
	if (current < 0 || current >= static_cast<int>(cells.size()) || player.flying)
		return false;
	const Cell& cell = here();
	if (!cell.bounded())
		return false;
	float x = fmaxf(cell.bounds[0] + margin, fminf(player.feet[0], cell.bounds[2] - margin));
	float y = fmaxf(cell.bounds[1] + margin, fminf(player.feet[1], cell.bounds[3] - margin));
	if (x == player.feet[0] && y == player.feet[1])
		return false;
	player.feet[0] = x;
	player.feet[1] = y;
	return true;
}

const RaceDef* World::race() const
{
	for (auto& r : game.races)
		if (strcasecmp(r.id.c_str(), stats.race.c_str()) == 0)
			return &r;
	return nullptr;
}

const ClassDef* World::playerClass() const
{
	if (!stats.customClass.id.empty() && strcasecmp(stats.customClass.id.c_str(), stats.cls.c_str()) == 0)
		return &stats.customClass;
	for (auto& c : game.classes)
		if (strcasecmp(c.id.c_str(), stats.cls.c_str()) == 0)    // (Athletics asks every frame a run lasts: no copies)
			return &c;
	return nullptr;
}

const BirthDef* World::birthsign() const
{
	for (auto& b : game.birthsigns)
		if (strcasecmp(b.id.c_str(), stats.birthsign.c_str()) == 0)
			return &b;
	return nullptr;
}

// The player's load (OpenMW's Actor::getEncumbrance): what the pack weighs, less Feather, plus Burden, never below 0;
// nothing in werewolf form (Npc::getEncumbrance)
float World::encumbrance() const
{
	if (stats.werewolf)
		return 0.0f;
	float weight = 0.0f;
	for (auto& it : inventory)
		if (const Object* o = game.object(it))
			weight += o->weight * it.count;
	return fmaxf(0.0f, weight - effectTotal(8) + effectTotal(7));     // Feather, Burden
}

// Character creation rules: race base attributes, +10 for the class's favored ones;
// skills 5, minors +10, majors +25, race bonuses, +5 for the class specialization;
// constant abilities from race and birthsign on top.
void World::recomputeStats()
{
	const RaceDef* r = race();
	const ClassDef* c = playerClass();
	const BirthDef* b = birthsign();
	std::fill(std::begin(stats.attrBelow), std::end(stats.attrBelow), 0);
	std::fill(std::begin(stats.skillBelow), std::end(stats.skillBelow), 0);
	for (int i = 0; i < 8; i++)
	{
		stats.attributes[i] = r ? r->attributes[i][stats.female ? 1 : 0] : 40;
		if (c && (c->attributes[0] == i || c->attributes[1] == i))
			stats.attributes[i] += 10;
		stats.attrCreation[i] = stats.attributes[i];
	}
	for (int s = 0; s < 27; s++)
	{
		stats.skills[s] = 5;
		if (c)
		{
			for (int k = 0; k < 5; k++)
			{
				if (c->major[k] == s) stats.skills[s] += 25;
				if (c->minor[k] == s) stats.skills[s] += 10;
			}
			if (s < (int)game.skills.size() && game.skills[s].specialization == c->specialization)
				stats.skills[s] += 5;
		}
	}
	if (r)
		for (auto& bonus : r->skillBonus)
			if (bonus.first >= 0 && bonus.first < 27)
				stats.skills[bonus.first] += bonus.second;
	for (int s = 0; s < 27; s++)
		stats.skillCreation[s] = stats.skills[s];

	float magickaMult = game.gmstf("fpcbasemagickamult", 1.0f);
	std::vector<std::string> abilities;
	if (r) abilities.insert(abilities.end(), r->spells.begin(), r->spells.end());
	// Worn constant-effect enchantments count as abilities while worn. Their magnitudes are rolled between min and max
	// when put on and kept while worn (OpenMW rolls an item's constant effects as it adds them to the active spells):
	// one die per item, taken only when an effect has a range; taken off, the item rolls again next time
	std::vector<u32> rolls(abilities.size(), 0u);
	std::vector<const short*> kept(abilities.size(), nullptr);   // (an item's resisted share of each effect)
	for (auto& it : inventory)
	{
		const SpellDef* en = it.equipped ? enchantmentOf(it) : nullptr;
		if (!en || en->type != ENCH_CONSTANT)
		{
			it.roll = 0;
			std::fill(it.kept, it.kept + 8, (short)-1);
			continue;
		}
		bool ranged = false;
		for (auto& e : en->effects)
			ranged |= e.max > e.min;
		if (ranged && it.roll == 0)
			it.roll = ((u32)rand() << 1) | 1u;
		if (it.kept[0] < 0)
			for (size_t k = 0; k < 8; k++)
			{
				it.kept[k] = k < en->effects.size() ? (short)lroundf(1000.0f * constantEffectKept(en->effects[k].effect)) : 1000;
				if (it.kept[k] == 0)
					wornResisted++;
			}
		abilities.push_back(en->id);
		rolls.push_back(ranged ? it.roll : 0u);
		kept.push_back(it.kept);
	}
	if (b) abilities.insert(abilities.end(), b->spells.begin(), b->spells.end());
	rolls.resize(abilities.size(), 0u);
	// The player's own abilities and diseases (AddSpell, caught from creatures) work the same way
	for (auto& id : stats.spells)
	{
		auto sp = game.spells.find(lower(id));
		if (sp != game.spells.end() && sp->second.type >= 1 && sp->second.type <= 3)
			abilities.push_back(id);
	}
	rolls.resize(abilities.size(), 0u);
	kept.resize(abilities.size(), nullptr);
	this->abilities.clear();
	abilitiesShown.clear();
	// Abilities' and worn constant enchantments' fortifies and drains are modifiers on top (OpenMW's modified value):
	// only the base is held to 100, so the Boots of Blinding Speed take Speed past it
	int attrMod[8] = {}, skillMod[27] = {};
	float healthMod = 0.0f, magickaMod = 0.0f, fatigueMod = 0.0f;      // Fortify Health / Magicka / Fatigue
	for (size_t ab = 0; ab < abilities.size(); ab++)
	{
		const std::string& id = abilities[ab];
		auto it = game.spells.find(lower(id));
		if (it == game.spells.end() || ((it->second.type < 1 || it->second.type > 3) && it->second.type != ENCH_CONSTANT))
			continue;                                  // abilities, diseases, worn constant enchantments
		// Corprus: its drains and fortifies are applied once more every worsening since it was caught; once cured the
		// whole spell is spent (corprusKept holds what its fortifies left)
		int scale = 1;
		bool corprus = false;
		for (auto& e : it->second.effects)
			corprus |= e.effect == 132;
		if (corprus && corprusSince < -1.5f)
			continue;
		if (corprus)
			scale = corprusLevel();
		for (size_t k = 0; k < it->second.effects.size(); k++)
		{
			SpellEffect e = it->second.effects[k];
			if (rolls[ab] && e.max > e.min)          // (each effect its own number from the item's die)
				e.min += (int)(((rolls[ab] + (u32)k * 0x9E3779B9u) * 2654435761u) >> 8) % (e.max - e.min + 1);
			if (e.effect == 17 || e.effect == 79)
				e.min *= scale;
			if (kept[ab] && k < 8 && kept[ab][k] < 1000)
			{
				e.min = (int)lroundf(e.min * kept[ab][k] / 1000.0f);
				if (e.min <= 0)
					continue;                              // resisted whole: it never took hold
			}
			abilitiesShown.push_back({ e.effect, e.attribute, e.skill, (float)e.min, 1e9f, it->second.name, -1, {}, {}, {} });
			if (e.effect == 79 && e.attribute >= 0 && e.attribute < 8) attrMod[e.attribute] += e.min;
			else if (e.effect == 83 && e.skill >= 0 && e.skill < 27) skillMod[e.skill] += e.min;
			else if (e.effect == 84) magickaMult += e.min / 10.0f;
			else if (e.effect == 80) healthMod += e.min;
			else if (e.effect == 81) magickaMod += e.min;
			else if (e.effect == 82) fatigueMod += e.min;
			else if (e.effect == 17 && e.attribute >= 0 && e.attribute < 8) attrMod[e.attribute] -= e.min;
			else if (e.effect == 21 && e.skill >= 0 && e.skill < 27) skillMod[e.skill] -= e.min;
			else          // resistances, weaknesses, night eye ...: read while they last (for good)
				this->abilities.push_back({ e.effect, e.attribute, e.skill, (float)e.min, 1e9f, it->second.name, -1, {}, {}, {} });
		}
	}
	for (int i = 0; i < 8; i++)
		attrMod[i] += corprusKept[i];
	for (int i = 0; i < 8; i++)
	{
		stats.attributes[i] = (stats.attributes[i] + stats.attrBonus[i] > 100 ? 100 : stats.attributes[i] + stats.attrBonus[i]) + attrMod[i];
		// OpenMW cuts (base - damage) to a whole number, so part of a point of damage takes a whole point. What a worn
		// drain takes below 0 is owed (attrBelow), so a fortify on top pays it back first: OpenMW sums every modifier
		// and shows max(0, the total)
		int raw = stats.attributes[i] - (int)ceilf(stats.attrDamage[i] - 0.001f);
		stats.attributes[i] = std::max(0, raw);
		stats.attrBelow[i] = std::min(0, raw);
	}
	for (int k = 0; k < 27; k++)
	{
		stats.skills[k] = (stats.skills[k] + stats.skillBonus[k] > 100 ? 100 : stats.skills[k] + stats.skillBonus[k]) + skillMod[k];
		int raw = stats.skills[k] - (int)ceilf(stats.skillDamage[k] - 0.001f);
		stats.skills[k] = std::max(0, raw);
		stats.skillBelow[k] = std::min(0, raw);
	}
	// The werewolf form (OpenMW's Player::setWerewolfStats): each attribute and every skill but Acrobatics at its
	// fWereWolf<name> setting whatever raised or lowered it; Acrobatics only once SetWerewolfAcrobatics asked
	// (fWereWolfAcrobatics); health doubled below (fWereWolfHealth). Rebuilt here from the flag, so the human values
	// come back on their own when it ends (OpenMW saves and restores them)
	if (stats.werewolf)
	{
		static const char* const kAttr[8] = { "strength", "intellegence", "willpower", "agility", "speed", "endurance",
			"personality", "luck" };
		static const char* const kSkill[27] = { "block", "armorer", "mediumarmor", "heavyarmor", "bluntweapon",
			"longblade", "axe", "spear", "athletics", "enchant", "destruction", "alteration", "illusion", "conjuration",
			"mysticism", "restoration", "alchemy", "unarmored", "security", "sneak", "acrobatics", "lightarmor",
			"shortblade", "marksman", "merchantile", "speechcraft", "handtohand" };
		for (int i = 0; i < 8; i++)
		{
			stats.attributes[i] = (int)game.gmstf((std::string("fwerewolf") + kAttr[i]).c_str(), (float)stats.attributes[i]);
			stats.attrBelow[i] = 0;
		}
		for (int k = 0; k < 27; k++)
			if (k != 20 || stats.werewolfAcrobatics)
			{
				stats.skills[k] = (int)game.gmstf((std::string("fwerewolf") + kSkill[k]).c_str(), (float)stats.skills[k]);
				stats.skillBelow[k] = 0;
			}
	}
	const int* a = stats.attributes;
	// OpenMW: base health is fixed at creation (floor of half Strength + Endurance) and grows only by the level-up
	// gains; raised, fortified or drained attributes do not move it (spec/derived.md)
	stats.healthMax = floorf(0.5f * (stats.attrCreation[ATTR_STRENGTH] + stats.attrCreation[ATTR_ENDURANCE])) + stats.healthBonus
		+ healthMod;
	if (stats.werewolf)
		stats.healthMax *= game.gmstf("fwerewolfhealth", 2.0f);
	stats.magickaMult = magickaMult;
	stats.magickaFortify = 0.0f;
	stats.magickaFlat = magickaMod;      // (reapplyEffects adds the active spells' back)
	stats.magickaMax = a[ATTR_INTELLIGENCE] * magickaMult + magickaMod;
	stats.fatigueMax = a[ATTR_STRENGTH] + a[ATTR_WILLPOWER] + a[ATTR_AGILITY] + a[ATTR_ENDURANCE] + fatigueMod;
	const float mods[3] = { healthMod, magickaMod, fatigueMod };
	for (int k = 0; k < 3; k++)
	{
		fortifyMoved[k] = mods[k] - fortifyMods[k];
		fortifyMods[k] = mods[k];
	}
	stats.health = stats.healthMax;
	stats.magicka = stats.magickaMax;
	stats.fatigue = stats.fatigueMax;
	reapplyEffects();
}

// Paralyzed: no moving, no fighting
// The stylus layout: the HUD's glass buttons tapped or held last frame (the bottom screen is drawn after the world's
// update) join the buttons' input; the glass B's sneak stays on until tapped again (as GoldenEye's B), and is let go
// when the layout changes or the glass buttons are hidden
void Session::stylusButtons(PlayerInput& in, bool menu)
{
	if (!stylusLayout() || !g_stylusButtons)
	{
		stylusTaps = 0;
		stylusSneakOn = stylusJumpHeld = stylusAttackHeld = false;
		return;
	}
	if (!menu)
	{
		in.activate |= (stylusTaps & STYLUS_USE) != 0;
		in.cast |= (stylusTaps & STYLUS_CAST) != 0;
		in.readyToggle |= (stylusTaps & STYLUS_READY) != 0;
		in.jump |= (stylusTaps & STYLUS_JUMP) != 0;
		in.up |= stylusJumpHeld;
		in.attack |= stylusAttackHeld;
		in.sneak |= stylusSneakOn;
		in.down |= stylusSneakOn;
	}
	stylusTaps = 0;
	stylusJumpHeld = stylusAttackHeld = false;
}

void Session::playerControls(PlayerInput& in, bool menu)
{
	stylusButtons(in, menu);
	if (w.forceSneak || testSneak)
		in.sneak = true;
	World::PlayerMovementState movement = w.preparePlayerMovement(in, menu, weaponDrawn);
	if (movement.overEncumbered && !overEncumbered)
		notify(w.game.gmst("snotifymessage59", "You are carrying too much to move."));
	overEncumbered = movement.overEncumbered;
	playerLoad = movement.load;
	// Invisibility ends when the player attacks or casts
	if ((in.attack || in.cast) && !menu)
	{
		for (size_t i = 0; i < w.effects.size();)
			if (w.effects[i].effect == 39)
				w.effects.erase(w.effects.begin() + i);
			else
				i++;
	}
}

void Session::playerMove(const PlayerInput& in, float dt, u64& t)
{
	bool jumped = in.jump && w.player.onGround && !w.player.flying;
	Scene scene = w.scene();
	profAddOther(PROF_O_SCENE, t);
	playerUpdate(w.player, scene, in, dt);
	profAdd(PROF_PLAYER, t);
	if (jumped)
		useSkill(20, 0);          // Acrobatics
	// Under water: fHoldBreathTime to come up, then fSuffocationDamage a second (Water Breathing: never)
	{
		Cell& here = w.here();
		bool under = w.player.swimming && here.hasWater() && playerEyeZ(w.player) < here.waterZ;
		if (!under || w.effectTotal(0) > 0.0f)
			breath = -1.0f;
		else
		{
			if (breath < 0.0f)
				breath = w.game.gmstf("fholdbreathtime", 20.0f);
			breath -= dt;
			if (breath <= 0.0f)
			{
				breath = 0.0f;
				w.stats.health -= w.game.gmstf("fsuffocationdamage", 3.0f) * dt;
				hurtFlashOngoing();
			}
		}
	}
	// A hard landing hurts (OpenMW's reading of Morrowind): past fFallDamageDistanceMin, less with
	// Acrobatics and Jump, and teaches Acrobatics
	if (w.player.landedFall > 0.0f)
	{
		float h = w.player.landedFall;
		w.player.landedFall = 0.0f;
		if (h > 4.0f && !w.player.swimming)
			playSound(-1, "DefaultLand");      // OpenMW: every landing makes this one, a jump's too
		float x = w.player.swimming ? 0.0f : fallDamage(h, w.stats.skills[20], w.effectTotal(9));   // (mwmechanics/formulas.cpp)
		if (x > 0.0f)
		{
			float ft = fatigueTermOf(w.stats.fatigue, w.stats.fatigueMax);
			logf("fall: %.0f units, %.1f damage", h, x * (1.0f - 0.25f * ft));
			damagePlayer(x * (1.0f - 0.25f * ft), false);
			// a fall past Acrobatics x fatigue knocks the player down; a softer one trains Acrobatics
			if (x > w.stats.skills[20] * ft)
				w.player.knockTimer = fmaxf(w.player.knockTimer, 2.0f);
			else
				useSkill(20, 1);
		}
	}
	// Athletics: per second spent running (or swimming)
	if (!w.player.flying && (fabsf(in.moveX) + fabsf(in.moveY)) > 0.5f)
		useSkill(8, w.player.swimming ? 1 : 0, dt);
	// Fatigue spent (fFatigue*Base + load x fFatigue*Mult): running at full tilt, swimming, sneaking
	// per second, and each jump
	{
		float tilt = sqrtf(in.moveX * in.moveX + in.moveY * in.moveY);
		const char* kind = nullptr;
		if (w.player.swimming && tilt > 0.2f)
			kind = tilt > 0.75f ? "swimrun" : "swimwalk";
		else if (w.player.sneaking && tilt > 0.2f)
			kind = "sneak";
		else if (tilt > 0.75f && w.player.onGround && !w.player.flying && w.player.levitate <= 0.0f)
			kind = "run";
		if (kind)
		{
			static const float defBase[4] = { 5.0f, 2.5f, 2.0f, 1.5f }, defMult[4] = { 2.0f, 4.0f, 1.5f, 2.0f };
			int k = !strcmp(kind, "run") ? 0 : !strcmp(kind, "swimrun") ? 1 : !strcmp(kind, "sneak") ? 2 : 3;
			// (the names as fixed texts: gmstf's cache keys on the text's address)
			static const char* const kBase[4] = { "ffatiguerunbase", "ffatigueswimrunbase", "ffatiguesneakbase", "ffatigueswimwalkbase" };
			static const char* const kMult[4] = { "ffatiguerunmult", "ffatigueswimrunmult", "ffatiguesneakmult", "ffatigueswimwalkmult" };
			float cost = w.game.gmstf(kBase[k], defBase[k]) + playerLoad * w.game.gmstf(kMult[k], defMult[k]);
			w.stats.fatigue = fmaxf(0.0f, w.stats.fatigue - cost * dt);
		}
		if (w.player.jumpedNow)
			w.stats.fatigue = fmaxf(0.0f, w.stats.fatigue - (w.game.gmstf("ffatiguejumpbase", 5.0f)
				+ playerLoad * w.game.gmstf("ffatiguejumpmult", 0.0f)));
		w.player.jumpedNow = false;
	}
}
