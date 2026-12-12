#include <cmath>

#include "components/debug/log.hpp"
#include "mwbase/session.hpp"

namespace
{
float* companionProfit(World& w, int ref)
{
	if (ref < 0 || w.refs[ref].script < 0 || w.refs[ref].script >= static_cast<int>(w.scripts.size()))
		return nullptr;
	return w.scripts[w.refs[ref].script].local("minimumprofit");
}
}

void Session::containerTake(int i, bool checkOwner)
{
	if (containerRef < 0 || containerRef >= static_cast<int>(w.refs.size()))
		return;
	Ref& c = w.refs[containerRef];
	if (i < 0 || i >= static_cast<int>(c.contents.size()))
		return;
	if (companionSharing)
	{
		checkOwner = false;
		const Object* o = w.game.object(c.contents[i].second);
		if (float* p = companionProfit(w, containerRef))
			*p -= static_cast<float>((o ? o->value : 0) * stockCount(c.contents[i].first));
	}
	if (checkOwner && (w.ownedByOther(containerRef) || (c.recType == REC_NPC_ && !c.dead)))
		takeOwned(containerRef, c.contents[i].second, stockCount(c.contents[i].first));
	w.takeStack(c.contents[i], stockCount(c.contents[i].first));
	playSound(-1, "Item Misc Up");
	c.contents.erase(c.contents.begin() + i);
}

bool Session::containerPut(int i)
{
	if (containerRef < 0 || containerRef >= static_cast<int>(w.refs.size()) || i < 0 || i >= static_cast<int>(w.inventory.size()))
		return false;
	Ref& c = w.refs[containerRef];
	InventoryItem it = w.inventory[i];
	const Object* o = w.game.object(it.id);
	for (auto& a : w.effects)
		if (!a.item.empty() && a.item == it.id)
		{
			notify(w.game.gmst("sbarterdialog12", "You cannot sell or give away conjured items."));
			return false;
		}
	if (c.recType == REC_CONT && c.obj)
	{
		if (c.obj->organic)
		{
			notify(w.game.gmst("scontentsmessage2", "You cannot place items in this container."));
			return false;
		}
		if (c.obj->capacity >= 0.0f)
		{
			float load = 0.0f;
			for (auto& e : c.contents)
				if (const Object* eo = w.game.object(e.second))
					load += eo->weight * stockCount(e.first);
			if (c.obj->capacity <= 0.0f || std::nextafterf(c.obj->capacity, 1e30f) < load + (o ? o->weight : 0.0f) * it.count)
			{
				notify(w.game.gmst("scontentsmessage3", "Your item does not fit in the container."));
				return false;
			}
		}
	}
	if (it.equipped)
	{
		w.inventory[i].equipped = false;
		w.refreshStats();
	}
	w.inventory.erase(w.inventory.begin() + i);
	w.itemLeft(it.id);
	w.refAddStack(c, it);
	if (companionSharing)
		if (float* p = companionProfit(w, containerRef))
			*p += static_cast<float>((o ? o->value : 0) * it.count);
	playSound(-1, "Item Misc Down");
	logf("container: put %s x%d into %s", it.id.c_str(), it.count, c.id.c_str());
	return true;
}

void Session::companionShareClose()
{
	float* p = companionProfit(w, containerRef);
	if (p && *p < 0.0f)
		companionWarning = true;
	else
	{
		companionSharing = false;
		containerRef = -1;
		screen = dlg.open ? SCR_DIALOGUE : SCR_NONE;
	}
	playSound(-1, "Menu Click");
}
