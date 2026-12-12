#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "components/debug/log.hpp"
#include "mwbase/session.hpp"

// What the deal is worth to the player: the price of what they sell less the price of what they buy (a line whose stack
// has gone is dropped, one with fewer left than it holds comes down to what is left)
int Session::barterBalance()
{
	int balance = 0;
	for (size_t k = 0; k < barterDeal.size();)
	{
		const BarterLine& l = barterDeal[k];
		const Object* o = nullptr;
		int have = 0, value = 0;
		if (l.sell && l.index >= 0 && l.index < (int)w.inventory.size())
		{
			o = w.game.object(w.inventory[l.index].id);
			have = w.inventory[l.index].count;
			value = w.itemValue(w.inventory[l.index].id, w.inventory[l.index].soul);
		}
		else if (!l.sell && l.from >= 0 && l.from < (int)w.refs.size() && l.index < (int)w.refs[l.from].contents.size())
		{
			ContentItem it = merchantGood({ l.from, l.index });
			o = w.game.object(it.second);
			have = stockCount(it.first);
			value = w.itemValue(it.second, it.soul);
		}
		if (!o || have <= 0)
		{
			barterDeal.erase(barterDeal.begin() + k);
			continue;
		}
		barterDeal[k].count = std::min(barterDeal[k].count, have);
		balance += (barterDeal[k].sell ? 1 : -1) * barterPrice(barterRef, value, !barterDeal[k].sell) * barterDeal[k].count;
		k++;
	}
	return balance;
}

// What the player offers for a balance of price0: the balance itself until it is haggled or typed
int Session::barterHaggled(int price0)
{
	return haggleOffer >= 0 ? haggleOffer : price0;
}

// The Offer button: the deal at the haggled balance (OpenMW's TradeWindow::onOfferButtonClicked). Only the balance has to
// be there, with whichever side pays it; one of the merchant's own stolen goods refuses the lot, and a haggled offer may be
// refused. Then everything changes hands and the balance moves once
bool Session::barterOffer()
{
	Ref& m = w.refs[barterRef];
	int balance = barterBalance();
	if (barterDeal.empty())
		return false;
	int price0 = abs(balance), offer = barterHaggled(price0);
	bool playerPays = balance < 0;
	for (const BarterLine& l : barterDeal)
	{
		if (!l.sell || m.actor < 0)
			continue;
		auto sf = w.stolenFrom.find(w.inventory[l.index].id);
		if (sf == w.stolenFrom.end())
			continue;
		std::string fac = lower(w.game.actors[m.actor].faction);
		for (auto& o : sf->second)
			if (o == m.idLower || (!fac.empty() && o == fac))
			{
				notify("That was stolen from me! I won't buy it back.");
				return false;
			}
	}
	if (playerPays ? w.itemCount("gold_001") < offer : m.gold < offer)
	{
		notify(playerPays ? w.game.gmst("sbarterdialog1", "You don't have enough gold.")
			: w.game.gmst("sbarterdialog2", "The trader can't afford that."));
		logf("barter: refused: %s (balance %d, offer %d)", playerPays ? "not enough gold" : "the merchant can't afford it", balance, offer);
		return false;
	}
	if (offer != price0 && price0 > 0)
	{
		bool side = barterSell;
		barterSell = !playerPays;                     // (judged as a sale when the merchant pays, a purchase when the player does)
		bool ok = haggleAccepted(price0, offer);
		barterSell = side;
		if (!ok)
		{
			notify(w.game.gmst("snotifymessage9", "Your offer has been refused."));
			playSound(-1, "Menu Click");
			return false;
		}
	}
	// (what is sold first, the last of the inventory first, then what is bought, the last of each holder's stacks first:
	// the indices of the rest hold)
	std::vector<BarterLine> lines = barterDeal;
	std::sort(lines.begin(), lines.end(), [](const BarterLine& a, const BarterLine& b) {
		if (a.sell != b.sell)
			return a.sell;
		if (a.from != b.from)
			return a.from < b.from;
		return a.index > b.index;
	});
	for (const BarterLine& l : lines)
		barterTrade(l.sell, l.index, 0, l.from, l.count, false);
	if (playerPays)
	{
		w.removeItem("gold_001", offer);
		m.gold += offer;
	}
	else
	{
		w.addItem("gold_001", offer);
		m.gold -= offer;
	}
	playSound(-1, playerPays ? "Item Gold Down" : "Item Gold Up");
	logf("barter: deal of %d lines, the player %s %d (balance %d)", (int)lines.size(), playerPays ? "pays" : "gets", offer, balance);
	barterDeal.clear();
	haggleOffer = -1;
	// A deal done: the speaker's thanks join the talk (OpenMW's onTradeComplete)
	dlg.history.push_back({ "", w.game.gmst("sbarterdialog5", "Thank you.") });
	dlg.revision++;
	return true;
}

void Session::openBarter(int ref)
{
	barterRef = ref;
	barterSell = false;
	barterDeal.clear();
	barterCounting = false;
	haggleOffer = -1;
	list2 = UiList();
	grid = UiGrid();
	screen = SCR_BARTER;
}

// count items bought (index into the merchant's goods) or sold (into the inventory) for price in all
// What a merchant sells: their own goods, what lies in the containers they own in the same cell (Morrowind keeps
// most shop stock in the shopkeeper's chests) and the loose items they own there, the books on their shelves (OpenMW's
// TradeWindow::setPtr: the actor, getContainersOwnedBy, getItemsOwnedBy): (reference, index into its contents; -1:
// the reference is the item itself)
std::vector<std::pair<int, int>> Session::merchantGoods(int ref)
{
	std::vector<std::pair<int, int>> out;
	const Ref& m = w.refs[ref];
	for (size_t i = 0; i < m.contents.size(); i++)
		out.emplace_back(ref, (int)i);
	int place = w.placeOf(ref);
	w.forLoadedRefs([&](int i) {
		const Ref& c = w.refs[i];
		if (c.recType != REC_CONT || c.contents.empty() || w.placeOf(i) != place || lower(c.owner) != m.idLower)
			return;
		for (size_t k = 0; k < c.contents.size(); k++)
			out.emplace_back(i, (int)k);
	});
	// the loose items they own in the cell: not taken, and not an object of another kind that merely has an owner
	static const char* kItemTypes[] = { "BOOK", "ALCH", "INGR", "WEAP", "ARMO", "CLOT", "MISC", "LOCK", "PROB", "REPA", "APPA" };
	w.forLoadedRefs([&](int i) {
		const Ref& c = w.refs[i];
		if (i == ref || !c.visible() || c.owner.empty() || w.placeOf(i) != place || lower(c.owner) != m.idLower)
			return;
		for (const char* t : kItemTypes)
			if (c.type == t)
			{
				out.emplace_back(i, -1);
				return;
			}
	});
	return out;
}

ContentItem Session::merchantGood(const std::pair<int, int>& g)
{
	const Ref& h = w.refs[g.first];
	if (g.second >= 0)
		return h.contents[g.second];
	ContentItem it(h.count > 0 ? h.count : 1, h.idLower);
	it.condition = h.dropState.condition;
	it.soul = h.dropState.soul;
	it.charge = h.dropState.charge;
	return it;
}

bool Session::barterTrade(bool sell, int index, int price, int from, int count, bool thanks)
{
	Ref& m = w.refs[barterRef];
	Ref& holder = w.refs[from >= 0 ? from : barterRef];
	bool can = sell ? m.gold >= price : w.itemCount("gold_001") >= price;
	bool barterSell = sell;
	int sel = 0;
	std::vector<std::pair<int, int>> items = { { index, price } };
	{
		if (!can)
		{
			notify(barterSell ? "The merchant can't afford that." : "You don't have enough gold.");
			logf("barter: refused: %s", barterSell ? "the merchant can't afford it" : "not enough gold");
			return false;
		}
		else if (!barterSell && items[sel].first < 0)
		{
			// a loose item of theirs from the shop floor: it leaves the cell with the buyer, no theft (OpenMW's
			// ContainerItemModel::removeItem takes it from the world)
			w.removeItem("gold_001", price);
			m.gold += price;
			if (count >= std::max(1, holder.count))
				w.pickUp(from);
			else
			{
				w.addItem(holder.idLower, count);
				holder.count -= count;
			}
			playSound(-1, "Item Gold Down");
		}
		else if (!barterSell)
		{
			auto& it = holder.contents[items[sel].first];
			w.removeItem("gold_001", price);
			m.gold += price;
			w.takeStack(it, count);             // (a worn or part-charged one, or a filled gem, as it is)
			// (a restocking quantity, a negative count, is never used up by a sale: OpenMW's removeItem)
			if (it.first > 0)
			{
				it.first -= count;
				if (it.first <= 0)
					holder.contents.erase(holder.contents.begin() + items[sel].first);
			}
			playSound(-1, "Item Gold Down");
			// (Mercantile only rises with a haggled offer, in haggleAccepted: as in OpenMW)
		}
		else if ([&] {
					// Their own stolen goods: they won't buy them back
					auto sf = w.stolenFrom.find(w.inventory[items[sel].first].id);
					if (sf == w.stolenFrom.end() || m.actor < 0)
						return false;
					std::string fac = lower(w.game.actors[m.actor].faction);
					for (auto& o : sf->second)
						if (o == m.idLower || (!fac.empty() && o == fac))
							return true;
					return false;
				}())
		{
			notify("That was stolen from me! I won't buy it back.");
			return false;
		}
		else
		{
			InventoryItem& it = w.inventory[items[sel].first];
			std::string id = it.id;
			InventoryItem sold = it;            // the picked stack goes, its wear, soul and charge with it
			sold.count = count;
			sold.equipped = false;
			if (sold.condition < 0 && sold.soul.empty() && sold.charge < 0.0f)
				w.removeItem(id, count);
			else
			{
				bool worn = it.equipped && it.count <= count;
				it.count -= count;
				if (it.count <= 0)
					w.inventory.erase(w.inventory.begin() + items[sel].first);
				if (worn)
					w.refreshStats();
				w.itemLeft(id);
			}
			w.addItem("gold_001", price);
			m.gold -= price;
			if (sold.condition < 0 && sold.soul.empty() && sold.charge < 0.0f)
			{
				bool stacked = false;
				for (auto& c : m.contents)
					if (lower(c.second) == id && c.plain())
					{
						c.first += c.first < 0 ? -count : count;
						stacked = true;
						break;
					}
				if (!stacked)
					m.contents.emplace_back(count, id);
			}
			else
				w.refAddStack(m, sold);
			playSound(-1, "Item Gold Up");
		}
	}
	// A deal done: the speaker's thanks join the talk (OpenMW's onTradeComplete)
	if (thanks)
	{
		dlg.history.push_back({ "", w.game.gmst("sbarterdialog5", "Thank you.") });
		dlg.revision++;
	}
	return true;
}
