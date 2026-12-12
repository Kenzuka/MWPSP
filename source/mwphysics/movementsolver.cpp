// Moving the player and actors through the world: collision, steps, slopes, swimming, gravity
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "components/debug/log.hpp"
#include "components/debug/profile.hpp"
#include "mwbase/session.hpp"
#include "mwmechanics/combathelpers.hpp"

static const float kNpcSwimDepth = 95.0f;          // as the player's: feet below the surface

// Moves an NPC `step` units along (dirX, dirY), following the floor and stopped by walls;
// false when blocked (no floor there)
// The steepest land an actor walks up: up to 60 degrees (OpenMW's actors climb what its navigation mesh allows), except in
// a fight, where it climbs no steeper than the player does (kWalkSlope, 46): backing up a slope too steep to walk was a
// way out of a fight that cost the player nothing, or one a foe took out of the player's reach. One following or
// escorting the player for a quest keeps up wherever they go, fight or not. (Out of a fight the 46 kept town guards from
// paths they walk.) Our own rule, not OpenMW's
float npcClimbSlope(const World& w, const Ref& r)
{
	(void)w;
	bool quest = (r.aiPackage == AIPKG_FOLLOW || r.aiPackage == AIPKG_ESCORT) && r.aiTarget == "player" && !r.aiDone && !r.ally;
	bool fighting = r.ai == AI_COMBAT || r.duelFoe >= 0;
	return fighting && !quest ? kWalkSlope : 60.0f;
}

// The room a walking actor needs over the floor it steps up onto: about half its height (people are some 128 tall;
// stairs under a sloping ceiling leave less than all of it straight over the step)
static const float kActorHeadroom = 64.0f;

// The room over a floor at (x, y, z) up to kActorHeadroom: how far up the first thing overhead is
static float actorRoomOver(Cell* const* cells, int count, float x, float y, float z)
{
	float from[3] = { x, y, z + 2.0f }, to[3] = { x, y, z + kActorHeadroom };
	float room = kActorHeadroom;
	for (int k = 0; k < count; k++)
	{
		float t;
		if (collisionRaycast(cells[k]->collision, from, to, &t))
			room = fminf(room, 2.0f + t * (kActorHeadroom - 2.0f));
	}
	return room;
}

bool Session::npcStep(int ri, Cell& cell, float dirX, float dirY, float step)
{
	g_profCalls[PCALL_STEPS]++;
	Ref& r = w.refs[ri];
	float body[3] = { r.pos[0] + dirX * step, r.pos[1] + dirY * step, r.pos[2] + 70.0f };
	// Another person's or creature's body is in the way (OpenMW's actors collide with each other: an actor's collision
	// mask holds CollisionType_Actor while its collision is on). Without it a pack of wolves under a levitating player
	// stood in one spot, five in one body, and bit as one. A step into one slides round it: never closer than the two
	// were, nor kept further off than their half-widths (their boxes: a bear wider than a wolf), so two put down in one
	// spot come apart as either steps away. Refused outright instead, people meeting in a doorway or a fight stood there
	// for good. First, so the walls still have the last word
	bool slid = false;
	if (!r.dead)
	{
		auto halfWidth = [](const Ref& a) {
			if (!a.hasBox)
				return 28.0f * a.scaleFactor;
			return fminf(64.0f, fmaxf(12.0f, 0.25f * ((a.boxMax[0] - a.boxMin[0]) + (a.boxMax[1] - a.boxMin[1]))));
		};
		float mine = halfWidth(r);
		for (int j : w.loadedActors)
		{
			const Ref& o = w.refs[j];
			if (j == ri || o.dead || fabsf(o.pos[2] - r.pos[2]) > 128.0f)
				continue;
			float reach = mine + halfWidth(o);
			float nx = body[0] - o.pos[0], ny = body[1] - o.pos[1];
			if (fabsf(nx) >= reach || fabsf(ny) >= reach || !w.active(j))
				continue;
			float ox = r.pos[0] - o.pos[0], oy = r.pos[1] - o.pos[1];
			float keep = fminf(reach, sqrtf(ox * ox + oy * oy)), nd = sqrtf(nx * nx + ny * ny);
			if (nd >= keep)
				continue;
			if (nd < 1e-3f)
			{
				// (the step ends on its middle: out the way it came)
				nx = ox;
				ny = oy;
				nd = keep;
			}
			// What of the step goes round it is kept; head on, round it to the right, as two people pass (pushed
			// straight back, two rats meeting in a back room walked into each other for good)
			float ux = nx / nd, uy = ny / nd, tx = -uy, ty = ux;
			float along = tx * dirX + ty * dirY;
			if (fabsf(along) < 0.3f)
				along = tx * dirY - ty * dirX >= 0.0f ? 0.3f : -0.3f;
			float gx = ux * keep + tx * along * step, gy = uy * keep + ty * along * step, gl = sqrtf(gx * gx + gy * gy);
			body[0] = o.pos[0] + gx / gl * keep;
			body[1] = o.pos[1] + gy / gl * keep;
			slid = true;
		}
		// (round one into another, in a pack: no step then)
		for (int j : w.loadedActors)
		{
			const Ref& o = w.refs[j];
			if (j == ri || o.dead || fabsf(o.pos[2] - r.pos[2]) > 128.0f)
				continue;
			float reach = mine + halfWidth(o) - 0.5f;
			float nx = body[0] - o.pos[0], ny = body[1] - o.pos[1], ox = r.pos[0] - o.pos[0], oy = r.pos[1] - o.pos[1];
			float nd = nx * nx + ny * ny;
			if (nd < reach * reach && nd < ox * ox + oy * oy - 0.5f && w.active(j))
				return false;
		}
	}
	// Outdoors the ground and walls past the cell's edge are the next cell's: every loaded cell whose collision
	// reaches the spot counts, as for the player and gravity (OpenMW moves actors in one physics world, whatever
	// cell they belong to). A follower stopped dead at the border before, with no floor ahead
	Cell* around[12] = { &cell };
	int aroundCount = 1;
	for (LoadedCell* l : w.loaded)
		if (&l->cell != &cell && aroundCount < 12 && collisionReaches(l->cell.collision, body[0], body[1], 40.0f))
			around[aroundCount++] = &l->cell;
	// (slid round someone, never through a wall: pushed clean through a thin one, a Skaal hunter in the Tombs of
	// Skaalara stood outside the rock with no floor under him, out of everyone's reach)
	if (slid)
	{
		float from[3] = { r.pos[0], r.pos[1], body[2] };
		float t;
		for (int k = 0; k < aroundCount; k++)
			if (collisionRaycast(around[k]->collision, from, body, &t))
				return false;
	}
	for (int k = 0; k < aroundCount; k++)
		collisionPushSphere(around[k]->collision, body, 22.0f, true);   // about a person's half width (Morrowind's boxes: 20..29)
	// Closed doors (and gates a script swings shut) block as boxes, as they block the player (OpenMW's actors collide
	// with doors); one walked into may be opened (npcOpenDoor). They walked through every shut door, locked ones too
	for (int k = 0; k < aroundCount; k++)
		for (const CollisionBox& b : around[k]->blockers)
		{
			if (body[2] < b.min[2] || body[2] > b.max[2])
				continue;
			float qx = fmaxf(b.min[0], fminf(body[0], b.max[0])), qy = fmaxf(b.min[1], fminf(body[1], b.max[1]));
			float dx = body[0] - qx, dy = body[1] - qy, d2 = dx * dx + dy * dy;
			if (d2 >= 22.0f * 22.0f)
				continue;
			if (b.door >= 0)
				npcOpenDoor(ri, b.door);
			if (d2 < 1e-4f)
			{
				// Inside it (a door shut on them): out through the nearest side, as the player leaves one
				float exits[4] = { body[0] - b.min[0], b.max[0] - body[0], body[1] - b.min[1], b.max[1] - body[1] };
				int e = 0;
				for (int j = 1; j < 4; j++)
					if (exits[j] < exits[e])
						e = j;
				if (e == 0) body[0] = b.min[0] - 22.0f;
				if (e == 1) body[0] = b.max[0] + 22.0f;
				if (e == 2) body[1] = b.min[1] - 22.0f;
				if (e == 3) body[1] = b.max[1] + 22.0f;
				continue;
			}
			float d = sqrtf(d2), push = (22.0f - d) / d;
			body[0] += dx * push;
			body[1] += dy * push;
		}
	// Slid round someone, nor through a wall by the pushes after it either (OpenMW's actors are swept against the world's
	// shapes, never through them): the slide can carry a body well past its step, and the pushes off whatever it lands
	// in go from there. The three assassins crowding the player by Barenziah's bed in Mournhold's palace slid one 72 units
	// in a step of 13, over a chair's seat and wedged against the chamber's wall, and the next step pushed it out through
	// the wall; it stood behind the tapestry for good. (Not one already inside something, which the pushes are bringing
	// out. A step of one's own is left as it was: a follower pushed on through a thin parasol stalk by the pushes alone,
	// as Edras Oril was in the Ascadian Isles, has no other way round it without a navigation mesh)
	if (slid)
	{
		float mx = body[0] - r.pos[0], my = body[1] - r.pos[1];
		if (mx * mx + my * my > (step + 2.0f) * (step + 2.0f))
		{
			float from[3] = { r.pos[0], r.pos[1], body[2] };
			float t;
			bool crossed = false;
			for (int k = 0; k < aroundCount && !crossed; k++)
				crossed = collisionRaycast(around[k]->collision, from, body, &t);
			if (crossed)
			{
				float held[3] = { from[0], from[1], from[2] };
				for (int k = 0; k < aroundCount; k++)
					collisionPushSphere(around[k]->collision, held, 22.0f, true);
				float hx = held[0] - from[0], hy = held[1] - from[1];
				if (hx * hx + hy * hy < 4.0f * 4.0f)
					return false;
			}
		}
	}
	// The player's body is in the way, as a wall is (OpenMW's actors collide with it; they don't shove it): no step
	// closer than the two bodies' widths (the player's 22, the cylinder they push the player out of, 28). Stepping
	// aside on the ledge in Abernanit, Alonisea Varys shoved the player off it
	{
		const float* pf = w.player.feet;
		float nx = body[0] - pf[0], ny = body[1] - pf[1], ox = r.pos[0] - pf[0], oy = r.pos[1] - pf[1];
		float nd = nx * nx + ny * ny;
		if (nd < 50.0f * 50.0f && nd < ox * ox + oy * oy && pf[2] < r.pos[2] + 128.0f && pf[2] + 128.0f > r.pos[2]
			&& w.distanceToPlayer(ri) < 1000.0f)
			return false;
	}
	float fz = -1e9f;
	// people swim in deep water, the head out (creatures keep to their depth)
	float swimZ = cell.hasWater() && r.recType == REC_NPC_ ? cell.waterZ - kNpcSwimDepth : -1e9f;
	// the floor under the feet, not under one point: the highest of the middle and four spots around it
	// (as the player's), so a crack or a hatch's corner under the middle isn't a drop
	bool found = false;
	for (int k = 0; k < aroundCount; k++)
	{
		float z;
		if (collisionFootFloor(around[k]->collision, body[0], body[1], kActorFootReach, r.pos[2] + 40.0f, r.pos[2] - 300.0f, &z)
			&& z > fz)
		{
			fz = z;
			found = true;
		}
	}
	// A creature that flies, or swims in water, keeps to the air / the water: only kept over the floor (and a swimmer under
	// the surface), no drop refused (OpenMW drops nothing that moves by Z; it goes on its pitch toward its point,
	// npcMoveTo). A cliff racer flying over a hill never took a step, a slaughterfish kept to the sea floor
	float top = zMoverTop(w, r, cell);
	if (top > -1e8f)
	{
		float mx = body[0] - r.pos[0], my = body[1] - r.pos[1];
		r.pos[0] = body[0];
		r.pos[1] = body[1];
		r.pos[2] = fminf(found ? fmaxf(r.pos[2], fz) : r.pos[2], fmaxf(top, found ? fz : -1e9f));
		r.fitBox();
		r.moved = true;
		return mx * mx + my * my > step * step * 0.1f;
	}
	if (!found)
	{
		// One in a fight with a foe in the water goes off an edge with nothing under it but deep water (OpenMW's actors walk
		// off one and swim): a guard after a slaughterfish in Balmora's canal ran up to the edge and back for good. Moved on
		// at its height, gravity takes it down into the water, which breaks the fall (actorGravity); not where any floor is
		// above the water. (Not after a foe on dry land: Vevos Nerethi dropped into Saturan's pool and the player after him)
		bool foeInWater = r.duelFoe >= 0 ? w.refs[r.duelFoe].pos[2] < cell.waterZ : r.ai == AI_COMBAT && w.player.swimming;
		if (foeInWater && swimZ > -1e8f && r.pos[2] > swimZ + 1.0f)
		{
			bool floorAbove = false;
			for (int k = 0; k < aroundCount && !floorAbove; k++)
			{
				float z;
				floorAbove = collisionFootFloor(around[k]->collision, body[0], body[1], kActorFootReach, r.pos[2] + 40.0f, swimZ - 1.0f, &z);
			}
			if (!floorAbove)
			{
				r.pos[0] = body[0];
				r.pos[1] = body[1];
				r.fitBox();
				r.moved = true;
				return true;
			}
		}
		if (swimZ < -1e8f || r.pos[2] > swimZ + 1.0f)
			return false;
		fz = swimZ;
	}
	fz = fmaxf(fz, swimZ);
	// A step goes down stairs and slopes, not over an edge: dropping more than a stair's height in one
	// step (the prison ship's guard walked into the stairwell opening and ended up inside the stairs)
	// (a follower held up outdoors, going where the player went, steps down a ledge as the player did: OpenMW's
	// actors fall off one where they walk)
	float maxDrop = (r.trailUntil > w.time || r.dropUntil > w.time) && !w.cells[w.placeOf(ri)].interior ? 250.0f : 48.0f;
	// One closing on a foe below goes off a ledge after it, down to the foe's own floor (OpenMW's fighters move straight at a
	// foe in sight and walk off an edge): Larienna Macrina, on a step 59 over the centurion sphere fighting her in
	// Nchurdamz, ran in place at its edge out of her reach and in the sphere's, and never followed the player on
	if ((r.ai == AI_COMBAT || r.duelFoe >= 0) && !r.backingUp && r.sideStep == 0)
	{
		float foeZ = r.duelFoe >= 0 ? w.refs[r.duelFoe].pos[2] : w.player.feet[2];
		if (fz >= foeZ - 16.0f)
			maxDrop = fmaxf(maxDrop, fminf(250.0f, r.pos[2] - foeZ + 16.0f));
	}
	// Indoors, one following the player who stands below goes off a ledge to them, down to their floor, as one in a fight
	// does (the same Larienna Macrina, perched on the dead sphere, stood at its edge while the player waited below).
	// Outdoors the player's footsteps lead them down instead (trailUntil above)
	if ((r.aiPackage == AIPKG_FOLLOW || r.aiPackage == AIPKG_ESCORT) && r.ai != AI_COMBAT && r.duelFoe < 0
		&& w.cells[w.placeOf(ri)].interior
		&& (r.aiTarget.empty() || r.aiTarget == "player") && !r.backingUp && r.sideStep == 0)
	{
		float leaderZ = w.player.feet[2];
		if (fz >= leaderZ - 16.0f)
			maxDrop = fmaxf(maxDrop, fminf(250.0f, r.pos[2] - leaderZ + 16.0f));
		// ... and to its way on below (the next grid point it walks to, this frame: npcMoveTo), the player above or not.
		// Krish, following the player up out of the Caverns of Karstaag, walked up onto a rock beside the ramp and stood at
		// its edge for good, the cave floor his way went down to 200 below and the player above him up the ramp; stepped
		// off it, the rocks round its foot held him the same way, one after another. Down to a stair under the point (a grid
		// point's height is rough: the floor under that rock's edge is 18 below the point beside it). Not in a cell under the
		// sky (Mournhold's streets: Thrud, following the player, went down onto the walk by the canal and stayed there)
		if (r.wayAt == w.time && fz >= r.wayZ - 48.0f && !w.cells[w.placeOf(ri)].sky)
			maxDrop = fmaxf(maxDrop, fminf(250.0f, r.pos[2] - r.wayZ + 48.0f));
	}
	if (fz < r.pos[2] - maxDrop && fz > swimZ + 0.5f)
	{
		return false;
	}
	// A drop of more than a stair that lands well under the heights the player walked at that spot is a dead-end ledge below
	// the way (OpenMW's navigation mesh would not route a follower into it), not a short cut: they keep to the way instead
	if (fz < r.pos[2] - 48.0f && fz > swimZ + 0.5f && r.trailUntil > w.time)
	{
		float th = trailHeightNear(body[0], body[1]);
		if (th > -1e8f && fz < th - 45.0f)
			return false;
	}
	// Up land steeper than it may climb (npcClimbSlope): no step. (The floor test at that limit finds no floor there, or one
	// well below the one the 60 degree test stepped up to; a few units' difference is a foot's spot on a small steep patch
	// of an even slope, not a slope too steep. Going down is never refused, nor anything in the water)
	// Objects' faces count as floor up to 60 degrees for the stair ramps a path grid route takes. Off one (walking
	// straight at its point, or stepping aside when stuck) an actor climbs objects no steeper than the player's 46
	// (OpenMW's sMaxSlope; its navigation mesh routes round the rest): the prison ship's guard walked straight at the
	// hold's side, faces of 37 to 58 degrees, and up it. A follower of the player (it walks their footsteps) and a
	// fighter closing in keep 60, on the stairs the player takes; a fighter backing away or stepping aside climbs the
	// player's 46 (Berengeval, backing off a blade in Tel Naga, went up the roots into a nook the player can't reach: the
	// in-fight rule of npcClimbSlope, for objects)
	float climb = npcClimbSlope(w, r);
	bool onRoute = !r.path.empty() && r.stuckTimer >= 0.0f;
	bool fighting = r.ai == AI_COMBAT || r.duelFoe >= 0;
	bool closing = fighting && !r.backingUp && r.sideStep == 0;
	bool follower = r.aiPackage == AIPKG_FOLLOW && r.aiTarget == "player" && !r.aiDone;
	float objectClimb = onRoute || closing || follower ? 90.0f : kWalkSlope;
	bool wet = cell.hasWater() && r.pos[2] < cell.waterZ + 10.0f;
	if ((climb < 60.0f || objectClimb < 90.0f) && fz > r.pos[2] + 2.0f && fz > swimZ + 0.5f && !wet)
	{
		float low = -1e9f;
		for (int k = 0; k < aroundCount; k++)
		{
			float z;
			if (collisionFootFloor(around[k]->collision, body[0], body[1], kActorFootReach, r.pos[2] + 40.0f, r.pos[2] - 300.0f, &z, climb,
				objectClimb) && z > low)
				low = z;
		}
		if (low < fz - 8.0f)
			return false;
	}
	// No step up into less room than the body needs under what is overhead (the sphere above only keeps it out of walls),
	// unless it stands in less where it is (put somewhere cramped, it can still get out): a guard at the top of the hold's
	// side stepped onto the hold's ceiling, inside the deck. (A follower of the player and a fighter go where the player
	// went: Larienna Macrina was held on the stairs up out of Nchurdamz's lower hall)
	if (fz > r.pos[2] + 2.0f && !follower)
	{
		float room = fighting ? kActorHeadroom : actorRoomOver(around, aroundCount, body[0], body[1], fz);
		if (room < kActorHeadroom && room < actorRoomOver(around, aroundCount, r.pos[0], r.pos[1], r.pos[2]))
			return false;
		// Nor up onto a spot held by a foot's edge alone with nothing at all under the middle (a crack has a floor below it):
		// Nistacey went up the rock's edge over the gap beside Zainsipilu's floor, and every step from there, pushed back off the
		// rock, came down over the gap
		bool under = false;
		for (int k = 0; k < aroundCount && !under; k++)
		{
			float z;
			under = collisionFloor(around[k]->collision, body[0], body[1], fz + 2.0f, r.pos[2] - 300.0f, &z);
		}
		if (!under)
			return false;
	}
	if (Actor* a = w.actorOf(ri))
		a->swimming = fz <= swimZ + 0.5f;
	float moved[3] = { body[0] - r.pos[0], body[1] - r.pos[1], fz - r.pos[2] };
	r.pos[0] = body[0];
	r.pos[1] = body[1];
	r.pos[2] = fz;
	r.fitBox();
	r.moved = true;
	return moved[0] * moved[0] + moved[1] * moved[1] > step * step * 0.1f;
}

// ---- Gravity for people and creatures

static const float kActorGravity = 627.0f;      // as the player's (mwworld/player.cpp)

// Outdoors: a neighbouring exterior cell (of the 8 round the actor's) that exists but isn't loaded, with the actor
// within 2048 units of the edge it shares. Nothing is known about the ground there, so nobody starts to fall
static bool actorFloorMaybeUnloaded(World& w, const Ref& r)
{
	if (w.current < 0 || w.cells[w.current].interior)
		return false;
	const float kReach = 2048.0f;
	int gx = (int)floorf(r.pos[0] / 8192.0f), gy = (int)floorf(r.pos[1] / 8192.0f);
	float fx = r.pos[0] - gx * 8192.0f, fy = r.pos[1] - gy * 8192.0f;      // 0..8192 inside their cell
	for (int dx = -1; dx <= 1; dx++)
		for (int dy = -1; dy <= 1; dy++)
		{
			if (!dx && !dy)
				continue;
			if ((dx < 0 && fx > kReach) || (dx > 0 && fx < 8192.0f - kReach) || (dy < 0 && fy > kReach)
				|| (dy > 0 && fy < 8192.0f - kReach))
				continue;
			int g = w.gridCell(gx + dx, gy + dy);
			if (g >= 0 && !w.cells[g].live)
				return true;
		}
	return false;
}

void Session::actorGravity(float dt)
{
	for (int i : w.loadedActors)
	{
		Ref& r = w.refs[i];
		if ((r.recType != REC_NPC_ && r.recType != REC_CREA) || !r.visible() || r.actor < 0)
			continue;
		// Creatures fall like anyone, but not the ones that fly, nor the ones that swim while they're in water
		// (as in OpenMW, where every actor falls unless it flies or is held up by water)
		bool creature = r.recType == REC_CREA;
		u8 afloat = w.game.actors[r.actor].afloat;
		// A corpse in water floats up to where it would swim and stays there (OpenMW's CharacterController: the dead
		// rise in water): a slaughterfish killed at the bottom comes up to the surface
		if (r.dead)
		{
			float level = -1e9f;
			for (LoadedCell* l : w.loaded)
				if (l->cell.hasWater() && r.pos[2] < l->cell.waterZ)
					level = fmaxf(level, l->cell.waterZ - (creature ? 50.0f : kNpcSwimDepth));
			if (level > -1e8f)
			{
				if (r.pos[2] < level)
				{
					r.pos[2] = fminf(level, r.pos[2] + 100.0f * dt);
					r.fitBox();
					r.moved = true;
					w.syncActor(i);
				}
				r.falling = false;
				continue;
			}
		}
		if (creature && !r.dead && (afloat & 0x20))
			continue;
		// (one held up by Levitate doesn't fall either; when it ends they drop as from a ledge)
		if (!r.effects.empty() && w.actorLevitating(r))
		{
			r.falling = false;
			continue;
		}
		if (creature && !r.dead && (afloat & 0x10) && w.underWater(r.pos[2]))
			continue;
		// The floor under them: every quarter second while standing, every frame while falling. Under the
		// feet, as a step measures it (npcStep): the middle alone dropped a walker on a slope by up to 15 units
		// every quarter second, and the next step lifted them back
		if (!r.falling)
		{
			r.floorCheck -= dt;
			if (r.floorCheck > 0.0f)
				continue;
			r.floorCheck = 0.25f + (i % 8) * 0.01f;
		}
		float best = -1e9f;
		for (LoadedCell* l : w.loaded)
		{
			float z;
			if (collisionFootFloor(l->cell.collision, r.pos[0], r.pos[1], kActorFootReach, r.pos[2] + 40.0f, r.pos[2] - 6000.0f,
					&z) && z > best)
				best = z;
		}
		// deep water holds people up (swimming); creatures that walk wade through it
		float swimZ = -1e9f;
		for (LoadedCell* l : w.loaded)
			if (l->cell.hasWater() && !creature)
				swimZ = fmaxf(swimZ, l->cell.waterZ - kNpcSwimDepth);
		bool swim = swimZ > -1e8f && swimZ > best;
		if (swim)
			best = swimZ;
		if (Actor* a = w.actorOf(i))
			a->swimming = swim && !r.dead && r.pos[2] <= swimZ + 40.0f;
		if (best < -1e8f)
		{
			r.falling = false;          // nothing at all below: the land isn't there, leave them be
			continue;
		}
		if (!r.falling)
		{
			if (best > r.pos[2] - 40.0f)
			{
				// standing; placed a little above the floor (Ganciele Douar), or a step down: onto it. The dead too (OpenMW's
				// physics drops them like anyone): the bodies the game places in Shishi hung a foot above the floor
				float dz = best - r.pos[2];
				// (a creature's model drawn where its collision box comes to rest: World::actorBoxLift)
				float lift = w.actorBoxLift(i);
				if (fabsf(lift - r.boxLift) > 0.5f)
				{
					r.boxLift = lift;
					r.moved = true;
					w.syncActor(i);
				}
				// (a body's box laid where it is drawn, however it died or came back from a save: Ref::fitBox)
				if (r.dead)
					r.fitBox();
				if (dz < -0.5f)
				{
					r.pos[2] = best;
					r.fitBox();
					r.moved = true;
					w.syncActor(i);
				}
				continue;
			}
			// The floor they stand on may be in a cell not loaded (yet, or any more) next to theirs: the Gnisis
			// strider platform's collision comes from the cell north of the caravaner's. OpenMW keeps an actor
			// still while the cell under it isn't loaded; so here when the drop is over 400 and one of the 8
			// neighbours within reach of the actor is missing
			if (r.pos[2] - best > 400.0f && actorFloorMaybeUnloaded(w, r))
				continue;
			r.falling = true;
			r.fallVz = 0.0f;
			r.fallTop = r.pos[2];
			if (r.pos[2] - best > 200.0f)
				logf("world: %s falls from %.0f (floor %.0f)", r.id.c_str(), r.pos[2], best);
		}
		r.fallVz = fmaxf(r.fallVz - kActorGravity * dt, -3000.0f);
		float z = r.pos[2] + r.fallVz * dt;
		bool landed = z <= best;
		if (landed)
			z = best;
		r.pos[2] = z;
		r.fitBox();
		r.moved = true;
		w.syncActor(i);
		if (!landed)
			continue;
		r.falling = false;
		// The player's fall damage, with their own Acrobatics
		float h = r.fallTop - z;
		if (r.dead || swim)
			continue;                   // water breaks a fall
		// A person's landing makes its sound, as the player's does (OpenMW's CharacterController: NPCs only); a drop within
		// OpenMW's step down (sStepSizeDown, 62) keeps an actor on the ground there, so makes none
		if (!creature && h > 62.0f)
			playSound(i, "DefaultLand");
		int acro = w.actorSkill(i, 20);
		float x = fallDamage(h, acro, 0.0f);
		if (x > 0.0f)
		{
			float ft = fatigueTermOf(r.fatigue, r.fatigueMax);
			// the hurt sound, as any fall damage makes it (OpenMW's CharacterController): Tarhiel's crunch
			playSound(i, "Health Damage");
			logf("world: %s lands after %.0f units, %.1f damage", r.id.c_str(), h, x * (1.0f - 0.25f * ft));
			r.health -= x * (1.0f - 0.25f * ft);
			if (r.health <= 0.0f)
				killNpc(i, false);
			else if (x > acro * ft)
				knockDown(i, false);
		}
	}
}
