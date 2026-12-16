# Manifest per-image guest data

> A manifest is just a description of the Game version

> The format is similar to [TOMTL](https://en.wikipedia.org/wiki/TOML)

The address headers (`Addresses/*Addrs.hpp`), `GameRevision.hpp`, the PLT stub table
(`PltAutoRegister.cpp`), and the PLT dispatch stubs (`PltStubs.cpp`)
are **generated from the manifest** and must not be edited by hand.

## Automatic selection

Every `Manifest/*.manifest` is a candidate. The recompiler hashes the RPX and
picks the manifest whose `[identity]` matches it, so nothing hardcodes a
filename and a new version or region only needs a new manifest file:

```bash
SplatPortRecompiler recompile --rpx /path/to/code/Gambit.rpx -o build/splatport/generated/Gambit
SplatPortRecompiler manifest list --rpx /path/to/code/Gambit.rpx   # what matches this image?
SplatPortRecompiler manifest show --rpx /path/to/code/Gambit.rpx   # selected manifest
```

`--manifest <file>` forces one manifest, and `--manifest-dir <dir>` adds a
directory to the discovery roots (the working directory, its parents and the
executable directory are always searched). The CMake build accepts
`-DSPLATPORT_RPX=<image>` (or `-DSPLATPORT_MANIFEST=<file>`) and performs the same
selection before generating the address headers.

## Sections

| Section | Purpose |
|---|---|
| `[manifest]` | metadata: id, format, notes. |
| `[identity]` | title id, version, region, image size, image SHA-256, entry point. |
| `[modules]` | which header file each OS module's addresses are emitted into. |
| `[imports]` | `module!symbol = address [data]`, the PLT stub map. The `data` marker means a `.dimport_` slot holding a guest data address: it gets an `ADDR_` define but no PLT stub. |
| `[entries]` | guest entry points. `normal`/`force` are discovery hints; `force` bypasses the code-address validity check. `corroborate` is external analyzer evidence, used only when the RPX also proves a reference and a non-fallthrough separator. |
| `[hooks]` | `address = hook`, guest function entries that get an opt-in host-hook wrapper. |
| `[patches]` | `address = instruction`, applied to the guest code before recompilation. |

## Adding a version or a region

1. Copy the closest manifest and rename it, e.g. `Gambit_usa_v16.manifest`. No
   registration step is needed: every `*.manifest` in `Manifest/` is discovered
   automatically and selected by the image's `[identity]`.
2. Update `[identity]` (`title_id`, `title_version`, `region`, `image_size`,
   `image_sha256`, `entry_point`, SDA bases) from that image's `app.xml`/`cos.xml`.
3. Refresh `[imports]`, `[entries]` and `[hooks]` — imports are derived from the
   image's ELF symbol and relocation tables; entries and hooks are address
   metadata from an execution log or analyzer. Keep hook addresses in `[hooks]`
   so Setup needs only the manifest.
4. `SplatPortRecompiler manifest emit <file> --emit-dir build/splatport/generated/Manifest`.
5. Build.

No C++ change is required for either step, which is the whole point of the split.

## Entries and hooks

`[entries]` keeps every guest entry address in the manifest, so there is no
second boundary-address file to maintain:

```ini
[entries]
0x02043938 = normal       # validated discovery hint
0x028C1C60 = force        # hint in a coverage gap
0x0200C6F0 = corroborate  # analyzer evidence, checked against the RPX
```

`[hooks]` lists the guest functions that receive an opt-in host-hook wrapper.
Without a registered host hook, the wrapper calls the original guest body:

```ini
[hooks]
0x026227C8 = hook  # player motion object constructor
```

## Patches

`[patches]` replaces instructions in the guest image before the recompiler
analyzes it, so the generated C++ and the optional PPC fallback image both
contain the patched code. Each entry is a 4-byte-aligned guest address and the
modified PowerPC instruction:

```ini
[patches]
# Disable a comparison used by a gameplay check.
0x0261C918 = cmpwi r6, 1
# Force a function to return immediately.
0x0261CA10 = blr
```

The instruction is assembled by the recompiler. Common integer, branch,
load/store and floating-point forms are supported (`li`, `lis`, `mr`, `nop`,
`blr`, `b`/`bl`, `beq`/`bne`, `cmpwi`, `lwz`/`stw`, `rlwinm`, ...). Branch
targets are written as absolute guest addresses. Relative `b`/`bc` targets must
fit their displacement field; use `ba`/`bca` for an absolute branch, whose
target must fit the sign-extended LI/BD field. For anything the assembler does
not cover, `.word 0x...` inserts a raw instruction word.

An invalid patch fails the build with its address and operand error; nothing is
written partially. Run `SplatPortRecompiler manifest verify --manifest <file>` to assemble
all patches without recompiling the full image.

## Why the image hash is checked

The generated PLT table registers a stub for every address. If the addresses came
from a different build, those stubs land on the wrong functions and the port
returns wrong values **silently** instead of failing. `[identity]` exists so a
mismatch is an explicit error at build time.
