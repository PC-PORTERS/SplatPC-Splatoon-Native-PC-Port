package main

import (
	"flag"
	"fmt"
	"os"
	"strings"

	"fyne.io/fyne/v2"
	"fyne.io/fyne/v2/app"

	"splatpc-builder/embedded"
	"splatpc-builder/prereq"
	"splatpc-builder/ui"
)

//go:generate python3 ../scripts/bundle_builder_assets.py

type stringListFlag []string

func (s *stringListFlag) String() string {
	return strings.Join(*s, ",")
}

func (s *stringListFlag) Set(val string) error {
	*s = append(*s, val)
	return nil
}

func main() {
	checkOnly := flag.Bool("check", false, "Check system prerequisites and exit")
	installDeps := flag.Bool("install-deps", false, "Download and install missing userspace build dependencies and exit")
	cleanupDeps := flag.Bool("cleanup-deps", false, "Delete downloaded build dependencies and intermediate build cache (or clean after --prepare)")
	autoDeps := flag.Bool("auto-deps", false, "Automatically download missing userspace dependencies during --prepare or --build-runtime")
	userspaceOnly := flag.Bool("userspace-only", false, "Ignore system tools/headers and use only userspace tools")
	buildRuntime := flag.Bool("build-runtime", false, "Build all native dependencies, SplatPortRecompiler, SplatPortRuntime, mods, and tests without a game dump")
	prepare := flag.Bool("prepare", false, "Run the setup without a window, print progress lines and exit")
	play := flag.Bool("play", false, "Start the built game and wait for it")
	gamePath := flag.String("game", "", "Path to the player's dump folder (with --prepare)")
	listMods := flag.Bool("list-mods", false, "List downloadable mods and exit")
	checkModUpdates := flag.Bool("check-mod-updates", false, "Check GitHub releases for mod updates and exit")
	installMod := flag.String("install-mod", "", "Download and install a mod by ID into the game folder")
	updateMod := flag.String("update-mod", "", "Update an installed catalog mod by ID to its latest release")
	updateAllMods := flag.Bool("update-all-mods", false, "Update all installed catalog mods that have newer releases")
	uninstallMod := flag.String("uninstall-mod", "", "Remove an installed mod by ID from the game folder")
	deleteMod := flag.String("delete-mod", "", "Delete a mod by catalog ID or filename from mods/")
	outputDir := flag.String("output", "", "Target game folder for mod CLI commands")
	var overlayPaths stringListFlag
	flag.Var(&overlayPaths, "overlay", "Path to an update or mod overlay dump folder (repeatable, with --prepare)")
	flag.Var(&overlayPaths, "update", "Alias for --overlay (path to an update dump folder, with --prepare)")

	// Launch options players add come after ours: an unknown flag must not
	// abort the process.
	flag.CommandLine.Init(os.Args[0], flag.ContinueOnError)
	if err := flag.CommandLine.Parse(os.Args[1:]); err == flag.ErrHelp {
		os.Exit(0)
	}
	if *userspaceOnly {
		_ = os.Setenv("SPLATPC_USERSPACE_ONLY", "1")
	}

	if *checkOnly {
		report := prereq.RunChecks()
		fmt.Printf("=== SplatPC Builder - Prerequisite Check ===\n")
		for _, it := range report.Items {
			status := "UNAVAILABLE"
			if it.Found {
				status = fmt.Sprintf("OK (%s)", it.Version)
			}
			fmt.Printf("• %-35s : %s\n", it.Name, status)
		}
		if !report.AllRequiredMet {
			fmt.Printf("\nMissing tools detected! Recommended install command:\n%s\n", report.InstallScript)
			os.Exit(1)
		}
		fmt.Println("\nAll system prerequisites are satisfied.")
		os.Exit(0)
	}

	if *installDeps {
		os.Exit(runInstallDeps())
	}
	if *listMods {
		os.Exit(runListMods())
	}

	repoRoot, isStandalone, err := embedded.ResolveRepoRoot()
	if err != nil {
		if *prepare || *play || *cleanupDeps || *buildRuntime || *checkModUpdates || *installMod != "" || *updateMod != "" || *updateAllMods || *uninstallMod != "" || *deleteMod != "" {
			fmt.Fprintf(os.Stderr, "Resolving builder environment: %v\n", err)
			os.Exit(exitSetupFailed)
		}
		fmt.Fprintf(os.Stderr, "Warning resolving builder environment: %v\n", err)
	}

	if *checkModUpdates {
		os.Exit(runCheckModUpdates(repoRoot, isStandalone, *outputDir))
	}
	if *installMod != "" {
		os.Exit(runInstallMod(repoRoot, isStandalone, *outputDir, *installMod))
	}
	if *updateMod != "" {
		os.Exit(runUpdateMod(repoRoot, isStandalone, *outputDir, *updateMod))
	}
	if *updateAllMods {
		os.Exit(runUpdateAllMods(repoRoot, isStandalone, *outputDir))
	}
	if *uninstallMod != "" {
		os.Exit(runUninstallMod(repoRoot, isStandalone, *outputDir, *uninstallMod))
	}
	if *deleteMod != "" {
		os.Exit(runDeleteMod(repoRoot, isStandalone, *outputDir, *deleteMod))
	}

	if *buildRuntime {
		os.Exit(runBuildRuntime(repoRoot, isStandalone, *autoDeps, *cleanupDeps))
	}
	if *prepare {
		os.Exit(runPrepareWithOverlays(repoRoot, isStandalone, *gamePath, overlayPaths, *autoDeps, *cleanupDeps))
	}
	if *cleanupDeps {
		os.Exit(runCleanupDeps(repoRoot, isStandalone))
	}
	if *play {
		os.Exit(runPlay(repoRoot, isStandalone))
	}

	a := app.NewWithID("com.splatpc.builder")
	a.Settings().SetTheme(&ui.SplatTheme{})
	a.SetIcon(ui.AppIcon)

	w := a.NewWindow("SplatPC - Splatoon PC Native Builder & Setup")
	w.SetIcon(ui.AppIcon)
	w.Resize(fyne.NewSize(960, 680))
	w.CenterOnScreen()

	wizard := ui.NewWizard(a, w, repoRoot, isStandalone)
	w.SetContent(wizard.Container())

	w.ShowAndRun()
}
