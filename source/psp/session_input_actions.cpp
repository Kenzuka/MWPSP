#include "mwbase/session.hpp"

#include <algorithm>

#include "mwgui/windowmanagerimp.hpp"

void Session::cycleSpell(int dir)
{
	if (castBusy() || vm.action == VM_CAST || !w.magicEnabled || werewolfRefused())
		return;
	std::vector<std::string> ids = knownSpells();
	for (const auto& item : w.inventory)
		if (const SpellDef* enchantment = w.enchantmentOf(item))
			if ((enchantment->type == ENCH_USE || enchantment->type == ENCH_ONCE) && w.game.object(item.id)
				&& std::find(ids.begin(), ids.end(), "item:" + item.id) == ids.end())
				ids.push_back("item:" + item.id);
	if (ids.empty())
	{
		notify("You know no spells.");
		return;
	}
	const int n = static_cast<int>(ids.size());
	const int at = static_cast<int>(std::find(ids.begin(), ids.end(), w.stats.selectedSpell) - ids.begin());
	const int next = at >= n ? (dir > 0 ? 0 : n - 1) : ((at + dir) % n + n) % n;
	w.stats.selectedSpell = ids[next];
	const Object* item = ids[next].compare(0, 5, "item:") == 0 ? w.game.object(ids[next].substr(5)) : nullptr;
	notify(item ? item->name.str() : w.game.spells[ids[next]].name);
}

void Session::cycleWeapon(int dir)
{
	if (attackCharge >= 0.0f || castBusy() || vm.action == VM_FOLLOW || vm.action == VM_CAST || werewolfRefused())
		return;
	std::vector<int> index;
	for (size_t i = 0; i < w.inventory.size(); i++)
	{
		const InventoryItem& item = w.inventory[i];
		const Object* object = w.game.object(item.id);
		const bool hand = object && ((object->recType == REC_WEAP && object->subtype < WEAP_ARROW)
			|| object->recType == REC_LOCK || object->recType == REC_PROB);
		if (hand && (item.equipped || item.condition != 0))
			index.push_back(static_cast<int>(i));
	}
	sortListed(w.game, index, [&](int i) {
		const InventoryItem& item = w.inventory[i];
		return ItemListed{ w.game.object(item.id), false, item.condition, item.charge };
	});
	const int n = static_cast<int>(index.size());
	int at = -1;
	for (int k = 0; k < n; k++)
		if (w.inventory[index[k]].equipped)
			at = k;
	for (int step = 1; step <= n; step++)
	{
		const int k = at < 0 ? (dir > 0 ? step - 1 : n - step) : ((at + dir * step) % n + n) % n;
		if (k == at)
			break;
		const std::string name = w.game.object(w.inventory[index[k]].id)->name.str();
		if (equipItem(index[k]))
		{
			notify(name);
			return;
		}
	}
}

void Session::useQuickKey(int key)
{
	if (key < 0 || key >= 4)
		return;
	static const char* directions[4] = { "Up", "Right", "Down", "Left" };
	const std::string& entry = w.stats.quickKeys[key];
	if (entry.empty())
	{
		notify(std::string("Quick key ") + directions[key] + " is empty.");
		return;
	}
	if (entry.compare(0, 6, "magic:") == 0)
	{
		const std::string id = entry.substr(6);
		const Object* item = id.compare(0, 5, "item:") == 0 ? w.game.object(id.substr(5)) : nullptr;
		const std::vector<std::string> known = knownSpells();
		const bool have = item ? w.itemCount(id.substr(5)) > 0
			: std::find(known.begin(), known.end(), id) != known.end();
		if (!have)
		{
			notify(item ? "You no longer have " + item->name.str() + "." : "You don't know that spell.");
			return;
		}
		w.stats.selectedSpell = id;
		notify(item ? item->name.str() + " is ready." : w.game.spells[id].name + " is ready.");
		return;
	}
	const std::string id = entry.compare(0, 4, "inv:") == 0 ? entry.substr(4) : entry;
	int index = -1;
	for (size_t i = 0; i < w.inventory.size(); i++)
		if (w.inventory[i].id == id)
		{
			index = static_cast<int>(i);
			break;
		}
	const Object* object = w.game.object(id);
	if (index < 0 || !object)
	{
		notify("You no longer have " + id + ".");
		return;
	}
	if ((object->recType == REC_ALCH || object->recType == REC_INGR) && !object->effects.empty())
		consume(id);
	else if (object->recType == REC_BOOK)
	{
		openScreen(SCR_BOOK);
		bookItem = id;
		playSound(-1, object->scroll ? "scroll" : "Book Open");
	}
	else if (object->recType == REC_WEAP || object->recType == REC_ARMO || object->recType == REC_CLOT
		|| object->recType == REC_LIGH || object->recType == REC_LOCK || object->recType == REC_PROB)
	{
		if (!w.inventory[index].equipped && !equipItem(index))
			return;
		notify(object->name.str() + " equipped.");
	}
	else
		notify(object->name.str() + " can't be used from a quick key.");
}
