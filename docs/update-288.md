# Experimental EUR / USA / JPN revision 288

Experimental build for the locally supplied EUR, USA, and JPN update RPX with SHA-256
`06684edefe90fea2de20430eb0e68500995980fef154caa88e4dcb59cdb7cd65`. Setup selects the
matching `Manifest/Gambit_v288.manifest` (EUR `WUP-P-AGMP`, `0005000E10176A00`),
`Manifest/Gambit_usa_v288.manifest` (USA `WUP-P-AGME`, `0005000E10176900`), or
`Manifest/Gambit_jpn_v288.manifest` (JPN `WUP-P-AGMJ`, `0005000E10162B00`) from the merged
ROM's executable and sibling `app.xml` / `meta/meta.xml`, so the build uses that image's import
addresses. The update is installed as a complete merged ROM, not as a second executable next to the
base game.

## Status and limits

- Experimental: expect crashes, graphical bugs and frame-rate drops. Tested on one PC (NVIDIA GPU) only.
- The game starts, completes the tutorial and reaches the plaza.
- The merged ROM contains the base v16 content overlaid by the update's content.
- No Nintendo files are added to the repository.
- Plaza game speed is regulated on revision 288 by `plaza_frame_rate.h` (PR-5): a measurement
  run gave about 59.9 logic steps/s between 35 and 60 FPS, with brief dips during loading.
- A message-broadcast loop guard (PR-6) fixes a freeze seen when touching the GamePad screen;
  confirmed in game.
- Tutorial enemy ink stamps are no longer dropped while their shaders compile on a cold pipeline
  cache (PR-7).

## Quick start

You need the base v16 dump and the update 288 dump (folders `code`, `content`, `meta`), Python 3,
the normal setup tools, and about 10 GB free. Do not use a save you cannot afford to reset.

1. Download and launch **SplatPC Builder**.
2. Either layer the update directly in SplatPC Builder's ROM step (**"Add update or mod..."**), or merge the two dumps first:
   ```bash
   python scripts/update_combinator.py --base "D:/Owned/Splatoon v16" --update "D:/Owned/Splatoon 288" --output "D:/Owned/Splatoon v288 combined"
   ```
   On Linux use `python3`. Add `--force` to replace an existing merged folder.
3. Select your ROM (or the merged folder) in **SplatPC Builder** and run the build.
4. Start `Game\Splatoon.exe` on Windows or `./Game/Splatoon` on Linux.

The merged folder is a normal Wii U dump structure, so SplatPC Builder builds it directly. The original
dumps are not modified. Keep the merged folder private; it contains Nintendo content.

## Reporting a problem

Say which step failed, your GPU, and the exact error text. Do not attach game content, dumps,
saves or generated files.

## Build

Windows needs Visual Studio 2022 (or 2026) C++ tools; Linux needs the packages listed in the README.
Both need Python 3. Update-combinator uses only the Python standard library and runs on either OS.

```bash
python scripts/update_combinator.py \
  --base "D:/Owned/Splatoon v16" \
  --update "D:/Owned/Splatoon 288" \
  --output "D:/Owned/Splatoon v288 combined"
```

The tool copies the base dump first and overlays the update dump. Original dumps are not changed.
It refuses to write into a non-empty folder unless `--force` is given. Then run SplatPC Builder on the merged
folder; SplatPC Builder reads the revision from the selected manifest and compiles the matching game.

## Validation

```bash
SplatPortRecompiler manifest verify --manifest Manifest/Gambit_v288.manifest
ctest --test-dir build/splatport --output-on-failure
```

`GameRevision.hpp` is generated from the selected manifest (`Manifest/*.manifest`) via `SplatPortRecompiler manifest emit` at build time and is not committed.

`SplatPortRecompiler` validates references, control flow, and separators before emitting discovered entries (`--discover-referenced-entries` opts into corroborated reference discovery; the base build default is unchanged). Configuring CMake with `-DSPLATPORT_BUILD_TESTS=ON` builds `SplatPortTests` covering manifest parsing, PPC decoding, and discovery rules.

## Source and private outputs

The update contains authored port code and address metadata only. `build/` and `Game/` are
ignored. Never commit RPX files, generated game C++, merged content, saves or diagnostics.
Existing third-party license notices are preserved.
