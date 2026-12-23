# NuWorld in the browser

The same game as the desktop version, compiled to WebAssembly: SDL3, WebGL 2, real threads.
A static page; nothing runs on the server and nothing the player picks leaves the device.
[WEB_PORT.md](WEB_PORT.md) says how it works inside.

## Playing

1. Open the page and give it your own copy of the PS2 game: an `.iso`, or a `.bin` with its `.cue`
   (USA v1.00 and v1.01, PAL v2.01: the same discs as on the desktop). There are two ways:
   - **Import disc…** checks the files and keeps a packed copy in the browser's private storage: 340 MB for USA v1.00
     (437 unpacked), about 390 for PAL. The disc image is not needed again.
   - **Play without copying…** checks the image once and then reads the game from it. It takes no space, but the file has to
     stay on the device. Chrome and Edge remember it and ask for permission; Firefox and Safari need it picked again each time the
     page is opened.
2. Press **Play**.

A disc that an older version of the page imported unpacked still works; import it again to have it packed.

| | Keyboard |
|---|---|
| Move | WASD or the arrows |
| Jump ✕ / crouch ○ / spin □ / △ | Space / C or K / E or J / F or I |
| L1, R1, L2, R2 | Q, left Shift, 1, 3 |
| Pause, Select | Enter or Esc, Tab |

Gamepads work after a button press. On a touch screen, buttons are drawn over the picture. Everything can be changed in
the game's own options. Move the mouse to the picture's top for the volume, full screen and close buttons.

**Saves and data** on the first screen exports saves, settings and profiles as a `.zip` with the same files as the desktop
version's data folder, takes such a `.zip` back, and imports a save from a PS2 memory card image. Browsers may delete a
site's storage when the disk is full, and Safari after seven days without a visit unless the page is on the home screen:
export what matters.

### Browsers

WebAssembly threads and SIMD, WebGL 2 from a worker, and the origin private file system are required:
Chrome or Edge 108, Firefox 111, Safari 17, or later. [docs/web/COMPATIBILITY.md](docs/web/COMPATIBILITY.md) has what was
tested and what was not.

## Building

Linux or macOS (Windows: in WSL), with git and Python 3.10 or later:

```sh
tools/web/setup.sh           # Emscripten 6.0.12, CMake, Ninja, libclang into .web-toolchain/, nothing outside the checkout
tools/web/build.sh           # build/web-release/web/
tools/web/build.sh debug     # build/web-debug/web/, with Emscripten's and WebGL's assertions
tools/web/serve.py           # http://localhost:8080/
```

`cmake --preset web-release` works too in a shell with `emsdk_env.sh` read. Options: `-DNUWORLD_WEB_SIMD=OFF`.

## Tests

```sh
tools/web/build.sh release all
.web-toolchain/venv/bin/ctest --test-dir build/web-release -j4      # the C tests, as WebAssembly in Node
cd web/tests && npm ci && npx playwright install
npx playwright test shell                                           # the page; no disc needed
NUWORLD_TEST_DATA=/path/to/data/disc npx playwright test      # and the game
NUWORLD_TEST_ISO=/path/to/disc.iso npx playwright test disc   # importing a real image, and playing from it
```

`NUWORLD_TEST_DATA` is the `disc` folder of a data folder with an imported disc, as for the desktop's tests; the C tests
use it too. The browsers' copies stay in `web/tests/out/`, which git ignores: delete it afterwards.
Firefox needs a display for WebGL (`HEADED=1`, with `xvfb-run` on a server).

The same frames can be compared between the versions, pixel by pixel:

```sh
printf 'frame 300: \n' > list.txt
build/release/NuWorld --data-dir DATA --level castle --capture list.txt --capture-dir desktop/castle
(cd web/tests && node capture.mjs chromium ../../web-pictures ../../list.txt castle)
tools/web/picture_diff.py desktop web-pictures
```

## Hosting

[web.yml](.github/workflows/web.yml) puts every push to `main` that passes its tests on GitHub Pages:
<https://victorgmbraga.github.io/crashwoc-nuworld-wasm/>. The site is the program alone, without game data.

Copy `build/web-release/web/` to any static host. Two things matter:

**HTTPS** (or `localhost`): browsers give threads, storage and service workers to secure pages only.

**Cross-origin isolation**, without which there are no threads:

```
Cross-Origin-Opener-Policy: same-origin
Cross-Origin-Embedder-Policy: require-corp
```

| Host | What to do |
|---|---|
| Cloudflare Pages, Netlify | Nothing: they read the `_headers` file in the folder. |
| GitHub Pages | Nothing: it cannot send the headers, so the page's service worker adds them. The first visit reloads once. It does not work where service workers are off (Firefox's private windows). |
| Nginx | [web/nginx.conf](web/nginx.conf) |
| This machine | `tools/web/serve.py`; `--no-isolation` behaves like GitHub Pages |

MIME types: `.wasm` must be `application/wasm` (else it is not compiled while it downloads), `.js` `text/javascript`,
`.webmanifest` `application/manifest+json`. Compress `.wasm` and `.js` (brotli or gzip).

Do not let a proxy or CDN rewrite the files, and never put a disc image or an imported `disc/` folder on the server: that
is not yours to distribute.

A new version is downloaded in the background, by its content's hash, and used from the next visit on.
