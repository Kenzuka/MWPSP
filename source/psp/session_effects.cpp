#include "mwbase/session.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_set>
#include <strings.h>

#include "components/debug/log.hpp"
#include "mwworld/esmstore.hpp"
#include "mwrender/animation.hpp"
#include "platform/linear.hpp"
#include "components/debug/profile.hpp"

// Keep script-driven world animation, scheduled sound keys, and collision changes
// in the shared Session semantics. PSP visual effects are handled separately.
void Session::playObjectGroup(int ref, const std::string& group, bool loop)
{
	if (!loop)
		objectGroups[ref] = { group, (float)w.time };

	if (!loop && ref >= 0 && ref < (int)w.refs.size())
	{
		for (size_t i = 0; i < objectSoundKeys.size();)
			if (objectSoundKeys[i].ref == ref)
				objectSoundKeys.erase(objectSoundKeys.begin() + i);
			else
				++i;

		auto def = w.game.firstPerson.worldFx.find(w.refs[ref].idLower);
		if (def != w.game.firstPerson.worldFx.end())
		{
			const std::string normalized = lower(group);
			auto keys = def->second.sounds.find(normalized);
			auto span = def->second.groups.find(normalized);
			if (keys != def->second.sounds.end() && span != def->second.groups.end())
				for (const auto& key : keys->second)
					objectSoundKeys.push_back({ ref, w.time + (key.first - span->second.first), key.second });
		}
	}

	const std::string normalized = lower(group);
	if (normalized.compare(0, 5, "death") == 0 && ref >= 0 && ref < (int)w.refs.size() && w.refs[ref].colCount)
	{
		w.loseCollision(ref);
		logf("world: %s's collision goes with its %s", w.refs[ref].id.c_str(), group.c_str());
	}

	if (ref >= 0 && ref < (int)w.refs.size() && w.refs[ref].colCount && !loop)
	{
		auto def = w.game.firstPerson.worldFx.find(w.refs[ref].idLower);
		if (def != w.game.firstPerson.worldFx.end())
		{
			auto away = def->second.away.find(normalized);
			auto back = def->second.back.find(normalized);
			if (away != def->second.away.end())
				objectCollision[ref] = { w.time, w.time + away->second, true };
			else if (back != def->second.back.end())
				objectCollision[ref] = { w.time, w.time + back->second, false };
		}
	}

	for (size_t i = 0; i < vfx.size();)
		if (vfx[i].world && vfx[i].rest && vfx[i].follow == ref)
			vfx.erase(vfx.begin() + i);
		else
			++i;
	for (auto& visual : vfx)
		if (visual.world && visual.follow == ref)
		{
			auto def = w.game.firstPerson.worldFx.find(visual.what);
			if (def == w.game.firstPerson.worldFx.end())
				return;
			auto span = def->second.groups.find(group);
			if (span == def->second.groups.end())
				visual.age = 0.0f;
			else
			{
				visual.age = span->second.first;
				visual.until = loop ? -1.0f : span->second.second;
				logf("worldfx: %s plays %s (%.2f - %.2f)", visual.what.c_str(), group.c_str(),
					span->second.first, span->second.second);
			}
			return;
		}
}

bool Session::spawnVfx(const std::string& staticId, const float pos[3], float life, int follow, float yaw,
	float scale, bool loop, int effect)
{
	auto found = w.game.firstPerson.vfx.find(lower(staticId));
	if (found == w.game.firstPerson.vfx.end())
		return false;
	auto distanceSquared = [&](const float* point) {
		const float dx = point[0] - w.player.feet[0], dy = point[1] - w.player.feet[1], dz = point[2] - w.player.feet[2];
		return dx * dx + dy * dy + dz * dz;
	};
	const float distance = distanceSquared(pos);
	if (distance > RenderState::kVfxRange * RenderState::kVfxRange)
		return false;
	int spellEffects = 0;
	for (const Vfx& visual : vfx)
		spellEffects += !visual.world;
	if (spellEffects >= kMaxVfx)
	{
		int farthest = -1;
		for (std::size_t i = 0; i < vfx.size(); ++i)
			if (!vfx[i].world && (farthest < 0 || distanceSquared(vfx[i].pos) > distanceSquared(vfx[farthest].pos)))
				farthest = static_cast<int>(i);
		if (farthest < 0 || distanceSquared(vfx[farthest].pos) <= distance)
			return false;
		vfx.erase(vfx.begin() + farthest);
	}
	if (loop)
	{
		for (std::size_t i = 0; i < vfx.size();)
			if (vfx[i].loop && vfx[i].piece == found->second && vfx[i].follow == follow)
				vfx.erase(vfx.begin() + i);
			else
				++i;
	}
	const FpPiece* piece = vm.piece(w, found->second);
	auto knownLength = w.game.firstPerson.vfxLength.find(found->second);
	const float maxLength = knownLength != w.game.firstPerson.vfxLength.end() ? knownLength->second
		: piece ? piece->length : 0.0f;
	Vfx visual;
	visual.piece = found->second;
	visual.what = lower(staticId);
	std::memcpy(visual.pos, pos, sizeof(visual.pos));
	visual.age = 0.0f;
	visual.life = maxLength > 0.0f && !loop ? maxLength : life;
	visual.loop = loop;
	visual.follow = follow;
	visual.yaw = yaw;
	visual.scale = scale;
	visual.effect = effect;
	vfx.push_back(std::move(visual));
	return true;
}

void Session::spellVfx(const SpellDef& spell, int kind, const float pos[3], int follow, float yaw, int range)
{
	static const char* const defaults[3] = { "vfx_defaultcast", "vfx_defaulthit", "vfx_defaultarea" };
	std::vector<std::pair<std::string, float>> shown;
	for (const SpellEffect& effect : spell.effects)
	{
		if (kind == 2 && (effect.range != range || effect.area <= 0))
			continue;
		auto magic = w.game.magicEffects.find(effect.effect);
		if (magic == w.game.magicEffects.end())
			continue;
		const std::string& id = kind == 0 ? magic->second.cvfx : kind == 1 ? magic->second.hvfx : magic->second.avfx;
		std::pair<std::string, float> candidate(id.empty() ? std::string(defaults[kind]) : id,
			kind == 2 ? effect.area * 2.0f : 1.0f);
		if (std::find(shown.begin(), shown.end(), candidate) != shown.end())
			continue;
		shown.push_back(candidate);
		const bool repeats = kind == 1 && (magic->second.flags & 0x20) && effect.duration > 1;
		spawnVfx(candidate.first, pos, repeats ? static_cast<float>(effect.duration) : 1.2f,
			follow, yaw, candidate.second, repeats, effect.effect);
		if (kind == 1)
			return;
	}
}

std::string Session::boltPiece(const SpellDef& spell, int* effect)
{
	for (const SpellEffect& item : spell.effects)
	{
		if (item.range != 2)
			continue;
		auto magic = w.game.magicEffects.find(item.effect);
		const std::string id = magic == w.game.magicEffects.end() || magic->second.bvfx.empty()
			? std::string("vfx_defaultbolt") : magic->second.bvfx;
		auto piece = w.game.firstPerson.vfx.find(id);
		if (piece != w.game.firstPerson.vfx.end())
		{
			if (effect)
				*effect = item.effect;
			return piece->second;
		}
	}
	return "";
}

void Session::castVfx(const SpellDef& spell, int caster)
{
	const float* feet = caster < 0 ? w.player.feet : w.refs[caster].pos;
	const float yaw = caster < 0 ? w.player.yaw : w.refs[caster].rot[2];
	spellVfx(spell, 0, feet, caster, yaw);
	if (spell.effects.empty())
		return;
	for (const char* bone : { "Bip01 L Hand", "Bip01 R Hand" })
	{
		float at[3];
		if (vfxBonePos(caster, bone, at)
			&& spawnVfx("vfx_hands", at, 1.2f, caster, yaw, 1.0f, false, spell.effects.back().effect))
			vfx.back().bone = bone;
	}
}

bool Session::vfxBonePos(int follow, const std::string& bone, float out[3])
{
	Actor* actor = nullptr;
	ActorSet* set = nullptr;
	if (follow == -1 && !thirdPerson)
	{
		float p[3];
		if (!armsEyeSet || !vm.boneFromEye(bone.c_str(), p))
			return false;
		const float cy = cosf(-w.player.yaw), sy = sinf(-w.player.yaw);
		const float cp = cosf(w.player.pitch), sp = sinf(w.player.pitch);
		const float y = cp * p[1] - sp * p[2], z = sp * p[1] + cp * p[2];
		out[0] = armsEye[0] + cy * p[0] - sy * y;
		out[1] = armsEye[1] + sy * p[0] + cy * y;
		out[2] = armsEye[2] + z;
		return true;
	}
	if (follow == -1)
	{
		if (!body.ready || body.set.actors.empty())
			return false;
		set = &body.set;
		actor = &body.set.actors[0];
	}
	else if (follow >= 0 && follow < static_cast<int>(w.refs.size()) && w.active(follow))
	{
		actor = w.actorOf(follow);
		set = actor ? w.actorsOf(follow) : nullptr;
	}
	if (!actor || !set)
		return false;
	const Skeleton& skeleton = actorSkeleton(*set, actor->skeleton);
	for (size_t i = 0; i < skeleton.bones.size(); ++i)
		if (strcasecmp(skeleton.bones[i].name, bone.c_str()) == 0)
		{
			if ((i + 1) * 12 > actor->pose.size())
				return false;
			const float* placement = actor->place;
			const float* pose = &actor->pose[i * 12];
			for (int k = 0; k < 3; ++k)
				out[k] = placement[k * 4] * pose[3] + placement[k * 4 + 1] * pose[7]
					+ placement[k * 4 + 2] * pose[11] + placement[k * 4 + 3];
			return true;
		}
	return false;
}

void Session::ageVfx(float dt)
{
	for (size_t i = 0; i < vfx.size();)
	{
		Vfx& visual = vfx[i];
		if ((visual.age += dt) >= visual.life && !visual.world)
		{
			vfx.erase(vfx.begin() + i);
			continue;
		}
		if (visual.follow == -1)
		{
			std::memcpy(visual.pos, w.player.feet, sizeof(visual.pos));
			visual.yaw = w.player.yaw;
		}
		else if (visual.follow >= 0 && visual.follow < static_cast<int>(w.refs.size()))
		{
			std::memcpy(visual.pos, w.refs[visual.follow].pos, sizeof(visual.pos));
			visual.yaw = w.refs[visual.follow].rot[2];
		}
		if (!visual.bone.empty())
			vfxBonePos(visual.follow, visual.bone, visual.pos);
		if (visual.until >= 0.0f && visual.age > visual.until)
			visual.age = visual.until;
		++i;
	}
}

void Session::updateAbilityVfx()
{
	std::vector<std::pair<int, int>> wanted;
	w.forLoadedActors([&](int ri) {
		const Ref& ref = w.refs[ri];
		if (ref.dead || !ref.visible() || ref.actor < 0)
			return;
		auto look = [&](const std::string& id) {
			auto spell = w.game.spells.find(id);
			if (spell == w.game.spells.end() || spell->second.type != 1 || !w.actorHasSpell(ref, id))
				return;
			for (const SpellEffect& item : spell->second.effects)
			{
				auto magic = w.game.magicEffects.find(item.effect);
				if (magic != w.game.magicEffects.end() && (magic->second.flags & 0x20) && !magic->second.hvfx.empty())
					wanted.push_back({ ri, item.effect });
			}
		};
		for (const std::string& id : ref.spells)
			look(id);
		for (const auto& id : w.game.actors[ref.actor].spells)
			look(lower(id));
	});
	for (size_t i = 0; i < vfx.size();)
		if (vfx[i].ability && std::find(wanted.begin(), wanted.end(), std::make_pair(vfx[i].follow, vfx[i].effect)) == wanted.end())
			vfx.erase(vfx.begin() + i);
		else
			++i;
	for (const auto& entry : wanted)
	{
		bool exists = false;
		for (const Vfx& visual : vfx)
			exists |= visual.ability && visual.follow == entry.first && visual.effect == entry.second;
		if (exists)
			continue;
		const Ref& ref = w.refs[entry.first];
		if (spawnVfx(w.game.magicEffects[entry.second].hvfx, ref.pos, 1e9f, entry.first, ref.rot[2], 1.0f, true, entry.second))
			vfx.back().ability = true;
	}
}

void Session::updateWorldFx()
{
	updateAbilityVfx();
	for (auto it = objectCollision.begin(); it != objectCollision.end();)
	{
		const CollisionDue& due = it->second;
		if (w.time < due.since || it->first >= static_cast<int>(w.refs.size()))
		{
			it = objectCollision.erase(it);
			continue;
		}
		if (w.time < due.at)
		{
			++it;
			continue;
		}
		if (due.gone)
			w.loseCollision(it->first);
		else
			w.regainCollision(it->first);
		logf("world: %s's collision %s", w.refs[it->first].id.c_str(), due.gone ? "moves away (open)" : "is back (shut)");
		it = objectCollision.erase(it);
	}
	const bool enabled = !w.game.firstPerson.worldFx.empty();
	std::unordered_set<int> present;
	for (size_t i = 0; i < vfx.size();)
	{
		const Vfx& visual = vfx[i];
		if (visual.world && (!enabled || visual.follow < 0 || visual.follow >= static_cast<int>(w.refs.size())
			|| !w.refs[visual.follow].visible() || w.refs[visual.follow].cell < 0
			|| !w.cells[w.placeOf(visual.follow)].live || w.distanceToPlayer(visual.follow) > kWorldFxRange * 1.1f))
		{
			vfx.erase(vfx.begin() + i);
			continue;
		}
		if (visual.world)
			present.insert(visual.follow);
		++i;
	}
	if (!enabled)
		return;
	w.forLoadedRefs([&](int ri) {
		const Ref& ref = w.refs[ri];
		if (!ref.obj || !(ref.obj->fx & 1) || !ref.visible() || present.count(ri))
			return;
		auto definition = w.game.firstPerson.worldFx.find(ref.idLower);
		if (definition == w.game.firstPerson.worldFx.end() || w.distanceToPlayer(ri) > kWorldFxRange)
			return;
		const FirstPersonDef::WorldFxDef& data = definition->second;
		Vfx visual;
		visual.piece = data.piece;
		std::memcpy(visual.pos, ref.pos, sizeof(visual.pos));
		visual.yaw = ref.rot[2];
		visual.scale = ref.scale;
		visual.follow = ri;
		visual.what = ref.idLower;
		visual.world = true;
		visual.life = 1e9f;
		visual.loop = data.loop;
		auto idle = data.groups.find("idle");
		visual.age = data.groups.empty() ? 0.0f : idle != data.groups.end() ? idle->second.first : 0.0f;
		visual.until = data.groups.empty() ? -1.0f : visual.age;
		auto previous = objectGroups.find(ri);
		auto group = previous != objectGroups.end() ? data.groups.find(previous->second.first) : data.groups.end();
		if (group != data.groups.end())
		{
			visual.age = std::min(group->second.second, group->second.first + static_cast<float>(w.time - previous->second.second));
			visual.until = group->second.second;
		}
		else if (ref.colGone && !data.away.empty())
		{
			auto open = data.groups.find(data.away.begin()->first);
			if (open != data.groups.end())
				visual.age = visual.until = open->second.second;
		}
		vm.piece(w, visual.piece);
		vfx.push_back(visual);
		if (!data.rest.empty() && previous == objectGroups.end())
		{
			Vfx rest = visual;
			rest.piece = data.rest;
			rest.loop = true;
			rest.age = 0.0f;
			rest.until = -1.0f;
			rest.rest = true;
			vm.piece(w, rest.piece);
			vfx.push_back(rest);
		}
	});
}

void Session::trimVfxPieces()
{
	if (linearSpaceFree() >= (g_profile.slowCpu ? (3u << 20) : (4u << 20)))
		return;
	std::unordered_set<std::string> visuals, used;
	for (const auto& item : w.game.firstPerson.vfx)
		visuals.insert(item.second);
	for (const Vfx& visual : vfx)
		used.insert(visual.piece);
	std::vector<std::string> idle;
	int kept = 0;
	for (const auto& piece : vm.pieces)
		if (piece.second && visuals.count(piece.first))
		{
			++kept;
			if (!used.count(piece.first))
				idle.push_back(piece.first);
		}
	int freed = 0;
	for (const std::string& name : idle)
	{
		fpFreePiece(w, vm.pieces[name]);
		vm.pieces.erase(name);
		--kept;
		++freed;
	}
	if (freed)
		logf("vfx: %d unused visual pieces let go (%d kept, linear free %u KB)", freed, kept,
			static_cast<unsigned>(linearSpaceFree() / 1024));
}

void Session::updateCreatureFx(float dt)
{
	if (w.game.firstPerson.cpfx.empty())
	{
		creatureFx.clear();
		return;
	}
	std::unordered_set<int> seen;
	w.forLoadedActors([&](int ri) {
		const Ref& ref = w.refs[ri];
		if (!ref.obj || !(ref.obj->fx & 2))
			return;
		auto config = w.game.firstPerson.cpfx.find(ref.idLower);
		Actor* actor = config != w.game.firstPerson.cpfx.end() && ref.visible() ? w.actorOf(ri) : nullptr;
		if (!actor || w.distanceToPlayer(ri) > kVfxRange)
			return;
		seen.insert(ri);
		CreatureFx& state = creatureFx[ri];
		state.piece = config->second;
		FpPiece* piece = vm.piece(w, state.piece);
		if (!piece)
			return;
		const Skeleton& skeleton = actorSkeleton(*w.actorsOf(ri), actor->skeleton);
		if (state.bones.size() != piece->meshes.size())
		{
			state.bones.assign(piece->meshes.size(), -1);
			for (size_t mesh = 0; mesh < piece->meshes.size(); ++mesh)
				for (size_t bone = 0; bone < skeleton.bones.size(); ++bone)
					if (strcasecmp(skeleton.bones[bone].name, piece->meshes[mesh].boneName.c_str()) == 0)
						state.bones[mesh] = static_cast<int>(bone);
		}
		const float current = actor->time;
		if (state.prevTime < 0.0f)
			state.prevTime = current;
		else if (state.prevGroup != actor->group || current < state.prevTime || current - state.prevTime > 1.0f)
			state.prevTime = current - 0.001f;
		for (size_t mesh = 0; mesh < piece->meshes.size(); ++mesh)
		{
			const ActorMesh& data = piece->meshes[mesh];
			const int bone = state.bones[mesh];
			if (data.sprites.empty() || bone < 0 || static_cast<size_t>(bone + 1) * 12 > actor->pose.size())
				continue;
			const float* placement = actor->place;
			const float* pose = &actor->pose[bone * 12];
			float transform[12];
			for (int row = 0; row < 3; ++row)
				for (int column = 0; column < 4; ++column)
				{
					float value = 0.0f;
					for (int k = 0; k < 3; ++k)
						value += placement[row * 4 + k] * pose[k * 4 + column];
					transform[row * 4 + column] = value + (column == 3 ? placement[row * 4 + 3] : 0.0f);
				}
			float period = data.spriteRepeat[0], from = data.spriteRepeat[1], until = data.spriteRepeat[2];
			if (period <= 0.0f && current == state.prevTime && !data.sprites.empty())
			{
				float low = 1e9f, high = -1e9f;
				for (size_t i = 0; i < data.sprites.size(); i += 9)
					low = std::min(low, data.sprites[i]), high = std::max(high, data.sprites[i]);
				if (current >= low && current <= high + 0.05f)
					period = std::max(0.2f, high - low + 0.05f), from = low, until = 1e9f;
			}
			if (state.clock.size() != piece->meshes.size())
				state.clock.assign(piece->meshes.size(), 0.0f);
			const float clockStart = state.clock[mesh];
			float clockEnd = clockStart;
			if (period > 0.0f && current >= from && current < until)
				clockEnd = state.clock[mesh] = clockStart + dt;
			for (size_t i = 0; i + 9 <= data.sprites.size(); i += 9)
			{
				const float* record = &data.sprites[i];
				float age;
				if (period > 0.0f)
				{
					const float offset = record[0] - from;
					const float n = std::floor((clockStart - offset) / period) + 1.0f;
					const float born = offset + std::max(0.0f, n) * period;
					if (born <= clockStart || born > clockEnd)
						continue;
					age = clockEnd - born;
				}
				else
				{
					if (record[0] <= state.prevTime || record[0] > current)
						continue;
					age = current - record[0];
				}
				if (state.live.size() >= 600 * 10)
					continue;
				float live[10];
				live[0] = static_cast<float>(mesh);
				for (int axis = 0; axis < 3; ++axis)
				{
					live[1 + axis] = transform[axis * 4] * record[1] + transform[axis * 4 + 1] * record[2]
						+ transform[axis * 4 + 2] * record[3] + transform[axis * 4 + 3];
					live[4 + axis] = transform[axis * 4] * record[4] + transform[axis * 4 + 1] * record[5]
						+ transform[axis * 4 + 2] * record[6];
					live[1 + axis] += live[4 + axis] * age;
				}
				live[7] = age;
				live[8] = record[7];
				live[9] = record[8];
				state.live.insert(state.live.end(), live, live + 10);
			}
		}
		state.prevTime = current;
		state.prevGroup = actor->group;
		size_t out = 0;
		for (size_t i = 0; i + 10 <= state.live.size(); i += 10)
		{
			float* live = &state.live[i];
			const ActorMesh& data = piece->meshes[static_cast<size_t>(live[0])];
			for (int axis = 0; axis < 3; ++axis)
			{
				const float acceleration = actor->place[axis * 4] * data.spriteAccel[0]
					+ actor->place[axis * 4 + 1] * data.spriteAccel[1] + actor->place[axis * 4 + 2] * data.spriteAccel[2];
				live[4 + axis] += acceleration * dt;
				live[1 + axis] += live[4 + axis] * dt;
			}
			live[7] += dt;
			if (live[7] < live[8])
			{
				if (out != i)
					std::memmove(&state.live[out], live, 10 * sizeof(float));
				out += 10;
			}
		}
		state.live.resize(out);
	});
	for (auto it = creatureFx.begin(); it != creatureFx.end();)
		if (!seen.count(it->first))
			it = creatureFx.erase(it);
		else
			++it;
}
