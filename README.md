# Splatoon 1 🦑 PC Port

[![contributions - welcome](https://img.shields.io/badge/contributions-welcome-blue)](/CODE_OF_CONDUCT.md "Go to contributions doc")  [![OS - Linux](https://img.shields.io/badge/OS-Linux-blue?logo=linux&logoColor=white)](https://www.linux.org/ "Go to Linux homepage") [![OS - Windows](https://img.shields.io/badge/OS-Windows-blue?logo=windows&logoColor=white)](https://www.microsoft.com/ "Go to Microsoft homepage") [![Licence - Mozilla Public License 2.0](https://img.shields.io/badge/Licence-Mozilla_Public_License_2.0-2ea44f)](https://) [![CodeFactor](https://www.codefactor.io/repository/github/pc-porters/splatpc-splatoon-native-pc-port/badge/main)](https://www.codefactor.io/repository/github/pc-porters/splatpc-splatoon-native-pc-port/overview/main) [![Youtube - Demo](https://img.shields.io/badge/Youtube-Demo-FF0000?logo=youtube)](https://www.youtube.com/watch?v=TY3kYmz3RQM) [![Discord](https://img.shields.io/badge/Join-5865F2?style=flat&logo=discord&logoColor=white)](https://discord.gg/a3HkVuuufx)
## The original repo is https://github.com/ApfelTeeSaft/RebrewU , Our Splatoon 1 PC Port is simply a continuation of ApfelTeeSaft's RebrewU Project

> IF YOU WANT TO HELP US DM `sussy_0897` IN DISCORD OR START A FORK (PREFERABLY DM ME ON DISCORD SINCE U MIGHT GET ADDED TO OUR TEAM), **Follow Code of conduct.md**
> IF YOU POST ANYTHING RELATED TO OUR PORT ON TIKTOK TAG @nevesboy67 @77emul AND @splatoon1multiplayer

An unofficial native PC port of **Splatoon (Wii U)** for **Windows and Linux**, made by statically recompiling the game's code into a native program, with a Vulkan renderer.

> **This project contains no Nintendo code, assets or game files.** You need your own copy of the game, dumped from your own Wii U. The setup builds the port on your PC from your files.

> ⚠️ **Work in progress.** Expect graphical glitches, missing effects, stutter and crashes. You need **strong hardware** (see below). If something goes wrong, please [open an issue](https://github.com/NEVESYA/SPLATOON-1-PC-PORT/issues). Include your PC specs and the text from the setup window or a screenshot. **AMD GPU compatibility is experimental**; NVIDIA remains the tested baseline.

## Features

- A complete mod loader and modding api

**HD textures (optional, built on your PC)**
- **SplatPC Builder** upscales the textures you saw while playing with Real-ESRGAN into `Game/textures`; nothing is downloaded or shared

**Releases for Windows and Linux**
- The [Releases page](https://github.com/NEVESYA/SPLATOON-1-PC-PORT/releases) provides standalone graphical builder tools for each release:
  - **`SplatPC-Builder-Windows-x64.zip`** for Windows (unzip it and run `SplatPC-Builder.exe`)
  - **`SplatPC-Builder-x86_64.AppImage`** for Linux
  Simply download the builder tool from the release, follow the wizard steps, and build your game without dealing with manual scripts.

**Settings menu (Esc / controller touchpad)**
- Render resolution, Plaza 60 FPS on/off, frame rate (30 / 60 / 120 / 180), G-Sync / FreeSync, fullscreen, performance overlay
- **Graphics preset (experimental):** Original (the clean game at 60 FPS, the default), Balanced, Realistic, Cinematic; pages for graphics, weather & time, camera & mouse, and cinema/photo/hacks, with a help line for every option
- Gyro on/off, gyro and mouse sensitivity, invert gyro, volume
- Rebind every button for keyboard/mouse and controller
- HOME moved from Esc to H

**Performance**
- Plaza runs at 60 FPS with normal game speed (keeps NPCs)
- New frame rates in the menu (experimental): 120 and 180 FPS with real extra frames between game steps (180 outside the plaza), 30 FPS for weak PCs; game speed stays normal in all
- Fewer shader stutters, faster rendering in levels

---

**Online server:** pick the SplatPC community server, [Protarium Network](https://protarium.online) or your own in the builder settings.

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
- **RAM:** **8GB**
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
   - **Configuration:** Set your initial graphics preset, resolution, and output destination folder.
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

**Esc** (or the touchpad button of a PlayStation controller) opens the port's settings menu (ImGui): render resolution (applies at the next start), the graphics preset, plaza 60 FPS on/off, frame rate, G-Sync / FreeSync, fullscreen, performance overlay, controller gyro on/off, gyro sensitivity, inverted gyro up/down, mouse sensitivity, volume and quit. Two pages show and rebind every GamePad input for keyboard & mouse and for the controller: select a row, press Enter/Cross, then the new key or button (a key already in use swaps with the old one; Delete/Square clears; "Reset to defaults" restores the layout below). The game keeps running but gets no input while the menu is open. Choices are saved in `settings.ini` next to the game executable (`Splatoon.exe` / `Splatoon`); an environment variable that is set (for example `SPLATPORT_PLAZA_60FPS`, `SPLATPORT_GYRO`, `SPLATPORT_RENDER_RESOLUTION`) still wins over the file.

**Graphics (experimental).** The default is the original look at 60 FPS. The *Graphics preset* turns on the new lighting: the game's own lights follow a time of day (sunrise, sunset, night with moon and stars) and the weather (clear, overcast, rain, thunderstorm, after the rain, or live), a physically based sky with volumetric clouds and light shafts, contact shadows, ambient occlusion, bloom, edge smoothing and colour controls. This runs in the plaza, Octo Valley and the tutorial; story levels keep their own sky and lights and get the picture effects only. The *Camera & mouse* page has direct PC mouse aiming (needs the game's Motion Controls on), field of view, camera distance/height and a camera wiggle. *Cinema, photo & hacks* hides the HUD and frees the camera (mouse to look, WASD to fly, Space/Ctrl up/down, Shift faster, F7 back), takes photos (**F12**, saved to `Screenshots`), and saves/restores camera spots and character spawn points. Every new effect has an environment switch back to the original behaviour (see `docs/performance.md`).

Controllers (Xbox, PlayStation or any SDL2 controller): buttons are mapped by position, like on the Wii U GamePad. The right stick controls the camera.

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
| Tab | GamePad view (the mouse becomes the touch screen) NOT WORKING YET|
| F3 | Show/hide the debug overlay (ImGui windows: FPS, frame time, 1% low, frame-time graph, waits, RAM, shader compiles and diagnostics). |
| F8 / F9 | Start/stop an extended diagnostic recording / save a diagnostic snapshot to `Game/Diagnostics` |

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

Built with RebrewU (static recompiler), a Latte shader decompiler adapted from [Cemu](https://github.com/cemu-project/Cemu) (MPL-2.0), SDL2, glslang, volk, Vulkan-Headers, zlib, curl, miniaudio and nlohmann/json. Automatic replacement fonts are Noto Sans JP/SC/KR/TC Medium by Adobe, distributed with Cemu under SIL OFL 1.1. License texts are in `LICENSES/` and next to their sources.

*Splatoon is a trademark of Nintendo. This project is not affiliated with or endorsed by Nintendo.*
