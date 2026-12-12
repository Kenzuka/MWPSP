#include <algorithm>
#include <functional>

#include "components/debug/log.hpp"
#include "mwbase/session.hpp"

int Session::spellmakePrice(float* costOut)
{
	const float cost = madeSpellCost(makeEffects);
	if (costOut)
		*costOut = cost;
	const int basePrice = std::max(1, static_cast<int>(cost * w.game.gmstf("fspellmakingvaluemult", 7.0f)));
	return barterRef >= 0 && barterRef < static_cast<int>(w.refs.size()) && w.refs[barterRef].actor >= 0
		? barterPrice(barterRef, basePrice, true) : basePrice;
}

bool Session::spellmakeConfirm()
{
	float cost = 0.0f;
	const int price = spellmakePrice(&cost);
	std::string refused;
	if (makeEffects.empty())
		refused = w.game.gmst("snotifymessage30", "You have to add at least one effect to a spell.");
	else if (makeName.empty())
		refused = w.game.gmst("snotifymessage10", "You have to name the spell before buying it.");
	else if (price > w.itemCount("gold_001"))
		refused = w.game.gmst("snotifymessage18", "You don't have enough gold.");
	if (!refused.empty())
	{
		notify(refused);
		logf("spellmaking: refused: %s", refused.c_str());
		return false;
	}
	SpellDef spell;
	spell.type = 0;
	spell.cost = std::max(1, static_cast<int>(cost));
	spell.effects = makeEffects;
	spell.name = makeName;
	std::string key = makeName + "_";
	for (const SpellEffect& effect : makeEffects)
		key += std::to_string(effect.effect) + "_" + std::to_string(effect.skill) + "_"
			+ std::to_string(effect.attribute) + "_" + std::to_string(effect.min) + "_"
			+ std::to_string(effect.max) + "_" + std::to_string(effect.duration) + "_"
			+ std::to_string(effect.range) + "_";
	spell.id = "mw3ds_spell_" + std::to_string(std::hash<std::string>()(key) % 1000000);
	if (!w.game.spells.count(spell.id))
	{
		w.game.spells[spell.id] = spell;
		w.madeSpells.push_back(spell.id);
	}
	w.stats.spells.push_back(spell.id);
	w.removeItem("gold_001", price);
	if (barterRef >= 0 && barterRef < static_cast<int>(w.refs.size()))
		w.refs[barterRef].gold += price;
	playSound(-1, "Item Gold Down");
	notify("You made the spell " + spell.name + ".");
	logf("spellmaking: %s (%s, %zu effects, cost %d, price %d)", spell.id.c_str(), spell.name.c_str(),
		spell.effects.size(), spell.cost, price);
	makeEffects.clear();
	makeSel = -1;
	makeName.clear();
	return true;
}
