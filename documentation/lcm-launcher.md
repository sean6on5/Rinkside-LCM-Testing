# Legacy Classic: our own launcher and Setup

This fork's launcher installs beside a normal RinkSide, shares nothing with it and never contacts its server.
It is RinkSide's launcher ([launcher-and-release.md](launcher-and-release.md) describes the shared code) with the
differences below. That page still describes RinkSide's own behaviour where the two differ.

## Where is ...

| Task | File |
|---|---|
| Name, folder names, the online switch | `launcher/core/src/brand.rs` |
| Refusing RinkSide's hosts | `launcher/core/src/http.rs`: `send`, `is_rinkside` |
| Always offline, no account | `launcher/core/src/config.rs`: `Config::for_brand` |
| Bringing the game up to the launcher's release | `launcher/core/src/updater.rs`: `apply_payload` |
| Setup: release on the end of its own file, silent mode | `launcher/setup/src/install.rs`, `main.rs` |
| Controller navigation (launcher and Setup) | `launcher/app/ui/pad.js` |
| Big screen (full screen, larger) | `launcher/app/src/app.rs`: `show_big_screen` |
| Hiding what needs a server | `data-online` in `launcher/app/ui/index.html`, `:root.no-server` in `styles.css` |
| Packaging | `tools/release/package_lcm.ps1`; Linux `tools/release/package_lcm_linux.py` |
| E2E and CI | `tools/e2e/lcm_launcher_test.mjs`, Linux `tools/e2e/lcm_launcher_linux_test.mjs`, `.github/workflows/lcm-launcher.yml` |

## What differs from RinkSide

| | RinkSide | Legacy Classic |
|---|---|---|
| Launcher, default folder | `RinkSide.exe`, `%LOCALAPPDATA%\Programs\RinkSide` | `LegacyClassic.exe`, `%LOCALAPPDATA%\Programs\Legacy Classic` |
| Settings and saves | `%APPDATA%\NHLLegacyOnline` | `%APPDATA%\LegacyClassic` |
| Updates | downloaded at every start | a newer Setup; the launcher then copies its payload onto the game at the next start |
| Rosters and pictures | the server's | the disc's, or a mod's |
| Online, accounts, crash uploads | yes | none; `NHL_MATCH_SERVER` is not set for the game |

- A game folder our installer made has a `.legacy-classic` file. The launcher uses only such folders, and the installer
  refuses to write into a RinkSide install.
- The installer takes an `.iso` or a folder with the game's files. From an install's folder it copies only what came off the
  disc (not `_compiled`, `_mods` or `mods`) and unpacks the archives itself.
- The launcher can still download vgmstream from GitHub, when a song is played on the Music page.
- In the game, the favourite-team schedule still reads the NHL's own API.

## Controller

D-pad or left stick moves to the nearest control, A presses, B goes back, LB/RB turn the pages, the right stick scrolls,
Start presses the page's big button. Input counts only while the window is in front, and only after every button was let go.
Windows' own file pickers and typing still need a mouse, touch or keyboard.

## Packaging

`package_lcm.ps1` makes `out\release-lcm\LegacyClassic-Setup-<version>.exe` from our game build, the programs
`launcher\build.ps1` makes (or CI's `launcher-programs` artifact), and the `payload` folder of an installed RinkSide (the archive
unpacker, ffmpeg, the tunables schema, the disc's hash). It uploads nothing. The mod is not in it: add its folder on the Mods page.

`LegacyClassic-Setup-<version>.exe --silent [--dir <folder>] [--no-shortcuts] [--no-open]` installs or updates with no window.
Setup is not code-signed, so SmartScreen warns the first time.

## Linux

The launcher, Setup and installer are Linux programs; the game is the same Windows program, run through Steam's newest Proton
or wine ([linux.md](linux.md), `launcher/core/src/runner.rs`). `LegacyClassic-Setup-<version>.AppImage` is Setup with the release on
its end, as on Windows. It installs to `~/.local/share/LegacyClassic/app`; settings and saves are in `~/.config/LegacyClassic`, the
game's prefix in `~/.local/share/LegacyClassic/prefix`.

1. `launcher/build-linux.sh` on Ubuntu 22.04 (the oldest glibc it should run on), or CI's `launcher-programs-linux` artifact.
2. `python tools/release/package_lcm_linux.py --windows-setup LegacyClassic-Setup-<version>.exe --linux-bin <those programs>`, on
   either system. The game build, its version and the rest of the payload come out of the Windows Setup, so package that first.
   The Visual C++ runtime is left out: Proton and wine bring their own.

quickbms.exe is a 32-bit program, so a system wine needs its 32-bit part (`wine32`) to install the game; Proton has it.

## E2E

`node tools/e2e/lcm_launcher_test.mjs launcher/target/release <run dir>` (Windows, needs rustc) packages two versions around a
stand-in game, then goes from Setup to an update in the real launcher window with a held controller. The failures it looks for are
listed at its top. It writes `result.txt` and `shot-*.png`. The older launcher rigs (`launcher_*_test.mjs`, `update_resume_test.ps1`)
test RinkSide's server features, which are off here.

`xvfb-run -a node tools/e2e/lcm_launcher_linux_test.mjs launcher/target/linux <run dir>` does the same on Linux with the packaged
AppImages, the system's wine and a stand-in Proton. It needs a recent wine (9; Ubuntu 24.04), and doesn't cover the real game under a real Proton.
