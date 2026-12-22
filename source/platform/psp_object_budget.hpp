#pragma once

#include <algorithm>
#include <cstddef>

// Pure policy for the PSP object budget so it can be host-tested. The PSP's whole user heap is smaller than the
// old 6 MiB threshold: comparing free bytes to 6 MiB shrank the budget to 3/4 of the current count on every call
// and logged every loaded cell as "over budget". Shrink only when the object count is already over the profile
// budget and the heap is genuinely low (reserve spent or <128 KiB free); normal play keeps the profile's budget.
inline int pspObjectBudget(int profileBudget, int refsInMemory, bool reserveHeld, std::size_t heapFreeBytes)
{
	int budget = profileBudget;
	if (refsInMemory > budget && (!reserveHeld || heapFreeBytes < (128u << 10)))
		budget = std::min(budget, std::max(1, refsInMemory * 3 / 4));
	return budget;
}
