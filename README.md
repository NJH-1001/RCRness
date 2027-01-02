# RCRness

River City Ransom (USA, NES) as a native program for **Windows, macOS and Linux**, built on your own computer from your own cartridge image.

Version 0.2 is a complete rewrite on the cycle-accurate [NESRecomp](https://github.com/RetroPortingToolKit/nesrecomp) backend. The 0.1 sources are in [`archive/`](archive/), and all earlier [releases](https://github.com/NJH-1001/RCRness/releases) are still there.

## Get it

Download the setup app for your system from the [latest release](https://github.com/NJH-1001/RCRness/releases/latest):

| System | File |
|---|---|
| Windows 10 and 11, 64-bit | `RCRness-Setup.exe` |
| macOS, Apple Silicon | `RCRness-Setup-macOS-arm64.zip` |
| macOS, Intel | `RCRness-Setup-macOS-x86_64.zip` |
| Linux, x86-64 (glibc 2.35 or newer) | `RCRness-Setup-Linux-x86_64.tar.gz` |

1. Run it and choose your `River City Ransom (USA)` `.nes` file.
2. Setup checks the file, fetches the open-source build tools and builds the game. This needs an internet connection, about 2 GB of disk space and about 10 minutes on a recent computer.
3. The game starts. Next time, **Play Previous Build** starts it at once.

No game is included, and your file is never uploaded. Any good copy works, whatever its file header says: the game data must have CRC32 `E9C387EC`.

**Coming from 0.1:** run the new setup and choose **Rebuild** once. Save states from 0.1 do not carry over; the game's own passwords do.

**Updating from 0.2.0 or later:** run the new setup and choose **Rebuild** once. Your achievements, save states and settings come along.

### Good to know

- **Windows:** nothing is signed, so SmartScreen may ask. Microsoft Defender has also flagged locally built copies as soon as Netplay opened a network port. Check the download against `SHA256SUMS.txt`, and [report a false alarm](https://www.microsoft.com/en-us/wdsi/filesubmission) rather than turning Defender off.
- **macOS:** the app is not notarised. The first time, macOS refuses it; then allow it in System Settings, Privacy & Security, **Open Anyway**. Apple's Command Line Tools are needed, and setup opens their installer if they are missing. Homebrew is not needed.
- **Linux:** on Debian and Ubuntu, setup asks for your password to install the compilers and development packages. Elsewhere it lists what is missing.

## What it does

(Note: Everything that was not in the game originally should have an option to toggle it off.)

- **Steady picture:** no sprite flicker, no characters made of the wrong tiles, no slowdown, and motion at 60 pictures a second. The speed and physics of the game stay as they were.
- **Widescreen:** fit to screen, 16:9, 21:9 or 32:9, with the real street out to its ends. In the wider view people also hit, act and leave at the edges the console did not show. Off plays exactly like the console.
- **Enemy HP bars** with names and gangs, **damage numbers** and a **combo counter**.
- **48 achievements**, kept on your computer. They follow the RetroAchievements set; nothing is sent there.
- **Gang captains** (off by default): mini bosses who turn up in the street.
- **Cheats** (off by default): 13 of them, from unlimited health to moon jump.
- **Netplay with rollback** for two players, on a local network, by address or through the NESRecomp project's public lobby. Windows, macOS and Linux can play each other.
- **CRT filter** (off by default): Sony Trinitron and JVC, from MiSTer's presets.
- **HD-2D** (off by default, work in progress): the same game with real depth, sunlight and shadows. Time of day and weather can be added with a switch of their own. F9 switches back and forth.
- **Controllers** through SDL3, plugged in at any time. Jump and run can each have a button of their own.

`Esc` opens the menu in the game. Everything else is in [`play/README.txt`](play/README.txt), which is also in the folder of your build.

### How far it is tested

The real game was played by test programs through all 73 entrances at several widths, including the boss fights, and by hand on Windows. Netplay was tested between copies on one computer over a simulated bad line, also Linux against Windows, not yet over a real internet connection. On macOS the automatic builds only show that it builds, starts and draws; nobody has reported playing it there yet. Please [open an issue](https://github.com/NJH-1001/RCRness/issues) with the newest file from the `diagnostics` folder if something is wrong.

## Build it yourself

Windows needs Git; PowerShell does the rest:

```powershell
.\build.ps1 -Rom 'C:\path\to\River City Ransom (USA).nes'
```

macOS and Linux need Git, CMake 3.21, Ninja and a C and C++ compiler (Linux also the development packages listed as `APT` in `bootstrap/setup_unix.py`):

```sh
bash build.sh '/path/to/River City Ransom (USA).nes'
```

The result is in `build-public`. Both hand over to `build.cmake`, which fetches the engine, SDL3 and sdl2-compat at the versions in `pins.cmake`.

| Where | What |
|---|---|
| `src/rcr_scene.c` | the picture: whole sprites, motion, widescreen |
| `src/rcr_rules.c` | everything that changes play: cheats, captains, the reach of the wider view |
| `src/rcr_track.c`, `rcr_hud.c`, `rcr_ach.c`, `rcr_gallery.cpp` | fights and progress, bars and numbers, achievements |
| `src/rcr_crt.c` | the CRT filter |
| `game.toml` | where the code above hooks into the game |
| `patches/` | changes to the engine and its launcher |
| `bootstrap/` | the setup apps |
| `tools/` | packaging and the checks the automatic builds run |
| `archive/` | version 0.1 |

Two copies can play together when their sources are the same: the build hashes them, so no two players need the same executable.

## What is not here

No game, no code made from it, no saves and no captures, here or in a release. A finished build contains the game's code: **keep it to yourself**. See [PUBLIC_DISTRIBUTION.md](PUBLIC_DISTRIBUTION.md) and [NOTICE.md](NOTICE.md).

## Credits

For contributions to the project and feedback. I appreciate all you do in making RCRness happen and making it better:

**Gamemaster, MrHaSaN, EliParker, Saftle**

**[Matthew Stanley (mstan)](https://github.com/mstan)** contributed the [widescreen renderer](https://github.com/NJH-1001/RCRness/pull/1) of version 0.1 and makes [NESRecomp](https://github.com/RetroPortingToolKit/nesrecomp), the engine everything here runs on.

Everyone else whose work is in RCRness is in [CREDITS.txt](CREDITS.txt).
