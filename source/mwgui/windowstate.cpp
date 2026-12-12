#include "mwbase/session.hpp"

#include "components/debug/log.hpp"

// The renderer owns the implementation; this declaration keeps state transitions
// independent of either screen's graphics headers.
void uiIconsRelease();

void Session::openScreen(Screen next)
{
	if (w.stats.werewolf && (next == SCR_INVENTORY || next == SCR_MAGIC || next == SCR_SPELLS))
	{
		notify(w.game.gmst("swerewolfrefusal", "You cannot do this as a werewolf."));
		return;
	}
	screen = next;
	if (next == SCR_RACE)
		for (auto& race : w.game.races)
			if (race.playable)
			{
				if (lower(w.stats.race) != lower(race.id))
				{
					w.stats.race = race.id;
					w.stats.head.clear();
					w.stats.hair.clear();
				}
				break;
			}
	list = UiList();
	list2 = UiList();
	grid = UiGrid();
	scroll = UiScroll();
	focus = 0;
	containerPutting = false;
	bookFromItems = false;
	if (next == SCR_SAVES)
		saveFilter = SaveFilter();
	playSound(-1, "Menu Click");
}

void Session::closeScreen()
{
	if (dlg.open || screen == SCR_DIALOGUE || screen == SCR_BARTER || screen == SCR_TRAVEL || screen == SCR_SPELLS
		|| screen == SCR_TRAINING || screen == SCR_PERSUADE || screen == SCR_SPELLMAKE
		|| (screen == SCR_REPAIR && repairRef >= 0) || (screen == SCR_ENCHANT && enchanterRef >= 0))
		dialogueClose(dlg, w);
	barterRef = -1;
	if (screen == SCR_CONTAINER && pickpocketing && containerRef >= 0 && pickpocketCaught(0.0f))
	{
		logf("pickpocket: caught leaving %s", w.refs[containerRef].id.c_str());
		say(containerRef, "", w.game.gmst("scaughtstealingmessage", "Hey he's stealing my stuff!"));
		crimeSeen(CRIME_PICKPOCKET, 0, containerRef);
		reportCrime(containerRef, static_cast<int>(w.game.gmstf("icrimepickpocket", 25)));
	}
	pickpocketing = false;
	companionSharing = companionWarning = false;
	dropCounting = false;
	screen = SCR_NONE;
	bookRef = containerRef = -1;
	bookItem.clear();
	bookPagesOf.clear();
	bookSpread = 0;
	uiIconsRelease();
}
