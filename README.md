<p align="center">
  <img src="assets/branding/nuworld-icon.svg" width="144" alt="NuWorld">
</p>

<h1 align="center">CrashWOC: NuWorld</h1>

<p align="center">
  A native port of <i>Crash Bandicoot: The Wrath of Cortex</i> (PS2) for Windows, Linux, macOS and Android
</p>

<p align="center">
  <a href="#download">Download</a> ·
  <a href="#first-startup">First startup</a> ·
  <a href="#settings">Settings</a> ·
  <a href="#movement-profiles">Movement profiles</a> ·
  <a href="#contributing">Contributing</a> ·
  <a href="#building">Building</a> ·
  <a href="https://discord.gg/kmCPpW4KvJ">Discord</a> ·
  <a href="https://github.com/denzi-gh/crashwoc-decomp-ps2">Decompilation</a>
</p>

<p align="center">
  <a href="https://github.com/denzi-gh/crashwoc-nuworld/releases"><img src="https://img.shields.io/endpoint?url=https%3A%2F%2Fdenzi.dev%2Fapi%2Fdownloads%2Fdenzi-gh%2Fcrashwoc-nuworld&style=flat-square" alt="downloads"></a>
  <a href="https://github.com/denzi-gh/crashwoc-nuworld/stargazers"><img src="https://img.shields.io/github/stars/denzi-gh/crashwoc-nuworld?style=flat-square&color=0084ff" alt="stars"></a>
  <a href="https://github.com/denzi-gh/crashwoc-nuworld/releases/latest"><img src="https://img.shields.io/github/v/release/denzi-gh/crashwoc-nuworld?style=flat-square&label=release" alt="release"></a>
  <img src="https://img.shields.io/badge/platform-Windows%20%7C%20Linux%20%7C%20macOS%20%7C%20Android-0084ff?style=flat-square" alt="platform">
  <a href="https://discord.gg/kmCPpW4KvJ"><img src="https://img.shields.io/badge/discord-join-5865F2?style=flat-square&logo=discord&logoColor=white" alt="discord"></a>
</p>

---

NuWorld is not an emulator or a static recomp. It runs the game's own code natively, rebuilt from the
[decompilation](https://github.com/denzi-gh/crashwoc-decomp-ps2). It contains no game data: you need your own copy
of the game.

| Region | Release | Version | Serial |
|---|---|---|---|
| PAL | Original | v1.03 | SLES-50386 |
| PAL | Platinum | v2.01 | SLES-50386 |
| USA | Original | v1.00 | SLUS-20238 |
| USA | Greatest Hits | v1.01 | SLUS-20238 |

## Features

- N. Hanced Movement for Crash, Coco and every vehicle, tunable in the game, or the original movement; profiles to
  save and share your tuning
- Native pause menu, options and level select in six languages
- 60 Hz on every disc, any aspect ratio, frame interpolation, draw distance up to 400 %
- Window, fullscreen and borderless, resolution scale, MSAA, enhanced gems and relics
- Remappable gamepad and keyboard, rumble, button prompts
- Touch controls on Android, second screen on the AYN Thor
- Autosave next to 100 manual slots, readable saves, import from and export to PCSX2 memory cards
- Air indicator, boss health, camera stability, longer time trial names, the loading minigame in the hub

## Download

Get the latest build from [Releases](https://github.com/denzi-gh/crashwoc-nuworld/releases/latest).

| Platform | Package | Start |
|---|---|---|
| Windows (x64) | `CrashWOC-NuWorld-v…-windows-x64.zip` | `NuWorld.exe` |
| Linux (x86_64) | `CrashWOC-NuWorld-v…-linux-x86_64.tar.gz` | `./NuWorld` |
| macOS (Apple Silicon) | `CrashWOC-NuWorld-v…-macos-arm64.dmg` | `NuWorld.app` in *Applications* |
| Android (ARM64) | `CrashWOC-NuWorld-v…-android-arm64.apk` | `NuWorld` |

- Windows: the exe is not signed, so Windows may warn about an unrecognised app: *More info*, then *Run anyway*.
- Linux: needs glibc 2.35 or newer (Ubuntu 22.04 or later) and OpenGL 3.3.
- macOS: needs macOS 14 or newer. Open the `.dmg` and drag NuWorld onto *Applications*; started from the disk image
  it cannot update itself (the `.zip` is the same app, for the updater). The app is not notarized, so macOS blocks its
  first start: *System Settings > Privacy & Security*, then *Open Anyway*.
- Android: needs Android 10 or newer and OpenGL ES 3.2. Allow installs from your browser or file manager when asked.

## First startup

On the first start NuWorld asks for your disc image (`.iso`, or `.bin`/`.cue`; on Android `.iso` or `.bin`), checks it
and imports it. After that the game starts right away.

### Data folder

Settings (`settings.toml`), saves, screenshots and the log (`nuworld.log`) are kept in

| | |
|---|---|
| Windows | `%APPDATA%\crashwoc-nuworld\` |
| Linux | `~/.local/share/crashwoc-nuworld/` (`$XDG_DATA_HOME`) |
| macOS | `~/Library/Application Support/crashwoc-nuworld/` |
| Android | *NuWorld* in the Files app |

## Settings

Video, audio, controls and gameplay are in the pause menu under *Options*.

| Key | |
|---|---|
| F1 | Menu: settings, gameplay, saves, N. Hanced Movement, help |
| F2 | Crash's movement (F3 to F10: Coco and the vehicles) |
| F11 | Fullscreen |
| F12 | Screenshot |
| Ctrl+V | Apply a copied movement profile |

On a Mac keyboard hold fn for the F keys. macOS keeps F11 for itself: Ctrl+Cmd+F toggles fullscreen. Cmd+V works too.

Changes are saved to `settings.toml`.

### Movement profiles

Tune your movement and share it as a profile: F1 > N. Hanced Movement > Profiles.

<p align="center">
  <img src="docs/images/movement-profiles.png" width="600" alt="The Profiles window">
</p>

- **Save** and **Load** your own profiles, **Copy** or **Export** them to share.
- **Copy** on a movement panel copies only that character.
- **Ctrl+V** in the game applies a copied profile. A Coco profile changes only Coco.
- **Drop** a profile file onto the window to import it.

<p align="center">
  <img src="docs/images/movement-profiles-apply.png" width="373" alt="Apply a copied profile">
  <img src="docs/images/movement-profiles-import.png" width="404" alt="Import a dropped profile">
</p>

## Feedback

Report bugs and suggest features with one of the
[forms](https://github.com/denzi-gh/crashwoc-nuworld/issues/new/choose). In the game, F1 > Help opens them and copies
your system info for the report. Updates are posted on [Discord](https://discord.gg/kmCPpW4KvJ).

## Contributing

Pull requests are welcome. Read [CONTRIBUTING.md](CONTRIBUTING.md) first: it covers the setup, where a change goes
and the rules for AI use. Everyone follows the [Code of Conduct](CODE_OF_CONDUCT.md).

## Building

Needs Clang, CMake 3.25+, Ninja and Python 3.11+. Platform details are in [CONTRIBUTING.md](CONTRIBUTING.md#setup).

```sh
git clone --recursive https://github.com/denzi-gh/crashwoc-nuworld.git
cd crashwoc-nuworld
cmake --preset release
cmake --build --preset release
```

The browser version: [README_WEB.md](README_WEB.md).

## Credits

- [Kenney](https://kenney.nl) Input Prompts (CC0)
- Atkinson Hyperlegible (SIL OFL)
- [SDL3](https://libsdl.org)
- [Dear ImGui](https://github.com/ocornut/imgui)
- SPU2 interpolation table and reverb filter from [PCSX2](https://pcsx2.net)

## License

GPL-3.0, see [LICENSE](LICENSE).

NuWorld is a fan project. It is not affiliated with or endorsed by Activision or Traveller's Tales.
