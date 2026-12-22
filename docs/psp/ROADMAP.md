# PSP port roadmap

Verified evidence gates (L0 source, L1 host tests, L2 PSP build, L3 PPSSPP, L4 physical PSP, L5 hardware soak).
A compiling file or PPSSPP frame is not physical PSP validation. The inherited 3DS target stays available as a
regression reference.

## M0 — Baseline and dependency audit
**DONE except reproducible 3DS baseline build.** Upstream MW3DS baseline `73354ee2882c9d628471d826a953aec022e958d1`
tagged `mw3ds-baseline-73354ee`; pinned upstream main `6058182206fd6a7fe5425c5aad57a7ac3e879f1b` fetched for ancestry
only. Dependency/ownership maps in [ARCHITECTURE.md](ARCHITECTURE.md), [PORTING_MATRIX.md](PORTING_MATRIX.md),
[ASSET_FORMAT.md](ASSET_FORMAT.md). Inherited 3DS build not run here (`DEVKITARM` absent).

## M1 — Native PSP bootstrap and services
**L2 PASS; L3 PASS; L4/L5 deferred.** Independent PSPDEV/PSPSDK target builds strict EBOOTs; native GU rendering,
input (nub/buttons), timing, bounded logging (256 KiB default, atomic truncation marker, breadcrumbs), exit callback,
heap/memory probes, path safety, save replacement and clean title/menu flow work in PPSSPP. Physical PSP-2000/3000
boot/clock/memory/storage/suspend-resume remains untested.

## M2 — PSP asset profile and rendering slice
**L1/L2/L3 PASS for converted default level; L4 deferred.** Converter emits versioned `MWPSP` manifest, MWC1
cells, PTX1 v3 palettized 128-texel textures, SND1 audio, packed `tex.pak`, full static UI/art/weather assets where
converted. Native GE renderer uses compact multi-cell static caches, direct actor meshes, guard-band clipping,
eye-relative transforms, cached doors/sea/distant terrain, depth-state correctness, adaptive view and fog; all
167 default-package cells audit clean. Remaining renderer features are tracked in [BACKLOG.md](BACKLOG.md).

## M3 — Shared runtime and world exploration
**L3 PASS in default level; L4 deferred.** Shared scripts/AI/weather/collision/movement/Session update run through
native PSP runtime. Opening ship → Census Office → Seyda Neen transitions, doors, saves/loads, cell borders, minimap
and dialogue/services work in PPSSPP with fixed-residency textures and bounded memory. Async neighbour streaming,
transition latency, compressed-neighbour inflate retry, object-budget policy, and terrain-seam conversion are
implemented and PPSSPP-verified (P2-A/B/C/D); ADR 0001 streaming (P0-A) is implemented for full-package objects/actors/items/enchantments/leveled plus distant-grid-on-card, with bounded eviction/pinning remaining. The 4 MiB reserve is met in 64 MB mode (`MEMSIZE=1`; P2-G), with the 24 MB fallback below it and warning at boot.

## M4 — Playable opening
**L3 PASS for controller/scripted opening; L4 deferred.** Character creation (name/race/stats/class/birthsign/review),
ship, census office, Seyda Neen, dialogue and openings (`duties` topic/package/87 gold), theft/platter lifecycle,
inventory/equip/consume/drop/repair/alchemy/self-enchant/recharge/quick keys, magic/spells/powers, book/scroll,
journal/topics, local/world map, rest/wait/level-up, services (barter/travel/spell buying/spellmaking/training/repair/
companion share), save/load and title/game menus are wired and exercised in PPSSPP. Remaining presentation gaps:
[research/M4_UI_GAP.md](research/M4_UI_GAP.md) and P1 backlog.

## M5 — Vanilla gameplay and full quests
**PARTIAL.** Shared mechanics/scripts link and opening/main-quest start works. Full-island conversion completes
locally (`out/full`: all 2,538 ESM cells + generated terrain tiles, 1.5 GiB, audit clean) and ADR 0001 streaming now
loads full-package interiors/exteriors and multi-cell neighbours with `0 missing, 0 deferred` at 60 fps in PPSSPP
(Seyda Neen, Balmora, Sadrith Mora, Vivec, Ald-ruhn, Vivec Arena Hidden Area, ship/ship-door, full-package save/load
and Morag Tong join covered). The provisional 4 MiB reserve is met in 64 MB mode (P2-G: 36,416 KB after two cells, 19,824 KB with all 9 neighbours in PPSSPP L3); bounded streamed object/actor definition caches with live-ref pinning landed (P0-A slice 3), and physical L4/L5 validation is deferred.
Dynamic sky/clouds, weather precipitation, carried/actor/door/viewmodel lights, enchantment caustics and werewolf
view/claw are implemented and PPSSPP-verified (P0-C closed with PSP fixed-function per-vertex falloff compromise).
Still required: representative full main-quest/faction/escort playthrough validation with a scenario adapter over
inherited `tools/test/cases/` semantics.

## M6 — Performance and release candidate
**PARTIAL / hardware blocked.** Default package runs 56–60 fps standing/walking in PPSSPP, release EBOOTs reproducible,
public repo contains no game data. Before release: finish remaining P0/P1/P2 items, extend PPSSPP regression suite,
CI asset-free checks, and on real PSP-2000/3000 measure frame pacing, CPU/GE/VRAM/memory, Memory Stick saves,
suspend/resume, 30-minute soak and document supported/unsupported scope. Physical hardware L4/L5 is deferred until a
device is available; never treat PPSSPP numbers as hardware results.

## Immediate sequence
1. Finish bounded per-cell record cache eviction/pinning (P0-A), keeping full-package two-cell/streaming guarantees;
   the 4 MiB reserve is resolved in 64 MB mode (`MEMSIZE=1`) and documented with the 24 MB fallback caveat. Physical
   L4/L5 remains the authority for an enforceable memory budget.
2. Extend PPSSPP behavioral/quest validation toward the inherited case semantics (escort/pathfinding, full quest/
   faction chains, remaining service flows) and add reproducible emulator smoke coverage in CI (P3).
3. Return to hardware L4/L5 timing, memory/VRAM and soak when a physical PSP is available; keep PPSSPP numbers
   distinct from hardware results.
