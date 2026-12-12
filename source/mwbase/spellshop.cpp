#include <algorithm>

#include "components/debug/log.hpp"
#include "mwbase/session.hpp"

bool Session::buySpell(int merchant, const std::string& id)
{
	if (merchant < 0 || merchant >= static_cast<int>(w.refs.size()))
		return false;
	auto it = w.game.spells.find(id);
	if (it == w.game.spells.end())
		return false;
	const SpellDef& spell = it->second;
	int price = barterPrice(merchant, std::max(1, static_cast<int>(spell.cost * w.game.gmstf("fspellvaluemult", 10.0f))), true);
	if (w.itemCount("gold_001") < price)
	{
		notify("You don't have enough gold.");
		return false;
	}
	w.removeItem("gold_001", price);
	w.refs[merchant].gold += price;
	w.stats.spells.push_back(id);
	playSound(-1, "Item Gold Down");
	notify("You learned " + spell.name + ".");
	logf("spells: bought %s from %s for %d", id.c_str(), w.refs[merchant].id.c_str(), price);
	return true;
}
