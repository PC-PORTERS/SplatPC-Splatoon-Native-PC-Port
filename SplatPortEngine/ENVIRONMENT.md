# Environment variables

Reference for every environment variable read by SplatPortEngine at runtime.

All variables are read through `SplatPortEngine::Utils` (`GetEnv`, `IsEnv`, `GetEnvFlag`) and cached on first use,
so a change requires restarting the game. Values set in the environment win over `settings.ini` (for the settings
they cover). The parsing convention differs per variable:

- `GetEnvFlag` variables are enabled only by `1`, `true`, `on` or `yes` (any case); anything else is off.
- Several flags are parsed locally as "first character is not `0`", so any non-zero value enables them.
- `IsEnv` variables are enabled by any non-empty value.

Each row below states the accepted values, so the exact spelling matters only where it is listed.

```bash
# Linux
SPLATPORT_LOG_LEVEL=debug ./Splatoon

# Windows (cmd)
set SPLATPORT_LOG_LEVEL=debug && Splatoon.exe
```

> The names below are the ones the code actually reads. `SPLATPORT_DETILE_WORKERS` is a fallback read only after
> `SPLAT_DETILE_WORKERS`, which keeps priority.

## Paths and files

| Variable | Values / Default | Description |
| --- | --- | --- |
| `SPLATPORT_CONTENT_DIR` | `<exe>/content` | Game content root (SARC/`content` folder). Falls back to `<exe>/Game/content`, `content`, `Game/content`. |
| `SPLATPORT_SAVE_DIR` | `<exe>/save` | Save root, used for `save.dat` and replays. |
| `SPLATPORT_MODS_DIR` | `<exe>/mods` | Directory of native mods (`*.dll`, `*.so`). |
| `SPLATPORT_MLC_DIR` | `<exe>/mlc01` | Guest MLC (`/vol/storage_mlc01`) root. |
| `SPLATPORT_SYSTEM_MLC_DIR` | falls back to `SPLATPORT_MLC_DIR` | System MLC root, used to load the shared fonts. |
| `SPLATPORT_BOSS_DIR` | `<settings dir>/boss` | BOSS task storage root. |
| `SPLATPORT_FRIENDS_DIR` | `<settings dir>/friends` | Friends/relay files; unset uses the online settings folder. |
| `SPLATPORT_INTEGRITY_ROOT` | auto-detected | Root containing `scripts/integrity-manifest.txt` for the install attestation. |
| `SPLATPORT_TITLE_METADATA` | `<content>/../meta/meta.xml` | `meta.xml` used for the console region profile. |
| `SPLATPORT_LOADING_IMAGE` | `meta/bootTvTex.tga` | TGA shown on the loading splash. |
| `SPLATPORT_NO_MODS` | off | `1`/`true`/`on`/`yes` disables loading of all native mods. |
| `SPLATPORT_MANIFEST_DIR` | `Manifest/` | Extra manifest search root for `SplatPortRecompiler manifest` (same name as the CMake cache variable). |

## Console profile

| Variable | Values / Default | Description |
| --- | --- | --- |
| `SPLATPORT_CONSOLE_REGION` | `EUR`, `USA`, `JPN` | Overrides the console region instead of reading it from `meta.xml`. |
| `SPLATPORT_CONSOLE_LANGUAGE` | settings key `language` | Uc system language scalar. |
| `SPLATPORT_COUNTRY_REGISTRATION` | `255` | Uc country registration scalar. |

## Logging and diagnostics

| Variable | Values / Default | Description |
| --- | --- | --- |
| `SPLATPORT_LOG_LEVEL` | `debug`, `info` (default), `warning`, `error`, `fatal`, `off` | Minimum level written to stderr. |
| `SPLATPORT_COLOR` | `0` disables, anything else enables | Forces ANSI colours on or off. |
| `NO_COLOR` | unset | Standard convention: set to disable colours. |
| `SPLATPORT_MEM_TRACE` | off | Logs every guest heap allocation/free with the caller `lr`. |
| `SPLATPORT_MUTEX_WATCH` | off | Reports guest mutex waits longer than 3 s. |
| `SPLATPORT_SLEEP_TRACE` | `<file>` | Writes per-call-chain total sleep time to the file. |
| `SPLATPORT_NET_TRACE` | `<file>` | Writes the nsysnet socket trace and enables the revision-288 error probe hooks. |
| `SPLATPORT_NET_PROBE` | comma-separated guest addresses | Guest functions probed into the net trace (requires `SPLATPORT_NET_TRACE`). |
| `SPLATPORT_WEATHER_LOG` | off | Camera-hook debug logging in the cinema camera mod. |
| `SPLATPORT_ANIM_LOG` | `<file>` | Player animation trace from the idle look-around mod. |
| `SPLAT_PERF` | `<file>` | Appends GX2 renderer performance samples to the file. |
| `SPLATPORT_STOP_ON_UNHANDLED` | off | Any non-empty value stops on an unknown guest jump target instead of logging and continuing. |

## Display, renderer and GPU

| Variable | Values / Default | Description |
| --- | --- | --- |
| `SPLATPORT_RENDER_RESOLUTION` | `1080p`, `1440p`, `WIDTHxHEIGHT` | Internal render target; default 1280x720. |
| `SPLAT_GPU` | device index or name substring | Selects the Vulkan physical device. |
| `SPLAT_VK_VALIDATION` | `1`, `sync` / `2` | Enables the Khronos validation layer; `sync` also enables synchronization validation. |
| `SPLAT_VK_PRESENT_MODE` | `immediate`, `mailbox` | Forces the swapchain present mode when the driver supports it. |
| `SPLATPORT_VK_CACHE_DIR` | `<runtime>/shader_cache` | Shader cache directory. |
| `SPLATPORT_WARM_ALL` | off | `1`/`true`/`on`/`yes` preloads the whole AOT shader warm list at boot (needs lots of RAM). Default preloads only the programs referenced by the recorded warm pipelines and loads the rest on demand. |
| `SPLATPORT_WARM_PROGRAMS` | auto | Max shader programs prelinked at boot when `SPLATPORT_WARM_ALL` is off (`0` disables bulk preload, fully on demand). Auto keeps every program needed by a recorded warm pipeline (512 minimum, 8192 maximum) so warmed pipelines are still created at boot. |
| `SPLATPORT_OVERLAY_CURSOR` | off | `1` shows the mouse cursor for the ImGui overlay. |
| `SPLATPORT_FRAME_PACING` | `0`, `vsync`, anything else = adaptive | `0` disables flip pacing, `vsync` uses console-strict flips, adaptive holds 30 FPS in heavy scenes. |
| `SPLATPORT_CONTEXT_STATE_SYNC` | off | `1` applies `GX2SetContextState` synchronously instead of queuing it. |
| `SPLAT_TEXTURE_DUMP` | off | Directory where used textures are dumped as DDS (feeds the HD texture builder). |
| `SPLAT_TEXTURE_PACK` | `<exe>/textures` | Directory of replacement DDS textures. |
| `SPLAT_DETILE_WORKERS` | `3` (capped at cores − 1) | Worker threads used to detile textures. Falls back to `SPLATPORT_DETILE_WORKERS`. |
| `SPLAT_WRITE_WATCH_DISABLE` | off | `1`/`true`/`on`/`yes` disables guest write tracking (correct but much slower). |
| `SPLAT_WRITE_WATCH_WINDOW` | `16` (power of two) | Pages per write-watch window on Windows. |
| `SPLAT_WRITE_WATCH_REUSE` | on | `0` disables write-watch window reuse. |

## Input, camera and settings

| Variable | Values / Default | Description |
| --- | --- | --- |
| `SPLATPORT_FRAME_RATE` | `30`, `60`, `120`, `180` | Overrides the frame rate saved in `settings.ini`. |
| `SPLATPORT_FPS_OVERLAY` | from `settings.ini` | `0` hides the performance overlay, any other value shows it. |
| `SPLATPORT_SIMPLE_OVERLAY` | from `settings.ini` | `0`/`1`: chrome-less overlay style. |
| `SPLATPORT_GYRO` | from `settings.ini` | `0` disables controller gyro. |
| `SPLATPORT_GYRO_REST_PITCH` | `-24.5` (range −80..80) | Rest pitch applied after `VPADSetGyroDirection`. |
| `SPLATPORT_STICK_GYRO_YAW` | off | `1`/`true`/`on`/`yes`: right stick yaw drives gyro yaw. |
| `SPLATPORT_STICK_GYRO_PITCH` | off | `1`/`true`/`on`/`yes`: right stick pitch drives gyro pitch even with physical gyro. |
| `SPLATPORT_GYRO_INVERT_YAW` | off | `1`/`true`/`on`/`yes`: inverts gyro yaw. |
| `SPLATPORT_RUMBLE` | from `settings.ini` | `0`/`1` forces rumble off/on. |
| `SPLATPORT_AUTO_INPUT` | off | Any non-empty value plays a scripted demo input sequence (diagnostics). |
| `SPLATPORT_BENCHMARK_ACTIONS` | off | Any non-empty value replaces scripted input with benchmark actions in scene type 6. |
| `SPLATPORT_INPUT_SCRIPT` | unset | Reserved input-script path; scripted playback is currently a stub. |
| `SPLATPORT_CAMERA_FOV` | menu value (40..90) | Camera field of view at start. |
| `SPLATPORT_CAMERA_DISTANCE` | menu value (50..250) | Camera distance at start. |
| `SPLATPORT_CAMERA_HEIGHT` | menu value (−20..60) | Camera height at start. |
| `SPLATPORT_CINEMA` | off | `1` starts in cinema mode with the free camera active. |
| `SPLATPORT_CAMERA_HOOK` | on | `0` disables all cinema-camera hooks. |
| `SPLATPORT_CAMERA_HOOK_288` | on | `0` disables the revision-288 look-at hook only. |
| `SPLATPORT_FLY_TEST` | off | `1`/`2` force the free camera in the plaza for testing. |
| `SPLATPORT_SPAWN_TEST` | off | Swap count at which the spawn diagnostic runs. |

## Audio

| Variable | Values / Default | Description |
| --- | --- | --- |
| `SPLATPORT_AUDIO_DEVICE` | from `audio_device.cfg` | Playback device name; startup fails if it is unavailable. |
| `SPLATPORT_AUDIO_MUTE` | `0` | `1` mutes the host output while the mixer keeps running. |
| `SPLATPORT_AX_FILTERS` | on | `0` disables the AX biquad/low-pass voice filters. |

## Emulation core

| Variable | Values / Default | Description |
| --- | --- | --- |
| `SPLATPORT_PAIRED_INLINE` | on | `0` restores the per-op paired-single interpreter instead of inlined code. |
| `SPLATPORT_STRICT_RESERVATIONS` | off | Non-zero enables strict `lwarx`/`stwcx.` reservation invalidation. |
| `SPLATPORT_HOST_SPIN` | `full` on ≥8 CPUs, else `50` | Spin cap in microseconds before sleeping, or `full` to never sleep. |

## Online

| Variable | Values / Default | Description |
| --- | --- | --- |
| `SPLATPORT_OFFLINE` | off | `1`/`true`/`on`/`yes` forces offline mode for the session. |
| `SPLATPORT_ONLINE_SERVER` | `online_server` setting, else the public server | Game server as `host:port`. |
| `SPLATPORT_ONLINE_ACCOUNT` | `online_account` setting | Account service URL (must be `https://`). |
| `SPLATPORT_ONLINE_REGISTER` | `online_register` setting, else the public register URL | Registration/social URL. |
| `SPLATPORT_ONLINE_BOSS` | `online_boss` setting | HTTPS base URL for BOSS content refresh. |
| `SPLATPORT_ONLINE_NNCS1` | `online_nncs1` setting | IP announced for `nncs1.app.nintendowifi.net`. |
| `SPLATPORT_ONLINE_NNCS2` | `online_nncs2` setting | IP announced for `nncs2.app.nintendowifi.net`. |
| `SPLATPORT_AC_CONNECT` | unset | `ok` forces `nn_ac::Connect` to succeed. |
| `SPLATPORT_NEX_TOKEN` | unset | `stub` makes NEX token acquisition return without a token. |
| `SPLATPORT_PSEUDO` | `pseudo` setting | Display pseudo used for login and relay. |
| `SPLATPORT_PLAYER_NAME` | `player_name` setting | Offline player name; also the login pseudo fallback. |
| `SPLATPORT_MII_NAME` | `player_name` setting | Legacy alias for the offline Mii name. |
| `SPLATPORT_SOCIAL_URL` | derived | Social/relay URL; when set, login is considered already done. |
| `SPLATPORT_DNS_OVERRIDE` | derived | Literal `nncs1=ip,nncs2=ip` DNS override string. |
| `SPLATPORT_PEERS` | unset | Comma-separated IPs added to the announced peer list. |
| `SPLATPORT_STRICT_UDP_IN` | off | `1` drops inbound UDP packets from addresses outside the allow list. |
| `SPLATPORT_DUO_NO_AFK` | off | `1` disables the idle kick in revision 288. |
| `SPLATPORT_BROADCAST_GUARD` | on | `0` disables the revision-288 broadcast guard hooks. |

## Gameplay mods

| Variable | Values / Default | Description |
| --- | --- | --- |
| `SPLATPORT_PLAZA_60FPS` | `0`, `1`, anything else = adaptive | Plaza frame rate mode: console 30 FPS, locked 60 FPS, or adaptive. |
| `SPLATPORT_IDLE_LOOKAROUND` | on | `0` disables the idle look-around animation. |
| `SPLATPORT_DISCORD_APP_ID` | `discord_app_id.txt` | Discord application ID for Rich Presence. |

### Atmosphere mod (graphics preset)

| Variable | Values / Default | Description |
| --- | --- | --- |
| `SPLATPORT_ATMOSPHERE` | `1` | `0` disables the whole post-process chain. |
| `SPLATPORT_SKY` | `1` | `0` keeps the game's own sky dome. |
| `SPLATPORT_SKY_ANYWHERE` | `1` | `0` restricts the replacement sky to the plaza. |
| `SPLATPORT_ENV_LIGHT` | `1` | `0` keeps the game's own light objects. |
| `SPLATPORT_SHADERS_ANYWHERE` | `1`, or `all` | `0` restricts shader patches to the plaza; `all` patches every draw. |
| `SPLATPORT_LEVEL_EFFECTS` | `1` | `0` disables picture effects in story levels. |
| `SPLATPORT_LIGHT_FADE` | `1` | `0` applies the new lighting without the fade-in. |
| `SPLATPORT_BLOOM` | `1` | `0` disables bloom. |
| `SPLATPORT_DOF` | `1` | `0` disables depth of field. |
| `SPLATPORT_HAZE` | `1` | `0` disables aerial haze. |
| `SPLATPORT_HAZE_ANYWHERE` | `0` | `1` also applies haze outside the plaza. |
| `SPLATPORT_HERO_CLOUD` | `1` | `0` removes the hero cumulus clouds. |
| `SPLATPORT_LOOK_STRENGTH` | `0.3` (0..1) | Strength of the realistic colour look. |
| `SPLATPORT_SHADOW_MIN_ELEVATION` | `14` | Minimum sun elevation in degrees before shadow direction is clamped. |
| `SPLATPORT_ENV_AMBIENT_SCALE` | `1.0` | Scale applied to ambient light intensities. |
| `SPLATPORT_SUN_FRAME` | unset | `game` derives the sky frame angle from the game's sun instead of the reference angle. |
| `SPLATPORT_LIGHTNING_TEST` | `0` | `1` forces a full lightning flash during storms. |
| `SPLATPORT_ENV_SCAN` | `0` | Frame index at which to dump the environment heap scan. |
| `SPLATPORT_ENV_SCAN_OUT` | `env_scan.txt` | Output file for `SPLATPORT_ENV_SCAN`. |
