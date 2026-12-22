# ADR 0001: Runtime object/actor record streaming for the full-island package

- Status: **Approved** (maintainer said "proceed with the best option", 2026-12-22); implementation in progress:
  slice 1 manifest contract, slice 2 runtime object/actor streaming and slice 3 bounded object/actor definition
  caches with live-ref pinning landed; remaining P0-A work is broader full-content/quest verification (P3-B), while
  neighbour streaming uses the bounded single-job worker
- Date: 2026-12-22
- Scope: P0-A (full-world content and bounded streaming), P2-G (reserve headroom), later P3-B coverage
- Evidence: [research/P0A_STREAMING_PROPOSAL.md](../research/P0A_STREAMING_PROPOSAL.md)

## Context

The default `out/world` package fits the PSP user heap only tightly. The full converted base-game package
(`out/full`) has 2,538 ESM cells (+752 generated terrain tiles), 9,972 objects, 2,885 actors, 1,721 dialogue topics,
20,883 speaker-filtered responses and 620 journals; `gameLoad` keeps about 11.2 MB of resident tables, and
`ext_m2_m9` cannot load neighbours and leaves only 32–64 KB of linear memory. Conversion and audit are clean
(3,290 cell files, 3,524 textures, `NO ISSUES FOUND`), so the blocker is runtime memory, not missing content.

Measured probes (PPSSPP profile builds, local `out/full`, 2026-12-22):

- Loading objects lazily from a record store cut boot tables 11,161 → 8,812 KB and raised `ext_m2_m9` textures from
  191 KB / 216 deferred to 2,223 KB / 42 deferred, but the neighbour still failed at 64 KB linear free and the test
  window's first frame did not complete. The integration was reverted; results are recorded in the proposal/STATUS.
- A dialogue/journal-skip probe saved ~1.2 MB and let `ext_m2_m9` load, but left 384 KB textures / 200 deferred and
  160 KB largest free block; trimming dialogue alone is not a solution.
- Prototype format/reader/cache work is already tested and in CI:
  - `tools/convert/recordstore.py` + `psp_recordstore_test.py`: deterministic `MWRS` v1 store, zlib JSON payloads,
    CRC32, sorted lowercase ids, bounds checks.
  - `MW3DS_RECORD_STORE=1` optional converter path: `out/world` 3,545 objects → 1,221 KB, 274 actors → 130 KB;
    `out/full` 9,972 objects → 2,363 KB, 2,885 actors → 1,417 KB; package audit stays clean.
  - C++ `RecordStore` (`source/platform/record_store.{hpp,cpp}`), compact 24-byte-entry index (~0.8 MB full-island
    estimate, no per-id strings), `RecordCache` (`record_cache.{hpp,cpp}`, byte-bounded LRU with pinning), Python↔C++
    cross-check, and PSP cross-compile checks. None is wired into runtime or `manifest.json`.

## Requirements

1. Load full-island package without OOM in measured PSP user heap; physical L4/L5 deferred.
2. All 2,538 cells / 11,927 objects / NPCs / dialogue / quests reachable; no gameplay-critical drops.
3. Preserve object identity, ref positions, ownership/theft, journal/quest state and save/load semantics.
4. Bounded queues/caches and explicit high-water reporting; no unbounded worker growth.
5. Visible cells keep full textures; no systematic texture deferral as the fix.
6. Asset-free public CI; game data stays local-only.

## Options

### Option A — Recommended: on-demand object/actor records + compact index
Converter emits versioned `records_objects.mwrs` / `records_actors.mwrs` (or one `records.mwrs` with two tables)
alongside existing JSON, behind an explicit PSP profile/manifest entry. Runtime loads only compact indexes and
streams record payloads on demand through a bounded cache with pinning. Selected because it preserves seamless cell
transitions, requires no region boundaries, keeps existing JSON/3DS/host paths intact, and reuses the tested
prototype modules.

### Option B — Regional package segmentation
Swap packages on travel. Rejected for now: changes traversal/hysteresis and persistent-state semantics, still needs
bounded caching, and makes exterior borders harder.

### Option C — Table compaction only
Savings (~1–2 MB) do not reach the required headroom; not sufficient for P0-A.

## Recommended contract (for approval)

- **Manifest:** add `"record_store": {"version": 1, "objects": "records_objects.mwrs", "actors":
  "records_actors.mwrs", "profile": "psp"}` (or equivalent documented manifest field); absent field keeps current
  JSON loading unchanged. Reject mismatched version/profile clearly.
- **Format:** existing `MWRS` v1 (`"MWRS"`, u32 version=1, count, index_offset=20, payload_offset; sorted lowercase
  ids; raw length + CRC32 + zlib payload). No game data committed; package generated locally.
- **Runtime ownership:** `GameData` owns the store indexes and bounded typed caches of streamed `Object` and
  `ActorDef` definitions (`GameData::trimStreamedCaches`, `ActorCollection::evictUnpinned`); loaded cells/assets pin
  the definitions their refs/inventory need and `World::trimStreamedDefinitions` runs on the 5 s eviction tick with
  budgets 256 objects / 64 actors. Eviction never removes pinned records, player inventory/spells, active
  dialogue/scripts, boot-marked `fx` visuals or `mw3ds_*` made items; it bumps `g_gameGeneration` to invalidate
  `InventoryItem::obj` caches, clears `carriedLights`, and reloads on demand. The standalone `RecordCache` LRU
  prototype (`record_cache.{hpp,cpp}`) remains a host-tested reference; the runtime typed-pointer cache was chosen
  because callers keep `const Object*`/`const ActorDef&` and retaining JSON alongside parsed records would double
  memory. Lookup failures are explicit (missing/corrupt) and logged once, never silent null-as-success.
- **Slices:** (1) manifest/format approval + converter emission; (2) boot indexes + cache/pin host tests + heap
  measurement; (3) cell pinning and ref materialization; (4) verify `out/full` interior start, `ext_m2_m9` →
  `ext_m2_m10`, A→B→A, save/load; (5) full main-quest/faction coverage.
- **Rollback:** feature-gated by manifest/profile; removing the manifest field restores current JSON loading without
  save-format or package changes. No save compatibility changes intended (records are keyed by id).

## Consequences

- Positive: full-island content becomes reachable; removes ~3.8 MB of resident object/actor JSON at a cost of
  ~0.8 MB compact index + bounded cache; quiet fallback path for 3DS/host/default packages.
- Costs/risks: pointer/lifetime audit (`Ref::obj` assumptions), save/pin interaction, background I/O synchronization
  on `ms0:`. The provisional 4 MiB P2-G reserve is now met in 64 MB mode (`MEMSIZE=1`, 36,416 KB after two cells
  and 19,824 KB with all neighbours in PPSSPP L3; 24 MB fallback 2,928–3,648 KB, still pending physical L4/L5).
- Open questions requiring maintainer decision: approve Option A and the manifest/runtime contract above; confirm
  whether record stores are PSP-only or all profiles; confirm target reserve remains provisional 4 MiB.
