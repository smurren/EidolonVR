# How EidolonVR works

## Desktop and game boundaries

The two managed entry points target 64-bit Windows. Manage opens the sibling launcher's fixed maintenance mode. The launcher verifies the caller-supplied supported stock image, registration and hashes. The stock list contains file identities and relative names. It excludes mutable saves. It is embedded as an assembly resource, alongside the expected hashes of the two DLLs. First preparation uses a separate owned directory before promotion. The game is started with local configuration, no Steam save integration and loopback object propagation. The game keeps its own first-run license setup. SteamVR is a prerequisite. There is no automatic headset session in maintenance.

The active Win32 UDK process loads its private d3d9.dll. This proxy authenticates the supported executable and the creator call site before installing its process-local hooks. Ordinary calls are forwarded to system D3D9. The game is the only process modified by the renderer. The proxy validates build-specific offsets and short instruction signatures. The original files and generated VR copy contain the game text, engine, Scaleform resources and sounds. Runtime code makes small in-memory changes for stock drawing and controls. No game art or fonts are player-package files.

## Rendering

* The graphics worker loads the pinned 32-bit OpenXR loader by absolute path. The implementation requests OpenXR 1.0, D3D12 and Win32 performance-counter conversion. It checks runtime identity at launch, verifies the graphics LUID and feature level, uses stereo opaque presentation and keeps the existing single-sample BGRA sRGB chains.
* The worker enumerates PRIMARY_STEREO before UE3 creates the viewport. RealD uses equal halves aligned to four pixels with enough width for the full movie and at least the initial 1920 x 1080 backing viewport. Smaller or unequal eye rectangles use only their requested regions. FP16 and depth rows align to eight. Each projection accounts for the centred crop in its half. The two submitted single-sample images have the exact recommended sizes. Three packed transfer slots preserve the asynchronous pipeline. The panel remains 2560 x 1440 and the desktop preview 1600 x 900.
* [The startup policy](../src/render/ViewLimits.h) checks both image rectangles, the system maxima including the actual panel, nonzero sample capacity, valid recommendations and at least two layers. Limits are checked before queue creation. The packed width cannot exceed 16384 or the actual D3D9 device limit. The runtime must still accept the exact format, usage and sample count, provide 1 to 32 images per chain and return compatible D3D12 descriptors. The renderer checks real allocations. Maxima do not guarantee availability.
* This is a large-address-aware 32-bit game on 64-bit Windows. The process can still fragment its address space. At the historical 4164 x 4244 reference a four-byte image takes about 67.41 MiB per eye, 134.83 MiB for the packed pair and 14.06 MiB for the default panel. Three images per chain would use about 446.67 MiB of logical image payload before alignment, private copies, depth buffers, other surfaces and driver allocations. GPU payload is not equivalent to user virtual address use. Validated dimensions and bounded enumeration avoid allocating from untrusted recommendations. Adapter memory, runtime count, existing fragmentation and driver limits can still cause allocation failure. Keep diagnostics when this happens.
* The worker converts OpenXR predictions into QPC ticks and publishes a calibrated grid to the desktop Present gate. Repeated target spacing changes trigger recalibration. The engine smoothing ceiling is 240 FPS and the desktop fallback is 60 FPS while the grid is unavailable. Neither is a headset setting. On a runtime stop the worker discards the prior grid and held projection. Runtime loss requires a restart. Stereo shares one gameplay state. Keep stock tick forwarding once per update, keep pitch, tracking, stereo ordering and existing transfer scheduling together. Test malformed and late orientation data at the ABI boundary before any headset run. The src/graphics directory contains shared math and D3D interop. Legacy 3x4 matrices are local adapters. No OpenVR client DLL is shipped.

### World and binoculars

Each stereo pair uses one tracked sample and one game update. The worker
selects an eligible completed image and submits the views associated with
its render sequence. A retained image keeps its original pose association.
The binoculars narrow the world projection and compensate the rendered
eye spacing. The runtime still receives the physical eye poses. The copy
keeps texel coordinates and clears the area outside the viewing window.

The yellow grass light pass uses a fixed adjustment. The indexed draw
must match the geometry, eye viewport, shaders, instance frequencies,
distance fade and texture description. The mod scales RGB in one additive
light constant by 0.392 around that draw and restores the original vector.
The base pass, cutout, depth and sampling stay unchanged.

## Input

Use the logical profiles and independent action inventory in src/render and tests. Suggested bindings are one complete set per effective profile. Advertised optional extensions can add seven profiles. Runtime translations can change the menu source. A physical Options supplement requires verified right Cross identity and a confirmed missing menu. The application never uses XR focus as the only test of foreground intent. The engine consumes conventional gamepad packets, with one active owner and neutral recovery.

## Maintenance map

- launcher covers private preparation, support messages, session lifecycle and progress. Check launch and maintenance under the same lock.
- src/d3d9-proxy authenticates and forwards system exports. src/native/hooks contains the 32-bit entry points, calling convention adapters and paired-state tests.
- src/render owns presentation, capture, game input, prompts, menu layers and XR session management. src/graphics supplies the desktop transfer and matrix helpers. Shaders and glyphs are authored inline.
- tests runs device-free controller snapshots, independent layout and failure cases, caller authentication and the same capability predicate compiled into the renderer. The ABI harness runs without opening a game, hardware session or display.
- The launcher preserves one prior initialization summary. Always diagnose the first failing operation and keep the relevant startup and runtime logs before another launch. Redact private data.

## Session artwork

The launcher verifies the supported startup package and original HUD movie.
It builds the VR movie locally, updates its export in the private copy and
verifies the resulting package before activation. UE3 loads and owns the
movie. The first confirmation can select one of four validated start methods
through a game script string argument. Each calls the original start method.
Authored frames are the default. Later input changes leave the choice intact.
The generated package and movie must remain private.
