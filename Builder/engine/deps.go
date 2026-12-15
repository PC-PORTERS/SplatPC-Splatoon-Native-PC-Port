package engine

import (
	"archive/tar"
	"bytes"
	"compress/gzip"
	"context"
	"fmt"
	"io"
	"os"
	"path/filepath"
	"runtime"
	"strings"

	"splatpc-builder/prereq"
	"splatpc-builder/proc"
)

// sourceDependency is a library the Builder downloads, builds with CMake and
// installs under build/deps/<name>.
type sourceDependency struct {
	name    string
	url     string
	archive string
	options []string
	// installed are file names, one of which is in the prefix once installed.
	installed []string
}

type dependencyBuilder struct {
	ctx        context.Context
	cmake      cmakeProject
	buildDir   string
	downloads  string
	prefixRoot string
	log        logFunc
}

// installStamp marks a prefix the Builder installed with buildConfig, so a
// library left over from a Debug build is built again instead of reused.
const installStamp = ".splatpc-build-config"

func (b dependencyBuilder) context() context.Context {
	if b.ctx != nil {
		return b.ctx
	}
	return context.Background()
}

func (b dependencyBuilder) cmakeExe() string {
	if b.cmake.exe != "" {
		return b.cmake.exe
	}
	return "cmake"
}

func (b dependencyBuilder) prefix(dep sourceDependency) string {
	return filepath.Join(b.prefixRoot, dep.name)
}

// installedDir returns the directory holding the dependency's installed
// file, if the Builder already installed it with buildConfig.
func (b dependencyBuilder) installedDir(dep sourceDependency) (string, bool) {
	stamp, err := os.ReadFile(filepath.Join(b.prefix(dep), installStamp))
	if err != nil || strings.TrimSpace(string(stamp)) != buildConfig {
		return "", false
	}
	return findConfigDir(b.prefix(dep), dep.installed...)
}

// install builds and installs the dependency unless it already is, and
// returns the directory holding its installed file.
func (b dependencyBuilder) install(dep sourceDependency) (string, error) {
	if err := b.context().Err(); err != nil {
		return "", err
	}
	if dir, ok := b.installedDir(dep); ok {
		return dir, nil
	}
	archive := filepath.Join(b.downloads, dep.archive)
	if _, err := os.Stat(archive); err != nil {
		b.log("Downloading %s...", dep.name)
		if err := downloadFile(b.context(), dep.url, archive); err != nil {
			return "", fmt.Errorf("downloading %s: %w", dep.name, err)
		}
	}
	source := filepath.Join(b.buildDir, dep.name+"-source")
	if _, err := os.Stat(filepath.Join(source, "CMakeLists.txt")); err != nil {
		_ = os.RemoveAll(source)
		if err := os.MkdirAll(source, 0755); err != nil {
			return "", err
		}
		if err := extractTarGzStrip1(archive, source); err != nil {
			return "", fmt.Errorf("extracting %s: %w", dep.name, err)
		}
	}
	if dep.name == sdl3Dependency.name {
		if err := patchSDL3WaylandIncludeOrder(source); err != nil {
			return "", err
		}
	}

	prefix := b.prefix(dep)
	_ = os.RemoveAll(prefix)
	build := filepath.Join(b.buildDir, dep.name+"-build")
	defines := append([]string{
		"-DCMAKE_INSTALL_PREFIX=" + prefix,
		// Lets CMake 4 configure projects that still declare a pre-3.5 minimum.
		"-DCMAKE_POLICY_VERSION_MINIMUM=3.5",
	}, dep.options...)
	configure := proc.CommandContext(b.ctx, b.cmakeExe(), b.cmake.configureArgs(source, build, defines...)...)
	if err := runCmdWithLog(configure, b.log); err != nil {
		return "", fmt.Errorf("configuring %s: %w", dep.name, err)
	}
	buildCmd := proc.CommandContext(b.ctx, b.cmakeExe(), b.cmake.buildArgs(build, "install")...)
	if err := runCmdWithLog(buildCmd, b.log); err != nil {
		return "", fmt.Errorf("building %s: %w", dep.name, err)
	}
	if err := os.WriteFile(filepath.Join(prefix, installStamp), []byte(buildConfig), 0644); err != nil {
		return "", err
	}
	dir, ok := findConfigDir(prefix, dep.installed...)
	if !ok {
		return "", fmt.Errorf("%s was installed to %s but %s is missing", dep.name, prefix, strings.Join(dep.installed, " / "))
	}
	return dir, nil
}

func volkDependency(vulkanHeaders string) sourceDependency {
	options := []string{"-DVOLK_INSTALL=ON", "-DCMAKE_POSITION_INDEPENDENT_CODE=ON"}
	if vulkanHeaders != "" {
		options = append(options, "-DVULKAN_HEADERS_INSTALL_DIR="+vulkanHeaders, "-DCMAKE_PREFIX_PATH="+vulkanHeaders)
	}
	return sourceDependency{
		name:      "volk",
		url:       "https://github.com/zeux/volk/archive/refs/tags/vulkan-sdk-1.4.363.0.tar.gz",
		archive:   "volk-1.4.363.tar.gz",
		options:   options,
		installed: []string{"volkConfig.cmake", "volk-config.cmake"},
	}
}

func curlDependencyFor(goos string) sourceDependency {
	opts := []string{
		"-DBUILD_SHARED_LIBS=OFF", "-DBUILD_STATIC_LIBS=ON", "-DBUILD_CURL_EXE=OFF", "-DBUILD_TESTING=OFF",
		"-DBUILD_LIBCURL_DOCS=OFF", "-DBUILD_MISC_DOCS=OFF", "-DENABLE_CURL_MANUAL=OFF",
		"-DCURL_USE_LIBPSL=OFF", "-DCURL_USE_LIBSSH2=OFF", "-DCURL_ZLIB=OFF",
		"-DCURL_ZSTD=OFF", "-DCURL_BROTLI=OFF", "-DUSE_NGHTTP2=OFF", "-DUSE_LIBIDN2=OFF", "-DCURL_DISABLE_LDAP=ON",
	}
	if goos == "windows" {
		opts = append(opts, "-DCURL_USE_SCHANNEL=ON")
	} else {
		opts = append(opts, "-DCURL_ENABLE_SSL=OFF", "-DHTTP_ONLY=ON")
	}
	return sourceDependency{
		name:      "curl",
		url:       "https://github.com/curl/curl/releases/download/curl-8_11_1/curl-8.11.1.tar.gz",
		archive:   "curl-8.11.1.tar.gz",
		options:   opts,
		installed: []string{"CURLConfig.cmake"},
	}
}

// Libraries built from official upstream sources in userspace as static
// Release libraries, so SplatPortEngine needs no system dev packages or extra DLLs.
var (
	sdl3Dependency = sourceDependency{
		name:    "sdl3-vulkan",
		url:     "https://github.com/libsdl-org/SDL/releases/download/release-3.4.22/SDL3-3.4.22.tar.gz",
		archive: "SDL3-3.4.22.tar.gz",
		options: []string{
			"-DSDL_SHARED=OFF", "-DSDL_STATIC=ON", "-DSDL_TEST_LIBRARY=OFF", "-DSDL_TESTS=OFF",
			"-DSDL_EXAMPLES=OFF", "-DSDL_OPENGL=OFF", "-DSDL_OPENGLES=OFF", "-DSDL_VULKAN=ON",
			"-DSDL_RENDER_D3D=OFF", "-DSDL_RENDER_D3D11=OFF", "-DSDL_RENDER_D3D12=OFF",
			"-DSDL_RENDER_GPU=OFF", "-DSDL_RENDER_METAL=OFF", "-DSDL_RENDER_VULKAN=OFF",
			"-DSDL_GPU=OFF", "-DSDL_DISABLE_INSTALL_DOCS=ON", "-DCMAKE_POSITION_INDEPENDENT_CODE=ON",
		},
		installed: []string{"SDL3Config.cmake", "sdl3-config.cmake"},
	}
	glslangDependency = sourceDependency{
		name:    "glslang-vulkan",
		url:     "https://github.com/KhronosGroup/glslang/archive/refs/tags/16.4.0.tar.gz",
		archive: "glslang-16.4.0.tar.gz",
		options: []string{
			"-DBUILD_EXTERNAL=OFF", "-DBUILD_SHARED_LIBS=OFF", "-DGLSLANG_TESTS=OFF",
			"-DENABLE_GLSLANG_BINARIES=OFF", "-DENABLE_HLSL=OFF", "-DENABLE_OPT=OFF",
			"-DENABLE_RTTI=OFF", "-DGLSLANG_ENABLE_INSTALL=ON", "-DCMAKE_POSITION_INDEPENDENT_CODE=ON",
		},
		installed: []string{"glslang-config.cmake", "glslangConfig.cmake"},
	}
	vulkanHeadersDependency = sourceDependency{
		name:      "vulkan-headers",
		url:       "https://github.com/KhronosGroup/Vulkan-Headers/archive/refs/tags/vulkan-sdk-1.4.363.0.tar.gz",
		archive:   "Vulkan-Headers-1.4.363.tar.gz",
		options:   []string{"-DVULKAN_HEADERS_ENABLE_TESTS=OFF", "-DVULKAN_HEADERS_ENABLE_MODULE=OFF"},
		installed: []string{"VulkanHeadersConfig.cmake"},
	}
	zlibDependency = sourceDependency{
		name:      "zlib",
		url:       "https://github.com/madler/zlib/releases/download/v1.3.1/zlib-1.3.1.tar.gz",
		archive:   "zlib-1.3.1.tar.gz",
		options:   []string{"-DZLIB_BUILD_EXAMPLES=OFF", "-DCMAKE_POSITION_INDEPENDENT_CODE=ON"},
		installed: []string{"zlib.h"},
	}
	curlDependency = curlDependencyFor(runtime.GOOS)
)

// vulkanOnlyMarkers proves the audited static Vulkan-only profile was built,
// so prefixes predating the markers are rebuilt once with the current profile.
// (Dependencies.cmake probes the SDL3 library itself to decide whether the
// OpenGL stubs are needed.)
var vulkanOnlyMarkers = map[string]string{
	"sdl3-vulkan":    "SDL3VulkanOnly.cmake",
	"glslang-vulkan": "GlslangVulkanOnly.cmake",
}

func ensureVulkanOnlyMarker(prefix, configDir, marker string) {
	if configDir == "" || marker == "" {
		return
	}
	path := filepath.Join(configDir, marker)
	if _, err := os.Stat(path); err == nil {
		return
	}
	_ = os.MkdirAll(configDir, 0755)
	_ = os.WriteFile(path, []byte("# Audited static Vulkan-only profile.\n"), 0644)
}

func installGraphicsDependencies(b dependencyBuilder) error {
	// Prefixes installed before the Vulkan-only markers existed (notably SDL
	// built with Wayland ON) are rebuilt once with the current profile.
	for _, dep := range []sourceDependency{sdl3Dependency, glslangDependency} {
		prefix := b.prefix(dep)
		if _, err := os.Stat(prefix); err != nil {
			continue
		}
		if _, ok := findConfigDir(prefix, dep.installed...); !ok {
			continue
		}
		marker := vulkanOnlyMarkers[dep.name]
		found := false
		_ = filepath.WalkDir(prefix, func(path string, entry os.DirEntry, err error) error {
			if err == nil && !entry.IsDir() && entry.Name() == marker {
				found = true
			}
			return nil
		})
		if !found {
			b.log("Rebuilding %s with the current Vulkan-only profile...", dep.name)
			_ = os.RemoveAll(prefix)
			_ = os.RemoveAll(filepath.Join(b.buildDir, dep.name+"-build"))
		} else if runtime.GOOS == "linux" && dep.name == sdl3Dependency.name && !hasLinuxDisplayDriver(prefix, filepath.Join(b.buildDir, dep.name+"-build")) {
			b.log("Rebuilding %s (previous build has no X11 or Wayland video driver)...", dep.name)
			_ = os.RemoveAll(prefix)
			_ = os.RemoveAll(filepath.Join(b.buildDir, dep.name+"-build"))
		}
	}
	sdlDir, err := b.install(sdl3Dependency)
	if err != nil {
		return err
	}
	if runtime.GOOS == "linux" && !hasLinuxDisplayDriver(b.prefix(sdl3Dependency), filepath.Join(b.buildDir, sdl3Dependency.name+"-build")) {
		return fmt.Errorf("SDL3 built without an X11 or Wayland video driver (only dummy/offscreen would be available). Install X11 or Wayland development headers (e.g. libx11-dev, libxext-dev, libxrandr-dev, libxi-dev, libxcursor-dev, or libwayland-dev, libxkbcommon-dev), or on immutable distros (SteamOS, Bazzite, Fedora Silverblue) build inside a distrobox/toolbox container with those headers")
	}
	ensureVulkanOnlyMarker(b.prefix(sdl3Dependency), sdlDir, vulkanOnlyMarkers[sdl3Dependency.name])
	glslangDir, err := b.install(glslangDependency)
	if err != nil {
		return err
	}
	ensureVulkanOnlyMarker(b.prefix(glslangDependency), glslangDir, vulkanOnlyMarkers[glslangDependency.name])
	return nil
}

// hasLinuxDisplayDriver reports whether the installed SDL3 prefix (or its build
// directory) has at least one real Linux display driver (X11 or Wayland).
// SDL3 does not install SDL_build_config.h into the install prefix, so we check
// SDL_build_config.h in any provided buildDirs first and fall back to checking
// libSDL3.a for X11_bootstrap / Wayland_bootstrap symbols.
func hasLinuxDisplayDriver(prefix string, buildDirs ...string) bool {
	searchRoots := append([]string{prefix}, buildDirs...)
	for _, root := range searchRoots {
		if root == "" {
			continue
		}
		var cfgPaths []string
		direct := filepath.Join(root, "include", "SDL3", "SDL_build_config.h")
		if _, err := os.Stat(direct); err == nil {
			cfgPaths = append(cfgPaths, direct)
		} else {
			_ = filepath.WalkDir(root, func(path string, entry os.DirEntry, walkErr error) error {
				if walkErr == nil && !entry.IsDir() && entry.Name() == "SDL_build_config.h" {
					cfgPaths = append(cfgPaths, path)
				}
				return nil
			})
		}
		for _, cfgPath := range cfgPaths {
			data, err := os.ReadFile(cfgPath)
			if err != nil {
				continue
			}
			for _, line := range strings.Split(string(data), "\n") {
				trimmed := strings.TrimSpace(line)
				if trimmed == "#define SDL_VIDEO_DRIVER_X11 1" || trimmed == "#define SDL_VIDEO_DRIVER_WAYLAND 1" {
					return true
				}
			}
			return false
		}
	}
	if libPath, ok := findFile(prefix, "libSDL3.a", "libSDL3-static.a"); ok {
		if data, err := os.ReadFile(libPath); err == nil {
			return bytes.Contains(data, []byte("X11_bootstrap\x00")) || bytes.Contains(data, []byte("Wayland_bootstrap\x00"))
		}
	}
	return false
}

// patchSDL3WaylandIncludeOrder removes SYSTEM from SDL3's generated Wayland
// protocol include directory so zig cc (-isystem after /usr/include) cannot
// shadow SDL's bundled wayland-client-protocol.h with older system headers.
func patchSDL3WaylandIncludeOrder(source string) error {
	path := filepath.Join(source, "cmake", "sdlchecks.cmake")
	data, err := os.ReadFile(path)
	if err != nil {
		if os.IsNotExist(err) {
			return nil
		}
		return err
	}
	const oldLine = `sdl_include_directories(PRIVATE SYSTEM BEFORE "${SDL3_BINARY_DIR}/wayland-generated-protocols")`
	const newLine = `sdl_include_directories(PRIVATE BEFORE "${SDL3_BINARY_DIR}/wayland-generated-protocols")`
	if !bytes.Contains(data, []byte(oldLine)) {
		return nil
	}
	updated := bytes.ReplaceAll(data, []byte(oldLine), []byte(newLine))
	return os.WriteFile(path, updated, 0644)
}

// zlibStaticNames are the static library names zlib's CMake build installs.
var zlibStaticNames = []string{"zlibstatic.lib", "zs.lib", "libzlibstatic.a", "libz.a"}

// bundledLibraries holds the CMake definitions pointing SplatPortEngine
// at the libraries the Builder built.
type bundledLibraries struct {
	vulkanHeaders string // install prefix, empty when the system provides it
	zlibDefines   []string
	gameDefines   []string
	prefixes      []string
}

func installVulkanHeaders(b dependencyBuilder) (bundledLibraries, error) {
	dir, err := b.install(vulkanHeadersDependency)
	if err != nil {
		return bundledLibraries{}, err
	}
	prefix := b.prefix(vulkanHeadersDependency)
	return bundledLibraries{
		vulkanHeaders: prefix,
		gameDefines:   []string{"-DVulkanHeaders_DIR=" + dir},
		prefixes:      []string{prefix},
	}, nil
}

func installZlib(b dependencyBuilder, libs *bundledLibraries) error {
	zlibInclude, err := b.install(zlibDependency)
	if err != nil {
		return err
	}
	zlibLib, ok := findFile(b.prefix(zlibDependency), zlibStaticNames...)
	if !ok {
		return fmt.Errorf("zlib has no static library (%s) in %s", strings.Join(zlibStaticNames, ", "), b.prefix(zlibDependency))
	}
	libs.zlibDefines = zlibDefines(zlibInclude, zlibLib)
	libs.gameDefines = append(libs.gameDefines, libs.zlibDefines...)
	libs.prefixes = append(libs.prefixes, b.prefix(zlibDependency))
	return nil
}

func installCurl(b dependencyBuilder, libs *bundledLibraries) error {
	curlDir, err := b.install(curlDependencyFor(runtime.GOOS))
	if err != nil {
		return err
	}
	libs.gameDefines = append(libs.gameDefines, "-DCURL_DIR="+curlDir)
	libs.prefixes = append(libs.prefixes, b.prefix(curlDependency))
	return nil
}

func installZlibAndCurl(b dependencyBuilder, libs *bundledLibraries) error {
	if err := installZlib(b, libs); err != nil {
		return err
	}
	return installCurl(b, libs)
}

// zlibDefines points FindZLIB at one library. ZLIB_LIBRARY_RELEASE is set
// too: FindZLIB links a cached ZLIB_LIBRARY_RELEASE before ZLIB_LIBRARY, so a
// build folder that once found another zlib would keep linking its DLL.
func zlibDefines(include, library string) []string {
	return []string{"-DZLIB_INCLUDE_DIR=" + include, "-DZLIB_LIBRARY=" + library, "-DZLIB_LIBRARY_RELEASE=" + library}
}

// locateVolk prefers volk the Builder installed, then a system volk (when not
// using the hermetic userspace compiler), and builds it otherwise.
func locateVolk(b dependencyBuilder, dep sourceDependency) (string, string, error) {
	if dir, ok := b.installedDir(dep); ok {
		return dir, b.prefix(dep), nil
	}
	if !prereq.UsingUserspaceCompiler() {
		if config, err := findVolkConfig(b.buildDir); err == nil && !strings.HasPrefix(config, b.prefix(dep)) {
			dir := filepath.Dir(config)
			p := filepath.Dir(dir)
			if filepath.Base(p) == "cmake" {
				p = filepath.Dir(p)
			}
			return dir, filepath.Dir(p), nil
		}
	}
	dir, err := b.install(dep)
	return dir, b.prefix(dep), err
}

const (
	imguiDockingURL = "https://github.com/ocornut/imgui/archive/refs/heads/docking.tar.gz"
	miniaudioURL    = "https://raw.githubusercontent.com/mackron/miniaudio/0.11.25/miniaudio.h"
	miniaudioSHA256 = "ac7af4de748b7e26b777f37e01cee313a308a7296a3eb080e2906b320cc55c89"
	nlohmannURL     = "https://github.com/nlohmann/json/releases/download/v3.11.3/json.hpp"
	nlohmannSHA256  = "9bea4c8066ef4a1c206b2be5a36302f8926f7fdc6087af5d20b417d0cf103ea6"
	catch2URL       = "https://github.com/catchorg/Catch2/archive/refs/tags/v3.7.1.tar.gz"
)

// prepareHeaderDependencies downloads imgui, miniaudio, nlohmann/json, and
// (when building tests) Catch2 into build/ from official upstream URLs so
// CMake never needs git or network access at configure time and never mutates
// the source tree.
func prepareHeaderDependencies(b dependencyBuilder, includeTests bool, libs *bundledLibraries) error {
	if err := b.context().Err(); err != nil {
		return err
	}
	// 1. nlohmann/json.hpp installed as a local CMake package under build/deps/nlohmann_json
	nlohmannPrefix := filepath.Join(b.prefixRoot, "nlohmann_json")
	jsonTarget := filepath.Join(nlohmannPrefix, "include", "nlohmann", "json.hpp")
	if _, err := os.Stat(jsonTarget); err != nil {
		jsonArchive := filepath.Join(b.downloads, "nlohmann-json-3.11.3.hpp")
		if err := ensureVerifiedDownload(b.context(), jsonArchive, nlohmannURL, nlohmannSHA256, "nlohmann/json", b.log); err != nil {
			return err
		}
		if err := copySingleFile(jsonArchive, jsonTarget); err != nil {
			return err
		}
	}
	nlohmannCfgDir, err := writeNlohmannConfig(nlohmannPrefix)
	if err != nil {
		return err
	}
	libs.gameDefines = append(libs.gameDefines, "-Dnlohmann_json_DIR="+nlohmannCfgDir)
	libs.prefixes = append(libs.prefixes, nlohmannPrefix)

	// 2. miniaudio.h staged into build/miniaudio-source for FetchContent
	miniaudioSource := filepath.Join(b.buildDir, "miniaudio-source")
	miniaudioTarget := filepath.Join(miniaudioSource, "miniaudio.h")
	if _, err := os.Stat(miniaudioTarget); err != nil {
		miniaudioCache := filepath.Join(b.downloads, "miniaudio-0.11.25.h")
		if err := ensureVerifiedDownload(b.context(), miniaudioCache, miniaudioURL, miniaudioSHA256, "miniaudio", b.log); err != nil {
			return err
		}
		if err := copySingleFile(miniaudioCache, miniaudioTarget); err != nil {
			return err
		}
	}
	libs.gameDefines = append(libs.gameDefines, "-DFETCHCONTENT_SOURCE_DIR_MINIAUDIO="+miniaudioSource)

	// 3. Dear ImGui (docking)
	imguiArchive := filepath.Join(b.downloads, "imgui-docking.tar.gz")
	if _, err := os.Stat(imguiArchive); err != nil {
		b.log("Downloading Dear ImGui (docking)...")
		if err := downloadFile(b.context(), imguiDockingURL, imguiArchive); err != nil {
			return fmt.Errorf("downloading imgui: %w", err)
		}
	}
	imguiSource := filepath.Join(b.buildDir, "imgui-source")
	if _, err := os.Stat(filepath.Join(imguiSource, "imgui.cpp")); err != nil {
		_ = os.RemoveAll(imguiSource)
		if err := os.MkdirAll(imguiSource, 0755); err != nil {
			return err
		}
		if err := extractTarGzStrip1(imguiArchive, imguiSource); err != nil {
			return fmt.Errorf("extracting imgui: %w", err)
		}
	}
	libs.gameDefines = append(libs.gameDefines, "-DFETCHCONTENT_SOURCE_DIR_IMGUI="+imguiSource)

	// 4. Catch2 v3.7.1 when building the test suite
	if includeTests {
		catch2Archive := filepath.Join(b.downloads, "Catch2-3.7.1.tar.gz")
		if _, err := os.Stat(catch2Archive); err != nil {
			b.log("Downloading Catch2 v3.7.1...")
			if err := downloadFile(b.context(), catch2URL, catch2Archive); err != nil {
				return fmt.Errorf("downloading Catch2: %w", err)
			}
		}
		catch2Source := filepath.Join(b.buildDir, "catch2-source")
		if _, err := os.Stat(filepath.Join(catch2Source, "CMakeLists.txt")); err != nil {
			_ = os.RemoveAll(catch2Source)
			if err := os.MkdirAll(catch2Source, 0755); err != nil {
				return err
			}
			if err := extractTarGzStrip1(catch2Archive, catch2Source); err != nil {
				return fmt.Errorf("extracting Catch2: %w", err)
			}
		}
		libs.gameDefines = append(libs.gameDefines, "-DFETCHCONTENT_SOURCE_DIR_CATCH2="+catch2Source)
	}
	return nil
}

func writeNlohmannConfig(prefix string) (string, error) {
	cfgDir := filepath.Join(prefix, "lib", "cmake", "nlohmann_json")
	if err := os.MkdirAll(cfgDir, 0755); err != nil {
		return "", err
	}
	cfgPath := filepath.Join(cfgDir, "nlohmann_jsonConfig.cmake")
	content := `if(NOT TARGET nlohmann_json::nlohmann_json)
    add_library(nlohmann_json INTERFACE)
    add_library(nlohmann_json::nlohmann_json ALIAS nlohmann_json)
    get_filename_component(_nlohmann_prefix "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
    target_include_directories(nlohmann_json INTERFACE "${_nlohmann_prefix}/include")
endif()
`
	if existing, err := os.ReadFile(cfgPath); err == nil && bytes.Equal(existing, []byte(content)) {
		return cfgDir, nil
	}
	if err := os.WriteFile(cfgPath, []byte(content), 0644); err != nil {
		return "", err
	}
	return cfgDir, nil
}

func ensureVerifiedDownload(ctx context.Context, dest, url, expectedHash, label string, log logFunc) error {
	if ctx == nil {
		ctx = context.Background()
	}
	if err := ctx.Err(); err != nil {
		return err
	}
	if _, err := os.Stat(dest); err == nil {
		if h, hErr := fileHash(dest); hErr == nil && (expectedHash == "" || strings.EqualFold(h, expectedHash)) {
			return nil
		}
		_ = os.Remove(dest)
	}
	log("Downloading %s...", label)
	if err := downloadFile(ctx, url, dest); err != nil {
		return fmt.Errorf("downloading %s: %w", label, err)
	}
	if expectedHash != "" {
		h, err := fileHash(dest)
		if err != nil || !strings.EqualFold(h, expectedHash) {
			_ = os.Remove(dest)
			return fmt.Errorf("integrity check failed for %s", label)
		}
	}
	return nil
}

// extractTarGzStrip1 extracts a .tar.gz archive into destDir, stripping the
// top-level directory component without relying on an external tar binary.
func extractTarGzStrip1(archivePath, destDir string) error {
	f, err := os.Open(archivePath)
	if err != nil {
		return err
	}
	defer f.Close()
	gz, err := gzip.NewReader(f)
	if err != nil {
		return err
	}
	defer gz.Close()

	absDest, err := filepath.Abs(destDir)
	if err != nil {
		return err
	}
	tr := tar.NewReader(gz)
	for {
		hdr, err := tr.Next()
		if err == io.EOF {
			break
		}
		if err != nil {
			return err
		}
		clean := filepath.ToSlash(filepath.Clean(hdr.Name))
		clean = strings.TrimPrefix(clean, "./")
		idx := strings.IndexByte(clean, '/')
		if idx < 0 {
			continue
		}
		rel := clean[idx+1:]
		if rel == "" || rel == "." || strings.HasPrefix(rel, "../") || rel == ".." || filepath.IsAbs(rel) {
			continue
		}
		target := filepath.Join(absDest, filepath.FromSlash(rel))
		if !strings.HasPrefix(target, absDest+string(filepath.Separator)) && target != absDest {
			continue
		}

		switch hdr.Typeflag {
		case tar.TypeDir:
			if err := os.MkdirAll(target, 0755); err != nil {
				return err
			}
		case tar.TypeSymlink:
			if filepath.IsAbs(hdr.Linkname) {
				continue
			}
			linkTarget := filepath.Clean(filepath.Join(filepath.Dir(target), hdr.Linkname))
			if !strings.HasPrefix(linkTarget, absDest+string(filepath.Separator)) {
				continue
			}
			if err := os.MkdirAll(filepath.Dir(target), 0755); err != nil {
				return err
			}
			_ = os.Remove(target)
			if err := os.Symlink(hdr.Linkname, target); err != nil {
				return err
			}
		case tar.TypeReg, tar.TypeRegA:
			if err := os.MkdirAll(filepath.Dir(target), 0755); err != nil {
				return err
			}
			mode := os.FileMode(hdr.Mode) & os.ModePerm
			if mode == 0 {
				mode = 0644
			}
			out, err := os.OpenFile(target, os.O_CREATE|os.O_WRONLY|os.O_TRUNC, mode)
			if err != nil {
				return err
			}
			if _, err := io.Copy(out, tr); err != nil {
				out.Close()
				return err
			}
			if err := out.Close(); err != nil {
				return err
			}
		}
	}
	return nil
}
