package engine

import (
	"context"
	"fmt"
	"io/fs"
	"os"
	"path/filepath"
	"runtime"
	"slices"
	"strings"
	"time"

	"splatpc-builder/mods"
	"splatpc-builder/prereq"
	"splatpc-builder/proc"
	"splatpc-builder/roms"
	"splatpc-builder/settings"
)

// ReleaseTag is injected at build time via -ldflags="-X splatpc-builder/engine.ReleaseTag=..."
// from the Git release/CI tag so CMake embeds the client version without a VERSION file.
var ReleaseTag string

var firstPartyModTargets = []string{
	"SplatPortDiscordRpcMod",
	"SplatPortPlazaSixtyFpsMod",
	"SplatPortPresentFxMod",
}

func versionDefines(releaseTag string) []string {
	tag := strings.TrimSpace(releaseTag)
	if tag != "" {
		return []string{
			fmt.Sprintf("-DSPLATPORT_APP_VERSION=%s", tag),
			fmt.Sprintf("-DSPLATPORT_BUILD_VERSION=%s", tag),
		}
	}
	return []string{
		"-DSPLATPORT_APP_VERSION=",
		"-DSPLATPORT_BUILD_VERSION=dev",
	}
}

type StepInfo struct {
	Index       int
	Total       int
	Title       string
	Description string
	Progress    float64 // 0.0 to 1.0
}

type BuildCallbacks struct {
	OnProgress func(step StepInfo)
	OnLog      func(line string)
	OnDone     func(success bool, err error, elapsed time.Duration, appImagePath string)
}

func RunBuild(ctx context.Context, repoRoot string, cfg settings.Configuration, overlays []roms.RomLayer, cb BuildCallbacks) {
	startTime := time.Now()
	totalSteps := 8
	if cfg.CreateAppImage && runtime.GOOS == "linux" {
		totalSteps = 9
	}

	buildDir := filepath.Join(repoRoot, "build")
	downloadsDir := filepath.Join(buildDir, "downloads")
	depsDir := filepath.Join(buildDir, "deps")
	manifestDir := filepath.Join(repoRoot, "Manifest")
	engineDir := filepath.Join(repoRoot, "SplatPortEngine")
	engineBuild := filepath.Join(buildDir, "splatport")
	genDir := filepath.Join(engineBuild, "generated")
	genManifestDir := filepath.Join(genDir, "Manifest")
	genGambitDir := filepath.Join(genDir, "Gambit")

	var cleanErr error
	if cfg.CleanBuild {
		cleanErr = cleanBuildDir(buildDir)
	}

	logPath := filepath.Join(buildDir, "build.log")
	buildLog := openBuildLog(logPath, cb.OnLog)
	defer buildLog.close()
	log := buildLog.printf

	if cfg.CleanBuild {
		log("Removed the previous build (--clean); downloaded archives were kept.")
		if cleanErr != nil {
			log("Warning: the previous build could not be fully removed: %v", cleanErr)
		}
	}

	progress := func(stepIdx int, title, desc string, p float64) {
		if cb.OnProgress != nil {
			cb.OnProgress(StepInfo{
				Index:       stepIdx,
				Total:       totalSteps,
				Title:       title,
				Description: desc,
				Progress:    p,
			})
		}
	}

	failDone := func(err error) {
		if ctx.Err() != nil {
			log("Build cancelled by user.")
			err = ctx.Err()
		} else {
			log("ERROR: %v", err)
			err = fmt.Errorf("%w\n\nFull log: %s", err, logPath)
		}
		if cb.OnDone != nil {
			cb.OnDone(false, err, time.Since(startTime), "")
		}
	}

	_ = os.MkdirAll(downloadsDir, 0755)
	_ = os.MkdirAll(depsDir, 0755)

	cmake := newCMakeProject(cfg.ParallelJobs)
	log("CMake generator: %s, configuration: %s", cmake.generator, buildConfig)
	deps := dependencyBuilder{
		ctx:        ctx,
		cmake:      cmake,
		buildDir:   buildDir,
		downloads:  downloadsDir,
		prefixRoot: depsDir,
		log:        log,
	}

	// STEP 1: Process and combine ROMs
	progress(1, "Preparing ROMs", "Validating and merging game dump files", 0.05)
	log("=== Step 1/8: ROM Validation ===")
	gameSourceDump := cfg.BaseDumpPath
	if len(overlays) > 0 {
		stagingROM := filepath.Join(buildDir, "staging-rom")
		stagingStamp := filepath.Join(stagingROM, stagingStampName)
		stagingFP, fpErr := stagingROMFingerprint(cfg.BaseDumpPath, overlays)
		if !cfg.CleanBuild && fpErr == nil && stampMatches(stagingStamp, stagingFP) &&
			fileExistsRegular(filepath.Join(stagingROM, "code", "Gambit.rpx")) &&
			fileExistsRegular(filepath.Join(stagingROM, "meta", "meta.xml")) {
			log("Staging ROM is already up to date; skipping merge.")
		} else {
			log("Overlays/mods detected. Merging into %s...", stagingROM)
			_ = os.RemoveAll(stagingROM)
			if err := roms.CombineROMsContext(ctx, cfg.BaseDumpPath, overlays, stagingROM, log); err != nil {
				failDone(fmt.Errorf("merging ROMs: %w", err))
				return
			}
			if fp, postErr := stagingROMFingerprint(cfg.BaseDumpPath, overlays); postErr == nil {
				_ = writeStamp(stagingStamp, fp)
			}
		}
		gameSourceDump = stagingROM
	}
	if err := ctx.Err(); err != nil {
		failDone(err)
		return
	}

	rpxPath := filepath.Join(gameSourceDump, "code", "Gambit.rpx")
	metaPath := filepath.Join(gameSourceDump, "meta", "meta.xml")
	if _, err := os.Stat(rpxPath); err != nil {
		failDone(fmt.Errorf("missing RPX file: %s", rpxPath))
		return
	}
	if _, err := os.Stat(metaPath); err != nil {
		failDone(fmt.Errorf("missing meta.xml file: %s", metaPath))
		return
	}

	log("Selecting manifest for Gambit.rpx...")
	manifestInfo, err := roms.SelectManifest(manifestDir, rpxPath)
	if err != nil {
		failDone(fmt.Errorf("unsupported game version or manifest selection failed: %w", err))
		return
	}
	selectedManifest := manifestInfo.Path
	gameRevision := manifestInfo.AppVersion
	if gameRevision == "" {
		gameRevision = "16"
	}
	log("Selected manifest: %s (%s, revision %s)", filepath.Base(selectedManifest), manifestInfo.ID, gameRevision)

	// STEP 2: Wii U Folders & Resources
	progress(2, "Wii U Resources & Fonts", "Initializing Wii U folders and Cemu replacement fonts", 0.15)
	log("=== Step 2/8: Initializing Wii U Resources ===")
	if err := PrepareWiiUResourcesContext(ctx, cfg.OutputDir, repoRoot, downloadsDir, log); err != nil {
		failDone(fmt.Errorf("preparing resources: %w", err))
		return
	}
	if err := ctx.Err(); err != nil {
		failDone(err)
		return
	}

	// STEP 3 & 4: Graphics & native dependencies
	progress(3, "Graphics Libraries", "Downloading and building SDL3 and glslang", 0.25)
	log("=== Step 3/8: SDL3 & glslang Dependencies ===")
	if err := installGraphicsDependencies(deps); err != nil {
		failDone(fmt.Errorf("building Vulkan graphics dependencies: %w", err))
		return
	}
	if err := ctx.Err(); err != nil {
		failDone(err)
		return
	}

	progress(4, "Native Libraries", "Setting up volk and the libraries the game links", 0.35)
	log("=== Step 4/8: Native Libraries ===")
	libs, volkDir, volkPrefix, err := prepareNativeDependencies(deps, false, log)
	if err != nil {
		failDone(err)
		return
	}
	if err := ctx.Err(); err != nil {
		failDone(err)
		return
	}

	// STEP 5: Configure SplatPortEngine and build SplatPortRecompiler
	progress(5, "SplatPortRecompiler", "Building the SplatPortRecompiler executable", 0.45)
	log("=== Step 5/8: SplatPortRecompiler ===")
	engineDefines := buildEngineDefines(depsDir, volkDir, volkPrefix, libs, cmake,
		fmt.Sprintf("-DSPLATPORT_RPX=%s", rpxPath),
		fmt.Sprintf("-DSPLATPORT_MANIFEST=%s", selectedManifest),
		fmt.Sprintf("-DSPLATPORT_MANIFEST_DIR=%s", manifestDir),
		fmt.Sprintf("-DSPLATPORT_GENERATED_DIR=%s", genGambitDir),
		fmt.Sprintf("-DSPLATPORT_TITLE_METADATA=%s", metaPath),
		"-DSPLATPORT_BUILD_TESTS=OFF",
	)
	recompilerExe, err := configureAndBuildRecompiler(ctx, engineDir, engineBuild, cmake, engineDefines, log)
	if err != nil {
		failDone(err)
		return
	}
	if err := ctx.Err(); err != nil {
		failDone(err)
		return
	}

	// STEP 6: Emit Manifest C++ tables and recompile RPX to C++
	progress(6, "Decompiling Gambit.rpx", "Emitting manifest tables and translating PowerPC code into native C++", 0.55)
	log("=== Step 6/8: Manifest Emission & RPX to C++ Decompilation ===")
	if err := os.MkdirAll(genManifestDir, 0755); err != nil {
		failDone(err)
		return
	}
	if err := os.MkdirAll(genGambitDir, 0755); err != nil {
		failDone(err)
		return
	}

	beforeCpp, _ := listCppFiles(genGambitDir)
	codegenStamp := filepath.Join(genDir, codegenStampName)
	codegenFP, codegenFPErr := codegenFingerprint(recompilerExe, manifestDir, selectedManifest, rpxPath)
	if !cfg.CleanBuild && codegenFPErr == nil && stampMatches(codegenStamp, codegenFP) &&
		codegenSentinelsExist(genManifestDir, genGambitDir) {
		log("Recompiler, manifests, and Gambit.rpx unchanged; skipping codegen (reusing existing generated C++).")
	} else {
		cmdManifestEmit := proc.CommandContext(ctx, recompilerExe, "manifest", "emit",
			"--manifest", selectedManifest,
			"--emit-dir", genManifestDir,
		)
		if err := runCmdWithLog(cmdManifestEmit, log); err != nil {
			failDone(fmt.Errorf("manifest C++ emission failed: %w", err))
			return
		}
		if err := ctx.Err(); err != nil {
			failDone(err)
			return
		}

		cmdRecompile := proc.CommandContext(ctx, recompilerExe, "recompile",
			"--rpx", rpxPath,
			"--output", genGambitDir,
			"--manifest", selectedManifest,
		)
		if err := runCmdWithLog(cmdRecompile, log); err != nil {
			failDone(fmt.Errorf("RPX recompilation failed: %w", err))
			return
		}
		if err := ctx.Err(); err != nil {
			failDone(err)
			return
		}
		if codegenFPErr == nil {
			_ = writeStamp(codegenStamp, codegenFP)
		}
		log("C++ code successfully generated in %s", genGambitDir)
	}
	afterCpp, _ := listCppFiles(genGambitDir)

	// STEP 7: Re-configure CMake only if Splatoon target isn't generated yet or shard files changed,
	// then build game, AOT tool, and mods
	progress(7, "Compiling Splatoon", fmt.Sprintf("C++ compilation with %d parallel jobs", cfg.ParallelJobs), 0.70)
	log("=== Step 7/8: Compiling Native Game & Mods (%d jobs) ===", cfg.ParallelJobs)
	if !cmake.hasSplatoonTarget(engineBuild) || !slices.Equal(beforeCpp, afterCpp) {
		if err := ensureCMakeConfigured(ctx, cmake, engineDir, engineBuild, engineDefines, true, log); err != nil {
			failDone(err)
			return
		}
	} else {
		log("Splatoon target already configured; skipping redundant CMake reconfigure.")
	}
	if err := ctx.Err(); err != nil {
		failDone(err)
		return
	}

	buildTargets := append([]string{"Splatoon", "SplatPortCachePrepare"}, firstPartyModTargets...)
	cmdGameBuild := proc.CommandContext(ctx, cmake.exe, cmake.buildTargetsArgs(engineBuild, buildTargets...)...)
	if err := runCmdWithLog(cmdGameBuild, log); err != nil {
		failDone(fmt.Errorf("compiling Splatoon and mods failed: %w", err))
		return
	}
	if err := ctx.Err(); err != nil {
		failDone(err)
		return
	}

	// STEP 8: Packaging game folder
	progress(8, "Packaging Game Directory", "Copying executable, mods, assets, and custom settings", 0.90)
	log("=== Step 8/8: Game Packaging ===")
	_ = os.MkdirAll(cfg.OutputDir, 0755)

	binDir := filepath.Join(engineBuild, "bin")
	exeSource, err := builtExecutable(binDir, "Splatoon")
	if err != nil {
		failDone(err)
		return
	}
	exeDest := GameExecutable(cfg.OutputDir)
	copiedExe, err := copyFileIfDifferent(exeSource, exeDest)
	if err != nil {
		failDone(fmt.Errorf("copying executable: %w", err))
		return
	}
	if copiedExe {
		_ = os.Chmod(exeDest, 0755)
	}

	if err := copyBuiltMods(filepath.Join(binDir, "mods"), filepath.Join(cfg.OutputDir, "mods"), log); err != nil {
		failDone(fmt.Errorf("copying native mods: %w", err))
		return
	}

	// Copy content and meta incrementally (skip files whose size + mtime already match)
	log("Syncing game content (content/ and meta/)...")
	contentCopied, contentSkipped, err := copyDirectoryTreeIncrementalContext(ctx, filepath.Join(gameSourceDump, "content"), filepath.Join(cfg.OutputDir, "content"))
	if err != nil && ctx.Err() != nil {
		failDone(ctx.Err())
		return
	}
	metaCopied, metaSkipped, err := copyDirectoryTreeIncrementalContext(ctx, filepath.Join(gameSourceDump, "meta"), filepath.Join(cfg.OutputDir, "meta"))
	if err != nil && ctx.Err() != nil {
		failDone(ctx.Err())
		return
	}
	log("Game assets synced: %d copied, %d unchanged.", contentCopied+metaCopied, contentSkipped+metaSkipped)

	// Ahead-of-time shader translation & SPIR-V compilation from ROM content.
	if cacheToolExe, toolErr := builtExecutable(binDir, "SplatPortCachePrepare"); toolErr == nil {
		vulkanCacheDir := filepath.Join(cfg.OutputDir, "vulkan_cache")
		aotStamp := filepath.Join(vulkanCacheDir, aotStampName)
		aotFP, aotErr := aotCacheFingerprint(cacheToolExe, gameSourceDump)
		if !cfg.CleanBuild && aotErr == nil && stampMatches(aotStamp, aotFP) && aotCachePopulated(vulkanCacheDir) {
			log("AOT shader cache is already up to date; skipping shader compilation.")
		} else {
			progress(8, "Packaging Game Directory", "Compiling game shaders ahead-of-time (this may take a few minutes)", 0.94)
			_ = os.MkdirAll(vulkanCacheDir, 0755)
			log("Compiling game shaders ahead-of-time from %s into %s (--spirv-only)...", gameSourceDump, vulkanCacheDir)
			cmdAot := proc.CommandContext(ctx, cacheToolExe, "--aot", "--spirv-only", gameSourceDump, vulkanCacheDir)
			if runErr := runCmdWithLog(cmdAot, log); runErr != nil {
				if ctx.Err() != nil {
					failDone(ctx.Err())
					return
				}
				log("Warning: AOT shader preparation finished with errors: %v", runErr)
			} else if aotErr == nil {
				_ = writeStamp(aotStamp, aotFP)
			}
		}
	} else {
		log("Warning: AOT shader tool unavailable: %v", toolErr)
	}

	if cfg.UpscaleTextures {
		log("HD Texturing enabled: preparing textures/ and texture-dump/ folders...")
		_ = os.MkdirAll(filepath.Join(cfg.OutputDir, "textures"), 0755)
		_ = os.MkdirAll(filepath.Join(cfg.OutputDir, "texture-dump"), 0755)
	}

	// Write settings.ini
	log("Writing custom settings (player nickname: %s)...", cfg.PlayerName)
	if cfg.EnableOnline && strings.TrimSpace(cfg.OnlineServer) != "" {
		log("Online multiplayer configured: server %s (pseudo: '%s')", strings.TrimSpace(cfg.OnlineServer), cfg.PlayerName)
	}
	if err := settings.WriteSettingsIni(cfg, cfg.OutputDir); err != nil {
		log("Warning: Failed to write settings.ini: %v", err)
	}
	if len(cfg.SelectedModIDs) > 0 {
		catalog := mods.CatalogWithExtras(mods.DefaultExtrasPath())
		for _, modID := range cfg.SelectedModIDs {
			entry, ok := mods.FindByIDInCatalog(catalog, modID)
			if !ok {
				continue
			}
			log("Installing mod %s (%s)...", entry.Name, entry.Version)
			if err := mods.Install(ctx, cfg.OutputDir, entry, nil); err != nil {
				log("Warning: Failed to install mod %s: %v", entry.Name, err)
			} else {
				log("Installed mod: %s (%s)", entry.Name, entry.Version)
			}
		}
	}
	// Remove the legacy AtmosphereMod.ini left by older builds (mod moved out of tree).
	_ = os.Remove(filepath.Join(cfg.OutputDir, "mods", "AtmosphereMod.ini"))
	// Remove legacy launcher scripts if present from earlier builds
	_ = os.Remove(filepath.Join(cfg.OutputDir, "Splatoon.sh"))
	_ = os.Remove(filepath.Join(cfg.OutputDir, "Launch_Splatoon.bat"))

	var appImagePath string
	// Optional STEP 9: AppImage for Linux
	if cfg.CreateAppImage && runtime.GOOS == "linux" {
		progress(9, "Packaging AppImage", "Creating portable standalone Linux AppImage", 0.96)
		log("=== Optional Step: AppImage Generation ===")
		var appErr error
		appImagePath, appErr = CreateAppImage(cfg.OutputDir, repoRoot, log)
		if appErr != nil {
			log("Warning: AppImage generation failed: %v", appErr)
		}
	}

	if cfg.CleanupDepsAfterBuild {
		log("=== Post-Build Cleanup: Removing dependencies & build cache ===")
		if _, cleanAfterErr := CleanupAfterBuild(repoRoot, cfg.OutputDir, true, log); cleanAfterErr != nil {
			log("Warning: post-build cleanup finished with errors: %v", cleanAfterErr)
		}
	}

	elapsed := time.Since(startTime)
	progress(totalSteps, "Build Complete!", fmt.Sprintf("Game ready in %.1f seconds", elapsed.Seconds()), 1.0)
	log("=== Success! The game is ready in %s ===", cfg.OutputDir)
	cb.OnDone(true, nil, elapsed, appImagePath)
}

// RunRuntimeBuild downloads and builds all native dependencies, SplatPortRecompiler,
// SplatPortRenderer, SplatPortRuntime, first-party mods, and CTest regression tests
// (when buildTests is true) without needing a game dump.
func RunRuntimeBuild(ctx context.Context, repoRoot string, cfg settings.Configuration, buildTests bool, sink func(string)) error {
	buildDir := filepath.Join(repoRoot, "build")
	downloadsDir := filepath.Join(buildDir, "downloads")
	depsDir := filepath.Join(buildDir, "deps")
	manifestDir := filepath.Join(repoRoot, "Manifest")
	engineDir := filepath.Join(repoRoot, "SplatPortEngine")
	engineBuild := filepath.Join(buildDir, "splatport")
	genDir := filepath.Join(engineBuild, "generated")
	genManifestDir := filepath.Join(genDir, "Manifest")
	genGambitDir := filepath.Join(genDir, "Gambit")

	_ = os.MkdirAll(downloadsDir, 0755)
	_ = os.MkdirAll(depsDir, 0755)

	buildLog := openBuildLog(filepath.Join(buildDir, "build.log"), sink)
	defer buildLog.close()
	log := buildLog.printf

	cmake := newCMakeProject(cfg.ParallelJobs)
	log("CMake: %s (%s)", cmake.exe, cmake.generator)

	deps := dependencyBuilder{
		ctx:        ctx,
		cmake:      cmake,
		buildDir:   buildDir,
		downloads:  downloadsDir,
		prefixRoot: depsDir,
		log:        log,
	}

	if err := installGraphicsDependencies(deps); err != nil {
		return fmt.Errorf("building Vulkan dependencies: %w", err)
	}
	libs, volkDir, volkPrefix, err := prepareNativeDependencies(deps, buildTests, log)
	if err != nil {
		return err
	}

	testsFlag := "OFF"
	if buildTests {
		testsFlag = "ON"
	}
	engineDefines := buildEngineDefines(depsDir, volkDir, volkPrefix, libs, cmake,
		fmt.Sprintf("-DSPLATPORT_MANIFEST_DIR=%s", manifestDir),
		fmt.Sprintf("-DSPLATPORT_GENERATED_DIR=%s", genGambitDir),
		"-DSPLATPORT_BUILD_TESTS="+testsFlag,
	)

	recompilerExe, err := configureAndBuildRecompiler(ctx, engineDir, engineBuild, cmake, engineDefines, log)
	if err != nil {
		return err
	}

	// Emit Manifest headers & address tables before building SplatPortRuntime/Tests.
	if err := os.MkdirAll(genManifestDir, 0755); err != nil {
		return err
	}
	defaultManifest := filepath.Join(manifestDir, "Gambit_v16.manifest")
	manifestStamp := filepath.Join(genDir, manifestEmitStampName)
	manifestFP, fpErr := codegenFingerprint(recompilerExe, manifestDir, defaultManifest, "")
	if fpErr == nil && stampMatches(manifestStamp, manifestFP) && manifestSentinelsExist(genManifestDir) {
		log("Recompiler and manifests unchanged; skipping manifest C++ emission.")
	} else {
		cmdManifestEmit := proc.CommandContext(ctx, recompilerExe, "manifest", "emit",
			"--manifest", defaultManifest,
			"--emit-dir", genManifestDir,
		)
		if err := runCmdWithLog(cmdManifestEmit, log); err != nil {
			return fmt.Errorf("manifest C++ emission failed: %w", err)
		}
		if fpErr == nil {
			_ = writeStamp(manifestStamp, manifestFP)
		}
	}

	cmdPortBuild := proc.CommandContext(ctx, cmake.exe, cmake.buildArgs(engineBuild, "")...)
	if err := runCmdWithLog(cmdPortBuild, log); err != nil {
		return fmt.Errorf("compiling SplatPortEngine runtime and tests: %w", err)
	}
	log("Runtime and dependencies built successfully in %s.", buildDir)
	return nil
}

func buildEngineDefines(depsDir, volkDir, volkPrefix string, libs bundledLibraries, cmake cmakeProject, extra ...string) []string {
	defines := append(engineBaseDefines(depsDir, volkDir, volkPrefix, libs),
		"-DSPLATPORT_BUILD_RECOMPILER=ON",
		"-DSPLATPORT_BUILD_RENDERER=ON",
		"-DSPLATPORT_BUILD_RUNTIME=ON",
		"-DSPLATPORT_BUILD_MODS=ON",
	)
	defines = append(defines, extra...)
	defines = append(defines, versionDefines(ReleaseTag)...)
	if strings.HasPrefix(cmake.generator, "Visual Studio") {
		// Parallelism on Visual Studio is managed globally by MSBuild MultiToolTask
		// (MultiProcMaxCount), so disable per-CL /MP in generated .vcxproj files.
		defines = append(defines, "-DSPLATPORT_MSVC_JOBS=0")
	}
	if cmake.isWindowsMinGW() {
		defines = append(defines,
			"-DCMAKE_EXE_LINKER_FLAGS=-static",
			"-DCMAKE_MODULE_LINKER_FLAGS=-static-libgcc -static-libstdc++ -Wl,-Bstatic -lwinpthread -Wl,-Bdynamic",
		)
	}
	return defines
}

func configureAndBuildRecompiler(ctx context.Context, engineDir, engineBuild string, cmake cmakeProject, engineDefines []string, log logFunc) (string, error) {
	if err := ensureCMakeConfigured(ctx, cmake, engineDir, engineBuild, engineDefines, false, log); err != nil {
		return "", err
	}
	cmdBuild := proc.CommandContext(ctx, cmake.exe, cmake.buildArgs(engineBuild, "SplatPortRecompiler")...)
	if err := runCmdWithLog(cmdBuild, log); err != nil {
		return "", fmt.Errorf("compiling SplatPortRecompiler: %w", err)
	}
	return builtExecutable(filepath.Join(engineBuild, "bin"), "SplatPortRecompiler")
}

func prepareNativeDependencies(deps dependencyBuilder, includeTests bool, log logFunc) (bundledLibraries, string, string, error) {
	var libs bundledLibraries
	var err error
	userspaceCC := prereq.UsingUserspaceCompiler()
	if runtime.GOOS == "windows" || userspaceCC || !prereq.HasSystemVulkan() {
		if libs, err = installVulkanHeaders(deps); err != nil {
			return bundledLibraries{}, "", "", err
		}
	}
	volkDir, volkPrefix, err := locateVolk(deps, volkDependency(libs.vulkanHeaders))
	if err != nil {
		return bundledLibraries{}, "", "", err
	}
	log("Volk ready: %s (prefix: %s)", volkDir, volkPrefix)
	if runtime.GOOS == "windows" || userspaceCC || !prereq.HasSystemZlib() {
		if err := installZlib(deps, &libs); err != nil {
			return bundledLibraries{}, "", "", err
		}
	}
	if runtime.GOOS != "windows" && (userspaceCC || !prereq.HasSystemCurl()) {
		if err := installCurl(deps, &libs); err != nil {
			return bundledLibraries{}, "", "", err
		}
	}
	if err := prepareHeaderDependencies(deps, includeTests, &libs); err != nil {
		return bundledLibraries{}, "", "", err
	}
	return libs, volkDir, volkPrefix, nil
}

func engineBaseDefines(depsDir, volkDir, volkPrefix string, libs bundledLibraries) []string {
	sdl3Prefix := filepath.Join(depsDir, "sdl3-vulkan")
	sdl3Dir, ok := findConfigDir(sdl3Prefix, "SDL3Config.cmake", "sdl3-config.cmake")
	if !ok {
		sdl3Dir = filepath.Join(sdl3Prefix, "lib", "cmake", "SDL3")
	}
	glslangPrefix := filepath.Join(depsDir, "glslang-vulkan")
	glslangDir, ok := findConfigDir(glslangPrefix, "glslang-config.cmake", "glslangConfig.cmake")
	if !ok {
		glslangDir = filepath.Join(glslangPrefix, "lib", "cmake", "glslang")
	}
	prefixes := append([]string{sdl3Prefix, glslangPrefix, volkPrefix}, libs.prefixes...)
	prefixPath := strings.Join(prefixes, ";")
	return append([]string{
		"-DSPLATPORT_RENDERER_BACKEND=Vulkan",
		fmt.Sprintf("-DSDL3_DIR=%s", sdl3Dir),
		fmt.Sprintf("-Dglslang_DIR=%s", glslangDir),
		fmt.Sprintf("-Dvolk_DIR=%s", volkDir),
		fmt.Sprintf("-DCMAKE_PREFIX_PATH=%s", prefixPath),
	}, libs.gameDefines...)
}

func syncModAssetDir(srcSub, dstSub string) error {
	entries, err := os.ReadDir(srcSub)
	if err != nil {
		return err
	}
	if err := os.MkdirAll(dstSub, 0755); err != nil {
		return err
	}
	for _, entry := range entries {
		srcPath := filepath.Join(srcSub, entry.Name())
		dstPath := filepath.Join(dstSub, entry.Name())
		if entry.IsDir() {
			if err := syncModAssetDir(srcPath, dstPath); err != nil {
				return err
			}
			continue
		}
		if _, err := copyFileIfDifferent(srcPath, dstPath); err != nil {
			return err
		}
	}
	return nil
}

func copyBuiltMods(srcDir, dstDir string, log logFunc) error {
	modExt := ".so"
	if runtime.GOOS == "windows" {
		modExt = ".dll"
	}
	searchDir := filepath.Join(srcDir, buildConfig)
	if info, err := os.Stat(searchDir); err != nil || !info.IsDir() {
		searchDir = srcDir
	}
	entries, err := os.ReadDir(searchDir)
	if err != nil {
		if os.IsNotExist(err) {
			return nil
		}
		return err
	}
	if err := os.MkdirAll(dstDir, 0755); err != nil {
		return err
	}
	updated := 0
	unchanged := 0
	built := make(map[string]bool)
	for _, entry := range entries {
		if entry.IsDir() {
			if err := syncModAssetDir(filepath.Join(searchDir, entry.Name()), filepath.Join(dstDir, entry.Name())); err != nil {
				return err
			}
			continue
		}
		if !strings.EqualFold(filepath.Ext(entry.Name()), modExt) {
			continue
		}
		built[entry.Name()] = true
		src := filepath.Join(searchDir, entry.Name())
		dst := filepath.Join(dstDir, entry.Name())
		copied, err := copyFileIfDifferent(src, dst)
		if err != nil {
			return err
		}
		if copied {
			_ = os.Chmod(dst, 0755)
			updated++
		} else {
			unchanged++
		}
	}
	// Remove stale mods deleted from the build (e.g. AtmosphereMod,
	// CinemaCameraMod, IdleLookAroundMod moved out of tree) so old
	// binaries do not linger in the game folder.
	removed := 0
	if dstEntries, err := os.ReadDir(dstDir); err == nil {
		for _, entry := range dstEntries {
			if entry.IsDir() || !strings.EqualFold(filepath.Ext(entry.Name()), modExt) {
				continue
			}
			if !built[entry.Name()] {
				if err := os.Remove(filepath.Join(dstDir, entry.Name())); err == nil {
					removed++
				}
			}
		}
	}
	_ = os.Remove(filepath.Join(dstDir, "AtmosphereMod.ini"))
	if log != nil {
		log("Packaged %d native mod(s) (%d updated, %d unchanged, %d removed) into %s.", updated+unchanged, updated, unchanged, removed, dstDir)
	}
	return nil
}

// findConfigDir returns the directory under root holding one of the CMake
// package config files, whatever the lib, lib64 or multiarch install layout.
func findConfigDir(root string, configNames ...string) (string, bool) {
	path, ok := findFile(root, configNames...)
	if !ok {
		return "", false
	}
	return filepath.Dir(path), true
}

// findFile returns the first file under root named one of names.
func findFile(root string, names ...string) (string, bool) {
	var found string
	_ = filepath.WalkDir(root, func(path string, entry fs.DirEntry, err error) error {
		if err != nil || entry.IsDir() {
			return nil
		}
		if slices.Contains(names, entry.Name()) {
			found = path
			return filepath.SkipAll
		}
		return nil
	})
	return found, found != ""
}

func findVolkConfig(buildDir string) (string, error) {
	depsVolk := filepath.Join(buildDir, "deps", "volk")
	if _, err := os.Stat(depsVolk); err == nil {
		var found string
		_ = filepath.Walk(depsVolk, func(path string, info os.FileInfo, err error) error {
			if err == nil && !info.IsDir() && (info.Name() == "volkConfig.cmake" || info.Name() == "volk-config.cmake") {
				found = path
				return filepath.SkipAll
			}
			return nil
		})
		if found != "" {
			return found, nil
		}
	}

	candidates := []string{
		filepath.Join(buildDir, "deps", "volk", "lib", "cmake", "volk", "volkConfig.cmake"),
		filepath.Join(buildDir, "deps", "volk", "lib64", "cmake", "volk", "volkConfig.cmake"),
		filepath.Join(buildDir, "deps", "volk", "share", "cmake", "volk", "volkConfig.cmake"),
		"/usr/lib/cmake/volk/volkConfig.cmake",
		"/usr/lib64/cmake/volk/volkConfig.cmake",
		"/usr/share/cmake/volk/volkConfig.cmake",
		"/usr/local/lib/cmake/volk/volkConfig.cmake",
		"/usr/local/share/cmake/volk/volkConfig.cmake",
	}

	if matches, err := filepath.Glob("/usr/lib/*-linux-gnu/cmake/volk/volkConfig.cmake"); err == nil {
		candidates = append(candidates, matches...)
	}
	if matches, err := filepath.Glob("/usr/local/lib/*-linux-gnu/cmake/volk/volkConfig.cmake"); err == nil {
		candidates = append(candidates, matches...)
	}

	for _, c := range candidates {
		if _, err := os.Stat(c); err == nil {
			return c, nil
		}
	}
	return "", fmt.Errorf("volkConfig.cmake not found")
}
