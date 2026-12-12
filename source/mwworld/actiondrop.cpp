#include <algorithm>
#include <cmath>

#include "mwbase/session.hpp"
#include "mwphysics/physicssystem.hpp"

// Drop is a world action shared by the 3DS inventory and the PSP native UI.
void Session::dropFromInventory(int sel, int count)
{
	if (sel < 0 || sel >= (int)w.inventory.size() || count <= 0)
		return;
	// A conjured item can't outlast its spell on the ground.
	if (isBoundItem(w.inventory[sel].id))
	{
		notify(w.game.gmst("sbarterdialog12", "You cannot drop summoned items!"));
		return;
	}
	InventoryItem it = w.inventory[sel];
	int n = std::min(count, it.count);
	it.count = n;
	it.equipped = false;
	if (w.inventory[sel].equipped)
	{
		w.inventory[sel].equipped = false;
		w.refreshStats();
	}
	if ((w.inventory[sel].count -= n) <= 0)
		w.inventory.erase(w.inventory.begin() + sel);
	w.itemLeft(it.id);

	float eye[3] = { w.player.feet[0], w.player.feet[1], playerEyeZ(w.player) };
	float cp = cosf(w.player.pitch);
	float end[3] = { eye[0] + sinf(w.player.yaw) * cp * 200.0f,
		eye[1] + cosf(w.player.yaw) * cp * 200.0f, eye[2] + sinf(w.player.pitch) * 200.0f };
	float best = 2.0f;
	for (LoadedCell* l : w.loaded)
	{
		float t;
		if (collisionRaycast(l->cell.collision, eye, end, &t) && t < best)
			best = t;
	}
	if (best <= 1.0f)
	{
		float hit[3] = { eye[0] + (end[0] - eye[0]) * best,
			eye[1] + (end[1] - eye[1]) * best, eye[2] + (end[2] - eye[2]) * best };
		float top = -1e9f;
		for (LoadedCell* l : w.loaded)
		{
			float z;
			if (collisionFloor(l->cell.collision, hit[0], hit[1], hit[2] + 4.0f,
				hit[2] - 8.0f, &z, 30.0f, 30.0f) && z > top)
				top = z;
		}
		if (top > -1e9f)
		{
			hit[2] = top;
			w.dropItem(it, hit, w.player.yaw);
			playSound(-1, "Item Misc Down");
			return;
		}
	}
	w.dropItemAt(it, w.player.feet, w.player.yaw, 50.0f);
	playSound(-1, "Item Misc Down");
}
