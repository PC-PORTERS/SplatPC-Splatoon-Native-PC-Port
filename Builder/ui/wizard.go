package ui

import (
	"context"
	"fmt"
	"os"
	"path/filepath"
	"time"

	"fyne.io/fyne/v2"
	"fyne.io/fyne/v2/container"
	"fyne.io/fyne/v2/dialog"
	"fyne.io/fyne/v2/widget"

	"splatpc-builder/engine"
	"splatpc-builder/prereq"
	"splatpc-builder/roms"
	"splatpc-builder/settings"
)

type StepID int

const (
	StepPrereq      StepID = -1
	StepRoms        StepID = 1
	StepSettings    StepID = 2
	StepBuildConfig StepID = 3
	StepBuilding    StepID = 5
	StepDone        StepID = 6
)

type Wizard struct {
	app      fyne.App
	window   fyne.Window
	repoRoot string

	config   settings.Configuration
	overlays []roms.RomLayer

	currentStep StepID
	building    bool
	cancelFunc  context.CancelFunc

	mainContainer *fyne.Container
	stepperBar    *fyne.Container
	stepContent   *fyne.Container

	prereqView      *StepPrereqView
	romsView        *StepRomsView
	settingsView    *StepSettingsView
	buildConfigView *StepBuildConfigView
	buildingView    *StepBuildingView
	doneView        *StepDoneView
}

func NewWizard(a fyne.App, w fyne.Window, repoRoot string, isStandalone bool) *Wizard {
	cfg := settings.DefaultConfiguration(repoRoot)
	cfg.OutputDir = settings.OutputDirFor(repoRoot, isStandalone)

	wiz := &Wizard{
		app:      a,
		window:   w,
		repoRoot: repoRoot,
		config:   cfg,
		overlays: make([]roms.RomLayer, 0),
	}

	build, installed := findInstalledBuild(a.Preferences(), wiz.config.OutputDir)
	if installed {
		wiz.config.OutputDir = build.dir
	}

	// Auto-import existing settings.ini if present in output folder or repo
	initialIniCandidates := []string{
		filepath.Join(wiz.config.OutputDir, "settings.ini"),
		filepath.Join(repoRoot, "Game", "settings.ini"),
		filepath.Join(repoRoot, "settings.ini"),
	}
	for _, iniPath := range initialIniCandidates {
		if _, err := os.Stat(iniPath); err == nil {
			_ = settings.LoadSettingsIni(iniPath, &wiz.config)
			break
		}
	}
	_ = settings.LoadAtmosphereIni(wiz.config.OutputDir, &wiz.config)

	wiz.initViews()
	wiz.settingsView.SyncUIFromConfig()
	wiz.initUI()

	// The system check starts several programs and takes a moment: show a
	// loading screen meanwhile instead of a window that is not there yet.
	wiz.stepContent.Add(loadingView())
	go func() {
		report := prereq.RunChecks()
		fyne.Do(func() { wiz.start(report, build, installed) })
	}()
	return wiz
}

// start opens the first step once the system check is done: the prerequisites
// if something is missing, otherwise the ROMs, or the installed game.
func (w *Wizard) start(report prereq.CheckReport, build installedBuild, installed bool) {
	w.prereqView.ShowReport(report)
	firstStep := StepRoms
	if !report.AllRequiredMet {
		firstStep = StepPrereq
	}
	if !installed {
		w.GoToStep(firstStep)
		return
	}
	w.doneView.SetInstalled(build)
	w.GoToStep(StepDone)
	w.askRebuild(build, firstStep)
}

func (w *Wizard) askRebuild(build installedBuild, firstStep StepID) {
	message := wrappedLabel(fmt.Sprintf("A build of Splatoon was found in:\n%s\n\nBuilt: %s\n\n"+
		"Rebuild it (for example after an update or to change the build settings), or keep it and play?",
		build.dir, build.describe()))
	confirm := dialog.NewCustomConfirm("Splatoon is already installed", "Rebuild", "Keep this build", message, func(rebuild bool) {
		if rebuild {
			w.GoToStep(firstStep)
		}
	}, w.window)
	confirm.Resize(fyne.NewSize(520, 0))
	confirm.Show()
}

func (w *Wizard) initViews() {
	w.prereqView = NewStepPrereqView(w)
	w.romsView = NewStepRomsView(w)
	w.settingsView = NewStepSettingsView(w)
	w.buildConfigView = NewStepBuildConfigView(w)
	w.buildingView = NewStepBuildingView(w)
	w.doneView = NewStepDoneView(w)
}

func (w *Wizard) initUI() {
	w.stepContent = container.NewStack()
	w.stepperBar = container.NewHBox()

	header := container.NewVBox(
		container.NewBorder(nil, nil, nil,
			container.NewHBox(w.troubleshootingButton(), w.discordButton()), w.stepperBar),
		widget.NewSeparator(),
	)

	w.mainContainer = container.NewBorder(
		header,
		nil,
		nil,
		nil,
		w.stepContent,
	)
}

func (w *Wizard) updateStepper() {
	w.stepperBar.Objects = nil

	steps := []struct {
		id    StepID
		label string
	}{
		{StepPrereq, "[-1] Prerequisites"},
		{StepRoms, "[1] ROMs & Output"},
		{StepSettings, "[2] Settings"},
		{StepBuildConfig, "[3] Build Config"},
		{StepBuilding, "[5] Build"},
		{StepDone, "[6] Play"},
	}

	for _, s := range steps {
		stepID := s.id
		text := s.label
		isCurrent := stepID == w.currentStep

		// Display-only indicator badge: clicking the top bar is disabled
		btn := widget.NewButton(text, nil)
		btn.Disable()

		if isCurrent {
			btn.Importance = widget.HighImportance
		}

		w.stepperBar.Add(btn)
	}
	w.stepperBar.Refresh()
}

func (w *Wizard) GoToStep(step StepID) {
	w.currentStep = step
	w.updateStepper()

	w.stepContent.Objects = nil
	switch step {
	case StepPrereq:
		w.stepContent.Add(w.prereqView.Container())
	case StepRoms:
		w.stepContent.Add(w.romsView.Container())
	case StepSettings:
		w.settingsView.SyncUIFromConfig()
		w.stepContent.Add(w.settingsView.Container())
	case StepBuildConfig:
		w.stepContent.Add(w.buildConfigView.Container())
	case StepBuilding:
		w.stepContent.Add(w.buildingView.Container())
	case StepDone:
		w.stepContent.Add(w.doneView.Container())
	}
	w.stepContent.Refresh()
}

func (w *Wizard) StartBuild() {
	if w.building {
		return
	}
	if w.config.BaseDumpPath == "" {
		dialog.ShowError(fmt.Errorf("please specify the base ROM in Step 1"), w.window)
		w.GoToStep(StepRoms)
		return
	}
	if w.config.EnableOnline && !roms.HasV288(w.config.BaseDumpPath, w.overlays, w.config.OutputDir) {
		dialog.ShowError(fmt.Errorf("online multiplayer requires the latest game version (v288). Please add the v288 update in Step 1 or disable Online in Step 2"), w.window)
		w.GoToStep(StepSettings)
		return
	}

	w.building = true
	w.GoToStep(StepBuilding)
	w.buildingView.Reset()

	ctx, cancel := context.WithCancel(context.Background())
	w.cancelFunc = cancel

	go func() {
		engine.RunBuild(ctx, w.repoRoot, w.config, w.overlays, engine.BuildCallbacks{
			OnProgress: func(info engine.StepInfo) {
				w.buildingView.UpdateProgress(info)
			},
			OnLog: func(line string) {
				w.buildingView.AppendLog(line)
			},
			OnDone: func(success bool, err error, elapsed time.Duration, appImagePath string) {
				fyne.Do(func() {
					w.building = false
					w.cancelFunc = nil
					w.buildingView.StopTimer()
					if success {
						rememberBuild(w.app.Preferences(), w.config.OutputDir, time.Now(), elapsed)
						w.doneView.SetSuccess(elapsed, appImagePath)
						w.GoToStep(StepDone)
					} else if ctx.Err() == context.Canceled {
						dialog.ShowInformation("Cancelled", "Build was cancelled by the user.", w.window)
						w.GoToStep(StepBuildConfig)
					} else {
						w.buildingView.SetFailed(err)
						w.showBuildFailed(err)
					}
				})
			},
		})
	}()
}

func (w *Wizard) showBuildFailed(err error) {
	message := wrappedLabel(fmt.Sprintf("Build failed: %v\n\nYou can inspect the build log and click Retry Build or Back to Config.", err))
	d := dialog.NewCustomConfirm("Build failed", "Troubleshooting", "Close", message, func(help bool) {
		if help {
			w.showTroubleshooting()
		}
	}, w.window)
	d.Resize(fyne.NewSize(520, 0))
	d.Show()
}

func (w *Wizard) CancelBuild() bool {
	if !w.building || w.cancelFunc == nil {
		return false
	}
	w.cancelFunc()
	return true
}

func (w *Wizard) Container() fyne.CanvasObject {
	return w.mainContainer
}
