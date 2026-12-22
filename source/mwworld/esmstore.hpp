#pragma once

#include <algorithm>
#include "components/misc/atom.hpp"
#include "components/misc/cardtext.hpp"
#include "mwgui/uitheme.hpp"

#include "components/misc/types.hpp"

#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#if defined(PSP)
#include <memory>
#include <mutex>
#include "platform/record_store.hpp"
#endif
#include "components/esm3/loadscpt.hpp"
#include "components/esm3/effectlist.hpp"
#include "components/esm3/objectrecord.hpp"
#include "components/esm3/loadinfo.hpp"
#include "components/esm3/loaddial.hpp"
#include "components/esm3/loadclas.hpp"
#include "components/esm3/loadrace.hpp"
#include "components/esm3/loadbsgn.hpp"
#include "components/esm3/loadspel.hpp"
#include "components/esm3/loadmgef.hpp"
#include "components/esm3/loadskil.hpp"
#include "components/esm3/loadsoun.hpp"
#include "components/esm3/loadnpc.hpp"
#include "components/esm3/loadglob.hpp"
#include "components/esm3/loadfact.hpp"
#include "components/esm3/loadcell.hpp"
#include "components/esm3/loadregn.hpp"
#include "components/fallback/fallback.hpp"

extern u32 g_gameGeneration;           // bumped whenever game data is loaded or handed on: caches of pointers into it
struct InventoryItem;

// First-person view model parts (tools/convert/firstperson.py): data/fp/<piece>.fpm files
struct FpItem
{
	// body part slot -> male, female piece (Atoms: the pieces repeat). A small vector saves the per-item hash-table
	// node overhead across the ~3,000 first-person items; lookups are short linear scans.
	std::vector<std::pair<int, std::pair<Atom, Atom>>> slots;
	const std::pair<Atom, Atom>* slot(int index) const
	{
		for (const auto& entry : slots)
			if (entry.first == index)
				return &entry.second;
		return nullptr;
	}
	bool hasSlot(int index) const { return slot(index) != nullptr; }
	Atom model;                          // the item's own mesh (arrows in flight)
	Atom ammo;                           // arrows and bolts: the piece that sits in the bow or crossbow
	std::vector<float> arrow;            // bows and crossbows: their ArrowBone (3x4 rows, kVfxFps a second of the weapon's time)
};
// Pictures (tools/convert/artassets.py): loading screens, the level-up art by class, book pictures by path
struct ArtRef { std::string file; int w = 0, h = 0; };
struct ArtDef
{
	std::vector<ArtRef> splash;
	std::unordered_map<std::string, ArtRef> levelup, bookart, hud;
	std::unordered_map<std::string, ArtRef> birthsign;   // the birthsign menu's constellations, by sign id
	std::unordered_map<std::string, ArtRef> book;   // the reading screen: "book", "scroll", "<button>_<idle|over|pressed>"
};
struct ThirdPersonDef
{
	// (the pieces as Atoms: the same few hundred names over thousands of slots)
	std::unordered_map<std::string, std::unordered_map<int, Atom>> races[2];
	std::unordered_map<std::string, std::vector<std::pair<Atom, Atom>>> heads[2], hairs[2];
	std::unordered_map<std::string, std::unordered_map<int, std::pair<Atom, Atom>>> items;
};
struct FirstPersonDef
{
	ThirdPersonDef third;
	// Bloodmoon's werewolf seen from its eyes (tools/convert/firstperson.py werewolf): its skeleton in fp/skeletons.skl
	// and its skin's piece (-1 / "" without the add-on)
	int werewolfSkeleton = -1;
	// ... the world seen wider through its eyes (Morrowind.ini [General] Werewolf FOV, a vertical angle: OpenMW's
	// General_Werewolf_FOV; level.py "werewolf")
	float werewolfFov = 100.0f;
	std::string werewolfPiece;
	std::unordered_map<std::string, std::string> vfx;   // spell visual static id -> piece
	std::unordered_map<int, std::string> ptex;          // magic effect -> its particle texture (a piece's fx shapes take it)
	std::unordered_map<std::string, float> vfxLength;  // spell visual piece -> seconds it plays (its longest controller)
	std::unordered_map<std::string, std::string> cpfx;  // creature id -> its sprays' sprite piece (particles.py)
	// World objects drawn as a visual where they are placed (particles.py world_entry): a steaming pool over
	// and over, an activator held at rest until a script plays one of its groups (start, stop on its timeline).
	// away / back: a door whose collision is animated (the Clockwork City's): a group that takes its moving collision
	// away (its opening) or puts it back (its closing), so many seconds after the group starts (particles.py collision_moves)
	struct WorldFxDef
	{
		std::string piece; bool loop = false; std::unordered_map<std::string, std::pair<float, float>> groups;
		std::unordered_map<std::string, float> away, back;
		std::string rest;          // its sprays that stream while it stands at rest (particles.py rest_sprays), looped
		// its groups' "Sound:" keys, group -> (time, sound id), played as the group passes them
		std::unordered_map<std::string, std::vector<std::pair<float, std::string>>> sounds;
	};
	std::unordered_map<std::string, WorldFxDef> worldFx;
	std::unordered_map<std::string, std::unordered_map<int, Atom>> races[2];   // [female] race -> slot -> piece
	std::unordered_map<std::string, FpItem> items;                                   // lowercase item id
};
struct QuizQuestion { std::string question, answers[3], sound; };
struct MapLabel { std::string text; float x, y; };
// A piece of the 2x-detail map: its own area is (x, y, w, h) in the detail picture's pixels, found at
// (ox, oy) in its texture (a pixel of margin on the sides that touch another tile)
struct MapTile { std::string file; int x = 0, y = 0, w = 0, h = 0, ox = 0, oy = 0, texWidth = 0, texHeight = 0; };
struct MapDef
{
	std::string file;                    // "" = no map
	float originX = 0, originY = 0, unitsPerPixel = 128;
	int width = 0, height = 0, texWidth = 0, texHeight = 0;
	std::vector<MapLabel> labels;
	float detailUnitsPerPixel = 0;       // the tiles' scale (0 = no detail map)
	int detailWidth = 0, detailHeight = 0;
	std::vector<MapTile> tiles;
};

// A creature / NPC scripts place at run time (PlaceAtPC / PlaceAtMe): its actor entry, mesh library,
// skeleton
struct SpawnDef { int actor; std::string lib, type; int skeleton; float size[2] = { 1.0f, 1.0f }; };   // size: across, up

struct GameData;

// Actor definitions by original actor-record index. Legacy packages keep every ActorDef loaded; a record-store
// package (ADR 0001) keeps only compact ids until a cell/ref or spawn needs one, then materializes through
// GameData::ensureActor while preserving original indices.
class ActorCollection
{
public:
	void bind(GameData* owner) { owner_ = owner; }
	void clearLoaded()
	{
		std::unordered_map<int, ActorDef>().swap(loaded_);
		state_.assign(ids_.size(), 0);
#if defined(PSP)
		tick_ = 1;
#endif
	}
	void useStreaming() { streaming_ = true; }
	bool streaming() const { return streaming_; }
	void reserve(size_t) {}
	void pushPlaceholder(const Atom& id)
	{
		ids_.push_back(id);
		state_.push_back(0);
	}
	void pushBack(ActorDef&& a)
	{
		ids_.push_back(a.id);
		state_.push_back(1);
		loaded_.emplace(static_cast<int>(ids_.size() - 1), std::move(a));
	}
	size_t size() const { return ids_.size(); }
	Atom idAt(size_t index) const { return index < ids_.size() ? ids_[index] : Atom(); }
	unsigned char state(size_t index) const { return index < state_.size() ? state_[index] : 2; }
	bool has(size_t index) const { return loaded_.count(static_cast<int>(index)) != 0; }
	void markFailed(size_t index) { if (index < state_.size()) state_[index] = 2; }
	void loadAt(size_t index, ActorDef&& a)
	{
#if defined(PSP)
		a.cacheTick = tick_++;
#endif
		loaded_.emplace(static_cast<int>(index), std::move(a));
		if (index >= state_.size())
			state_.resize(index + 1, 0);
		state_[index] = 1;
	}
	size_t loadedCount() const { return loaded_.size(); }
#if defined(PSP)
	// (ADR 0001: evict streamed ActorDefs not pinned by a live Ref, oldest cacheTick first, until <= budget)
	size_t evictUnpinned(const std::vector<unsigned char>& pinned, size_t budget);
#endif
	ActorDef& operator[](size_t index);
	const ActorDef& operator[](size_t index) const;
	struct iterator
	{
		ActorCollection* collection;
		size_t index;
		ActorDef& operator*() const { return (*collection)[index]; }
		iterator& operator++() { ++index; return *this; }
		bool operator!=(const iterator& o) const { return index != o.index; }
	};
	iterator begin() { return { this, 0 }; }
	iterator end() { return { this, size() }; }
	struct const_iterator
	{
		const ActorCollection* collection;
		size_t index;
		const ActorDef& operator*() const { return (*collection)[index]; }
		const_iterator& operator++() { ++index; return *this; }
		bool operator!=(const const_iterator& o) const { return index != o.index; }
	};
	const_iterator begin() const { return { this, 0 }; }
	const_iterator end() const { return { this, size() }; }

private:
	mutable std::vector<Atom> ids_;
	mutable std::vector<unsigned char> state_;
	mutable std::unordered_map<int, ActorDef> loaded_;
	bool streaming_ = false;
	GameData* owner_ = nullptr;
#if defined(PSP)
	mutable u32 tick_ = 1;
#endif
};

struct GameData
{
	// Morrowind's automatic spell choice (OpenMW's autocalcspell.cpp): for NPCs flagged autocalc, the
	// Autocalc spells their Intelligence can cast three times, their attributes / skills allow and they
	// cast at fAutoSpellChance, at most iAutoSpell<School>Max a school (the dearest kept); for a new
	// player the PC Start spells at fAutoPCSpellChance. race: its own spells (powers, abilities) are never picked
	std::vector<std::string> autoCalcSpells(const int* attributes, const int* skills, bool player,
		const RaceDef* race = nullptr) const;
	const RaceDef* raceOf(const char* idOrName) const;      // a race by its id or name, nullptr if none
	std::unordered_map<std::string, SpawnDef> spawns;       // lowercase id
	std::vector<std::vector<float>> divineMarkers, templeMarkers;   // x, y, z, yaw: Intervention destinations
	// Jail: prison markers in towns; a released player is sent to the marker's destination
	struct PrisonMarker { float pos[3]; std::string cell; float dest[4]; };
	std::vector<PrisonMarker> prisonMarkers;
	// Weather colours (sky, fog, ambient, sun) at sunrise, day, sunset, night: day and night outdoors
	float weather[4][4][3] = {};
	bool hasWeather = false;
	std::vector<std::string> startScripts;        // the data's start scripts (SSCR, Tribunal's): run once a game has them
	std::vector<std::string> addons;              // what the data was converted with besides Morrowind.esm ("tribunal", "bloodmoon")
	bool tribunal() const { return std::find(addons.begin(), addons.end(), "tribunal") != addons.end(); }
	bool bloodmoon() const { return std::find(addons.begin(), addons.end(), "bloodmoon") != addons.end(); }
	std::vector<WeatherType> weatherTypes;       // in the regions' chance order
	float weatherHours = 20.0f;                   // game hours between weather rolls
	WeatherClock weatherClock;
	std::unordered_map<std::string, RegionDef> regions;   // lowercase id
	// Leveled creature lists: entries (level, creature or list), any entry up to the level (all) or only
	// the highest such, the chance (percent) of nothing
	struct LeveledList { bool all = false, each = false; int none = 0; std::vector<std::pair<int, std::string>> entries; };
	mutable std::unordered_map<std::string, LeveledList> leveled;
	// A creature id for that player level ("" = none); seed: a pick that comes out the same each time
	const LeveledList* leveledList(const std::string& id) const;
	std::string pickLeveled(const std::string& list, int level, unsigned* seed = nullptr) const;
	// The entries (positions in the list) a roll can land on once chance-none has passed (OpenMW's candidates)
	static void levCandidates(const LeveledList& l, int level, std::vector<int>& out);
	std::string cellName;                                  // where the level starts
	bool chargen = true;                                   // starts with character creation
	std::vector<CellDef> cells;                            // the level's cells, the starting one first
	int schoolIcons[6] = { -1, -1, -1, -1, -1, -1 };   // the magic schools' skill icons (item icon pages), alteration .. restoration
	std::unordered_map<std::string, std::string> levelUpText;   // Morrowind.ini [Level Up]: "level2".., "default"
	mutable ActorCollection actors;
	mutable std::unordered_map<Atom, Object, AtomKeyHash, AtomKeyEq> objects;   // lowercase id (interned: object() looks one up by text)
#if defined(PSP)
	// P0-A record streaming (ADR 0001), enabled only by a manifest record_store block.
	mutable bool objectStreaming = false, actorStreaming = false, fpItemsStreaming = false;
	mutable bool enchantmentsStreaming = false, leveledStreaming = false;
	mutable RecordStore objectStore, actorStore, fpItemsStore, enchantmentsStore, leveledStore;
	mutable std::unordered_map<std::string, FpItem> fpItemsCache;
	mutable std::unique_ptr<std::mutex> recordStreamLock;
	std::mutex& recordLock() const
	{
		if (!recordStreamLock)
			recordStreamLock.reset(new std::mutex());
		return *recordStreamLock;
	}
	mutable std::unordered_map<Atom, uint32_t, AtomKeyHash, AtomKeyEq> objectTextOffsets;
	bool ensureActor(int index) const;
	const ActorDef* actor(const std::string& id) const;
	const FpItem* firstPersonItem(const std::string& id) const;
	void dropStreamedCaches();
	// ADR 0001 bounded caches: evict streamed object/actor definitions not pinned by live refs/items, oldest first.
	struct StreamTrim { size_t objects = 0, actors = 0; };
	StreamTrim trimStreamedCaches(const std::unordered_set<Atom, AtomKeyHash, AtomKeyEq>& pinnedObjects,
		const std::vector<unsigned char>& pinnedActors, size_t objectBudget, size_t actorBudget);
	size_t streamedObjectCount() const { return objects.size(); }
	size_t streamedActorCount() const { return actors.loadedCount(); }
#endif
	std::unordered_map<std::string, Script> scripts;       // lowercase name
	std::vector<Topic> topics;
	std::unordered_set<std::string> speakers;   // lowercase ids some response names as its speaker
	std::unordered_map<std::string, Journal> journals;     // lowercase quest id
	std::unordered_map<std::string, GlobalDef> globals;
	std::unordered_map<std::string, std::string> gmstText;
	std::unordered_map<std::string, float> gmstNum;
	std::vector<ClassDef> classes;
	std::vector<RaceDef> races;
	std::vector<BirthDef> birthsigns;
	std::unordered_map<std::string, SpellDef> spells;
	std::unordered_map<int, MagicEffectDef> magicEffects;
	std::vector<SkillDef> skills;
	std::unordered_map<std::string, SoundDef> sounds;      // lowercase sound id
	// Voice lines by their lowercase "vo\...mp3" path. Their files are named from it (voiceName: the converter's
	// snd_name), so only the path is kept; the odd one whose file isn't is kept with its file
	std::string voicePaths;                 // sorted voice paths in one buffer
	std::vector<u32> voiceOffsets;
	size_t voiceCount() const { return voiceOffsets.size(); }
	bool hasVoice(const std::string& path) const;
	std::string voiceAt(size_t index) const;
	std::unordered_map<std::string, std::string> voiceFiles;
	std::vector<std::string> music, battleMusic;
	std::unordered_map<std::string, FactionDef> factions;
	std::vector<QuizQuestion> quiz;                        // class generation questions
	std::vector<std::pair<int, std::string>> startItems;   // new game: the player's clothes (count, id)
	std::vector<std::pair<int, std::string>> skipChargenItems;  // starting past chargen: weapon, gold
	std::unordered_map<std::string, std::vector<float>> townSpawns;   // lowercase town -> feet x y z, yaw
	std::string waterSound;                                // looping shore ambience (sound id)
	float waterFps = 12.0f;                                // the water surface's frames a second (Morrowind.ini [Water] SurfaceFPS)
#if defined(PSP)
	unsigned int waterSourceFrames = 32;                  // source loop length before PSP conversion subsamples it
#endif
	MapDef map;
	UiThemeDef ui;
	std::unordered_map<std::string, std::vector<int>> refCells;   // object id scripts name -> cells holding it
	mutable FirstPersonDef firstPerson;
	mutable bool thirdPersonLoaded = false;
	void ensureThirdPerson() const;
	SkyBodiesDef skyBodies;
	ArtDef art;
	// A translation's own files beside its Morrowind.esm (OpenMW's Translation::Storage), keys as the files spell them:
	// .cel shown cell names, .top topic forms an "@...#" link may use, .mrk the words that link a topic in text
	std::unordered_map<std::string, std::string> cellNames, phraseForms, topicKeywords;

	const Object* object(const std::string& id) const;
	const Object* object(const InventoryItem& it) const;     // found once, kept on the item
	bool voiceFile(const std::string& path, std::string* file = nullptr) const;   // a voice line's sound file, if any
	const Object* carriedLight(const Object* actor) const;   // the first light it carries that can be held out, or none
	mutable std::unordered_map<const Object*, const Object*> carriedLights;   // (carriedLight's answers, in generation:)
	mutable u32 carriedLightsGeneration = 0;
	// the id an item's models (first-person, worn, lying about) are kept under: an item the player made has the one it
	// was made from (an enchanted copy: its base; a brewed potion: a potion of the look it was given), else its own
	std::string modelId(const std::string& itemId) const;
	void madePotionLook(Object& potion) const;   // a potion the player made gets its model (iconBase), and an icon if it has none
	u32 enchantGlow(const std::string& itemId) const;   // an enchanted item's glow (0xRRGGBB: its first effect's colour), 0 none
	const Script* script(const std::string& name) const;
	std::string gmst(const char* name, const char* fallback = "") const;
	std::string gmstLabel(const char* name, const char* fallback) const;   // gmst without its edge spaces ("Map ")
	float gmstf(const char* name, float fallback = 0.0f) const;
	const Topic* topic(const std::string& name) const;
	std::string factionName(const std::string& id) const;
	std::string rankName(const std::string& faction, int rank) const;
	std::string cellLabel(const std::string& cell) const;        // a cell's name as shown (.cel), else its ID
	std::string topicStandardForm(const std::string& phrase) const;   // .top: the topic a phrase form links to
	std::string topicKeyword(const std::string& topic) const;   // .mrk: what names the topic in text
};

inline ActorDef& ActorCollection::operator[](size_t index)
{
	auto it = loaded_.find(static_cast<int>(index));
	if (it != loaded_.end())
		return it->second;
	if (streaming_ && owner_ && owner_->ensureActor(static_cast<int>(index)))
	{
		it = loaded_.find(static_cast<int>(index));
		if (it != loaded_.end())
			return it->second;
	}
	static ActorDef missing;
	return missing;
}

inline const ActorDef& ActorCollection::operator[](size_t index) const
{
	return const_cast<ActorCollection*>(this)->operator[](index);
}

std::string lower(const std::string& s);
bool gameLoad(GameData& game, const char* path);
bool gameLoadUiTheme(const char* path, UiThemeDef& t);   // only game.json's "ui" (the startup, before the game loads)
