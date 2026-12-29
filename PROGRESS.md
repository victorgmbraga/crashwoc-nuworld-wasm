# Progress of the web port

State on 2026-12-29: works in Chromium and Firefox. The code is on this fork's `main`; GitHub Pages serves the site from it. This fork's CI does not build the Windows and Linux versions.

## Milestones
- [x] M0 audit, desktop baseline (87 of 87 tests)
- [x] M1 compiles and links as WebAssembly, Release and Debug
- [x] M2 C tests as WebAssembly: 75 of 75; with a disc, the same result as the desktop in all 72 common ones
- [x] M3 WebGL 2 renderer: 0 pixels differ from the desktop in 30 frames of 5 levels
- [x] M4 page, `requestAnimationFrame` loop, storage, import, export, saves
- [x] M5 keyboard, gamepad, touch, sound, full screen, offline use
- [x] M6 measurements, optimisation, browser tests, workflow, documents
- [x] M7 less storage: packed import, and play from the disc image without a copy
- [x] M8 the original project's v0.12.0 merged; its Android version and releases are not built here

## Decisions
- Emscripten 6.0.12, pinned; `PROXY_TO_PTHREAD` + OffscreenCanvas + WASMFS/OPFS; no Asyncify.
- Threads are necessary: the game's `main` blocks and is not rewritten. So the host must isolate the page, or its service worker does.
- Rounding toward zero in software: exactness before speed, then SIMD where the profile showed it (`docs/web/PERFORMANCE.md`).
- The GL state cache is in the web's `gl.h`; the renderer and the desktop do not know about it.
- Closing the game reloads the page: SDL's listeners would keep each run's memory.

## Found by the last checks, and fixed
- Letters typed for the player's name never arrived: the page stopped their `keydown`.
- About 125 MB stayed after each closed game.
- Infinity plus a finite number gave the largest number.
- The debug build stopped on two assertions.
- `tools/web/build.sh` worked only in a shell that had Emscripten's environment already.
- A game that stopped did not say why on the page.

## Next
What needs other machines or a decision: `docs/web/COMPATIBILITY.md`, *Not tested*. First: Safari, a machine with a GPU, a phone,
an undamaged disc image, the Windows build, the workflow on GitHub.

## Blockers
- The disc image at hand has four damaged files, so the import cannot be shown whole with it.
