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
| Pixels against the desktop | 30 frames, 5 levels: 0 differ | 15 frames, 3 levels: 0 differ (before the last optimisations) | - |
| Five and ten minutes of play | yes | not run | - |

Import of a real image, in Chromium only: the 444 MB file is read in place and refused at its damaged file. With the four
hashes replaced in a private copy of the page, it is imported whole in 6 seconds.

The game itself, WebAssembly against the desktop build:

- 72 C tests common to both, with a disc: the same result in every one (50 pass, 3 skipped; the 19 that fail need another disc or
  an undamaged one, and fail on the desktop too). Without a disc: 75 of 75.
- The game's memory after up to 2000 vblanks is the same, byte by byte but for addresses, in 13 of 14 levels; farm differs
  because the original reads memory it never set.
- 37 levels run; water, western and snow_b stop on the damaged files.

Desktop: the Linux build passes 87 of 87 tests after the changes. **Windows was not built.**

## Not tested

| | Why |
|---|---|
| Safari on macOS and iOS | no such machine. The page needs version 17 or later |
| Chrome and Firefox on Android; touch on a real screen | no device |
| A real GPU, and so real frame rates | the server has none |
| A physical gamepad, rumble | only the browser's Gamepad API, simulated |
| Edge, Opera, Brave | the same engine as Chromium |
| Cloudflare Pages, GitHub Pages, Netlify themselves | nothing was published. Their header behaviour was imitated locally; `web/nginx.conf` ran in a real Nginx |
| The GitHub workflow | it has never run on GitHub. Its build and C tests were repeated in a clean copy with an empty environment |
| Import of an undamaged disc; PAL v2.01, USA v1.01 | no such image |
| Import of a save from a memory card image in the browser | no card image |
| Playing the game from start to end | |
