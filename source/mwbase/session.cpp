#include <algorithm>
#include <array>
#include <functional>
#include <sys/stat.h>
#if !defined(PSP)
#include <tex3ds.h>
#include <citro2d.h>
#endif
#include "mwscript/scriptstore.hpp"
#include "mwbase/session.hpp"
#include "components/debug/profile.hpp"

#include <cmath>
#include <cstdlib>
#include <cstring>

#include "mwmechanics/magiceffects.hpp"
#include "mwsound/soundmanagerimp.hpp"
#include "platform/linear.hpp"
#if defined(PSP)
#include "components/debug/log.hpp"
#include "platform/time.hpp"
#define MARK(where) ((void)0)
#else
#include "components/debug/debuglog.hpp"
#endif
#include <malloc.h>
#include "mwbase/sessionhelpers.hpp"


// How much of the view Blind takes, 0 to 100 (god mode sees through it: OpenMW's Player::update). Shared: the 3DS HUD
// and the PSP HUD both draw the black fader.
int Session::blindView()
{
	return testGod ? 0 : std::max(0, std::min(100, static_cast<int>(w.effectTotal(EFF_BLIND))));
}

void Session::shutdown()
{
	// (each part marked and timed: the quit and a save's load run this)
	u64 t0 = platformMonotonicMilliseconds();
	MARK("shutdown: sounds");
	if (waterChannel >= 0)
		audioStop(waterChannel);
	waterChannel = -1;
	for (auto& r : w.refs)
		if (r.voiceChannel >= 0)
			audioStop(r.voiceChannel);
	MARK("shutdown: hands and body");
	vm.free(w);
	body.free(w);
	// PSP VFX material overrides are acquired lazily into the Session's shared texture-name cache.
#if defined(PSP)
	for (auto& texture : skyTextures)
		w.textures.release(texture.first);
	skyTextures.clear();
#endif
	u64 t1 = platformMonotonicMilliseconds();
	MARK("shutdown: cells");
	w.freeAll();
	u64 t2 = platformMonotonicMilliseconds();
	// what outlives a session in globals: freed now, before a loaded save's session reads its own (the
	// skeletons and sounds of two sessions at once ran out of memory loading a save). The distant land
	// stays: the next session reuses it (distantLoad), its ~20 MB read being the hard part of a reload.
	MARK("shutdown: skeletons and sounds");
	skeletonsFree();
	audioCacheClear();
	u64 t3 = platformMonotonicMilliseconds();
	MARK("shutdown: game data");
	w.keepGame();
	u64 t4 = platformMonotonicMilliseconds();
	MARK("shutdown: map");
	if (mapLoaded)
	{
#if defined(PSP)
		deferredTexDelete(&mapTex);
#else
		LinearGuard guard;
		deferredTexDelete(&mapTex);
#endif
		mapLoaded = false;
	}
	freeMapTiles();
	logf("shutdown: %llu ms (sounds, hands and body %llu, cells %llu, skeletons and sounds %llu, game data %llu, map %llu)",
		platformMonotonicMilliseconds() - t0, t1 - t0, t2 - t1, t3 - t2, t4 - t3,
		platformMonotonicMilliseconds() - t4);
}

// Per-frame time of each part of the update, summed until main logs them once a second; the hot paths' call counts
// beside them (components/debug/profile.hpp)
float g_profParts[PROF_COUNT];

// The menus that stop the world (OpenMW: a GUI mode stops the simulation). Talk, barter and the other
// services with an NPC don't (he keeps moving, as in Morrowind), nor do rest, travel, death or creation.
bool Session::worldPaused() const
{
	if (dlg.open)
		return false;
	switch (screen)
	{
	case SCR_INVENTORY: case SCR_MAGIC: case SCR_SPELLS: case SCR_STATS: case SCR_MAP: case SCR_JOURNAL:
	case SCR_SAVES: case SCR_OPTIONS: case SCR_AUDIO: case SCR_CONTROLS: case SCR_DISPLAY: case SCR_LOOK: case SCR_CONSOLE: case SCR_GAMEMENU: case SCR_BOOK: case SCR_CONTAINER:
		return true;
	default:
		return false;
	}
}

void Session::update(const PlayerInput& inRaw, float dt)
{
#if !defined(PSP)
	// Gyro aim's calibration, as it went (main's gyroInput)
	extern int g_gyroCalNotice;
	if (g_gyroCalNotice)
	{
		notify(g_gyroCalNotice > 0 ? "Gyro calibrated." : "The 3DS moved, so the gyro wasn't calibrated: lay it down and choose the speed again.");
		g_gyroCalNotice = 0;
	}
#endif
	u64 t = profTick();
	MARK("world update");
	w.pcWeaponDrawn = weaponDrawn;
	w.update(dt);
	profAdd(PROF_WORLD, t);
	updateWindows();
	// Every few seconds: cells the player left far behind give their objects' memory back
	if ((evictTimer -= dt) <= 0.0f)
	{
		evictTimer = 5.0f;
		evictFarCells();
#if defined(PSP)
		w.trimStreamedDefinitions();
#endif
		// An Old 3DS lets go of the animation skeletons no loaded actor uses (they are read again when met)
		if (g_profile.cleanAtDoors && !w.streamJob)
			trimSkeletons();
		// ... and the string pool takes its next block now, while the heap is tidy, not mid-parse
		if (g_profile.cleanAtDoors)
			Atom::prefill();
		updateCorprus();
	}

	// A worn item's effect wholly resisted as it went on says so, one notice an effect (OpenMW's applyMagicEffect)
	for (; w.wornResisted > 0; w.wornResisted--)
		notify(w.game.gmst("smagicpcresisted", "You resisted the effects of the spell."));

	openPendingMenu();
	profAddOther(PROF_O_SCREENS, t);

	bool menu = menuOpen() || wantName;
	PlayerInput in = inRaw;
	playerControls(in, menu);
	povUpdate(in, menu, dt);
	// Classic: B opens the menus (the inventory first, as Morrowind's B), SELECT the rest menu
	if (in.openMenus && !menu && !playerDead && (w.menusEnabled & MENU_INVENTORY))
	{
		// (the B that opens the menus isn't also the inventory's B, which closes it)
#if !defined(PSP)
		uiConsume(KEY_B);
#endif
		openScreen(SCR_INVENTORY);
	}
	else if (in.rest && !menu && !playerDead && restEnabled())
		openRest(false);
	profAddOther(PROF_O_CONTROLS, t);
	playerMove(in, dt, t);

	// The converted land ends at the walkable bounds
	if (w.clampPlayerToBounds())
	{
		if (w.time > boundsNoteUntil)
		{
			notify("The land beyond here is not converted yet.");
			boundsNoteUntil = w.time + 8.0f;
		}
	}
	// Outdoors: follow the player into other grid cells, loading one missing neighbour per frame
	profAddOther(PROF_O_CONTROLS, t);
	w.streamExterior(false);
	w.retryMissingTextures(dt);
	// (the responses a talk read back from the card go again once it is over)
	if (!dlg.open)
		topicsRelease();
	scriptsTick();
	profAdd(PROF_STREAM, t);

	aimAndActivate(in, menu);

	profAddOther(PROF_O_AIM, t);
	MARK("combat");
	combatUpdate(in, dt, menu);
	profAdd(PROF_AI, t);
	viewModelUpdate(in, dt);
	profAddOther(PROF_O_VIEWMODEL, t);
	MARK("gravity");
	actorGravity(dt);
	profAddOther(PROF_O_GRAVITY, t);
	MARK("effects");
	updateEffects(dt);
	rechargeItems(dt);
	castUpdate(dt);
	// (a cast, like a blow, plays out before the next: OpenMW has one spellcast animation at a time)
	// (magic raised: the attack button casts, once a press, as Morrowind's Ready Magic then Use)
	bool castNow = in.cast || (spellReadied && in.attack && !castHeld);
	castHeld = in.attack;
	if (castNow && !menu && w.controlsEnabled && !playerDead && w.magicEnabled && vm.action != VM_CAST && vm.action != VM_FOLLOW
		&& !castBusy())
	{
		// (a werewolf casts nothing, nor uses quick keys: OpenMW's HUD refuses magic and items in wolf form)
		if (!werewolfRefused())
			castSpell();
	}
	if (in.quick >= 0 && !menu && w.controlsEnabled && !playerDead && !werewolfRefused())
		useQuickKey(in.quick);
	// Classic: X or Y held with L / R steps through the weapons or the spells (OpenMW's Next / Previous Weapon and Spell)
	if (in.cycleWeapon && !menu && w.controlsEnabled && !playerDead)
		cycleWeapon(in.cycleWeapon);
	if (in.cycleSpell && !menu && w.controlsEnabled && !playerDead)
		cycleSpell(in.cycleSpell);
	profAddOther(PROF_O_EFFECTS, t);
	MARK("scripts");
	w.unsetUnwornEquip();
	scriptsRun(w, *this, dt);
	if (w.pcTraveling > 0 && travelCell < 0)
		w.pcTraveling--;
	if (w.pcInJail > 0)
		w.pcInJail--;
	profAdd(PROF_SCRIPTS, t);
	if (!menuOpen())
	{
		MARK("monitors");
		monitorActors(dt);
		MARK("greetings");
		greetings(dt);
	}
	profAdd(PROF_GREET, t);

	updateMouths(dt);

	updateFootsteps(in, menu, dt);
	updateAnimationSounds();
	updateObjectSoundKeys();
	if (w.werewolfJustChanged)
	{
		w.werewolfJustChanged = false;
		werewolfWitnesses();
	}

	// (the loops' mixes every third frame: a lookup by name and trig per loop, and the ear can't tell)
	u64 soundPart = profTick();
	if (w.frame % 3 == 0 || !cadenceOn(CAD_LOOPS))
	{
		updateAmbience();
		updateLoopSounds();
	}
	updateWeatherEffects(dt);
	updateMusic(dt);
	profAdd(PROF_SOUND, t);
	profAddPart(PROF_SOUND_LOOPS, soundPart);
	updateSky();
	updateDress(dt);
	profAdd(PROF_TAIL, t);
	soundPart = profTick();
	updateRegionSounds(dt);
	profAdd(PROF_SOUND, t);
	profAddPart(PROF_SOUND_REGION, soundPart);
	burnHeldLight(dt);
	updateLights();
	ageVfx(dt);
	if (!playerDead && w.stats.health <= 0.0f)
		playerDies();
	updateFadeAndNotes(dt);
	profAdd(PROF_TAIL, t);
	soundPart = profTick();
	audioUpdate();
	profAdd(PROF_SOUND, t);
	profAddPart(PROF_SOUND_PUMP, soundPart);
}
