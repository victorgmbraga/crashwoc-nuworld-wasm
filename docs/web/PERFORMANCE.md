# Performance of the web version

Measured on 2026-12-22 on a virtual server: 4 cores of an AMD EPYC 9355P, **no GPU**. Pictures are drawn by Mesa's llvmpipe on the
same 4 cores, so frames per second here say nothing about a real machine: the processor times of the game do.
A real GPU has not been measured yet.

## The simulation

`nuworld-headless` (the whole game without a picture, WebAssembly in Node 24) and the desktop build, both Release, stepped as fast
as they go. Milliseconds of wall time per vblank, vblanks 300 to 1500, best of two. A 60 Hz game has 16.7.

| Level | Desktop, x86-64 | Web before | Web, SIMD off | **Web** | Web / desktop |
|---|---|---|---|---|---|
| castle | 0.57 | 1.33 | 1.43 | **0.84** | 1.5 |
| jungle | 0.74 | 3.20 | 2.66 | **1.29** | 1.7 |
| coral | 0.77 | not measured | 4.97 | **2.21** | 2.9 |

*Before* is the first complete version. Its profile gave 60 % of jungle's time to `nw_rz_add` and `nw_rz_mul`, which round
toward zero as the PS2 does and WebAssembly cannot. What changed:

- The sum is taken to nearest in single precision and corrected by the sign of its error, not in double precision.
- The VU0's matrix products (80 % of the calls) do four at a time with SIMD.

Checked against x86's rounding mode with 120 million pairs of operands, extremes included: no difference. That check also found
an older mistake (infinity plus a finite number gave the largest number), now fixed. The game's state in castle and jungle after
2000 vblanks is still the same as the desktop's, but for addresses. Repeated runs differ by 10 to 20 %.

In the browser (Chromium, 320x180) the game's thread went from 40 to **20.7 %** of a core in castle, and from 57 to
**31.8 %** in jungle.

## WebGL calls

Every WebGL call leaves WebAssembly and is validated by the browser. `src/web/glcache.c` drops those that change nothing:

| Level | Calls a frame before | **After** | Draws | Uploads |
|---|---|---|---|---|
| castle | 34,126 | **6,271** | 1,425 | 52 KB |
| jungle | 36,533 | **11,455** | 1,625 | 183 KB |

Here this did not change the frame rate measurably (castle 14.0 to 14.3 frames/s), because the software GPU is the limit. The pictures
are the same: 30 frames of 5 levels, no pixel differs from the desktop's.

## Memory

| | |
|---|---|
| WebAssembly memory | 192 MB, never grew |
| Chromium's page process, playing | about 280 to 320 MB |
| Import of a 444 MB image | read in slices; never whole in memory |

`soak.mjs` played castle for 5 and for 10 minutes, with a change of level on the way: no error,
and the page process stayed between 273 and 338 MB, back to 289 after 6 minutes. WebGL objects stay the same in number.

Closing the game used to keep about 125 MB each time (SDL leaves nameless listeners on the page); the page now starts anew, and
four rounds of play end where they began (290 and 283 MB).

## The disc

USA v1.00, 437 MB of files, on the four cores of the test machine:

| | Chromium | Firefox | WebKit |
|---|---|---|---|
| Storage: packed copy | 340.8 MB (-22 %) | the same | the same |
| Storage: without a copy | none | none | none |
| Import, packed (6 s in Chromium when it was not) | 15 s | 36 s | 13 s |
| First check without a copy | 7 to 8 s | 8 s | 8 s |
| Play pressed to first picture, packed copy | 1.3 s | 1.7 s | - |
| Play pressed to first picture, from the image | 1.8 to 2.8 s | 2.4 s | - |

Playing castle from the image, 20 seconds needed 7 reads of 128 KB for the music, the slowest 7 ms (Firefox: 8 reads, 3 ms). The
sound in Chromium had no gaps beside the packed copy's (1 of 1275 samples silent, against 0 of 1291).

Packing more would gain little: the music is 227 MB of ADPCM, which deflate shrinks by 17 %. LZMA would save some 35 MB more
at several times the unpacking time.

## Download

| | Size | gzip |
|---|---|---|
| `NuWorld.wasm` | 5.6 MB | 2.1 MB |
| Everything | 5.9 MB | |

With SIMD off the headless build is 3 % smaller. The debug build's `.wasm` is 19.6 MB.

## Measuring again

```sh
cd web/tests
export NUWORLD_TEST_DATA=/path/to/data/disc
W=320 H=180 node calls.mjs jungle       # WebGL calls, uploads, processor time of the threads
node soak.mjs castle 300                # memory over five minutes
node soak.mjs castle 15 4               # memory over four rounds
build/web-release/nuworld-headless --data-dir DATA --level jungle --stepped --hardware-speed off --boot-check 1500
```
