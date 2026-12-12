# PSP architecture audit

## Current observed data flow

The console entry `source/main.cpp` defines the 3DS-specific hooks in `source/platform/platform.hpp` and calls `appMain()`. `appMain` is implemented in `source/engine.cpp`; `Engine` owns startup, title/retry flow, input polling, session lifetime, rendering frames and shutdown. It creates Citro3D render targets, prepares Citro2D UI drawing, polls 3DS HID/touch, and selects `romfs:/data` or an SD path. `Session` and the MWWorld/gameplay subsystems are created and stepped from this engine loop. Rendering and UI code below it still uses Citro3D/Citro2D texture and matrix types extensively.

The existing PC harness (`tools/test/native/`) compiles the same engine against stand-in 3DS headers and platform stubs. It is useful evidence of test semantics and selected platform seams, but it does not prove a native PSP build or behavior. The root Makefile is unambiguously a devkitARM/3DS build.

## Proposed incremental boundary

Keep gameplay/session behavior shared. Introduce only the narrow interfaces required by actual call sites, in dependency order:

1. A distinct PSP build entry and lifecycle services: logging, monotonic timing, button state, storage roots, memory probe, and clean exit.
2. A PSP GE renderer path that owns frame/depth buffers, command submission, texture/vertex visibility and synchronization.
3. Explicit renderer/UI contracts that avoid leaking `C3D_*` and `C2D_*` types into shared gameplay-facing code; migrate one visible synthetic scene at a time.
4. An explicit PSP asset profile and converter output, validated independently before real-data rendering.
5. Audio, saves and streaming adapted through observed ownership boundaries, preserving game semantics.

This is a direction, not a claim that such interfaces or directories exist. Avoid a giant generic hardware abstraction. Preserve the 3DS backend as a regression reference.

## Open architecture questions

- Which runtime translation units can compile unchanged under PSPSDK after replacing 3DS utility headers and fixed-width types?
- How much PSP user heap is available under the chosen homebrew loader and module configuration, and how should a bounded allocator report failures?
- Which GPU resources should reside in VRAM versus cached main RAM, given framebuffer/depth needs and GE synchronization?
- What parts of the current UI depend on the 3DS's second screen or touch, beyond drawing calls?
- Can the current cell package retain geometry semantics while changing vertex/texture payloads, or is a versioned PSP package needed?
- What audio format and channel strategy meet memory and CPU constraints without changing sound/gameplay behavior?

Resolve these with source traces, installed PSPSDK headers, synthetic fixtures and eventually real hardware evidence. No hardware measurements are currently available.
