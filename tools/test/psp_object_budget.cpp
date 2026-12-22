#include "platform/psp_object_budget.hpp"

#include <cstdio>

namespace
{
bool require(bool condition, const char* message)
{
	if (!condition)
		std::fprintf(stderr, "FAIL: %s\n", message);
	return condition;
}
}

int main()
{
	bool ok = true;
	// Normal play under the profile budget keeps the full budget even under heap pressure.
	ok &= require(pspObjectBudget(5000, 523, false, 64u << 20) == 5000, "under budget keeps profile budget");
	ok &= require(pspObjectBudget(5000, 5000, false, 0) == 5000, "at budget keeps profile budget");
	// The old bug shrank a normal cell (523 refs) against an effective 392 budget.
	ok &= require(pspObjectBudget(5000, 523, true, 128u << 10) == 5000, "no phantom 3/4 shrink");
	// Over budget without pressure keeps the profile budget (eviction targets that larger budget).
	ok &= require(pspObjectBudget(5000, 6000, true, (128u << 10)) == 5000, "over budget with reserve keeps budget");
	ok &= require(pspObjectBudget(5000, 6000, true, (128u << 10) + 1) == 5000, "at threshold keeps budget");
	// Over budget with pressure shrinks to 3/4 of the current count, capped by the profile budget.
	ok &= require(pspObjectBudget(5000, 6000, false, 1u << 20) == 4500, "spent reserve shrinks to 3/4");
	ok &= require(pspObjectBudget(5000, 6000, true, (128u << 10) - 1) == 4500, "low heap shrinks to 3/4");
	ok &= require(pspObjectBudget(10, 13, false, 0) == 9, "integer 3/4 truncation");
	// Never shrink below one object under pressure.
	ok &= require(pspObjectBudget(100, 1, false, 0) == 100, "not over budget");
	if (ok)
		std::puts("PASS: PSP object budget policy");
	return ok ? 0 : 1;
}
