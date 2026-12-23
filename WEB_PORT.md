# Web port: how it works

Target: the unmodified game code running in a browser through WebAssembly (Emscripten), SDL3 and WebGL 2, with the
native Windows/Linux targets building from the same tree.

[README_WEB.md](README_WEB.md) is for playing, building and hosting. Results:
[compatibility](docs/web/COMPATIBILITY.md), [performance](docs/web/PERFORMANCE.md), [known issues](docs/web/KNOWN_ISSUES.md).
Sections 1 to 3 are the audit and the plan as they were before the work; section 4 is what was built.

## 1. Audit (before any code change)

| Area | What the project does | Consequence for the web |
|---|---|---|
| Game code | The decompiled PS2 `main` runs unmodified, blocking, on its own **game thread** | Needs real threads: SharedArrayBuffer, so COOP/COEP |
| Clock | A **clock thread** emits the 50/60 Hz vblank edges the game waits on | Simulation rate does not depend on the display; kept as is |
| EE threads | Host threads handing over a baton (mutex/cond), left with `longjmp` | pthreads + `-sSUPPORT_LONGJMP=wasm` |
| Frame loop | The main thread waits, polls SDL and draws the newest frame packet | Becomes a per-frame function driven by `requestAnimationFrame` |
| Arithmetic | EE FPU: rounds toward zero, no denormals, via MXCSR on x86; doubles are soft (`tools/softdouble.py`) | wasm has no rounding control: done in software |
| Prototypes | Retail calls functions through mismatched prototypes | Undefined behaviour x86 tolerates; wasm **traps** |
| Pointers | Host view already LP64 and PS2 ILP32, converted by generated code | wasm32 is ILP32: closer to the PS2 than x86-64 is |
| Renderer | OpenGL 3.3 core, GLSL 330, buffer textures, `glPolygonMode`, `glClearDepth` | WebGL 2 lacks all four |
| Files | Data folder on disk; import streams a disc image, renames a directory | OPFS; a directory cannot be renamed there |
| Audio | SDL audio stream, mixed on SDL's thread | Works; needs a user gesture to start |
| Desktop only | Updater, Discord IPC, libcurl, signals/ucontext crash reports, native file dialogs, mmap high heap | Replaced by stubs or by the page |

## 2. Risks

| # | Risk | Mitigation |
|---|---|---|
| R1 | Float results diverge from the PS2 (rounding) | Software toward-zero helpers, tested against the native build's results |
| R2 | A signature mismatch traps only when that code path runs | Every wasm-ld mismatch warning fixed; indirect calls audited |
| R3 | WebGL rejects draws desktop GL accepts (sampler type mismatch, feedback loops) | Placeholder textures on unused units |
| R4 | SharedArrayBuffer needs COOP/COEP, which GitHub Pages cannot send | The service worker adds the headers |
| R5 | OPFS absent (private windows, old browsers) or full | Memory fallback with a clear warning; quota check before the import |
| R6 | Game data is ~420-475 MB | Streamed in chunks, never held in memory whole |
| R7 | Retail data cannot be distributed or committed | The player supplies the disc image; tests use synthetic data |
| R8 | Loss of the WebGL context | Detected; GPU objects rebuilt |

## 3. Plan

1. Emscripten toolchain, CMake target, presets, stubs; everything compiles and links.
2. The C tests run as wasm under Node.
3. WebGL 2 renderer; synthetic scenes compared in browsers.
4. `requestAnimationFrame` loop, page, OPFS, import, saves.
5. Input, audio, fullscreen, touch, PWA.
6. Benchmarks, optimisation, browser tests, CI, documentation.

## 4. How it works

### Threads

| Thread | Runs on | Blocks? |
|---|---|---|
| The page | the browser's main thread: DOM, input events, Web Audio, storage worker | never |
| `main` (`PROXY_TO_PTHREAD`) | a worker that owns the canvas (OffscreenCanvas) | no: `requestAnimationFrame` calls it |
| The game's own `main`, the clock, EE threads, loading and saving | workers | yes, on futexes, as on the desktop |

`src/main.c` splits the desktop's frame loop in `NwWebLoop { frame, restore, finish }`; the desktop runs the same `frame` in
its `while`. Nothing needs Asyncify. The simulation keeps the disc's 50 or 60 Hz whatever the display does: the clock
thread is the same as on the desktop, and the picture is interpolated as there.

A hidden tab holds the clock (`nw_web_suspend`), as does a lost context, and the game goes on from the same vblank.
At most two frames are queued to the GPU (`glFenceSync`): without that, Firefox piles up seconds of pictures.

### Arithmetic

The PS2's FPU rounds toward zero; x86 does so with a mode bit and WebAssembly cannot. `tools/softdouble.py`, which already
rewrote the game's doubles, sends its singles to `src/hle/eefpu.c` too, where a sum is taken to nearest and corrected by the
sign of what it lost. The VU0's matrix products, most of the game's arithmetic, have a SIMD version. The result is the same bits as
on x86.

### Calls through wrong prototypes

Retail calls functions with arguments they do not take. WebAssembly traps on those. `tools/softdouble.py` redirects them to
the adapters in `src/web/loose.c`; a port patch (`port/patches/99-web-calls/`) repairs one more.

### Rendering

`src/gfx/gl.h` maps the renderer to GLSL ES 3.00: buffer textures become 2D textures, wireframe is not there.
`src/web/glcache.c` drops the state changes and uniforms that change nothing. After `webglcontextrestored`,
`nw_backend_restore` builds every live texture and mesh again from the game's memory.

### Files

WASMFS mounts the origin private file system at `/opfs`; the data folder is `/opfs/nuworld`, with the desktop's layout.
An import reads the picked file in place, in slices (`nw_js_file_read`), checks every file's SHA-256 and writes only what the
game needs: the image is never copied and never whole in memory. Directories cannot be renamed there, so an import is
complete when its `.nuworld-disc` stamp is written, last.

### The page

`web/`: plain modules, no framework, no build step but `tools/web/dist.py`, which fills in the service worker's file list and
content hash. The service worker caches the application (never the game's data, which is in OPFS already) and adds
the COOP and COEP headers where the host cannot.

### The disc

`src/vfs/store.c` gives the game's files as streams from one of three places, and nothing above it knows which:

- loose files in `disc/`, as on the desktop;
- packed files, `<name>.nwz`, which the page's import writes: blocks of 128 KB, each deflated by itself (miniz) or left as it is
  when that does not help. A read unpacks only the blocks it touches, and a stream keeps the last four, since the music's two
  channels are read in turn;
- the disc image itself, with `--disc IMAGE` (also on the desktop, for tests): the player's `File`, read in slices.

With `--disc` the game checks the boot program and the names and sizes of the files at each start. The page has every file hashed
(`--disc IMAGE --verify`) the first time, and again when the file's name, size or date changed. `web/link.js` keeps those three and,
where the browser has them, the file's handle (IndexedDB).

### Files added

| Path | |
|---|---|
| `cmake/web.cmake` | flags, link options, targets |
| `src/web/` | page and browser bindings, GL cache, prototype adapters, stubs of the desktop-only parts |
| `web/`, `web/tests/` | the page; its Playwright tests |
| `tools/web/` | setup, build, packaging, local server, comparison of states and pictures |
| `.github/workflows/web.yml` | builds and tests; on `main`, publishes the page on GitHub Pages |

Desktop only, left out: updater, Discord presence, native dialogs, Crashpad, preview image downloads.
