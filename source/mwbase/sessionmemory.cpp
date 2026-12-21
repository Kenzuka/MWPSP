#include <algorithm>
#include <malloc.h>

#if defined(PSP)
#include "components/debug/log.hpp"
#include "platform/time.hpp"
#include "platform/psp_memory.h"
#else
#include "components/debug/debuglog.hpp"
#endif
#include "components/debug/profile.hpp"
#include "mwbase/session.hpp"
#include "mwbase/sessionhelpers.hpp"
#include "mwsound/soundmanagerimp.hpp"
#include "platform/cellarena.hpp"
#include "platform/memstat.hpp"
#include "mwworld/worldimp.hpp"

bool Session::refInUse(int ri) const
{
	if (ri == target || ri == enemyRef || ri == repairRef || ri == barterRef || ri == bookRef || ri == containerRef
		|| ri == arrestingGuard || ri == dlg.ref || w.followsPlayer(ri))
		return true;
	// one fighting the player near enough to go on: their cell's objects stay (an assassin going for the player as the
	// player goes out of Arrille's door). Left behind by a far trip the fight is over, as npcCombat ends it at
	// kHostileGiveUp when they are loaded: kept, a cell with anyone fighting when the player Recalled away stayed in
	// memory for the rest of the game
	const Ref& r = w.refs[ri];
	if (r.ai == AI_COMBAT && r.duelFoe < 0 && !r.dead && r.actor >= 0 && w.distanceToPlayer(ri) < 5000.0f)   // (npcCombat's kHostileGiveUp)
		return true;
	// speaking now (an entry stayed for everyone who ever said a line: a cell where someone once greeted the player was
	// never let go of, so memory filled with them and saves carried them whole)
	auto say = sayUntil.find(ri);
	if (say != sayUntil.end() && w.time < say->second)
		return true;
	for (auto& p : projectiles)
		if (p.owner == ri)
			return true;
	return false;
}

extern "C" u32 __ctru_heap_size;

int Session::refBudget() const
{
	int budget = g_profile.refBudget;
	// The heap filling up (past four fifths): fewer still, whatever the console. The heap outside the arenas: objects live
	// there, not in a cell's arena room (counted as free, it kept an Old 3DS 5000 objects where it had kept 2000, and the
	// heap the rest of the game has was cut into small pieces)
#if defined(PSP)
	// (the PSP's whole user heap is smaller than the old 6 MiB threshold, so comparing free bytes to 6 MiB shrank
	// the budget to 3/4 of the current count on every call and logged every loaded cell as "over budget". Shrink
	// only when the heap is genuinely low or the reserve has been spent; normal play keeps the profile's budget.)
	if (w.refsInMemory() > budget && (!memoryReserveHeld() || pspHeapFreeBytes() < (128u << 10)))
		budget = std::min(budget, std::max(1, w.refsInMemory() * 3 / 4));
#else
	size_t arenas = g_cellArena.size() + g_scriptArena.size(), used = mallinfo().uordblks;
	if (used > arenas && used - arenas > (__ctru_heap_size - arenas) / 5 * 4)
		budget = std::min(budget, w.refsInMemory() * 3 / 4);
#endif
	return budget;
}

// The skeletons no loaded actor uses go (read again when met). Returns the KB freed
int Session::trimSkeletons()
{
	std::vector<int> keep;
	for (LoadedCell* l : w.loaded)
		for (const Actor& a : l->actors.actors)
			keep.push_back(a.skeleton);
	for (const Actor& a : body.set.actors)
		keep.push_back(a.skeleton);
	if (body.skel >= 0)
		keep.push_back(body.skel);
	int kb = skeletonsTrim(keep);
	if (kb > 0)
		logf("memory: %d KB of animation skeletons let go, heap used %d KB", kb, mallinfo().uordblks / 1024);
	return kb;
}

void Session::cleanForLoad()
{
	int before = mallinfo().uordblks / 1024;
	w.waitForStream();                 // (no cell streaming: its actors may be reading a skeleton)
	// (behind the loading screen anything far goes, a cell a script asked for a moment ago or keeps asking for too: it
	// is read back if asked again. Kept, an Old 3DS on a Recall held 7,500 objects of a 5,000 budget, the heap down to a
	// 32 KB block, and Curio Manor couldn't be unpacked: the player stood in an empty cell)
	evictFarCells(0, true);
	#if !defined(PSP)
	freeMapTiles();
	#endif
#if defined(PSP)
	audioCacheTrim();      // (the sounds of the place left: their PCM held most of the cache; music is untouched)
#else
	audioCacheClear();
	trimSkeletons();       // (PSP: skeletons are ~15 KB and shared by all humanoids; trimming before the load made
	                       // the next cell's actors re-read them, 1.3 s on the Seyda Neen travel; trimmed after instead)
#endif
	Atom::prefill();
	logf("memory: cleaned for the load: heap used %d KB (was %d KB), biggest free block %u KB", mallinfo().uordblks / 1024, before,
		(unsigned)(heapLargestBlock() / 1024));
}

void Session::relieveMemory(bool force)
{
	// (at most a few times a second: while nothing more can go, every frame would scan the cells again)
	static u64 last = 0;
	u64 now = platformMonotonicMilliseconds();
	if (!force && now - last < 250)
		return;
	last = now;
	int before = mallinfo().uordblks / 1024;
	evictFarCells(0);
	#if !defined(PSP)
	freeMapTiles();
	#endif
	memoryReserveTake();
	// Still spent: the first round freed nothing contiguous (far cells were already gone). Escalate, or
	// the streaming thread retries its allocation forever against the same holes — the step-631 freeze:
	// unused skeletons first, then a loaded neighbour's geometry (its collision arrays are the large
	// single blocks the loader wants; the cell streams back in once there is room)
	if (!memoryReserveHeld())
	{
		trimSkeletons();
		memoryReserveTake();
		if (!memoryReserveHeld() && w.dropFarthestLiveNeighbour())
			memoryReserveTake();
	}
	int after = mallinfo().uordblks / 1024;
	static int lastLogged = -1;
	if (after != lastLogged || memoryReserveHeld())
		logf("memory: the heap ran out: far cells and map tiles freed, %d KB used (was %d KB), reserve %s", after,
			before, memoryReserveHeld() ? "taken again" : "still spent");
	lastLogged = after;
}

void Session::evictFarCells(int budget, bool now)
{
	if (budget < 0)
		budget = refBudget();
	// lines said and done are forgotten (their references' slots go to other cells' objects)
	for (auto it = sayUntil.begin(); it != sayUntil.end();)
		it = w.time >= it->second ? sayUntil.erase(it) : std::next(it);
	dropDeadLoops();
	auto inUse = [this](int ri) { return refInUse(ri); };
	int n = w.evictCells(budget, inUse, now);
	if (n)
		logf("world: %d cells' objects out of memory, %d objects in memory, %d cells' changes kept",
			n, w.refsInMemory(), (int)w.cellStates.size());
	// Over the budget with nothing more to let go, on an Old 3DS: once a minute, what holds each cell (a console's log
	// is all there is to go on: an Old 3DS crashed with thirteen far cells kept, and the log didn't say why)
	static float lastHeld = -1e9f;
	if (g_profile.cleanAtDoors && w.refsInMemory() > budget && w.time - lastHeld > 60.0f)
	{
		lastHeld = w.time;
		int listed = 0;
		for (size_t c = 0; c < w.cells.size() && listed < 12; c++)
		{
			if (!w.cells[c].refsLoaded || w.cells[c].live)
				continue;
			std::string why = w.holdReason((int)c, inUse);
			if (!why.empty())
			{
				logf("world: %s (%d objects) stays: %s", w.cells[c].file.c_str(), w.cells[c].refCount, why.c_str());
				listed++;
			}
		}
		logf("world: %d objects in memory over the budget of %d", w.refsInMemory(), budget);
	}
}
