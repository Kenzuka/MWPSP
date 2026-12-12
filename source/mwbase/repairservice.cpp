#include <algorithm>
#include <cmath>

#include "mwbase/session.hpp"

void Session::openRepair(int smith, int tool)
{
	repairRef = smith;
	repairTool = tool;
	list2 = UiList();
	screen = SCR_REPAIR;
}

// Smith price follows Morrowind's missing-condition formula and the normal merchant markup.
int Session::repairPrice(int ref, const InventoryItem& item)
{
	const Object* object = w.game.object(item.id);
	if (!object || object->health <= 0)
		return 0;
	const float price = fmaxf(1.0f, static_cast<float>(object->value));
	const float rate = fmaxf(1.0f, static_cast<float>(static_cast<int>(object->health / price)));
	int value = static_cast<int>((object->health - itemCondition(item)) / rate);
	value = static_cast<int>(w.game.gmstf("frepairmult", 1.0f) * value);
	return barterPrice(ref, value < 1 ? 1 : value, true);
}
