#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
SRC_DIR="$REPO_ROOT/SplatPortEngine"
BUILD_DIR="$REPO_ROOT/build/splatport"
DEPS_DIR="$REPO_ROOT/build/deps"
MANIFEST_DIR="$REPO_ROOT/Manifest"
GAME_DIR="$REPO_ROOT/Game"
GEN_DIR="$BUILD_DIR/generated"
GEN_MANIFEST_DIR="$GEN_DIR/Manifest"
GEN_GAMBIT_DIR="$GEN_DIR/Gambit"
STAMP_FILE="$GEN_DIR/.codegen.stamp"

MODE="game"
FORCE_CODEGEN=0
BACKEND="${SPLATPORT_BACKEND:-Vulkan}"
BUILD_TYPE="${SPLATPORT_BUILD_TYPE:-Release}"

for arg in "$@"; do
    case "$arg" in
        --force-codegen)
            FORCE_CODEGEN=1
            ;;
        --recompiler)
            MODE="recompiler"
            ;;
        --tests)
            MODE="tests"
            ;;
        --reconfigure)
            MODE="reconfigure"
            ;;
        --game)
            MODE="game"
            ;;
        --backend=*)
            BACKEND="${arg#--backend=}"
            ;;
        *)
            echo "Unknown option: $arg" >&2
            exit 2
            ;;
    esac
done

case "$BACKEND" in
    Vulkan|Null) ;;
    *)
        echo "Unknown backend: $BACKEND (use --backend=Vulkan or --backend=Null)" >&2
        exit 2
        ;;
esac

find_rpx() {
    local candidates=()
    if [[ -n "${SPLATPORT_RPX:-}" ]]; then
        candidates+=("$SPLATPORT_RPX")
    fi
    candidates+=(
        "$REPO_ROOT/build/staging-rom/code/Gambit.rpx"
        "$GAME_DIR/code/Gambit.rpx"
    )
    for c in "${candidates[@]}"; do
        if [[ -f "$c" ]]; then
            printf '%s\n' "$c"
            return 0
        fi
    done
    return 1
}

build_prefix_path() {
    local prefixes=()
    for sub in sdl3-vulkan glslang-vulkan volk; do
        if [[ -d "$DEPS_DIR/$sub" ]]; then
            prefixes+=("$DEPS_DIR/$sub")
        fi
    done
    local IFS=';'
    printf '%s\n' "${prefixes[*]}"
}

configure_cmake() {
    local prefix_path
    prefix_path="$(build_prefix_path)"
    local args=(
        -S "$SRC_DIR"
        -B "$BUILD_DIR"
        -G Ninja
        -DCMAKE_BUILD_TYPE="$BUILD_TYPE"
        -DSPLATPORT_BUILD_TESTS=ON
        -DSPLATPORT_HOST_DEBUG_INFO=ON
        -DSPLATPORT_RENDERER_BACKEND="$BACKEND"
    )
    if [[ -n "$prefix_path" ]]; then
        args+=("-DCMAKE_PREFIX_PATH=$prefix_path")
    fi
    echo "[SplatPC] Configuring CMake in $BUILD_DIR..."
    cmake "${args[@]}"
}

ensure_configured() {
    local backend_stamp="$GEN_DIR/.backend"
    if [[ ! -f "$BUILD_DIR/build.ninja" ]]; then
        configure_cmake
        mkdir -p "$GEN_DIR"
        printf '%s\n' "$BACKEND" > "$backend_stamp"
        return 0
    fi
    if [[ ! -f "$backend_stamp" ]] || [[ "$(cat "$backend_stamp")" != "$BACKEND" ]]; then
        echo "[SplatPC] Backend changed -> reconfiguring (backend=$BACKEND)..."
        configure_cmake
        mkdir -p "$GEN_DIR"
        printf '%s\n' "$BACKEND" > "$backend_stamp"
        return 0
    fi
    local cached_type=""
    if [[ -f "$BUILD_DIR/CMakeCache.txt" ]]; then
        cached_type="$(grep -E '^CMAKE_BUILD_TYPE:STRING=' "$BUILD_DIR/CMakeCache.txt" | head -n1 | cut -d= -f2- || true)"
    fi
    if [[ "$cached_type" != "$BUILD_TYPE" ]]; then
        echo "[SplatPC] Build type changed (${cached_type:-unset} -> $BUILD_TYPE) -> reconfiguring..."
        configure_cmake
        mkdir -p "$GEN_DIR"
        printf '%s\n' "$BACKEND" > "$backend_stamp"
    fi
}

needs_codegen() {
    if [[ "$FORCE_CODEGEN" -eq 1 ]]; then
        return 0
    fi
    if [[ ! -f "$STAMP_FILE" ]]; then
        return 0
    fi
    local sentinels=(
        "$GEN_MANIFEST_DIR/PltAutoRegister.cpp"
        "$GEN_MANIFEST_DIR/PltStubs.cpp"
        "$GEN_MANIFEST_DIR/GameRevision.hpp"
        "$GEN_GAMBIT_DIR/Gambit_data.cpp"
        "$GEN_GAMBIT_DIR/Gambit_register.cpp"
        "$GEN_GAMBIT_DIR/Gambit.h"
    )
    for f in "${sentinels[@]}"; do
        if [[ ! -f "$f" ]]; then
            return 0
        fi
    done
    local recompiler_bin="$BUILD_DIR/bin/SplatPortRecompiler"
    if [[ "$recompiler_bin" -nt "$STAMP_FILE" ]]; then
        return 0
    fi
    for mf in "$MANIFEST_DIR"/*.manifest; do
        if [[ -f "$mf" && "$mf" -nt "$STAMP_FILE" ]]; then
            return 0
        fi
    done
    if rpx_path="$(find_rpx)"; then
        if [[ "$rpx_path" -nt "$STAMP_FILE" ]]; then
            return 0
        fi
    fi
    return 1
}

run_codegen_if_needed() {
    if ! needs_codegen; then
        echo "[SplatPC] Generator & manifests unchanged; skipping codegen."
        return 0
    fi

    local rpx_path
    if ! rpx_path="$(find_rpx)"; then
        echo "error: Gambit.rpx not found (checked SPLATPORT_RPX, build/staging-rom/code/Gambit.rpx, Game/code/Gambit.rpx)" >&2
        exit 1
    fi

    local recompiler_bin="$BUILD_DIR/bin/SplatPortRecompiler"
    mkdir -p "$GEN_MANIFEST_DIR" "$GEN_GAMBIT_DIR"

    echo "[SplatPC] Generator/manifest changed -> emitting Manifest headers & PLT tables..."
    "$recompiler_bin" manifest emit \
        --rpx "$rpx_path" \
        --manifest-dir "$MANIFEST_DIR" \
        --emit-dir "$GEN_MANIFEST_DIR"

    echo "[SplatPC] Recompiling Gambit.rpx -> $GEN_GAMBIT_DIR (unchanged files keep timestamps)..."
    "$recompiler_bin" recompile \
        --rpx "$rpx_path" \
        --manifest-dir "$MANIFEST_DIR" \
        --output "$GEN_GAMBIT_DIR"

    touch "$STAMP_FILE"

    if ! grep -q '^build bin/Splatoon:' "$BUILD_DIR/build.ninja" 2>/dev/null; then
        configure_cmake
    fi
}

sync_to_game_dir() {
    mkdir -p "$GAME_DIR/mods"
    local src_exe="$BUILD_DIR/bin/Splatoon"
    local dst_exe="$GAME_DIR/Splatoon"
    if [[ -f "$src_exe" ]] && { [[ ! -f "$dst_exe" ]] || ! cmp -s "$src_exe" "$dst_exe"; }; then
        echo "[SplatPC] Updating $dst_exe..."
        install -m 755 "$src_exe" "$dst_exe"
    fi
    if [[ -d "$BUILD_DIR/bin/mods" ]]; then
        for mod in "$BUILD_DIR/bin/mods"/*.so; do
            [[ -f "$mod" ]] || continue
            local dst_mod="$GAME_DIR/mods/$(basename "$mod")"
            if [[ ! -f "$dst_mod" ]] || ! cmp -s "$mod" "$dst_mod"; then
                echo "[SplatPC] Updating $dst_mod..."
                install -m 755 "$mod" "$dst_mod"
            fi
        done
    fi
}

if [[ "$MODE" == "reconfigure" ]]; then
    configure_cmake
    exit 0
fi

ensure_configured

echo "[SplatPC] Checking/building SplatPortRecompiler..."
cmake --build "$BUILD_DIR" --target SplatPortRecompiler

if [[ "$MODE" == "recompiler" ]]; then
    exit 0
fi

run_codegen_if_needed

if [[ "$MODE" == "tests" ]]; then
    echo "[SplatPC] Building & running SplatPortTests..."
    cmake --build "$BUILD_DIR" --target SplatPortTests SplatPortTestMod
    ctest --test-dir "$BUILD_DIR" --output-on-failure
    exit 0
fi

echo "[SplatPC] Building Splatoon & native mods (incremental)..."
cmake --build "$BUILD_DIR" --target \
    Splatoon \
    SplatPortAtmosphereMod \
    SplatPortCinemaCameraMod \
    SplatPortDiscordRpcMod \
    SplatPortIdleLookAroundMod \
    SplatPortPlazaSixtyFpsMod

sync_to_game_dir
echo "[SplatPC] Ready: $GAME_DIR/Splatoon"
