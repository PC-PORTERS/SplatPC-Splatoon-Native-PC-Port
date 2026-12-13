# Splatoon 1 🦑 PC Port

[![contributions - welcome](https://img.shields.io/badge/contributions-welcome-blue)](/CODE_OF_CONDUCT.md "Go to contributions doc")  [![OS - Linux](https://img.shields.io/badge/OS-Linux-blue?logo=linux&logoColor=white)](https://www.linux.org/ "Go to Linux homepage") [![OS - Windows](https://img.shields.io/badge/OS-Windows-blue?logo=windows&logoColor=white)](https://www.microsoft.com/ "Go to Microsoft homepage") [![Licence - Mozilla Public License 2.0](https://img.shields.io/badge/Licence-Mozilla_Public_License_2.0-2ea44f)](https://) [![CodeFactor](https://www.codefactor.io/repository/github/pc-porters/splatpc-splatoon-native-pc-port/badge/main)](https://www.codefactor.io/repository/github/pc-porters/splatpc-splatoon-native-pc-port/overview/main) [![Youtube - Demo](https://img.shields.io/badge/Youtube-Demo-FF0000?logo=youtube)](https://www.youtube.com/watch?v=TY3kYmz3RQM) [![Discord](https://img.shields.io/badge/Join-5865F2?style=flat&logo=discord&logoColor=white)](https://discord.gg/a3HkVuuufx)
## The original repo is https://github.com/ApfelTeeSaft/RebrewU , Our Splatoon 1 PC Port is simply a continuation of ApfelTeeSaft's RebrewU Project

> IF YOU WANT TO HELP US DM `sussy_0897` IN DISCORD OR START A FORK (PREFERABLY DM ME ON DISCORD SINCE U MIGHT GET ADDED TO OUR TEAM), **Follow Code of conduct.md**
> IF YOU POST ANYTHING RELATED TO OUR PORT ON TIKTOK TAG @nevesboy67 @77emul AND @splatoon1multiplayer

An unofficial native PC port of **Splatoon (Wii U)** for **Windows and Linux**, made by statically recompiling the game's code into a native program, with a Vulkan renderer.

> **This project contains no Nintendo code, assets or game files.** You need your own copy of the game, dumped from your own Wii U. The setup builds the port on your PC from your files.

> ⚠️ **Work in progress.** Expect graphical glitches, missing effects, stutter and crashes. You need **strong hardware** (see below). If something goes wrong, please [open an issue](https://github.com/NEVESYA/SPLATOON-1-PC-PORT/issues). Include your PC specs and the text from the setup window or a screenshot. **AMD GPU compatibility is experimental**; NVIDIA remains the tested baseline.

## Features

SplatPC is intentionally kept simple and faithful to the original Wii U game for **preservation** : no built-in visual overhauls or gameplay alterations. Extra features belong in separate mods.

- **The entire game works:** Boot, tutorial, Inkopolis Plaza, single-player (Octo Valley), Battle Dojo, and online multiplayer (v288).
- **Native PC controls:** Keyboard & mouse (direct mouse aiming), SDL3 controllers with gyro support, and full key/button rebinding.
- **Display & frame rate:** 30 / 60 / 120 / 180 FPS, optional 60 FPS Inkopolis Plaza, fullscreen/borderless, and VRR (G-Sync / FreeSync).
- **Online multiplayer:** Built-in `SplatPcServer` backend (plus offline mode) and in-game friends menu (`F4`).
- **Modding API & mod loader:** Standalone C/C++ plugin API (`SplatPortModSdk`) for external mods.
- **Optional local HD textures:** Real-ESRGAN upscaling via **SplatPC Builder** into `Game/textures` (built locally from textures dumped while playing).
- **Windows & Linux Builder:** Standalone graphical wizard (`SplatPC-Builder-Windows-x64.zip` / `SplatPC-Builder-x86_64.AppImage`) to compile the port locally from your own Wii U dump.

## Requirements

### Bare Minimum for Building (Recompiling)
- **OS:** 64-bit Windows 10/11 or 64-bit Linux
- **CPU:** 4-core x86_64 CPU *(fewer cores work, just much slower)*
- **RAM:** **8GB** *(with `ParallelJobs = 1` and swap/pagefile, expect slow builds, that's why we recommend 16GB)*
- **GPU:** None required to build
- **Storage:** **about 40GB** free temporary space during compilation
- **Software:** CMake ≥ 3.20 + C++20 compiler (MSVC / GCC / Clang) + your own Splatoon Wii U dump (`code`, `content`, `meta`)

---

### Bare Minimum for running the Game
- **OS:** 64-bit Windows 10/11 or 64-bit Linux
- **CPU:** 4-core x86_64 CPU *(for example Intel Core i3 8th gen / AMD Ryzen 3 2200G or newer)*
- **RAM:** **4GB**
- **GPU:** Any **Vulkan 1.3** GPU with updated drivers *(2 GB VRAM dGPU like GTX 950 / GTX 1050 / RX 460, or a Vulkan 1.3 iGPU like Intel Iris Xe / UHD or AMD Vega/RDNA)*
- **Storage:** **~6GB** free space *(for the built game and shader cache)*

## Installation

1. Download **SplatPC Builder** from the latest [Release](https://github.com/NEVESYA/SPLATOON-1-PC-PORT/releases):
   - **Windows:** **`SplatPC-Builder-Windows-x64.zip`** (unzip it, then run `SplatPC-Builder.exe`)
   - **Linux:** **`SplatPC-Builder-x86_64.AppImage`** (make it executable: `chmod +x SplatPC-Builder-x86_64.AppImage`)
2. Launch the builder and follow the wizard steps:
   - **Prerequisites:** Automatically checks for required tools and offers to install anything missing.
   - **Base ROM:** Select your official Splatoon v16 dump folder (`code`, `content`, `meta`).
   - **Updates & Mods:** Click **"Add update or mod..."** to layer an official update (e.g. v288) or resource mods.
   - **Configuration:** Set your player nickname, language, online options, frame rate, controls, and output destination folder.
   - **Build:** Click **Build** and let the tool compile your game. If it fails, attach `build/build.log` (in the builder's work folder) to your issue.
3. Play: Launch **`Splatoon.exe`** (Windows) or **`./Splatoon`** (Linux) in your output directory.

> **Updating:** When a new release comes out, simply download the new builder from Releases and run it again. Your saves (`save/`) and shader cache are always preserved.

> **RecompLauncher:** Started from [RecompLauncher](https://recomplauncher.com), the game, its saves, `settings.ini` and caches are kept in the launcher's data folder for it (`recompdata/Game` in the game's folder), on Windows and Linux.

---

### Optional: HD textures

Upscales textures captured during gameplay using Real-ESRGAN into `textures/`.
- **SplatPC Builder** detects compatible NVIDIA GPUs and automatically activates HD texturing (CUDA acceleration). Play the game to capture textures into `texture-dump/`, then click **"Upscale Dumped Textures to HD (Real-ESRGAN)"** in the builder.

---

## Updates & Mods

Official game updates (such as EUR revision 288) and resource mods are handled directly in **SplatPC Builder**:

1. In the builder's ROM step, select your base Splatoon v16 dump folder.
2. Click **"Add update or mod..."**:
   - **For Updates (e.g. revision 288):** Select your dumped update folder. The builder automatically detects official updates and pairs them with the matching manifest (`Gambit_v288.manifest`).
   - **For Resource Mods:** Mods modifying game resources (custom textures, audio, models, or UI inside `content/` and `meta/`) can also be added as overlay layers in the exact same way.
3. Proceed with the wizard and build. The builder layers and merges everything automatically during compilation without modifying your original files.

> **Note:** **Update-combinator** (`scripts/update_combinator.py`) can also be used as a standalone script to manually merge dumps (see [docs/update-288.md](docs/update-288.md)).

## Controls

**Esc** (or the touchpad button of a PlayStation controller) opens the port's settings menu (ImGui): display options (fullscreen, borderless, 16:9 aspect lock, G-Sync / FreeSync, 120/180 FPS interpolation, anisotropic filtering, performance overlay, ImGui scale), controls & keybinds (direct mouse aim, gyro on/off and sensitivities, disable automatic downward camera tilt, volume, controller rumble, and full keyboard/mouse & controller rebinding), plus Amiibo, Online Account, Friends, and Mods (when mods are installed). The game keeps running but gets no input while the menu is open. Choices are saved in `settings.ini` next to the game executable (`Splatoon.exe` / `Splatoon`); an environment variable that is set (for example `SPLATPORT_PLAZA_60FPS`, `SPLATPORT_GYRO`, `SPLATPORT_FRAME_RATE`) still wins over the file.

Controllers (Xbox, PlayStation or any SDL3 controller): buttons are mapped by position, like on the Wii U GamePad. The right stick controls the camera.

The tutorial keeps its original camera behavior, controlled with the **right stick or mouse**. Outside the tutorial, including the plaza, the port applies **neutral camera sensitivity (0)** automatically and uses the motion-control setting stored in your save (change it in the game options). It saves only the sensitivity and the updated checksum; progress, character data, camera inversion and other settings are preserved. The first edited save is backed up as `save.dat.before-control-defaults`. A new save is still created by the game normally.

Keyboard and mouse (default layout, rebindable in the menu):

| Input | Action |
|---|---|
| W A S D | Move |
| Mouse | Aim / camera |
| Left click | Shoot (ZR) |
| Right click | Squid form (ZL) |
| Space | Jump (X) |
| Q | Sub weapon |
| E | Special |
| F | Map (+) |
| G | Options (−) |
| Esc | Settings menu |
| H | Home |
| Tab | GamePad view (the mouse becomes the touch screen) |
| F3 | Show/hide the performance overlay (FPS, frame time, 1% low, frame-time graph, waits, RAM, shader compiles and diagnostics) |
| F4 | Open/close the Friends menu |
| F11 | Toggle fullscreen |
| F12 | Save a screenshot |

## Why this project is legal

This project follows the same approach as other recompilation and decompilation projects:

- **No Nintendo material is in this repository.** There is no game code, no generated code, no textures, models, sounds, fonts, keys or firmware. It contains only original source code (the recompiler and the runtime) and open-source libraries under their own licenses (see `LICENSES/`).
- **You supply the game.** The port only works with a copy that you dumped yourself from a console and a game you own. The setup refuses unknown files.
- **The conversion happens on your own PC.** The recompiled code is created locally from your dump and is never uploaded or shared by this project.
- **Interoperability.** The runtime re-implements the Wii U system services (Cafe OS) in original code, so your game runs natively on your PC. This is the same kind of interoperability work that emulators like Cemu do.

Do not share your game files or the generated `build` folder. This explanation is not legal advice, and laws differ between countries. Only use games you legally own.

## How the port works

```mermaid
graph LR

GAMEORIGINAL[Original game ROM] --> STATIC(Static Recompilation, fork of RebrewU in C++) --> TARGET[Final, native build]

CustomRuntime[Native Cafe OS runtime.] --> STATIC

Renderer[Differents backend to convert GX2 calls to other graphicals api] --> STATIC

ShaderCache[Shader cache AOT Generator] --> Renderer

CemuShader[Cemu Shader converter] --> Renderer

CemuShader --> ShaderCache

```

## Credits and licenses

Built with RebrewU (static recompiler), a Latte shader decompiler adapted from [Cemu](https://github.com/cemu-project/Cemu) (MPL-2.0), SDL3, glslang, volk, Vulkan-Headers, zlib, curl, miniaudio and nlohmann/json. Automatic replacement fonts are Noto Sans JP/SC/KR/TC Medium by Adobe, distributed with Cemu under SIL OFL 1.1. License texts are in `LICENSES/` and next to their sources.

*Splatoon is a trademark of Nintendo. This project is not affiliated with or endorsed by Nintendo.*
