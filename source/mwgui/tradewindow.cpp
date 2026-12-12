// Bartering: the merchant's goods, offers and haggling
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include "components/debug/debuglog.hpp"
#include "mwgui/windowmanagerimp.hpp"
#include "mwbase/session.hpp"

// Bartering as OpenMW's trade window: what to buy and what to sell is put together first (A, or tapping the picked item
// again; a stack asks how many, 0 taking it back out of the deal), and one offer settles it. Only the balance is paid, by
// whichever side owes it: a sword sold for 5000 pays for one bought for 5000, whatever gold either side has
void Session::drawBarter()
{
	u32 keys = uiIn().down;
	bool counting = barterCounting;
	Ref& m = w.refs[barterRef];
	int gold = w.itemCount("gold_001");
	header(w.game.actors[m.actor].name, "Their " + std::to_string(m.gold) + "  You " + std::to_string(gold));

	// Buy from their goods or sell yours (L / R switch); the deal keeps both sides
	bool sell = barterSell;
	if (keys & (KEY_L | KEY_R) && !counting)
		sell = !sell;
	if (uiButton(4, 24, 154, 18, w.game.gmst("sbuy", "Buy"), !sell) && !counting)
		sell = false;
	if (uiButton(162, 24, 154, 18, w.game.gmst("ssell", "Sell"), sell) && !counting)
		sell = true;
	if (sell != barterSell)
	{
		barterSell = sell;
		grid = UiGrid();
		playSound(-1, "Menu Click");
	}
	auto inDeal = [&](bool sold, int from, int index) {
		for (const BarterLine& l : barterDeal)
			if (l.sell == sold && l.from == from && l.index == index)
				return l.count;
		return 0;
	};

	// cells: (from, index) of each, and its price
	std::vector<std::pair<int, int>> where;
	std::vector<int> prices;
	std::vector<UiGridItem> cells;
	gridShown.clear();
	// (both sides in OpenMW's order: by kind and name, the player's own worn and held things first)
	std::vector<std::pair<int, int>> goods;
	std::vector<int> order;
	if (!barterSell)
	{
		goods = merchantGoods(barterRef);
		for (size_t k = 0; k < goods.size(); k++)
			order.push_back((int)k);
		sortListed(w.game, order, [&](int k) {
			ContentItem good = merchantGood(goods[k]);
			return ItemListed{ w.game.object(good.second), false, good.condition, good.charge };
		});
	}
	else
	{
		for (size_t i = 0; i < w.inventory.size(); i++)
			order.push_back((int)i);
		sortListed(w.game, order, [&](int i) {
			const InventoryItem& it = w.inventory[i];
			return ItemListed{ w.game.object(it.id), it.equipped, it.condition, it.charge };
		});
	}
	if (!barterSell)
		for (int k : order)
		{
			const std::pair<int, int>& g = goods[k];
			ContentItem good = merchantGood(g);
			const Object* o = w.game.object(good.second);
			if (!merchantTrades(barterRef, o))
				continue;
			where.push_back(g);
			prices.push_back(barterPrice(barterRef, w.itemValue(good.second, good.soul), true));
			int left = stockCount(good.first) - inDeal(false, g.first, g.second);
			UiGridItem c = gridItem(o, good.second, left, false);
			if (left <= 0)
				c.flags |= UIGRID_DIM;
			cells.push_back(c);
			gridShown.push_back(good.second);
		}
	else
		for (int i : order)
		{
			const Object* o = w.game.object(w.inventory[i].id);
			if (!merchantTrades(barterRef, o))
				continue;
			where.emplace_back(-1, (int)i);
			prices.push_back(barterPrice(barterRef, w.itemValue(w.inventory[i].id, w.inventory[i].soul), false));
			int left = w.inventory[i].count - inDeal(true, -1, (int)i);
			UiGridItem c = gridItem(o, w.inventory[i].id, left, w.inventory[i].equipped);
			if (left <= 0)
				c.flags |= UIGRID_DIM;
			cells.push_back(c);
			gridShown.push_back(w.inventory[i].id);
		}
	if (cells.empty())
		uiTextCentered(160, 110, 0.5f, col::textDim, barterSell ? "Nothing they would buy" : "Nothing for sale");
	int before = grid.selected;
	bool aKey = keys & KEY_A;
	int pick = uiItemGrid(grid, 4, 45, 312, 144, cells);
	if (counting)
	{
		grid.selected = before;           // the D-pad picks the count now, not the item
		pick = -1;
	}
	int sel = grid.selected >= 0 && grid.selected < (int)where.size() ? grid.selected : -1;
	if (sel < 0)
		barterCounting = counting = false;
	// How many of the picked item there are, and how many of them are in the deal
	int have = 0, dealt = 0;
	if (sel >= 0)
	{
		have = barterSell ? w.inventory[where[sel].second].count : stockCount(merchantGood(where[sel]).first);
		dealt = inDeal(barterSell, where[sel].first, where[sel].second);
	}
	if (counting)
	{
		// D-pad left / right: one fewer / more, L / R: ten
		if (keys & KEY_LEFT) barterCount--;
		if (keys & KEY_RIGHT) barterCount++;
		if (keys & KEY_L) barterCount -= 10;
		if (keys & KEY_R) barterCount += 10;
		barterCount = std::max(dealt > 0 ? 0 : 1, std::min(barterCount, have));   // (0 takes one already in the deal out)
		barterCountMax = have;
	}
	int balance = barterBalance();
	if (sel >= 0)
	{
		const Object* o = w.game.object(barterSell ? w.inventory[where[sel].second].id : merchantGood(where[sel]).second);
		std::string info = std::to_string(prices[sel]) + " gold";
		if (counting)
			info = std::to_string(barterCount) + " of " + std::to_string(have) + ": " + std::to_string(prices[sel] * barterCount) + " gold";
		else if (dealt > 0)
			info += ", " + std::to_string(dealt) + " in the deal";
		itemInfo(o, 191, info);
		ContentItem e = barterSell ? ContentItem() : merchantGood(where[sel]);
		InventoryItem state = !barterSell ? InventoryItem{ lower(e.second), have, false, e.condition, e.soul, e.charge } : InventoryItem{};
		itemTip(o, barterSell ? &w.inventory[where[sel].second] : &state);
	}
	else if (!barterDeal.empty())
		uiTextCentered(160, 194, 0.42f, col::textDim, "Y / X haggle, tap the total to type one, SELECT offers");
	uiConsume(KEY_A | KEY_LEFT | KEY_RIGHT | KEY_UP | KEY_DOWN);
	// Haggling: Y / X (or - / +) lower or raise the offer 5% of the balance at a time, or a number is typed on the number
	// pad (the merchant may refuse)
	const UiInput& hin = uiIn();
	int price0 = abs(balance), offer = barterHaggled(price0);
	bool dealOn = !barterDeal.empty();
	auto nudge = [&](int dir) {
		// (in 5% steps of the balance from it, as Morrowind's; a typed offer goes to the nearest step first)
		float step = std::max(1.0f, price0 * 0.05f);
		int k = (int)roundf((offer - price0) / step) + dir;
		haggleOffer = std::max(0, price0 + (int)roundf(step * k));
		offer = haggleOffer;
	};
	if (dealOn && (hin.down & KEY_Y)) nudge(-1);
	if (dealOn && (hin.down & KEY_X)) nudge(1);
	auto setDealt = [&](int n) {
		for (size_t k = 0; k < barterDeal.size(); k++)
			if (barterDeal[k].sell == barterSell && barterDeal[k].from == where[sel].first && barterDeal[k].index == where[sel].second)
			{
				if (n > 0)
					barterDeal[k].count = n;
				else
					barterDeal.erase(barterDeal.begin() + k);
				haggleOffer = -1;                         // (a new deal: the offer is its balance again, as OpenMW's)
				return;
			}
		if (n > 0)
			barterDeal.push_back({ barterSell, where[sel].first, where[sel].second, n });
		haggleOffer = -1;
	};
	if (counting)
	{
		// [-] [5] [+]  Buy 5  Cancel: A sets how many go in the deal (0 takes them out), B (or Cancel) goes back to the grid; a
		// tap on the number types it on the number pad, for a large stack
		std::string label = barterCount == 0 ? std::string("None")
			: (barterSell ? w.game.gmstLabel("ssell", "Sell") : w.game.gmstLabel("sbuy", "Buy")) + " " + std::to_string(barterCount);
		bool set = false;
		if (uiButton(4, 208, 28, 28, "-", false))
			barterCount = std::max(dealt > 0 ? 0 : 1, barterCount - 1);
		if (uiButton(34, 208, 64, 28, "", false))
		{
			wantText = TEXT_BARTERCOUNT;
			playSound(-1, "Menu Click");
		}
		float labelH = uiLineHeight(0.28f) * 0.8f, numH = uiLineHeight(0.55f), top = 208 + (28 - labelH - numH) / 2;
		uiTextCentered(66, top, 0.28f, col::textDim, "HOW MANY");
		uiTextCentered(66, top + labelH, 0.55f, col::text, std::to_string(barterCount));
		if (uiButton(100, 208, 28, 28, "+", false))
			barterCount = std::min(have, barterCount + 1);
		if (uiButton(132, 208, 120, 28, label, true))
			set = true;
		if (uiButton(256, 208, 60, 28, w.game.gmst("scancel", "Cancel"), false) || (hin.down & KEY_B))
		{
			barterCounting = false;
			playSound(-1, "Menu Click");
			return;
		}
		if (set || aKey)
		{
			setDealt(barterCount);
			barterCounting = false;
			playSound(-1, "Menu Click");
		}
		return;
	}
	// The balance, as OpenMW's TOTAL COST / TOTAL SOLD with its - / + haggle buttons and the number typed into it, then
	// Offer, Clear, Done
	if (uiButton(4, 208, 22, 28, "-", false, dealOn))
		nudge(-1);
	if (uiButton(114, 208, 22, 28, "+", false, dealOn))
		nudge(1);
	if (uiButton(28, 208, 84, 28, "", false, dealOn))
	{
		wantText = TEXT_OFFER;
		playSound(-1, "Menu Click");
	}
	// (the label and the number fit inside the box's frame, 3 high top and bottom)
	float labelH = uiLineHeight(0.28f) * 0.8f, numH = uiLineHeight(0.55f), top = 208 + (28 - labelH - numH) / 2;
	uiTextCentered(70, top, 0.28f, col::textDim, balance < 0 ? w.game.gmst("stotalcost", "TOTAL COST") : w.game.gmst("stotalsold", "TOTAL SOLD"));
	uiTextCentered(70, top + labelH, 0.55f, offer != price0 ? col::textOver : col::text, std::to_string(offer));
	bool offerB = uiButton(140, 208, 58, 28, w.game.gmst("soffer", "Offer"));
	bool clearB = uiButton(202, 208, 56, 28, "Clear");
	bool doneB = uiButton(262, 208, 54, 28, w.game.gmst("sdone", "Done"));
	int b = offerB ? 0 : clearB ? 1 : doneB ? 2 : -1;
	if (b == 0 || (hin.down & KEY_SELECT))
	{
		if (dealOn)
			barterOffer();
		else
			notify(w.game.gmst("sbarterdialog11", "You need to trade items before making an offer."));
		return;
	}
	if (b == 1)
	{
		barterDeal.clear();
		haggleOffer = -1;
		playSound(-1, "Menu Click");
		return;
	}
	// A, or tapping the selected item again, puts it in the deal (or takes it out); a stack asks how many
	if (sel >= 0 && pick >= 0 && (aKey || pick == before))
	{
		if (have > 1)
		{
			barterCounting = true;
			barterCount = dealt > 0 ? dealt : 1;
		}
		else
			setDealt(dealt > 0 ? 0 : 1);
		playSound(-1, "Menu Click");
		return;
	}
	if (b == 2 || (hin.down & KEY_B))
	{
		barterRef = -1;
		barterDeal.clear();
		screen = SCR_DIALOGUE;
		playSound(-1, "Menu Click");
	}
}
