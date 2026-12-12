#include <algorithm>
#include <cmath>

#include "mwbase/session.hpp"

namespace
{
const int kEffectSelf = 0x40;
const int kEffectTouch = 0x80;
const int kEffectTarget = 0x100;
const int kEffectAppliedOnce = 0x1000;
const int kEffectNoDuration = 0x4;
const int kEffectNoMagnitude = 0x8;
}

int Session::effectFlags(int effect)
{
	auto it = w.game.magicEffects.find(effect);
	return it != w.game.magicEffects.end() ? it->second.flags : 0;
}

// List distinct magic effects known through the player's spells, not duplicate spell variants.
std::vector<SpellEffect> Session::knownEffects()
{
	std::vector<SpellEffect> result;
	for (const std::string& id : knownSpells())
	{
		auto spell = w.game.spells.find(id);
		if (spell == w.game.spells.end())
			continue;
		for (const SpellEffect& effect : spell->second.effects)
		{
			const bool found = std::any_of(result.begin(), result.end(), [&](const SpellEffect& current) {
				return current.effect == effect.effect;
			});
			if (!found)
			{
				SpellEffect unique = effect;
				unique.skill = unique.attribute = -1;
				result.push_back(unique);
			}
		}
	}
	return result;
}

void Session::askEffectTarget()
{
	if (makeSel < 0 || makeSel >= static_cast<int>(makeEffects.size()))
		return;
	const int flags = effectFlags(makeEffects[makeSel].effect);
	makePick = (flags & 0x1) ? 1 : (flags & 0x2) ? 2 : 0;
	makePickList = UiList();
}

SpellEffect Session::newEffect(const SpellEffect& source, int ranges)
{
	SpellEffect effect = { source.effect, source.skill, source.attribute, 1, 1, 1, 0 };
	const int flags = effectFlags(effect.effect);
	const int available[] = { kEffectSelf, kEffectTouch, kEffectTarget };
	for (int range = 0; range < 3; ++range)
		if ((flags & available[range]) && (ranges & (1 << range)))
		{
			effect.range = range;
			break;
		}
	return effect;
}

float Session::effectCost(const SpellEffect& effect)
{
	auto found = w.game.magicEffects.find(effect.effect);
	const float base = found != w.game.magicEffects.end() ? found->second.cost : 1.0f;
	const int flags = effectFlags(effect.effect);
	const float minimum = (flags & kEffectNoMagnitude) ? 1.0f : fmaxf(1.0f, static_cast<float>(effect.min));
	const float maximum = (flags & kEffectNoMagnitude) ? 1.0f : fmaxf(1.0f, static_cast<float>(effect.max));
	float duration = (flags & kEffectNoDuration) ? 1.0f : static_cast<float>(effect.duration);
	if (!(flags & kEffectAppliedOnce))
		duration = fmaxf(1.0f, duration);
	const float value = 0.5f * (minimum + maximum) * 0.1f * base * (1.0f + duration)
		+ 0.05f * fmaxf(1.0f, static_cast<float>(effect.area)) * base;
	return value * w.game.gmstf("feffectcostmult", 0.5f);
}

float Session::madeSpellCost(const std::vector<SpellEffect>& effects)
{
	float cost = 0.0f;
	for (const SpellEffect& effect : effects)
	{
		cost += fmaxf(1.0f, effectCost(effect));
		if (effect.range == 2)
			cost *= 1.5f;
	}
	return cost;
}
