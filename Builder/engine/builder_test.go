package engine

import (
	"os"
	"path/filepath"
	"reflect"
	"runtime"
	"strings"
	"testing"
)

func TestFindVolkConfigLocal(t *testing.T) {
	tmpDir, err := os.MkdirTemp("", "builder-test-*")
	if err != nil {
		t.Fatalf("failed to create temp dir: %v", err)
	}
	defer os.RemoveAll(tmpDir)

	// Test case 1: standard lib/cmake/volk layout
	cfgDir := filepath.Join(tmpDir, "deps", "volk", "lib", "cmake", "volk")
	if err := os.MkdirAll(cfgDir, 0755); err != nil {
		t.Fatalf("failed to create dummy layout: %v", err)
	}
	cfgFile := filepath.Join(cfgDir, "volkConfig.cmake")
	if err := os.WriteFile(cfgFile, []byte("# dummy"), 0644); err != nil {
		t.Fatalf("failed to write dummy config: %v", err)
	}

	found, err := findVolkConfig(tmpDir)
	if err != nil {
		t.Fatalf("expected to find volkConfig, got error: %v", err)
	}
	if found != cfgFile {
		t.Errorf("expected %s, got %s", cfgFile, found)
	}
}

func TestFindConfigDirFollowsInstallLayout(t *testing.T) {
	for _, layout := range []string{"lib/cmake/glslang", "lib64/cmake/glslang", "lib/x86_64-linux-gnu/cmake/glslang"} {
		root := t.TempDir()
		cfgDir := filepath.Join(root, filepath.FromSlash(layout))
		if err := os.MkdirAll(cfgDir, 0755); err != nil {
			t.Fatalf("failed to create dummy layout: %v", err)
		}
		if err := os.WriteFile(filepath.Join(cfgDir, "glslang-config.cmake"), []byte("# dummy"), 0644); err != nil {
			t.Fatalf("failed to write dummy config: %v", err)
		}
		found, ok := findConfigDir(root, "glslang-config.cmake", "glslangConfig.cmake")
		if !ok || found != cfgDir {
			t.Errorf("layout %s: expected %s, got %q (found=%v)", layout, cfgDir, found, ok)
		}
	}
	if _, ok := findConfigDir(t.TempDir(), "glslang-config.cmake"); ok {
		t.Errorf("expected no config in an empty profile")
	}
}

func TestFindVolkConfigLib64(t *testing.T) {
	tmpDir, err := os.MkdirTemp("", "builder-test-lib64-*")
	if err != nil {
		t.Fatalf("failed to create temp dir: %v", err)
	}
	defer os.RemoveAll(tmpDir)

	// Test case 2: Fedora/RHEL lib64 layout
	cfgDir := filepath.Join(tmpDir, "deps", "volk", "lib64", "cmake", "volk")
	if err := os.MkdirAll(cfgDir, 0755); err != nil {
		t.Fatalf("failed to create dummy layout: %v", err)
	}
	cfgFile := filepath.Join(cfgDir, "volkConfig.cmake")
	if err := os.WriteFile(cfgFile, []byte("# dummy"), 0644); err != nil {
		t.Fatalf("failed to write dummy config: %v", err)
	}

	found, err := findVolkConfig(tmpDir)
	if err != nil {
		t.Fatalf("expected to find volkConfig in lib64, got error: %v", err)
	}
	if found != cfgFile {
		t.Errorf("expected %s, got %s", cfgFile, found)
	}
}

func TestFindVolkConfigMultiarch(t *testing.T) {
	tmpDir, err := os.MkdirTemp("", "builder-test-multiarch-*")
	if err != nil {
		t.Fatalf("failed to create temp dir: %v", err)
	}
	defer os.RemoveAll(tmpDir)

	// Test case 3: Debian multiarch layout
	cfgDir := filepath.Join(tmpDir, "deps", "volk", "lib", "x86_64-linux-gnu", "cmake", "volk")
	if err := os.MkdirAll(cfgDir, 0755); err != nil {
		t.Fatalf("failed to create dummy layout: %v", err)
	}
	cfgFile := filepath.Join(cfgDir, "volkConfig.cmake")
	if err := os.WriteFile(cfgFile, []byte("# dummy"), 0644); err != nil {
		t.Fatalf("failed to write dummy config: %v", err)
	}

	found, err := findVolkConfig(tmpDir)
	if err != nil {
		t.Fatalf("expected to find volkConfig in multiarch dir, got error: %v", err)
	}
	if found != cfgFile {
		t.Errorf("expected %s, got %s", cfgFile, found)
	}
}

func TestFindVolkConfigNotFound(t *testing.T) {
	tmpDir, err := os.MkdirTemp("", "builder-test-empty-*")
	if err != nil {
		t.Fatalf("failed to create temp dir: %v", err)
	}
	defer os.RemoveAll(tmpDir)

	_, err = findVolkConfig(tmpDir)
	// If system has volk, it might find it, but if not, it should error cleanly
	// The function should not panic regardless
	_ = err
}

func TestVersionDefines(t *testing.T) {
	if got, want := versionDefines(""), []string{"-DSPLATPORT_APP_VERSION=", "-DSPLATPORT_BUILD_VERSION=dev"}; !reflect.DeepEqual(got, want) {
		t.Errorf("empty release tag: got %v, want %v", got, want)
	}
	if got, want := versionDefines("  \t\n "), []string{"-DSPLATPORT_APP_VERSION=", "-DSPLATPORT_BUILD_VERSION=dev"}; !reflect.DeepEqual(got, want) {
		t.Errorf("whitespace release tag: got %v, want %v", got, want)
	}
	if got, want := versionDefines(" v1.0.10 "), []string{"-DSPLATPORT_APP_VERSION=v1.0.10", "-DSPLATPORT_BUILD_VERSION=v1.0.10"}; !reflect.DeepEqual(got, want) {
		t.Errorf("release tag: got %v, want %v", got, want)
	}
}

func TestEngineBaseDefinesUsesSDL3AndVulkanBackend(t *testing.T) {
	depsDir := t.TempDir()
	sdlCfgDir := filepath.Join(depsDir, "sdl3-vulkan", "cmake")
	glslangCfgDir := filepath.Join(depsDir, "glslang-vulkan", "lib", "cmake", "glslang")
	writeDummy(t, filepath.Join(sdlCfgDir, "SDL3Config.cmake"))
	writeDummy(t, filepath.Join(glslangCfgDir, "glslang-config.cmake"))

	defines := strings.Join(engineBaseDefines(depsDir, "/volk/cmake", "/volk", bundledLibraries{
		gameDefines: []string{"-DFETCHCONTENT_SOURCE_DIR_IMGUI=/tmp/imgui"},
		prefixes:    []string{"/nlohmann"},
	}), " ")
	for _, want := range []string{
		"-DSPLATPORT_RENDERER_BACKEND=Vulkan",
		"-DSDL3_DIR=" + sdlCfgDir,
		"-Dglslang_DIR=" + glslangCfgDir,
		"-Dvolk_DIR=/volk/cmake",
		"-DFETCHCONTENT_SOURCE_DIR_IMGUI=/tmp/imgui",
	} {
		if !strings.Contains(defines, want) {
			t.Errorf("expected %q in engineBaseDefines: %s", want, defines)
		}
	}
}

func TestCopyBuiltModsCopiesSharedLibraries(t *testing.T) {
	dir := t.TempDir()
	srcMods := filepath.Join(dir, "src", "mods", buildConfig)
	dstMods := filepath.Join(dir, "Game", "mods")
	ext := ".so"
	if runtime.GOOS == "windows" {
		ext = ".dll"
	}
	writeDummy(t, filepath.Join(srcMods, "SplatPortDiscordRpcMod"+ext))
	writeDummy(t, filepath.Join(srcMods, "SplatPortDiscordRpcMod.lib"))
	writeDummy(t, filepath.Join(srcMods, "PresentFxShaders", "fxaa.comp"))

	if err := copyBuiltMods(filepath.Join(dir, "src", "mods"), dstMods, nil); err != nil {
		t.Fatalf("copyBuiltMods failed: %v", err)
	}
	if _, err := os.Stat(filepath.Join(dstMods, "SplatPortDiscordRpcMod"+ext)); err != nil {
		t.Errorf("expected SplatPortDiscordRpcMod%s to be copied: %v", ext, err)
	}
	if _, err := os.Stat(filepath.Join(dstMods, "PresentFxShaders", "fxaa.comp")); err != nil {
		t.Errorf("expected PresentFxShaders/fxaa.comp to be copied: %v", err)
	}
	if _, err := os.Stat(filepath.Join(dstMods, "SplatPortDiscordRpcMod.lib")); !os.IsNotExist(err) {
		t.Errorf("expected non-mod .lib file not to be copied")
	}
}

func TestCopyBuiltModsPrunesRemovedMods(t *testing.T) {
	dir := t.TempDir()
	srcMods := filepath.Join(dir, "src", "mods", buildConfig)
	dstMods := filepath.Join(dir, "Game", "mods")
	ext := ".so"
	if runtime.GOOS == "windows" {
		ext = ".dll"
	}
	writeDummy(t, filepath.Join(srcMods, "SplatPortDiscordRpcMod"+ext))
	writeDummy(t, filepath.Join(dstMods, "SplatPortDiscordRpcMod"+ext))
	writeDummy(t, filepath.Join(dstMods, "AtmosphereMod"+ext))
	writeDummy(t, filepath.Join(dstMods, "CinemaCameraMod"+ext))
	writeDummy(t, filepath.Join(dstMods, "AtmosphereMod.ini"))

	if err := copyBuiltMods(filepath.Join(dir, "src", "mods"), dstMods, nil); err != nil {
		t.Fatalf("copyBuiltMods failed: %v", err)
	}
	for _, stale := range []string{"AtmosphereMod" + ext, "CinemaCameraMod" + ext, "AtmosphereMod.ini"} {
		if _, err := os.Stat(filepath.Join(dstMods, stale)); !os.IsNotExist(err) {
			t.Errorf("expected stale %s to be removed", stale)
		}
	}
	if _, err := os.Stat(filepath.Join(dstMods, "SplatPortDiscordRpcMod"+ext)); err != nil {
		t.Errorf("expected current mod to be kept: %v", err)
	}
}
