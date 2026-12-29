CrashWOC: NuWorld {version}
A native port of Crash Bandicoot: The Wrath of Cortex (PS2), built on its decompilation.
https://github.com/denzi-gh/crashwoc-nuworld

NuWorld contains no game data. You need your own disc image (.iso, or .bin/.cue) of the
PS2 game: PAL v1.03 or Platinum v2.01 (SLES-50386), USA v1.00 or Greatest Hits v1.01
(SLUS-20238).

Starting
  Windows: run NuWorld.exe. The exe is not signed, so Windows may warn about an
  unrecognised app: choose "More info", then "Run anyway".
  Linux: run ./NuWorld. Needs glibc 2.35 or newer (Ubuntu 22.04 or later) and OpenGL 3.3.
  macOS: Apple Silicon and macOS 14 or newer. Drag NuWorld from the .dmg (or NuWorld.app from
  the .zip) to Applications and start it there, or it cannot update itself. The app is not
  notarized, so macOS blocks its first start: open System Settings > Privacy & Security,
  scroll down to NuWorld and choose "Open Anyway".
  Android: install the .apk. Needs Android 10 or newer, ARM64 and OpenGL ES 3.2.
  On the first start NuWorld asks for the disc image, checks it and imports it.

Settings
  Video, audio, controls and gameplay are in the pause menu under Options.

Keys
  F1   menu: settings, saves, N. Hanced Movement, help
  F2   Crash's movement
  F11  fullscreen
  F12  screenshot
  On a Mac keyboard hold fn as well; Ctrl+Cmd+F is fullscreen there, macOS keeps F11.

Data folder (settings.toml, saves, screenshots, nuworld.log)
  Windows: %APPDATA%\crashwoc-nuworld\
  Linux:   ~/.local/share/crashwoc-nuworld/
  macOS:   ~/Library/Application Support/crashwoc-nuworld/
  Android: NuWorld in the Files app
  Portable: put an empty portable.txt next to the executable (macOS: next to
  NuWorld.app); the data then goes to user/ beside it.

Feedback and bugs
  F1 > Help in the game, or https://github.com/denzi-gh/crashwoc-nuworld/issues
  Discord: https://discord.gg/kmCPpW4KvJ

Linux app menu (optional)
  Copy NuWorld to ~/.local/bin/, nuworld.png to ~/.local/share/icons/hicolor/256x256/apps/
  and nuworld.desktop to ~/.local/share/applications/.

License
  GPL-3.0, see LICENSE.txt. Third-party licences: THIRD_PARTY_NOTICES.txt.
  NuWorld is a fan project and not affiliated with Activision or Traveller's Tales.
