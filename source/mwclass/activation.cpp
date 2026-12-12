// Type-based activation dispatch shared by the 3DS and PSP runtimes.
#include "mwbase/session.hpp"
#include "mwclass/classes.hpp"

void MWClass::activate(Session& s, int ref)
{
	// Inventory actions are unavailable until character creation enables them.
	const bool items = (s.w.menusEnabled & MENU_INVENTORY) != 0;
	switch (s.w.refs[ref].recType)
	{
	case REC_NPC_: Npc::activate(s, ref); return;
	case REC_CREA: Creature::activate(s, ref); return;
	case REC_DOOR: s.useDoor(ref); return;
	case REC_CONT: if (items) Container::activate(s, ref); return;
	case REC_BOOK: Book::activate(s, ref); return;
	case REC_LIGH: if (items) Light::activate(s, ref); return;
	case REC_ACTI: case REC_STAT: return;
	default: if (items) s.pickUp(ref); return;
	}
}

bool MWClass::canActivate(Session& s, int ref)
{
	const bool items = (s.w.menusEnabled & MENU_INVENTORY) != 0;
	switch (s.w.refs[ref].recType)
	{
	case REC_NPC_: case REC_DOOR: case REC_BOOK: return true;
	case REC_CREA: return Creature::canActivate(s, ref);
	case REC_CONT: case REC_LIGH: return items;
	case REC_ACTI: case REC_STAT: return false;
	default: return items;
	}
}
