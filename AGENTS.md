# AGENTS.md — MWPSP - Normal

## 1. Mission and scope

MWPSP is an unofficial, native Sony PlayStation Portable port of MW3DS, an independent implementation of The Elder Scrolls III: Morrowind. The goal is to make the original game playable on real PSP hardware using legally obtained user-supplied game data. This is a port of MW3DS, not a port of the Bethesda executable, not an OpenMW fork, and not a new engine from scratch.

**Primary directive: preserve working MW3DS functionality; adapt platform-dependent code and optimize only where evidence requires it.** Prefer small reversible changes over speculative redesigns.

### Priority order

1. Correctness, data integrity and reproducible builds.
2. Native execution on physical PSP-2000/3000 hardware.
3. Bounded memory and stable world streaming.
4. Playable controls, rendering and audio.
5. Vanilla Morrowind gameplay compatibility, including main quest completion.
6. Performance, visual quality and additional compatibility.

Initial scope: English base game, single-player offline, first-person exploration, interiors/exteriors, NPCs, dialogue, inventory, combat, magic, scripts, quests, saving/loading and progression. Preserve inherited expansion/localization/plugin code when practical, but do not prioritize validating it before the base game.

Deferred: PSP-1000, Tribunal/Bloodmoon certification, broad mod compatibility, OpenMW Lua/MWSE, multiplayer, original executable compatibility, advanced shaders, full visual parity, save interchange with other engines, and 3DS-specific UI features. Never silently remove functionality to claim completion.

## 2. Target hardware and performance contract

Primary target: PSP-2000 and PSP-3000 (64 MiB physical RAM), Allegrex MIPS CPU up to 333 MHz, 480×272 display, fixed-function Graphics Engine (GE), approximately 2 MiB dedicated VRAM, one analog nub, digital controls and Memory Stick storage. PSP-1000 has 32 MiB physical RAM and is not an initial supported target.

Use PSPDEV/PSPSDK, native EBOOT.PBP, libGU/libGUM or appropriately justified native APIs. Do not assume that all physical RAM is available to user-mode homebrew. Confirm firmware, loader, executable configuration and available allocation sizes on hardware. Record actual clock configuration. The Old 3DS 64 MiB mode is a useful starting profile, not proof of PSP compatibility: its heap partition, GPU, drivers, CPU, texture formats and storage behavior differ.

Provisional targets, pending hardware measurements:

| Metric | Initial goal |
|---|---|
| Outdoor frame rate | 20 FPS sustained in representative scenes |
| Indoor frame rate | 30 FPS where practical |
| Frame budgets | 50 ms at 20 FPS; 33.3 ms at 30 FPS |
| CPU-side memory | Illustrative 48 MiB envelope, only if measured available |
| Memory reserve | At least 4 MiB within the verified application envelope, initially |
| VRAM | Fit render/depth buffers and resident GPU resources within measured capacity |
| Stability | 30-minute soak with repeated cell transitions and save/load, no crash or unbounded growth |

These are goals, not measured results or merge guarantees. Establish a hardware baseline before setting enforceable budgets. If measured available memory is lower, revise the budget explicitly. Prioritize smooth frame pacing and correctness over peak FPS. Never infer real PSP timing from PPSSPP.

## 3. Source of truth and reference hierarchy

- MW3DS: https://github.com/3ds-conspiracy/mw3ds — primary implementation and inherited tests.
- OpenMW: https://github.com/OpenMW/openmw — secondary reference for gameplay semantics and formats.
- PSPDEV: https://github.com/pspdev/pspdev — toolchain.
- PSPSDK: https://github.com/pspdev/pspsdk — platform API definitions and samples.
- PPSSPP: https://github.com/hrydgard/ppsspp — emulator/testing reference, not hardware authority.

Use the checked-out source and pinned commits as primary technical evidence. Read relevant upstream tests and `spec/` before changing gameplay. For disputed Morrowind behavior, compare original game observations where lawfully available, MW3DS and OpenMW; document differences rather than assuming any one implementation is perfect. For PSP API questions, inspect installed PSPSDK headers and examples. Record source paths, symbols and commit IDs in research notes. Never invent functions, measurements, files or API capabilities.

## 4. Repository organization and upstream policy

Fork MW3DS with its Git history intact. Record the exact upstream baseline SHA and submodule revisions before making changes. Keep `origin` for MWPSP and `upstream` for MW3DS. Keep a reproducible baseline tag or branch. Do not clone a second copy of MW3DS inside its own fork. Use separate external checkouts for OpenMW/PSPSDK references where needed; record their revisions, do not vendor them wholesale.

Current upstream areas to preserve (verify against the pinned checkout):

```text
source/                 # C++ runtime, gameplay, renderer, platform code
spec/                   # gameplay specifications
tools/convert/          # Python asset pipeline (level.py orchestrates conversion)
tools/build/            # build and packaging tools
tools/test/             # runners, test cases, performance tooling
mods/                  # upstream optional optimization submodules
.github/workflows/      # existing automation
Makefile                # existing build entry point
```

Proposed additions; create incrementally only when needed:

```text
AGENTS.md
source/platform/        # narrow platform contracts and implementations
  psp/                  # PSP services
  ctr/                  # 3DS services extracted only as needed
source/mwrender/        # retain existing renderer structure; introduce PSP backend here if appropriate
tools/convert/          # PSP profile and texture/mesh conversion extensions
tools/build/            # PSP build/package entry point
tools/test/             # PPSSPP runner and reusable scenario adapters
docs/psp/
  ARCHITECTURE.md       # platform boundaries and data flow
  STATUS.md             # verified state, current milestone and next action
  ROADMAP.md            # milestone gates and issue links
  PORTING_MATRIX.md     # subsystem dependencies and disposition
  MEMORY_BUDGET.md      # measured capacities, reservations and high-water marks
  BUILD.md              # exact reproducible commands and setup
  ASSET_FORMAT.md       # schemas, versions, compatibility and units
  TESTING.md            # runners and verification levels
  decisions/            # architecture decision records (ADRs)
  research/             # evidence, source maps and unresolved questions
  hardware-tests/       # sanitized physical-hardware run reports
```

This layout is proposed, not a description of already implemented PSP files. Match existing naming and build conventions; avoid relocating working code merely to fit this tree. Keep the 3DS build available as a regression reference where practical. If maintaining it becomes disproportionately expensive, obtain maintainer approval before dropping it. Prefer one shared gameplay implementation with separate backends over permanent duplicated engine trees.

Keep upstream merges/rebases explicit and reviewable. Never automatically pull an unpinned upstream revision in a task. Separate imported upstream changes from PSP-specific edits. Protect main; never force-push shared branches or merge without review. Upstream's contribution policy must be respected; this fork does not assume upstream will accept pull requests.

## 5. Agent workflow

Before editing:

1. Read this file, applicable nested AGENTS.md files, README, relevant specs, STATUS and ADRs if present.
2. Inspect git status, branch, baseline commit, build files and relevant source. Do not overwrite another contributor's uncommitted changes.
3. Identify the task's acceptance criteria, platform dependencies, tests and risk. If no task is assigned, propose the smallest next task in the current milestone; do not launch a broad rewrite.
4. Trace real callers, data ownership and lifecycle before extracting code. Distinguish observed facts from hypotheses.
5. For complex work, write a short implementation plan and identify files to change. Escalate decisions affecting shared contracts or project scope.

During implementation:

- Work on one issue per branch/worktree. Use names such as `psp/004-gu-init`.
- Implement the smallest complete vertical slice. Keep commits focused and understandable.
- Preserve user changes, existing tests and behavior outside the task scope.
- Use repository-local, reproducible tools. Never make undocumented global toolchain changes.
- Do not install untrusted code, expose secrets, upload assets or take destructive actions without authorization.
- Do not perform large unrelated formatting, renames, dependency upgrades or style migrations.
- Add or update tests as part of the change, not as a promised future task.

Before handoff:

- Review the diff, run relevant checks and inspect warnings.
- Update durable documentation if an interface, requirement, build command or measured limitation changed.
- Report what was changed, exact commands and outcomes, tests not run, evidence paths, remaining risks and next step. Do not claim completion for unverified acceptance criteria.

### Multi-agent collaboration

Use independent Git worktrees and one task owner per branch. Research agents may inspect source and write notes; implementation agents own scoped changes; reviewers inspect independently. Coordinate changes to shared interfaces, asset schema, save format and build system before parallel implementation. A task may not modify another agent's owned files without coordination. Keep one integration branch and merge in dependency order. A human maintainer approves irreversible architecture, scope, licensing and release decisions. Agent roles do not confer permission to bypass these rules.

## 6. Architecture rules

Keep gameplay, world rules, scripting, dialogue, AI and persistence platform-neutral wherever possible. Isolate graphics, input, audio, filesystem paths, timing, threads, synchronization, memory allocation, debug output and application lifecycle. Use narrow contracts based on actual call sites; avoid a giant generic hardware abstraction layer. Do not wrap every PSP API unnecessarily. Keep platform selection in build targets and a small number of boundaries rather than scattering `#ifdef __PSP__` throughout gameplay.

Audit includes and symbols such as `3ds.h`, Citro3D/Citro2D, tex3ds, C3D_/C2D_, HID, NDSP, linear allocators, platform clocks, thread primitives and RomFS/SD paths. Verify actual usage before classifying a dependency. Map each dependency in PORTING_MATRIX with source locations, consumers, platform assumption, PSP replacement, test and status. Retain the shared algorithms unless there is a measured reason to change them.

Do not create permanent fake-success stubs. Temporary unsupported operations must fail explicitly or expose an accurate feature flag, log once, and have a tracked removal issue. Do not disable scripts, collisions, quest checks or memory failures to make a demonstration appear successful.

Use upstream C++ language level and style initially. Keep new interfaces explicit about ownership, lifetime, units, errors and thread affinity. Use fixed-width integer types in serialized formats. Avoid packed struct casts, unaligned MIPS access, strict-aliasing violations, reliance on pointer width, and unchecked offset arithmetic. Prefer RAII where compatible with inherited code. No blanket prohibition of STL or exceptions: measure costs and verify toolchain configuration first.

## 7. Subsystem requirements

### 7.1 Build, lifecycle and diagnostics

Pin PSPDEV, PSPSDK, host Python dependencies and relevant build tools; document versions and setup. Prefer extending the existing Makefile/Python build before introducing a second build system. A PSP target must not link 3DS libraries. Provide an asset-free synthetic EBOOT smoke test early. Emit ELF, map file and EBOOT.PBP; keep debug symbols for local analysis. Verify module metadata, memory configuration, startup/shutdown, exit, pause/resume and resource cleanup. Use a single logging facility with severity, timestamps and bounded buffers. Logs must survive crashes where feasible without causing expensive per-frame storage writes. Capture build ID and asset format/profile in startup logs.

### 7.2 Graphics

Replace Citro3D/Citro2D and PICA200-specific behavior with native PSP GE rendering, preferably libGU/libGUM. Do not port PICA shaders verbatim or assume PSP has programmable shaders. Start with clear screen, triangle, textured indexed mesh, then static interior and exterior. Preserve coordinate conventions, transforms, UVs, winding, culling, normals, alpha modes, texture orientation and depth behavior; test each with synthetic fixtures.

Explicitly manage framebuffer/depth formats, stride, alignment, VRAM offsets, command list capacity and synchronization. Track GE-visible buffer lifetimes and cache writeback/invalidation using verified PSP APIs. Never free or overwrite memory while the GE may still use it. Batch compatible geometry, minimize state changes, frustum-cull and bound draw lists. Start with simple fixed-function lighting and fog, then evaluate alpha sorting, water, sky, particles, skinning and distant geometry. Record any visual compromise and ensure it does not hide gameplay-critical objects. VFPU optimization requires a scalar reference and tests for precision and calling conventions. Prefer measured gains to hand-written assembly for its own sake.

### 7.3 Assets and desktop conversion

Retain MW3DS's Python conversion pipeline (`tools/convert/`), inherited parsers and game-data semantics. Start from the Old 3DS profile, but introduce an explicit PSP target profile rather than pretending PSP is a 3DS. Keep preprocessing on PC: parse original data, resolve references, convert textures, generate compact meshes and collision data, index world cells, and package streamable files. Reuse existing formats where compatible; change only hardware-specific representations or proven bottlenecks.

Investigate PSP-supported texture formats (e.g. RGB565, RGBA5551/4444, indexed textures) and swizzling; use correct format/alpha per texture class. Validate stride, alignment, power-of-two constraints, palette representation, UV scaling, mipmaps and GE compatibility. Never assume tex3ds or PICA texture blobs can be consumed directly. Avoid blanket texture downscaling that makes UI unreadable. Keep asset profiles configurable and conversion deterministic.

Version schemas and manifests. Include magic, version, byte order, bounds, counts, lengths and target profile where appropriate. Validate all input before allocating or reading. Reject incompatible packages clearly. Converter caches must be keyed by inputs, version and profile; avoid stale mixed-platform data. Preserve record identifiers, load order, script references and localization data. Document format changes and provide round-trip or golden tests using synthetic assets. Never modify the user's original game installation. No original or converted commercial data in Git, public CI, releases or agent uploads.

### 7.4 Memory and streaming

Instrument memory before loading real game data. Track total and per-subsystem allocations, high-water marks, largest free block where measurable, allocation failures, cache occupancy, queued I/O and GPU resources. Account separately for executable/static data, heap, stacks, transient decode buffers, GE buffers, audio, VRAM, allocator overhead and fragmentation. Do not count the same buffer twice or treat all physical RAM as usable.

Initial illustrative CPU-side envelope (MiB; revise from measured baseline): core/static/stacks 8; world/gameplay 8; texture cache 10; geometry/animation 7; collision 4; audio 2; streaming/scratch 3; reserve 6. Total 48. VRAM is tracked separately. This is not a benchmark, nor a mandate to use all available memory.

Use bounded caches with explicit eviction, pin resources in use, avoid duplicate CPU/GPU copies where safe, and avoid full-world preload. Evaluate distant geometry as an early pressure point. Keep streaming prioritized, cancellable and bounded by bytes/jobs; avoid unbounded worker queues. Start synchronously if easier to verify, then introduce async only with defined ownership and synchronization. Avoid blocking main-loop I/O in steady-state play where practical. Never evict persistent world state along with render-only assets. Preserve actor and quest semantics when reducing simulation radius; any behavior change requires tests and documentation. Out-of-memory handling must be recoverable where possible or fail clearly without corrupting saves. Test repeated A→B→A cell transitions and verify resource reclamation.

### 7.5 Input and user interface

Provide a single-screen 480×272 UI; do not assume touch, second screen, gyro, C-stick or ZL/ZR. Reuse Old 3DS one-stick movement/aim concepts where useful. Map physical buttons to semantic actions, separate held/pressed/released events and support configurable dead zones and sensitivity. Provide a menu navigation/focus model with all critical actions accessible. Ensure character creation, dialogue scrolling, inventory, spells, journal, map, rest, settings, save/load and exit can be operated entirely with PSP controls. Document provisional bindings and check conflicts before finalizing. Use readable fonts and safe-area layouts, avoid expensive full-screen redraws when unnecessary, and preserve modal pause behavior. Test dialogs and menus with long strings and no touch input.

### 7.6 Audio

Replace 3DS NDSP-specific output with PSP-compatible audio. Reuse game sound/music metadata and mixing logic where possible. Start with one PCM sound then bounded simultaneous voices, volume/panning, ambient loops, music and speech. Prefer streaming music/long speech instead of decoding entire tracks into RAM. Use bounded buffers, correct sample rates, nonblocking game-thread behavior and explicit underrun handling. Keep audio optional for diagnostic builds only; never claim audio support based on silent stubs. Stop/join workers safely and release channels on exit/suspend.

### 7.7 Filesystem, timing and threading

Replace RomFS/SD paths with documented PSP paths; use a configurable game data root under the application directory, separate writable saves/logs/settings, and host overrides for tests. Do not hardcode a user's mount path. Handle missing files, short reads, corrupt packages, storage-full errors and directory creation. Use bounded path construction and prevent asset path traversal. Separate monotonic simulation timing from wall time. Preserve simulation semantics independent of render FPS; cap catch-up after suspend and test long-frame behavior. Replace platform threads/mutexes/events at narrow boundaries, size stacks explicitly and avoid assuming desktop/3DS concurrency performance on the PSP.

### 7.8 Gameplay, physics, scripting and persistence

Preserve inherited MW3DS mechanics, collision, actor state, dialogue, quest progression, inventory, combat, magic, AI and MWScript behavior. Do not simplify formulas or script opcodes for convenience. Compare behavior to existing specs and OpenMW when bugs arise. Graphics and physics may use different optimized representations but must agree on object identity and coordinate transforms. No invisible barriers, missing doors or absent quest-critical NPCs accepted as rendering optimizations. Keep gameplay deterministic in tests with controlled seed/timing where possible.

Preserve save semantics and versioning; do not promise 3DS save compatibility without tests. Write saves using a temporary file and verified safe replacement strategy appropriate to PSP storage; retain the prior valid save until success. Test save/load across interiors/exteriors, inventory, quest variables and persistent objects, corrupt/truncated saves and storage-full failure. Never silently discard unknown state or overwrite user saves in automated tests.

## 8. Testing and verification

Reuse `tools/test/cases/`, gameplay specs and existing performance/log tools. Inspect the existing Azahar harness and separate portable test semantics from emulator launch, filesystem transport and input injection. Do not assume PPSSPP implements Azahar's interfaces. Add a PSP/PPSSPP adapter incrementally; preserve scenario assertions. Debug/test commands must not accidentally ship enabled in release builds.

Verification levels (record independently):

| Level | Evidence |
|---|---|
| L0 | Source inspection only |
| L1 | Host unit tests / Python converter tests |
| L2 | PSP cross-compile and link, packaged EBOOT |
| L3 | PPSSPP functional execution with logs/assertions |
| L4 | Physical PSP functional execution |
| L5 | Physical PSP measured performance and stability |

Not all tasks require all levels. Set required levels in each task. Missing toolchain, emulator, game assets or hardware must be reported as NOT RUN/BLOCKED, never as PASS. A desktop build is not PSP validation; a screenshot is not a gameplay test; emulator FPS is not hardware FPS.

Test layers:

- Host: converter schemas, malformed inputs, math, serialization and platform-neutral mechanics; introduce a host/headless harness only where practical.
- Build: debug/release PSP cross-compilation, link map, warnings, asset-free packaging; retain inherited 3DS checks when feasible.
- Emulator: synthetic graphics/input/audio, load real converted data locally, scenario assertions, transitions, saves and crash logs.
- Hardware: rendering correctness, controller usability, audio, Memory Stick I/O, suspend/resume, heap/VRAM usage, frame pacing and soak.
- Behavioral regression: reuse upstream quest cases; compare baseline and fork with same asset profile, seed and scripted actions where feasible. Never weaken assertions to pass.

Initial required scenarios: synthetic room; original static mesh; starting interior/ship; Seyda Neen exterior; interior/exterior door; character creation; dialogue and item pickup; combat/magic; save/load; repeated transitions; Balmora stress scene; main quest chapters. Expand by milestone. Use synthetic fixtures in public automation. Real game test data stays on authorized local systems. Record scenario, build SHA, asset profile/version, device model/firmware, clock, duration, observed outcome and sanitized evidence.

## 9. Performance engineering

Measure first. Collect frame-time distribution (median, p95/p99 and worst frame where feasible), CPU/GPU or synchronization time, draw calls, triangles, asset I/O/decode time, cell latency, heap/VRAM high-water marks, largest free block, cache misses/evictions and audio underruns. Do not add intrusive instrumentation to release hot paths without measuring its cost. Compare changes under the same build/profile/scene/clock and report baseline and after values. Avoid per-frame heap churn, unbounded allocations, busy waits and redundant state changes. Optimize the measured dominant bottleneck. Use reduced draw distance, LODs, animation update rates and visual quality before changing game mechanics. Keep a rollback path and document trade-offs. Do not claim stable FPS from one favorable screenshot or short scene.

## 10. Roadmap and milestone gates

M0 — Baseline and dependency audit: pin MW3DS commit; inspect inherited build, converter, tests and platform dependencies; establish legal data handling; document reproducible baseline and blockers. Exit: source map and porting matrix with concrete symbols, first issue backlog, toolchain decision.

M1 — PSP bootstrap: native toolchain, asset-free EBOOT, startup/logging, input, timing, memory probe, graphics clear, clean exit. Exit: L2/L3; L4 physical boot and measured memory before claiming hardware readiness.

M2 — PSP asset and rendering slice: synthetic textured geometry, PSP conversion profile, original mesh converted locally, correct textures/depth/coordinate transforms. Exit: synthetic format tests and visible mesh on emulator and real PSP.

M3 — World exploration: load a static interior, then Seyda Neen; movement, camera, collision, terrain, doors and bounded streaming. Exit: reproducible physical walk-through, repeated transitions and memory report; no unchecked growth.

M4 — Playable opening: single-screen menus, character creation, dialogue, inventory, NPCs, basic scripts, audio, saving/loading. Exit: complete opening sequence with controller alone and save/load verification.

M5 — Vanilla gameplay: combat, magic, AI, quest/persistence behavior and inherited regression suite. Exit: main quest scenarios pass or failures tracked accurately; physical playthrough evidence for certified behavior.

M6 — Performance and release candidate: profile heavy scenes, fix fragmentation, frame pacing and crashes; verify lifecycle, saves and long runs. Exit: agreed hardware budgets and soak gates pass; documented supported/unsupported features; asset-free distributable package and local converter.

M7 — Optional follow-up: expansions, mods, languages, PSP-1000 feasibility and further optimization. Requires explicit prioritization after core gates.

Do not start broad gameplay rewrites before M0/M1 findings. Parallel tasks may proceed when dependencies and contracts are clear. A milestone is not complete because an agent produced code; its evidence must satisfy its exit criteria. Update STATUS after each accepted milestone/task.

## 11. CI and reproducibility

Prefer existing GitHub Actions conventions. Introduce pinned PSP build environment, host checks, asset-free test fixtures and EBOOT/ELF artifacts. Add emulator smoke testing when the runner is proven reproducible. CI must never require copyrighted game data for public jobs. Keep local private-data test runs separate and opt-in. Cache dependencies by exact revisions; do not publish converter cache or game-containing packages. Fail on failed required checks; do not hide errors with unconditional success or skip flags. Record toolchain/build versions in artifacts. Keep proposed commands distinct from implemented commands; document actual verified invocations in BUILD.md. Never claim CI is configured or green unless it actually ran.

## 12. Documentation and task system

Use GitHub Issues as the task source of truth (or local task files if offline, not both as competing authorities). STATUS is a short handoff, not a duplicate backlog. Keep ADRs for cross-cutting decisions; include context, options, choice, evidence, consequences, status and rollback. Record verified facts, hypotheses and open questions separately. Keep docs close to code and avoid sprawling agent-generated speculative notes.

Every task should have:

```text
ID / title:
Milestone / dependencies:
Objective:
Evidence / relevant source paths and symbols:
In scope / out of scope:
Owned files or subsystems:
Implementation constraints:
Acceptance criteria (observable):
Required verification levels:
Expected performance/memory impact:
Results / exact commands / evidence:
Remaining limitations / follow-up:
```

Use `PASS`, `FAIL`, `NOT RUN`, `BLOCKED` consistently for checks. Handoff should state task ID, commit SHA, changed behavior, files, test results, measurements, blockers and next recommended task. Do not store private conversation transcripts, credentials or copyrighted data in handoff files.

## 13. Licensing and distribution

Retain MW3DS GPL-3.0-or-later notices, copyright attribution and history; preserve third-party notices and evaluate dependency license compatibility before importing code. When distributing binaries, comply with applicable corresponding-source and license obligations. Keep a provenance record for borrowed code (project, URL, revision, path, license, local modifications). Do not assume optional mod assets are redistributable because a Git repository is public. Do not commit or redistribute Bethesda game files, converted game assets, proprietary SDKs, firmware, BIOS files or asset-bearing builds. Release only engine code/binaries and lawful tools/fixtures; users convert their own legitimate game installation locally. Keep `.env`, private data, generated packages, local saves, crash dumps containing game content and secrets out of version control. Review inherited generated directories before public distribution. Never bypass these rules to make CI convenient.

## 14. Decisions requiring maintainer approval

Changing project scope or baseline; dropping shared gameplay or 3DS regression support; new major dependencies/build systems; changing save/asset compatibility; major public API or architecture changes; lowering acceptance criteria; shipping gameplay approximations; disabling security/data validation; increasing hardware budgets beyond measured capacity; destructive operations; public releases. Present options, concrete evidence, costs and a recommended reversible choice. Ordinary scoped implementation decisions do not require approval.

## 15. Definition of done

A task is done only when the scoped behavior exists, acceptance criteria are met, required verification levels pass, the diff is reviewed, tests and docs are updated, and measured effects/limitations are reported. If hardware is unavailable, mark hardware validation pending and do not certify physical compatibility. If a necessary test cannot run, report partial completion or blocked status. Preserve game data and upstream behavior. No fake outputs, fabricated measurements, silent exceptions, test weakening, unresolved critical stubs or hidden regressions.

## 16. First assignment for a fresh checkout

Perform M0 only unless explicitly asked otherwise:

1. Record upstream SHA, Git status, submodules, build/config files, language/toolchain requirements and inherited license notices.
2. Inventory runtime source folders and platform-specific headers, symbols and resource lifetimes. Trace entry point → session → frame loop → renderer → asset loader → input/audio/save systems.
3. Audit Old 3DS memory/profile configuration, texture formats, asset schema and converter entry points. Identify hardware-dependent binary data and large allocations.
4. Inspect existing test cases and how Azahar is controlled. Identify which scenario semantics can be reused on PPSSPP without rewriting them.
5. Attempt a reproducible inherited baseline if prerequisites are available; record actual commands, outcomes and unavailable requirements. Do not download commercial assets.
6. Create `docs/psp/PORTING_MATRIX.md`, `ARCHITECTURE.md`, `BUILD.md`, `MEMORY_BUDGET.md`, `STATUS.md` and the initial milestone issues or local backlog. Mark assumptions and proposed paths.
7. Propose the smallest M1 implementation (asset-free PSP bootstrap) with concrete acceptance criteria and dependencies. Stop before large runtime changes; hand off findings for review.

Final principle: a small verified PSP port that preserves inherited functionality is more valuable than a large untested rewrite. Optimize for evidence, incremental progress, compatibility and maintainability.
