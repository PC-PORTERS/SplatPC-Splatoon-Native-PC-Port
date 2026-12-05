package main

import (
	"os"
	"path/filepath"
	"runtime"
	"strings"
	"testing"
)

func TestRunPrepareNeedsAGameFolder(t *testing.T) {
	if got := runPrepare(t.TempDir(), false, ""); got != exitUnsupportedROM {
		t.Errorf("Expected exit code %d without a game folder, got %d", exitUnsupportedROM, got)
	}
	if got := runPrepare(t.TempDir(), false, filepath.Join(t.TempDir(), "missing")); got != exitUnsupportedROM {
		t.Errorf("Expected exit code %d for a missing folder, got %d", exitUnsupportedROM, got)
	}
}

func TestRunPrepareRejectsAnUnsupportedCopy(t *testing.T) {
	dump := t.TempDir()
	for _, folder := range []string{"code", "content", "meta"} {
		if err := os.MkdirAll(filepath.Join(dump, folder), 0755); err != nil {
			t.Fatal(err)
		}
	}
	// Not a real RPX: no manifest describes it.
	if err := os.WriteFile(filepath.Join(dump, "code", "Gambit.rpx"), []byte("not an rpx"), 0644); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(filepath.Join(dump, "meta", "meta.xml"), []byte("<menu><title_version>16</title_version></menu>"), 0644); err != nil {
		t.Fatal(err)
	}
	if got := runPrepare("..", false, dump); got != exitUnsupportedROM {
		t.Errorf("Expected exit code %d for an unsupported copy, got %d", exitUnsupportedROM, got)
	}
}

func TestRunPrepareRejectsAnInvalidOverlay(t *testing.T) {
	dump := t.TempDir()
	for _, folder := range []string{"code", "content", "meta"} {
		if err := os.MkdirAll(filepath.Join(dump, folder), 0755); err != nil {
			t.Fatal(err)
		}
	}
	missingOverlay := filepath.Join(t.TempDir(), "does-not-exist")
	if got := runPrepareWithOverlays("..", false, dump, []string{missingOverlay}, false, false); got != exitUnsupportedROM {
		t.Errorf("Expected exit code %d for an invalid overlay, got %d", exitUnsupportedROM, got)
	}
}

func TestRunPlayNeedsABuiltGame(t *testing.T) {
	if got := runPlay(t.TempDir(), false); got != exitNotBuiltYet {
		t.Errorf("Expected exit code %d before the build, got %d", exitNotBuiltYet, got)
	}
}

func TestRunPlayReturnsTheGameExitCode(t *testing.T) {
	if runtime.GOOS == "windows" {
		t.Skip("the stand-in game is a shell script")
	}
	repoRoot := t.TempDir()
	gameDir := filepath.Join(repoRoot, "Game")
	if err := os.MkdirAll(gameDir, 0755); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(filepath.Join(gameDir, "Splatoon"), []byte("#!/bin/sh\nexit 7\n"), 0755); err != nil {
		t.Fatal(err)
	}
	if got := runPlay(repoRoot, false); got != 7 {
		t.Errorf("Expected the game's exit code 7, got %d", got)
	}
}

func TestPathTooLongLine(t *testing.T) {
	short := `C:\Users\sam\Games\RecompLauncher\splatpc\recompdata\b`
	long := `C:\Users\samantha.longname\Games\RecompLauncher\Library\Nintendo\splatpc\recompdata\b`
	cases := []struct {
		dir, output string
		want        bool
	}{
		{short, "Gambit_part0001.cpp: error: expected ';'", false},
		{long, "Gambit_part0001.cpp: error: expected ';'", true},
		{short, "ninja: fatal: CreateProcess: The filename or extension is too long.", true},
		{short, "System.IO.PathTooLongException: The specified path, file name, or both are too long.", true},
		{short, "error: unable to open output file: File name too long", true},
	}
	for _, c := range cases {
		line := pathTooLongLine(c.dir, c.output)
		if got := line != ""; got != c.want {
			t.Errorf("pathTooLongLine(%q, %q) = %q, expected a line: %v", c.dir, c.output, line, c.want)
		}
		if line != "" && (!strings.Contains(line, "The filename or extension is too long") || !strings.Contains(line, c.dir)) {
			t.Errorf("pathTooLongLine line %q must name the error text and %s", line, c.dir)
		}
	}
}
