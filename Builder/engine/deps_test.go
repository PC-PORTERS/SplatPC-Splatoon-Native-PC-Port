package engine

import (
	"context"
	"net/http"
	"net/http/httptest"
	"os"
	"path/filepath"
	"strings"
	"sync/atomic"
	"testing"
	"time"
)

func TestInstalledDirNeedsTheReleaseStamp(t *testing.T) {
	b := dependencyBuilder{prefixRoot: t.TempDir()}
	dep := volkDependency("")
	cfgDir := filepath.Join(b.prefix(dep), "lib", "cmake", "volk")
	writeDummy(t, filepath.Join(cfgDir, "volkConfig.cmake"))

	// A volk installed by an older Builder may be a Debug build.
	if _, ok := b.installedDir(dep); ok {
		t.Errorf("expected an install without a stamp to be rebuilt")
	}
	stamp := filepath.Join(b.prefix(dep), installStamp)
	if err := os.WriteFile(stamp, []byte("Debug"), 0644); err != nil {
		t.Fatal(err)
	}
	if _, ok := b.installedDir(dep); ok {
		t.Errorf("expected a Debug install to be rebuilt")
	}
	if err := os.WriteFile(stamp, []byte(buildConfig), 0644); err != nil {
		t.Fatal(err)
	}
	if dir, ok := b.installedDir(dep); !ok || dir != cfgDir {
		t.Errorf("expected %s, got %q (found=%v)", cfgDir, dir, ok)
	}
}

func TestVolkUsesTheBundledVulkanHeaders(t *testing.T) {
	options := strings.Join(volkDependency(`C:\deps\vulkan-headers`).options, " ")
	if !strings.Contains(options, `-DVULKAN_HEADERS_INSTALL_DIR=C:\deps\vulkan-headers`) {
		t.Errorf("expected volk to be pointed at the Vulkan headers, got %s", options)
	}
	if !strings.Contains(options, `-DCMAKE_POSITION_INDEPENDENT_CODE=ON`) {
		t.Errorf("expected PIC enabled for volk so shared mods can link it, got %s", options)
	}
	if strings.Contains(strings.Join(volkDependency("").options, " "), "VULKAN_HEADERS") {
		t.Errorf("expected no Vulkan headers option without bundled headers")
	}
}

func TestSDL3AndGlslangProfilesAreStaticAndVulkanOnly(t *testing.T) {
	sdlOpts := strings.Join(sdl3Dependency.options, " ")
	for _, want := range []string{"-DSDL_SHARED=OFF", "-DSDL_STATIC=ON", "-DSDL_OPENGL=OFF", "-DSDL_VULKAN=ON", "-DCMAKE_POSITION_INDEPENDENT_CODE=ON"} {
		if !strings.Contains(sdlOpts, want) {
			t.Errorf("expected %s in SDL3 options: %s", want, sdlOpts)
		}
	}
	for _, forbid := range []string{"-DSDL_UNIX_CONSOLE_BUILD=ON", "-DSDL_WAYLAND=OFF"} {
		if strings.Contains(sdlOpts, forbid) {
			t.Errorf("did not expect %s in SDL3 options: %s", forbid, sdlOpts)
		}
	}
	glslangOpts := strings.Join(glslangDependency.options, " ")
	for _, want := range []string{"-DBUILD_SHARED_LIBS=OFF", "-DGLSLANG_ENABLE_INSTALL=ON", "-DCMAKE_POSITION_INDEPENDENT_CODE=ON"} {
		if !strings.Contains(glslangOpts, want) {
			t.Errorf("expected %s in glslang options: %s", want, glslangOpts)
		}
	}
}

func TestHasLinuxDisplayDriver(t *testing.T) {
	t.Run("missing header", func(t *testing.T) {
		if hasLinuxDisplayDriver(t.TempDir()) {
			t.Errorf("expected false when SDL_build_config.h is missing")
		}
	})
	t.Run("dummy only", func(t *testing.T) {
		prefix := t.TempDir()
		writeDummy(t, filepath.Join(prefix, "include", "SDL3", "SDL_build_config.h"))
		_ = os.WriteFile(filepath.Join(prefix, "include", "SDL3", "SDL_build_config.h"), []byte(
			"#define SDL_VIDEO_DRIVER_DUMMY 1\n/* #undef SDL_VIDEO_DRIVER_X11 */\n/* #undef SDL_VIDEO_DRIVER_WAYLAND */\n",
		), 0644)
		if hasLinuxDisplayDriver(prefix) {
			t.Errorf("expected false when only dummy video driver is enabled")
		}
	})
	t.Run("x11 enabled", func(t *testing.T) {
		prefix := t.TempDir()
		cfg := filepath.Join(prefix, "include", "SDL3", "SDL_build_config.h")
		writeDummy(t, cfg)
		_ = os.WriteFile(cfg, []byte("#define SDL_VIDEO_DRIVER_X11 1\n"), 0644)
		if !hasLinuxDisplayDriver(prefix) {
			t.Errorf("expected true when SDL_VIDEO_DRIVER_X11 is enabled")
		}
	})
	t.Run("wayland enabled", func(t *testing.T) {
		prefix := t.TempDir()
		cfg := filepath.Join(prefix, "include", "SDL3", "SDL_build_config.h")
		writeDummy(t, cfg)
		_ = os.WriteFile(cfg, []byte("#define SDL_VIDEO_DRIVER_WAYLAND 1\n"), 0644)
		if !hasLinuxDisplayDriver(prefix) {
			t.Errorf("expected true when SDL_VIDEO_DRIVER_WAYLAND is enabled")
		}
	})
	t.Run("build dir config when not installed to prefix", func(t *testing.T) {
		prefix := t.TempDir()
		buildDir := t.TempDir()
		cfg := filepath.Join(buildDir, "include-config-release", "build_config", "SDL_build_config.h")
		writeDummy(t, cfg)
		_ = os.WriteFile(cfg, []byte("#define SDL_VIDEO_DRIVER_WAYLAND 1\n"), 0644)
		if !hasLinuxDisplayDriver(prefix, buildDir) {
			t.Errorf("expected true when SDL_build_config.h is in buildDir")
		}
	})
	t.Run("libSDL3.a fallback", func(t *testing.T) {
		prefix := t.TempDir()
		lib := filepath.Join(prefix, "lib", "libSDL3.a")
		writeDummy(t, lib)
		_ = os.WriteFile(lib, []byte("!<arch>\nDUMMY_bootstrap\x00"), 0644)
		if hasLinuxDisplayDriver(prefix) {
			t.Errorf("expected false when libSDL3.a lacks X11/Wayland bootstrap")
		}
		_ = os.WriteFile(lib, []byte("!<arch>\nWayland_bootstrap\x00"), 0644)
		if !hasLinuxDisplayDriver(prefix) {
			t.Errorf("expected true when libSDL3.a has Wayland_bootstrap")
		}
	})
}

func TestPatchSDL3WaylandIncludeOrder(t *testing.T) {
	source := t.TempDir()
	cmakeFile := filepath.Join(source, "cmake", "sdlchecks.cmake")
	writeDummy(t, cmakeFile)
	orig := "      sdl_include_directories(PRIVATE SYSTEM BEFORE \"${SDL3_BINARY_DIR}/wayland-generated-protocols\")\n"
	if err := os.WriteFile(cmakeFile, []byte(orig), 0644); err != nil {
		t.Fatal(err)
	}
	if err := patchSDL3WaylandIncludeOrder(source); err != nil {
		t.Fatalf("patchSDL3WaylandIncludeOrder failed: %v", err)
	}
	got, err := os.ReadFile(cmakeFile)
	if err != nil {
		t.Fatal(err)
	}
	want := "      sdl_include_directories(PRIVATE BEFORE \"${SDL3_BINARY_DIR}/wayland-generated-protocols\")\n"
	if string(got) != want {
		t.Errorf("got %q, want %q", string(got), want)
	}
	// Idempotent on second call.
	if err := patchSDL3WaylandIncludeOrder(source); err != nil {
		t.Fatalf("second patchSDL3WaylandIncludeOrder failed: %v", err)
	}
}

func TestWriteNlohmannConfig(t *testing.T) {
	dir := t.TempDir()
	prefix := filepath.Join(dir, "nlohmann_json")
	cfgDir, err := writeNlohmannConfig(prefix)
	if err != nil {
		t.Fatalf("writeNlohmannConfig failed: %v", err)
	}
	data, err := os.ReadFile(filepath.Join(cfgDir, "nlohmann_jsonConfig.cmake"))
	if err != nil {
		t.Fatal(err)
	}
	if !strings.Contains(string(data), "nlohmann_json::nlohmann_json") {
		t.Errorf("expected nlohmann_json::nlohmann_json target in config:\n%s", string(data))
	}
}

func TestBundledLibrariesAreStatic(t *testing.T) {
	winOptions := strings.Join(curlDependencyFor("windows").options, " ")
	for _, want := range []string{"-DBUILD_SHARED_LIBS=OFF", "-DBUILD_STATIC_LIBS=ON", "-DCURL_USE_SCHANNEL=ON"} {
		if !strings.Contains(winOptions, want) {
			t.Errorf("expected %s in the Windows curl options", want)
		}
	}
	linuxOptions := strings.Join(curlDependencyFor("linux").options, " ")
	for _, want := range []string{"-DBUILD_SHARED_LIBS=OFF", "-DBUILD_STATIC_LIBS=ON", "-DCURL_ENABLE_SSL=OFF"} {
		if !strings.Contains(linuxOptions, want) {
			t.Errorf("expected %s in the Linux curl options", want)
		}
	}
}

func TestZlibDefinesOverrideACachedRelease(t *testing.T) {
	defines := strings.Join(zlibDefines("inc", "zlibstatic.lib"), " ")
	for _, want := range []string{"-DZLIB_INCLUDE_DIR=inc", "-DZLIB_LIBRARY=zlibstatic.lib", "-DZLIB_LIBRARY_RELEASE=zlibstatic.lib"} {
		if !strings.Contains(defines, want) {
			t.Errorf("expected %s in %s", want, defines)
		}
	}
}

func TestFindFileFindsStaticZlib(t *testing.T) {
	root := t.TempDir()
	writeDummy(t, filepath.Join(root, "lib", "zlib.lib"))
	lib := filepath.Join(root, "lib", "zlibstatic.lib")
	writeDummy(t, lib)
	if found, ok := findFile(root, zlibStaticNames...); !ok || found != lib {
		t.Errorf("expected %s, got %q (found=%v)", lib, found, ok)
	}
}

func TestCleanBuildDirKeepsDownloads(t *testing.T) {
	buildDir := t.TempDir()
	archive := filepath.Join(buildDir, "downloads", "zlib-1.3.1.tar.gz")
	writeDummy(t, archive)
	writeDummy(t, filepath.Join(buildDir, "game", "CMakeCache.txt"))
	writeDummy(t, filepath.Join(buildDir, "deps", "volk", "lib", "volk.lib"))

	if err := cleanBuildDir(buildDir); err != nil {
		t.Fatal(err)
	}
	if _, err := os.Stat(archive); err != nil {
		t.Errorf("expected the downloaded archive to be kept: %v", err)
	}
	for _, removed := range []string{"game", "deps"} {
		if _, err := os.Stat(filepath.Join(buildDir, removed)); !os.IsNotExist(err) {
			t.Errorf("expected %s to be removed", removed)
		}
	}
	if err := cleanBuildDir(filepath.Join(buildDir, "missing")); err != nil {
		t.Errorf("expected no error for a missing build folder, got %v", err)
	}
}

func TestBuildLogWritesTheFile(t *testing.T) {
	path := filepath.Join(t.TempDir(), "build", "build.log")
	var shown []string
	l := openBuildLog(path, func(line string) { shown = append(shown, line) })
	l.printf("=== Step %d/8 ===", 5)
	l.close()

	data, err := os.ReadFile(path)
	if err != nil {
		t.Fatal(err)
	}
	if strings.TrimSpace(string(data)) != "=== Step 5/8 ===" || len(shown) != 1 {
		t.Errorf("expected the line in the file and the UI, got %q and %v", data, shown)
	}
}

func TestWriteNlohmannConfigPreservesMtime(t *testing.T) {
	prefix := t.TempDir()
	cfgDir, err := writeNlohmannConfig(prefix)
	if err != nil {
		t.Fatal(err)
	}
	cfgPath := filepath.Join(cfgDir, "nlohmann_jsonConfig.cmake")
	oldTime := time.Now().Add(-2 * time.Hour).Truncate(time.Second)
	if err := os.Chtimes(cfgPath, oldTime, oldTime); err != nil {
		t.Fatal(err)
	}

	if _, err := writeNlohmannConfig(prefix); err != nil {
		t.Fatal(err)
	}
	info, err := os.Stat(cfgPath)
	if err != nil {
		t.Fatal(err)
	}
	if !info.ModTime().Truncate(time.Second).Equal(oldTime) {
		t.Errorf("expected nlohmann_jsonConfig.cmake mtime to be preserved: got %v, want %v", info.ModTime(), oldTime)
	}
}

func TestDownloadFileRetriesTransientErrors(t *testing.T) {
	origDelay := downloadRetryDelay
	downloadRetryDelay = time.Millisecond
	t.Cleanup(func() { downloadRetryDelay = origDelay })

	var attempts atomic.Int32
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		if attempts.Add(1) == 1 {
			http.Error(w, "temporary failure", http.StatusBadGateway)
			return
		}
		_, _ = w.Write([]byte("ok-body"))
	}))
	defer srv.Close()

	dest := filepath.Join(t.TempDir(), "archive.tar.gz")
	if err := downloadFile(context.Background(), srv.URL, dest); err != nil {
		t.Fatalf("downloadFile failed: %v", err)
	}
	if got := attempts.Load(); got != 2 {
		t.Errorf("attempts = %d, want 2", got)
	}
}
