# Compatibility of the web version

On 2026-12-22, Debian 13, x86-64, no GPU (Mesa llvmpipe), with Playwright 1.66. **Run** means a test did it on that day.
Everything under *Not tested* is expected to work or not, and nothing more.

## Run

| | Chromium 160 | Firefox 162 | WebKit 27.2 (WPE) |
|---|---|---|---|
| Page starts, isolated | yes | yes | yes |
| A file that is no disc is refused, with the reason | yes | yes | yes |
| Only GET requests, to its own files | yes | yes | yes |
| Export and restore of the data | yes | yes | yes |
| A second tab is refused | yes | yes | yes |
| Offline (PWA), and on a host without the headers | yes | yes | not run: Playwright has no service workers there |
| The game runs to the title: threads, SIMD, storage | yes | yes | yes |
| A game that stops says why | yes | yes | yes |
| Picture | yes | yes | **no**: no WebGL in workers |
| Sound reaches the output | yes | yes | - |
| Keyboard, touch buttons, gamepad (simulated) | yes | yes | - |
| Volume; settings after a reload | yes | yes | - |
| Typed name, automatic save, loaded in a new session | yes | yes | - |
| Resize; stands still in a hidden tab | yes | yes | - |
| Full screen | yes | yes | - |
| Lost WebGL context comes back | yes | not run: the test cannot reach it | - |
| Pixels against the desktop | 45 frames, 3 levels: jungle and the hub the same, castle within 0.001 % | 30 frames, castle and jungle: the same as Chromium | - |
| Five and ten minutes of play | yes | not run | - |

Added on 2026-12-23, with a real 444 MB image. It has four damaged files, for which the page refused it then; the runs below used a private
copy of the page with those four hashes replaced (`web/tests/disc.spec.mjs`):

| | Chromium | Firefox | WebKit |
|---|---|---|---|
| Import, packed | yes | yes | yes |
| Level from the packed copy | yes | yes | - |
| Check and link without a copy; nothing of the disc stored | yes | yes | yes |
| Level from the image after the file is picked again | yes | yes | - |
| Level through a remembered handle | yes, with a handle of the page's own storage: a test cannot use the dialog | no such API | no such API |
| The file goes while the game runs: the page says so | yes, imitated | not run | not run |

With an undamaged PAL v2.01 image, and no changed page, all of these pass too. A copy of it with two files damaged is named so,
refused on Cancel, and linked and imported on "Use it anyway", in Chromium and Firefox. The image with four damaged files, unchanged,
plays castle in Chromium; water, western and snow_b stop with the reason.

After 200 and 600 vblanks of castle and jungle, the game's memory is the same but for addresses with loose files, packed files and
the image (WebAssembly in Node).

The game itself, WebAssembly against the desktop build:

- 72 C tests common to both, with a disc: the same result in every one (50 pass, 3 skipped; the 19 that fail need another disc or
  an undamaged one, and fail on the desktop too). Without a disc: 81 of 81.
- The state of the game at every vblank (`--state-hash`), 700 vblanks of each of 37 levels of an undamaged PAL v2.01: the same in
  every level with the original movement. With N. Hanced it is the same too once the desktop computes the jump table with the
  game's rounding; it computes it on the main thread, which rounds to nearest, so jumps can differ in the last bit.
- 37 levels run; water, western and snow_b stop on the damaged files.

Desktop: the Linux build passes 94 of 94 tests after the changes. Windows builds and passes its tests on
GitHub (2026-12-22, before the packed files); the game was not run there.

## Not tested

| | Why |
|---|---|
| Safari on macOS and iOS | no such machine. The page needs version 17 or later |
| Chrome and Firefox on Android; touch on a real screen | no device |
| A real GPU, and so real frame rates | the server has none |
| A physical gamepad, rumble | only the browser's Gamepad API, simulated |
| Edge, Opera, Brave | the same engine as Chromium |
| Cloudflare Pages, GitHub Pages, Netlify themselves | nothing was published. Their header behaviour was imitated locally; `web/nginx.conf` ran in a real Nginx |
| Import of PAL v1.03, USA v1.01 | no such image |
| The permission dialog of a remembered disc file; a `.bin` with its `.cue` without a copy | no test can press the dialog; no such image |
| A disc file on a phone, a network drive or a USB drive | no such device |
| Import of a save from a memory card image in the browser | no card image |
| Playing the game from start to end | |
