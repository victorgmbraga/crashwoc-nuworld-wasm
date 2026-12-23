# Known issues of the web version

## Browsers

- **Linux WebKit (GTK, WPE) cannot draw the game**: it has no WebGL in workers. The page says so. Safari 17 and later has it, but
  has not been tried yet ([COMPATIBILITY.md](COMPATIBILITY.md)).
- **Private windows** may give no lasting storage, and in Firefox no service worker: there the page works only on hosts that
  send the headers, if at all. Not tested.
- **Safari deletes a site's storage** after seven days without a visit, unless the page is on the home screen. Export the saves.
- Firefox logs that the `try` instruction of WebAssembly is deprecated. The game's `longjmp` uses it; the new form needs
  browsers from 2025 on. Nothing fails.
- Chromium logs that `ScriptProcessorNode` is deprecated: SDL 3.4 plays sound through it.

## Behaviour

- **The first start of a level can stand still** while the browser builds the shaders. With a software GPU that was 8 seconds,
  once per browser profile.
- With less than 5 frames per second, a key pressed and released between two frames is lost.
- Closing the game reloads the page: SDL leaves listeners behind that would keep about 125 MB each time.
- Only one tab can use the data at a time.
- **Without a copy**, the disc file has to stay where it is and as it is. When it goes while the game runs, the page says so and the
  game has to be closed; what was not saved is lost. Firefox and Safari cannot remember a file and ask for it at each visit.
- The pictures lag up to two frames, so that Firefox does not queue seconds of them.

## Not in the web version

The updater, the level select's pictures (the desktop downloads them; here it shows numbers), Discord presence, overlays (mods)
picked on the page, wireframe in the debug view, crash report files and the
desktop's native file dialogs.

## Discs

A disc with damaged files plays only when the player says so: the page names the files, asks, and keeps a note on the home
screen. Levels that need these files may stop the game, look wrong or lack sounds. With more than 20 damaged files, a wrong
program file, or a file missing or of another size, the disc is refused. On the command line `--allow-damaged` with
`--import` does the same; the desktop's setup wizard still refuses such a disc.

The image these tests had is such a one: four of
its files (`LEVELS/A/WATER_R/WATER.GSC`, `WESTERN.TER`, `SNOW_B.GSC`, `SFX.DAT`) do not match USA v1.00. The tests of the
game ran on its files copied past that check; levels water, western and snow_b stop on it, on the desktop too, and the page then
says that the damaged files may be the reason.
