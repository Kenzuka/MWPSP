// Travel services (silt strider, boat, guild guide), and arriving
#include <algorithm>
#include <array>
#include <functional>
#include <sys/stat.h>
#include <tex3ds.h>
#include <citro2d.h>
#include "mwbase/session.hpp"

#include <cmath>
#include <cstdlib>
#include <cstring>

#include "mwsound/soundmanagerimp.hpp"
#include "components/debug/debuglog.hpp"
#include <malloc.h>
#include <cstdio>
#include "mwgui/windowmanagerimp.hpp"

void Session::drawTravel()
{
	const Ref& r = w.refs[barterRef];
	const ActorDef& def = w.game.actors[r.actor];
	int gold = w.itemCount("gold_001");
	header(w.game.gmst("stravel", "Travel") + " - " + def.name, "Gold: " + std::to_string(gold));
	std::vector<std::string> rows;
	for (auto& d : def.travel)
		rows.push_back(w.game.cellLabel(d.cell) + "   " + std::to_string(travelPrice(barterRef, d)) + "g");
	uiList(list2, 4, 24, 312, 176, rows, 0.5f, true);
	int sel = list2.selected < (int)def.travel.size() ? list2.selected : -1;
	int b = buttonRow({ "Go", w.game.gmst("sdone", "Done") }, focus);
	if (b == 0 && sel >= 0)
		travelGo(sel);
	else if (b == 1 || (uiIn().down & KEY_B))
	{
		barterRef = -1;
		screen = SCR_DIALOGUE;
	}
}
