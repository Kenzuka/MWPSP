#include "mwbase/session.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "components/debug/log.hpp"
#include "mwsound/soundmanagerimp.hpp"
#include "mwworld/worldimp.hpp"
#include "platform/linear.hpp"
#include "psp/log.h"

namespace
{
bool interiorMapArea(const Cell& cell, float* minX, float* minY, float* size)
{
	float lo[2] = { 1e9f, 1e9f }, hi[2] = { -1e9f, -1e9f };
	for (const auto& batch : cell.batches)
		for (int k = 0; k < 2; k++)
		{
			lo[k] = std::min(lo[k], batch.bmin[k]);
			hi[k] = std::max(hi[k], batch.bmax[k]);
		}
	if (lo[0] > hi[0])
		return false;
	*size = std::max(hi[0] - lo[0], hi[1] - lo[1]) * 1.04f + 64.0f;
	*minX = (lo[0] + hi[0] - *size) / 2.0f;
	*minY = (lo[1] + hi[1] - *size) / 2.0f;
	return true;
}
}

void Session::revealLocalMap()
{
	if (w.current < 0 || !w.cells[w.current].live || !w.cells[w.current].interior)
		return;
	if (!interiorMapArea(w.here(), &localMin[0], &localMin[1], &localSize))
		return;
	const int n = World::kMapFog;
	std::vector<u8>& fog = w.mapFog[lower(w.cells[w.current].name)];
	if (fog.size() != static_cast<size_t>(n * n))
		fog.assign(n * n, 15);
	const float radius = 0.17f * 31.0f * 8192.0f / 32.0f;
	const float square = localSize / n;
	const float gx = (w.player.feet[0] - localMin[0]) / square;
	const float gy = (localMin[1] + localSize - w.player.feet[1]) / square;
	const int reach = static_cast<int>(std::ceil(radius / square));
	for (int j = std::max(0, static_cast<int>(gy) - reach); j <= std::min(n - 1, static_cast<int>(gy) + reach); j++)
		for (int i = std::max(0, static_cast<int>(gx) - reach); i <= std::min(n - 1, static_cast<int>(gx) + reach); i++)
		{
			const float dx = (i + 0.5f - gx) * square, dy = (j + 0.5f - gy) * square;
			const float d2 = (dx * dx + dy * dy) / (radius * radius);
			if (d2 >= 1.0f)
				continue;
			const u8 level = static_cast<u8>(d2 * 15.0f);
			u8& f = fog[j * n + i];
			if (level < f)
				f = level;
		}
}

void Session::freeMapTiles()
{
	for (MapTileTex& tile : mapTiles)
	{
		if (tile.loaded)
			deferredTexDelete(&tile.tex);
		tile.loaded = false;
	}
}

void Session::updateWindows()
{
	revealLocalMap();
	if (w.current >= 0 && w.current != mapCell)
	{
		mapCell = w.current;
		if (!w.cells[mapCell].interior)
		{
			w.mapKnown.insert(lower(w.cells[mapCell].name));
			w.mapCells.insert(World::mapCellKey(w.cells[mapCell].gx, w.cells[mapCell].gy));
		}
	}
	if (screen != SCR_JOURNAL)
	{
		journalPage = 0;
		journalPicking = false;
	}
	if (screen != SCR_MAP)
	{
		mapViewSet = false;
		freeMapTiles();
		mapDoorTip = -1;
		mapLocal = (w.current >= 0 && w.cells[w.current].interior) || mapLocalOutdoors;
	}
}

void Session::openPendingMenu()
{
	if (menuOpen() || wantName || pendingMenus.empty())
		return;
	const ScriptMenu menu = pendingMenus.front();
	pendingMenus.erase(pendingMenus.begin());
	logf("menu: open pending %d", (int)menu);
	pspLogFlush();
	switch (menu)
	{
	case SMENU_NAME: wantName = true; break;
	case SMENU_RACE:
	{
		// On the 24 MB fallback, arriving at Seyda Neen can leave under 1 MiB after three exterior cells load.
		// Character creation's race screen then needs the preview body/heap; let the non-current neighbours go
		// (they stream back once the menu closes), return any deferred texture blocks and trim idle caches first.
		if (linearSpaceFree() < (2u << 20))
		{
			audioCacheTrim();
			trimSkeletons();
			int dropped = 0;
			while (dropped < 8 && w.dropFarthestLiveNeighbour())
				++dropped;
			if (dropped)
			{
				linearReclaim();
				logf("chargen: race menu freed %d neighbouring cells, linear free %u KB", dropped,
					static_cast<unsigned>(linearSpaceFree() / 1024));
			}
		}
		openScreen(SCR_RACE);
		break;
	}
	case SMENU_CLASS: openScreen(SCR_CLASS_METHOD); break;
	case SMENU_BIRTH: openScreen(SCR_BIRTH); break;
	case SMENU_REVIEW: openScreen(SCR_REVIEW); break;
	case SMENU_REST: openRest(false); break;
	case SMENU_REST_BED: openRest(true); break;
	}
	pspLogFlush();
}

bool Session::restEnabled()
{
	auto cg = w.globals.find("chargenstate");
	return (w.menusEnabled & MENU_REST) || !w.game.chargen || (cg != w.globals.end() && cg->second == -1.0f);
}

void Session::openRest(bool bed)
{
	if (enemiesNear())
	{
		notify(w.game.gmst("snotifymessage2", "You can't rest here enemies are nearby."));
		return;
	}
	if ((!w.player.onGround && !w.player.flying) || w.player.swimming)
	{
		notify(w.game.gmst("snotifymessage1", "You can only rest on solid ground."));
		return;
	}
	restBed = bed;
	restSleep = bed || ((w.current < 0 || !w.cells[w.current].noSleep) && !w.stats.werewolf);
	restDone = -1;
	restHours = restHours < 1 ? 1 : restHours > 24 ? 24 : restHours;
	openScreen(SCR_REST);
	focus = restSleep ? 1 : 0;
}

void Session::addIndicator(const std::string& text, u32 rgb)
{
	if (!hitIndicators)
		return;
	const float ox = ((std::rand() % 1000) / 1000.0f - 0.5f) * 40.0f;
	const float oy = ((std::rand() % 1000) / 1000.0f - 0.5f) * 12.0f;
	indicators.push_back({ text, rgb, 200.0f + ox, 110.0f + oy, 1.0f });
}

void Session::updateFadeAndNotes(float dt)
{
	if (fade > fadeTarget)
		fade = std::max(fadeTarget, fade - dt * fadeRate);
	else if (fade < fadeTarget)
		fade = std::min(fadeTarget, fade + dt * fadeRate);
	if (fade == fadeTarget && fadeTarget == 0.0f)
		fadeRate = 2.5f;
	for (size_t i = 0; i < notes.size();)
		if (w.time > notes[i].until)
			notes.erase(notes.begin() + i);
		else
			i++;
}
