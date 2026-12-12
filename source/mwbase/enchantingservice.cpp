#include "mwbase/session.hpp"

void Session::openEnchanting(int enchanter)
{
	enchanterRef = enchanter;
	makeEffects.clear();
	makeSel = -1;
	makePick = 0;
	makeName.clear();
	makeNameItem.clear();
	enchantItem = enchantGem = -1;
	enchantType = -1;
	enchantPick = 0;
	list2 = UiList();
	std::vector<int> items, gems;
	enchantChoices(items, gems);
	if (!items.empty())
		enchantItem = items[0];
	if (!gems.empty())
		enchantGem = gems[0];
	screen = SCR_ENCHANT;
}

void Session::syncEnchantName()
{
	const std::string id = enchantItem >= 0 && enchantItem < static_cast<int>(w.inventory.size())
		? w.inventory[enchantItem].id : "";
	if (id == makeNameItem)
		return;
	const Object* object = id.empty() ? nullptr : w.game.object(id);
	makeName = object ? object->name : "";
	makeNameItem = id;
}
