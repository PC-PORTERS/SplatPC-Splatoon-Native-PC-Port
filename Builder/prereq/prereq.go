package prereq

import (
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"runtime"
	"slices"
	"strconv"
	"strings"

	"splatpc-builder/proc"
)

type CheckItem struct {
	ID           string
	Name         string
	Category     string // "Tool", "Compiler", "Library"
	Required     bool
	Found        bool
	Userspace    bool
	Downloadable bool
	Version      string
	Path         string
	ErrorMsg     string
	InstallCmd   string
}

type CheckReport struct {
	Items               []CheckItem
	AllRequiredMet      bool
	MissingDownloadable []string
	OSName              string
	Distro              string
	// InstallSteps install the missing required tools on this system their
	// commands one per line are InstallScripts
	InstallSteps  []InstallStep
	InstallScript string
}

func DetectDistro() string {
	if runtime.GOOS != "linux" {
		return runtime.GOOS
	}
	data, err := os.ReadFile("/etc/os-release")
	if err != nil {
		return "linux"
	}
	content := string(data)
	if strings.Contains(content, "ID=arch") || strings.Contains(content, "ID_LIKE=arch") {
		return "arch"
	}
	if strings.Contains(content, "ID=ubuntu") || strings.Contains(content, "ID=debian") || strings.Contains(content, "ID_LIKE=debian") {
		return "debian"
	}
	if strings.Contains(content, "ID=fedora") || strings.Contains(content, "ID_LIKE=rhel") {
		return "fedora"
	}
	if strings.Contains(content, "ID=opensuse") || strings.Contains(content, "ID_LIKE=suse") {
		return "opensuse"
	}
	return "linux"
}

func RunChecks() CheckReport {
	report := CheckReport{
		Items:  make([]CheckItem, 0),
		OSName: runtime.GOOS,
		Distro: DetectDistro(),
	}

	toolsRoot := UserToolsDir()

	report.Items = append(report.Items,
		newCMakeCheck(toolsRoot),
		newGitCheck(toolsRoot),
		newPythonCheck(toolsRoot),
		newCompilerCheck(toolsRoot),
		newNinjaCheck(toolsRoot),
		newVulkanCheck(),
	)

	if runtime.GOOS == "linux" {
		report.Items = append(report.Items, linuxCheckItems(toolsRoot)...)
	}

	report.Items = append(report.Items, newGPUCheck())

	report.AllRequiredMet = true
	for _, item := range report.Items {
		if item.Required && !item.Found {
			report.AllRequiredMet = false
			break
		}
	}
	report.MissingDownloadable = DownloadableMissingTools(report)

	missing := missingRequired(report.Items)
	var partialVS *VisualStudio
	if runtime.GOOS == "windows" && slices.Contains(missing, "compiler") {
		if vs, ok := findVisualStudioWithoutCpp(); ok {
			partialVS = &vs
		}
	}
	report.InstallSteps = installSteps(report.Distro, missing, partialVS)
	report.InstallScript = installScript(report.InstallSteps, missing)
	return report
}

func newCMakeCheck(toolsRoot string) CheckItem {
	item := CheckItem{
		ID: "cmake", Name: "CMake (>= 3.20)", Category: "Tool",
		Required: true, Downloadable: true,
	}
	checkCMake(&item, toolsRoot)
	return item
}

func newGitCheck(toolsRoot string) CheckItem {
	item := CheckItem{
		ID: "git", Name: "Git", Category: "Tool",
		Required: true, Downloadable: true,
	}
	checkGit(&item, toolsRoot)
	return item
}

func newPythonCheck(toolsRoot string) CheckItem {
	item := CheckItem{
		ID: "python3", Name: "Python 3 (>= 3.12, optional)", Category: "Tool",
		Required: false, Downloadable: true,
	}
	python, versionLine, ok := FindPython()
	if !ok {
		item.ErrorMsg = "Optional (only needed for HD texture upscaling)"
		return item
	}
	item.Path = strings.Join(python, " ")
	v := parseVersion(versionLine)
	if isVersionOlder(v, "3.12") {
		item.Version = v
		item.ErrorMsg = fmt.Sprintf("Python %s is older than 3.12 (optional; >= 3.12 recommended for HD texture upscaling)", v)
		return item
	}
	setToolFound(&item, item.Path, v, isUnderDir(python[0], toolsRoot))
	return item
}

func newCompilerCheck(toolsRoot string) CheckItem {
	item := CheckItem{
		ID: "compiler", Name: "C++ Compiler (GCC / Clang / MSVC)", Category: "Compiler",
		Required: true, Downloadable: true,
	}
	checkCompilers(&item, toolsRoot)
	return item
}

func newNinjaCheck(toolsRoot string) CheckItem {
	item := CheckItem{
		ID: "ninja", Name: "Ninja Build System", Category: "Tool",
		Required: false, Downloadable: true,
	}
	path, ok := LookPath("ninja")
	if !ok {
		item.ErrorMsg = "Optional (speeds up compilation significantly)"
		return item
	}
	var version string
	if out, err := proc.Command(path, "--version").Output(); err == nil {
		version = strings.TrimSpace(string(out))
	}
	setToolFound(&item, path, version, isUnderDir(path, toolsRoot))
	return item
}

func newVulkanCheck() CheckItem {
	item := CheckItem{
		ID: "vulkan", Name: "Vulkan Headers / SDK", Category: "Library",
		Required: true,
	}
	checkVulkan(&item)
	return item
}

func linuxCheckItems(toolsRoot string) []CheckItem {
	appImageItem := CheckItem{
		ID: "appimagetool", Name: "AppImageTool (Linux AppImage)", Category: "Tool",
		Required: false, Downloadable: true,
	}
	if path, ok := LookPath("appimagetool"); ok {
		appImageItem.Found = true
		appImageItem.Path = path
		if isUnderDir(path, toolsRoot) {
			appImageItem.Userspace = true
			appImageItem.Version = "userspace"
		} else {
			appImageItem.Version = "System"
		}
	} else {
		appImageItem.ErrorMsg = "Optional (needed for standalone Linux AppImage packaging)"
	}

	zlibItem := newUserspaceOrSystemLibCheck("zlib", "zlib development headers", HasSystemZlib)
	curlItem := newUserspaceOrSystemLibCheck("libcurl", "libcurl development headers", HasSystemCurl)

	displayItem := CheckItem{
		ID: "display_headers", Name: "X11 / Wayland development headers", Category: "Library",
		Required: true,
	}
	if hasLinuxDisplayHeaders() {
		displayItem.Found = true
		displayItem.Version = "System Headers"
	} else {
		displayItem.ErrorMsg = "Missing X11 or Wayland development headers (SDL3 cannot open a window without them; on immutable distros, build inside a distrobox/toolbox container)"
	}

	return []CheckItem{appImageItem, zlibItem, curlItem, displayItem}
}

func newUserspaceOrSystemLibCheck(id, name string, hasSystem func() bool) CheckItem {
	item := CheckItem{
		ID: id, Name: name, Category: "Library",
		Required: true, Found: true,
	}
	if hasSystem() && !UsingUserspaceCompiler() {
		item.Version = "System"
		return item
	}
	item.Userspace = true
	item.Version = "built by the Builder (userspace)"
	return item
}

func newGPUCheck() CheckItem {
	gpu := DetectGPU()
	item := CheckItem{
		ID: "gpu_nvidia", Name: "Graphics Card (GPU)", Category: "Hardware",
		Required: false, Found: true, Version: gpu.Name,
	}
	if gpu.IsNvidia {
		item.Name = "NVIDIA GPU (CUDA / HD Textures)"
		item.ErrorMsg = "Compatible NVIDIA GPU detected: " + gpu.Name
	} else {
		item.ErrorMsg = gpu.StatusMessage
	}
	return item
}

func toolCandidates(name string) []string {
	var candidates []string
	if path, ok := LookPath(name); ok {
		candidates = append(candidates, path)
	}
	if !UserspaceOnly() {
		if sysPath, err := exec.LookPath(name); err == nil && !slices.Contains(candidates, sysPath) {
			candidates = append(candidates, sysPath)
		}
	}
	return candidates
}

func setToolFound(item *CheckItem, path, version string, userspace bool) {
	item.Found = true
	item.Path = path
	item.Version = version
	item.Userspace = userspace
	if !userspace {
		return
	}
	if item.Version != "" {
		item.Version += " (userspace)"
		return
	}
	item.Version = "userspace"
}

func checkCMake(item *CheckItem, toolsRoot string) {
	candidates := toolCandidates("cmake")
	if len(candidates) == 0 {
		item.ErrorMsg = "CMake is not installed or not in PATH"
		return
	}
	var vs VisualStudio
	var hasVS bool
	if runtime.GOOS == "windows" && !UserspaceOnly() {
		vs, hasVS = FindVisualStudio()
	}

	var firstErr, firstPath, firstVer string
	for _, path := range candidates {
		out, err := proc.Command(path, "--version").Output()
		if err != nil {
			continue
		}
		v := parseVersion(string(out))
		if firstPath == "" {
			firstPath = path
			firstVer = v
		}
		if isVersionOlder(v, "3.20") {
			if firstErr == "" {
				firstErr = fmt.Sprintf("CMake %s is too old (>= 3.20 required)", v)
			}
			continue
		}
		if hasVS {
			if msg := cmakeSupportsVisualStudio(v, vs); msg != "" {
				if firstErr == "" {
					firstErr = msg
				}
				continue
			}
		}
		setToolFound(item, path, v, isUnderDir(path, toolsRoot))
		return
	}
	item.Path = firstPath
	item.Version = firstVer
	if firstErr != "" {
		item.ErrorMsg = firstErr
		return
	}
	item.ErrorMsg = "CMake could not be executed"
}

func checkGit(item *CheckItem, toolsRoot string) {
	candidates := toolCandidates("git")
	if len(candidates) == 0 {
		item.ErrorMsg = "Git is not installed or not in PATH"
		return
	}

	for _, path := range candidates {
		out, err := proc.Command(path, "--version").Output()
		if err != nil {
			continue
		}
		v := parseVersion(string(out))
		if v == "" {
			v = strings.TrimSpace(string(out))
		}
		setToolFound(item, path, v, isUnderDir(path, toolsRoot))
		return
	}

	item.Path = candidates[0]
	item.ErrorMsg = "Git could not be executed"
}

func checkCompilers(item *CheckItem, toolsRoot string) {
	if !UserspaceOnly() {
		// Prefer system compilers or Visual Studio first; fall back to userspace toolchain.
		compilers := []string{"g++", "clang++", "cl"}
		for _, c := range compilers {
			if path, err := exec.LookPath(c); err == nil && !isUnderDir(path, toolsRoot) {
				setCompilerFound(item, path, c, false)
				return
			}
		}
		if runtime.GOOS == "windows" {
			if vs, ok := FindVisualStudio(); ok {
				item.Found = true
				item.Path = vs.Path
				item.Version = "MSVC (" + vs.DisplayName + " " + vs.Version + ")"
				return
			}
		}
	}
	if path, ok := LookPath("clang++"); ok && isUnderDir(path, toolsRoot) {
		setCompilerFound(item, path, "clang++", true)
		return
	}
	if runtime.GOOS == "windows" {
		item.ErrorMsg = "No C++ compiler found (Visual Studio Build Tools or userspace LLVM-MinGW)"
		return
	}
	item.ErrorMsg = "No C++ compiler found (system g++/clang++ or userspace Zig toolchain)"
}

func setCompilerFound(item *CheckItem, path, cmdName string, userspace bool) {
	item.Found = true
	item.Path = path
	item.Userspace = userspace
	if out, err := proc.Command(path, "--version").Output(); err == nil {
		lines := strings.Split(string(out), "\n")
		if len(lines) > 0 {
			item.Version = strings.TrimSpace(lines[0])
		}
	}
	if item.Version == "" {
		item.Version = cmdName
	}
	if userspace {
		item.Version += " (userspace)"
	}
}

// HasSystemVulkan reports whether a CMake VulkanHeaders config package is
// available from the OS or VULKAN_SDK (matching find_package(VulkanHeaders CONFIG)).
func HasSystemVulkan() bool {
	if runtime.GOOS == "windows" || UserspaceOnly() {
		return false
	}
	if sdk := os.Getenv("VULKAN_SDK"); sdk != "" {
		for _, sub := range []string{
			filepath.Join(sdk, "share", "cmake", "VulkanHeaders", "VulkanHeadersConfig.cmake"),
			filepath.Join(sdk, "lib", "cmake", "VulkanHeaders", "VulkanHeadersConfig.cmake"),
		} {
			if fileExists(sub) {
				return true
			}
		}
	}
	paths := []string{
		"/usr/share/cmake/VulkanHeaders/VulkanHeadersConfig.cmake",
		"/usr/lib/cmake/VulkanHeaders/VulkanHeadersConfig.cmake",
		"/usr/local/share/cmake/VulkanHeaders/VulkanHeadersConfig.cmake",
		"/usr/local/lib/cmake/VulkanHeaders/VulkanHeadersConfig.cmake",
	}
	for _, p := range paths {
		if fileExists(p) {
			return true
		}
	}
	return false
}

// HasSystemZlib reports whether zlib development headers are present on the OS.
func HasSystemZlib() bool {
	if runtime.GOOS != "linux" || UserspaceOnly() {
		return false
	}
	return fileExists("/usr/include/zlib.h") || fileExists("/usr/local/include/zlib.h") || pkgConfigExists("zlib")
}

// HasSystemCurl reports whether libcurl development headers are present on the OS.
func HasSystemCurl() bool {
	if runtime.GOOS != "linux" || UserspaceOnly() {
		return false
	}
	return fileExists("/usr/include/curl/curl.h") || fileExists("/usr/local/include/curl/curl.h") || pkgConfigExists("libcurl")
}

func hasLinuxDisplayHeaders() bool {
	if runtime.GOOS != "linux" {
		return false
	}
	hasX11 := (hasIncludeFile("X11/Xlib.h") && hasIncludeFile("X11/extensions/Xext.h")) ||
		(pkgConfigExists("x11") && pkgConfigExists("xext"))
	hasWayland := (hasIncludeFile("wayland-client.h") && hasIncludeFile("xkbcommon/xkbcommon.h")) ||
		(pkgConfigExists("wayland-client") && pkgConfigExists("xkbcommon"))
	return hasX11 || hasWayland
}

func hasIncludeFile(rel string) bool {
	dirs := []string{"/usr/include", "/usr/local/include"}
	for _, envVar := range []string{"CPATH", "C_INCLUDE_PATH"} {
		if val := os.Getenv(envVar); val != "" {
			dirs = append(dirs, filepath.SplitList(val)...)
		}
	}
	for _, dir := range dirs {
		if dir != "" && fileExists(filepath.Join(dir, rel)) {
			return true
		}
	}
	return false
}

func checkVulkan(item *CheckItem) {
	if runtime.GOOS == "windows" {
		// The Builder downloads and builds Vulkan-Headers itself on Windows.
		item.Found = true
		item.Userspace = true
		item.Version = "built by the Builder (userspace)"
		return
	}
	if !UsingUserspaceCompiler() && HasSystemVulkan() {
		if sdk := os.Getenv("VULKAN_SDK"); sdk != "" {
			item.Found = true
			item.Path = sdk
			item.Version = "SDK"
			return
		}
		paths := []string{
			"/usr/share/cmake/VulkanHeaders/VulkanHeadersConfig.cmake",
			"/usr/lib/cmake/VulkanHeaders/VulkanHeadersConfig.cmake",
			"/usr/local/share/cmake/VulkanHeaders/VulkanHeadersConfig.cmake",
			"/usr/local/lib/cmake/VulkanHeaders/VulkanHeadersConfig.cmake",
		}
		for _, p := range paths {
			if fileExists(p) {
				item.Found = true
				item.Path = filepath.Dir(p)
				item.Version = "System Headers"
				return
			}
		}
	}
	item.Found = true
	item.Userspace = true
	item.Version = "built by the Builder (userspace)"
}

func fileExists(p string) bool {
	_, err := os.Stat(p)
	return err == nil
}

func pkgConfigExists(pkg string) bool {
	cmd := proc.Command("pkg-config", "--exists", pkg)
	return cmd.Run() == nil
}

func parseVersion(str string) string {
	re := regexp.MustCompile(`[0-9]+(\.[0-9]+)+`)
	match := re.FindString(str)
	return match
}

func isVersionOlder(curr, req string) bool {
	currParts := strings.Split(curr, ".")
	reqParts := strings.Split(req, ".")
	for i := 0; i < len(currParts) && i < len(reqParts); i++ {
		c, _ := strconv.Atoi(currParts[i])
		r, _ := strconv.Atoi(reqParts[i])
		if c < r {
			return true
		}
		if c > r {
			return false
		}
	}
	return len(currParts) < len(reqParts)
}
