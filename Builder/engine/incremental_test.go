package engine

import (
	"context"
	"os"
	"path/filepath"
	"testing"
	"time"

	"splatpc-builder/roms"
)

func TestCMakeNeedsConfigureAndSplatoonTargetDetection(t *testing.T) {
	srcDir := t.TempDir()
	buildDir := t.TempDir()
	defines := []string{"-DSPLATPORT_BUILD_TESTS=ON", "-DSPLATPORT_APP_VERSION=v1.0.0"}

	for _, generator := range []string{"Visual Studio 18 2026", "Ninja", "Unix Makefiles"} {
		t.Run(generator, func(t *testing.T) {
			gBuild := filepath.Join(buildDir, generator)
			cmake := cmakeProject{generator: generator}
			if !cmakeNeedsConfigure(cmake, srcDir, gBuild, defines) {
				t.Fatalf("expected configure needed when build dir is empty")
			}

			writeDummy(t, filepath.Join(gBuild, "CMakeCache.txt"))
			writeDummy(t, cmake.primaryBuildFile(gBuild))
			fp := cmakeConfigFingerprint(srcDir, generator, defines)
			if err := writeStamp(filepath.Join(gBuild, cmakeConfigStampName), fp); err != nil {
				t.Fatal(err)
			}

			if cmakeNeedsConfigure(cmake, srcDir, gBuild, defines) {
				t.Fatalf("expected configure to be skipped when stamp and build files match")
			}
			if !cmakeNeedsConfigure(cmake, srcDir, gBuild, append(append([]string{}, defines...), "-DFOO=1")) {
				t.Fatalf("expected configure to be required when defines change")
			}

			if cmake.hasSplatoonTarget(gBuild) {
				t.Fatalf("did not expect Splatoon target before target artifact exists")
			}

			switch {
			case generator == "Ninja":
				if err := os.WriteFile(cmake.primaryBuildFile(gBuild), []byte("build Runtime/CMakeFiles/Splatoon.dir/Main.cpp.obj\n"), 0644); err != nil {
					t.Fatal(err)
				}
			case generator == "Unix Makefiles":
				writeDummy(t, filepath.Join(gBuild, "Runtime", "CMakeFiles", "Splatoon.dir", "build.make"))
			default:
				writeDummy(t, filepath.Join(gBuild, "Runtime", "Splatoon.vcxproj"))
			}

			if !cmake.hasSplatoonTarget(gBuild) {
				t.Fatalf("expected Splatoon target to be detected for %s", generator)
			}
		})
	}
}

func TestCodegenFingerprintAndSentinels(t *testing.T) {
	root := t.TempDir()
	recompilerExe := filepath.Join(root, "SplatPortRecompiler.exe")
	manifestDir := filepath.Join(root, "Manifest")
	baseManifest := filepath.Join(manifestDir, "Gambit_v16.manifest")
	eurManifest := filepath.Join(manifestDir, "Gambit_v288_EUR.manifest")
	rpxPath := filepath.Join(root, "code", "Gambit.rpx")

	writeDummy(t, recompilerExe)
	writeDummy(t, baseManifest)
	writeDummy(t, eurManifest)
	writeDummy(t, rpxPath)

	fp1, err := codegenFingerprint(recompilerExe, manifestDir, eurManifest, rpxPath)
	if err != nil {
		t.Fatal(err)
	}
	fp2, err := codegenFingerprint(recompilerExe, manifestDir, eurManifest, rpxPath)
	if err != nil {
		t.Fatal(err)
	}
	if fp1 != fp2 {
		t.Fatalf("expected deterministic codegen fingerprint: %q vs %q", fp1, fp2)
	}

	// Editing base manifest invalidates child manifest codegen fingerprint.
	if err := os.WriteFile(baseManifest, []byte("# modified base manifest"), 0644); err != nil {
		t.Fatal(err)
	}
	fpManifestChanged, err := codegenFingerprint(recompilerExe, manifestDir, eurManifest, rpxPath)
	if err != nil {
		t.Fatal(err)
	}
	if fpManifestChanged == fp1 {
		t.Fatalf("expected manifest change to invalidate codegen fingerprint")
	}

	// Changing recompiler binary invalidates fingerprint.
	if err := os.WriteFile(recompilerExe, []byte("new-recompiler-binary"), 0644); err != nil {
		t.Fatal(err)
	}
	fpRecompilerChanged, err := codegenFingerprint(recompilerExe, manifestDir, eurManifest, rpxPath)
	if err != nil {
		t.Fatal(err)
	}
	if fpRecompilerChanged == fpManifestChanged {
		t.Fatalf("expected recompiler change to invalidate codegen fingerprint")
	}

	// Changing RPX invalidates fingerprint.
	if err := os.WriteFile(rpxPath, []byte("new-rpx-bytes"), 0644); err != nil {
		t.Fatal(err)
	}
	fpRpxChanged, err := codegenFingerprint(recompilerExe, manifestDir, eurManifest, rpxPath)
	if err != nil {
		t.Fatal(err)
	}
	if fpRpxChanged == fpRecompilerChanged {
		t.Fatalf("expected RPX change to invalidate codegen fingerprint")
	}

	// Verify sentinel completeness check.
	genManifestDir := filepath.Join(root, "generated", "Manifest")
	genGambitDir := filepath.Join(root, "generated", "Gambit")
	if codegenSentinelsExist(genManifestDir, genGambitDir) {
		t.Fatalf("expected false when sentinels are missing")
	}
	for _, f := range []string{"PltAutoRegister.cpp", "PltStubs.cpp", "GameRevision.hpp"} {
		writeDummy(t, filepath.Join(genManifestDir, f))
	}
	for _, f := range []string{"Gambit_data.cpp", "Gambit_register.cpp", "Gambit.h"} {
		writeDummy(t, filepath.Join(genGambitDir, f))
	}
	if !codegenSentinelsExist(genManifestDir, genGambitDir) {
		t.Fatalf("expected all sentinels to be reported present")
	}

	genGambitC := filepath.Join(root, "generated", "GambitC")
	for _, f := range []string{"Gambit_data.c", "Gambit_register.c", "Gambit.h"} {
		writeDummy(t, filepath.Join(genGambitC, f))
	}
	if !codegenSentinelsExist(genManifestDir, genGambitC) {
		t.Fatalf("expected all C11 sentinels to be reported present")
	}
}

func TestStagingROMFingerprint(t *testing.T) {
	root := t.TempDir()
	baseDir := filepath.Join(root, "base")
	modDir := filepath.Join(root, "mod")
	writeDummy(t, filepath.Join(baseDir, "code", "Gambit.rpx"))
	writeDummy(t, filepath.Join(modDir, "content", "Model.szs"))

	overlays := []roms.RomLayer{{Name: "MyMod", Path: modDir}}
	fp1, err := stagingROMFingerprint(baseDir, overlays)
	if err != nil {
		t.Fatal(err)
	}
	fp2, err := stagingROMFingerprint(baseDir, overlays)
	if err != nil {
		t.Fatal(err)
	}
	if fp1 != fp2 {
		t.Fatalf("expected stable staging ROM fingerprint")
	}

	if err := os.WriteFile(filepath.Join(modDir, "content", "Model.szs"), []byte("updated-model-szs-content"), 0644); err != nil {
		t.Fatal(err)
	}
	fp3, err := stagingROMFingerprint(baseDir, overlays)
	if err != nil {
		t.Fatal(err)
	}
	if fp3 == fp1 {
		t.Fatalf("expected modified overlay file to invalidate staging ROM fingerprint")
	}
}

func TestCopyFileIfDifferentPreservesMtimeWhenIdentical(t *testing.T) {
	dir := t.TempDir()
	src := filepath.Join(dir, "src.dll")
	dst := filepath.Join(dir, "dst.dll")
	if err := os.WriteFile(src, []byte("payload-v1"), 0644); err != nil {
		t.Fatal(err)
	}

	copied, err := copyFileIfDifferent(src, dst)
	if err != nil || !copied {
		t.Fatalf("expected initial copy to write file: copied=%v err=%v", copied, err)
	}

	oldTime := time.Now().Add(-2 * time.Hour).Truncate(time.Second)
	if err := os.Chtimes(dst, oldTime, oldTime); err != nil {
		t.Fatal(err)
	}

	copied, err = copyFileIfDifferent(src, dst)
	if err != nil || copied {
		t.Fatalf("expected identical content to skip copy: copied=%v err=%v", copied, err)
	}
	info, err := os.Stat(dst)
	if err != nil {
		t.Fatal(err)
	}
	if !info.ModTime().Truncate(time.Second).Equal(oldTime) {
		t.Fatalf("expected dst mtime to be preserved: got %v, want %v", info.ModTime(), oldTime)
	}

	if err := os.WriteFile(src, []byte("payload-v2"), 0644); err != nil {
		t.Fatal(err)
	}
	copied, err = copyFileIfDifferent(src, dst)
	if err != nil || !copied {
		t.Fatalf("expected changed content to trigger copy: copied=%v err=%v", copied, err)
	}
	got, err := os.ReadFile(dst)
	if err != nil || string(got) != "payload-v2" {
		t.Fatalf("unexpected destination content %q: %v", got, err)
	}
}

func TestCopyDirectoryTreeIncrementalContext(t *testing.T) {
	root := t.TempDir()
	src := filepath.Join(root, "src")
	dst := filepath.Join(root, "dst")
	writeDummy(t, filepath.Join(src, "a.pack"))
	writeDummy(t, filepath.Join(src, "sub", "b.szs"))

	copied, skipped, err := copyDirectoryTreeIncrementalContext(context.Background(), src, dst)
	if err != nil {
		t.Fatal(err)
	}
	if copied != 2 || skipped != 0 {
		t.Fatalf("first sync: expected copied=2 skipped=0, got copied=%d skipped=%d", copied, skipped)
	}

	copied, skipped, err = copyDirectoryTreeIncrementalContext(context.Background(), src, dst)
	if err != nil {
		t.Fatal(err)
	}
	if copied != 0 || skipped != 2 {
		t.Fatalf("second sync: expected copied=0 skipped=2, got copied=%d skipped=%d", copied, skipped)
	}

	if err := os.WriteFile(filepath.Join(src, "sub", "b.szs"), []byte("updated-archive-bytes"), 0644); err != nil {
		t.Fatal(err)
	}
	copied, skipped, err = copyDirectoryTreeIncrementalContext(context.Background(), src, dst)
	if err != nil {
		t.Fatal(err)
	}
	if copied != 1 || skipped != 1 {
		t.Fatalf("third sync: expected copied=1 skipped=1, got copied=%d skipped=%d", copied, skipped)
	}
}

func TestAOTCacheFingerprint(t *testing.T) {
	root := t.TempDir()
	toolExe := filepath.Join(root, "SplatPortCachePrepare.exe")
	romDir := filepath.Join(root, "rom")
	writeDummy(t, toolExe)
	writeDummy(t, filepath.Join(romDir, "content", "Model", "Obj.bfres"))
	writeDummy(t, filepath.Join(romDir, "content", "Sound", "Music.bfstm"))

	fp1, err := aotCacheFingerprint(toolExe, romDir)
	if err != nil {
		t.Fatal(err)
	}

	// Non-shader archive changes must not invalidate the AOT shader cache.
	if err := os.WriteFile(filepath.Join(romDir, "content", "Sound", "Music.bfstm"), []byte("audio-changed"), 0644); err != nil {
		t.Fatal(err)
	}
	fp2, err := aotCacheFingerprint(toolExe, romDir)
	if err != nil {
		t.Fatal(err)
	}
	if fp1 != fp2 {
		t.Fatalf("expected non-shader file change not to affect AOT cache fingerprint")
	}

	// Modifying a .bfres archive invalidates AOT fingerprint.
	if err := os.WriteFile(filepath.Join(romDir, "content", "Model", "Obj.bfres"), []byte("shader-changed"), 0644); err != nil {
		t.Fatal(err)
	}
	fp3, err := aotCacheFingerprint(toolExe, romDir)
	if err != nil {
		t.Fatal(err)
	}
	if fp3 == fp2 {
		t.Fatalf("expected .bfres change to invalidate AOT cache fingerprint")
	}

	// Changing SplatPortCachePrepare binary invalidates AOT fingerprint.
	if err := os.WriteFile(toolExe, []byte("new-aot-tool"), 0644); err != nil {
		t.Fatal(err)
	}
	fp4, err := aotCacheFingerprint(toolExe, romDir)
	if err != nil {
		t.Fatal(err)
	}
	if fp4 == fp3 {
		t.Fatalf("expected cache tool binary change to invalidate AOT cache fingerprint")
	}
}

func TestAOTCachePopulatedRequiresTranslatedAndSpirv(t *testing.T) {
	cacheDir := t.TempDir()
	if aotCachePopulated(cacheDir) {
		t.Fatalf("expected empty cache dir not to be populated")
	}
	writeDummy(t, filepath.Join(cacheDir, "translated", "v4_c1_0000000000000001.tl"))
	if aotCachePopulated(cacheDir) {
		t.Fatalf("expected cache with only translated/ not to be populated")
	}
	writeDummy(t, filepath.Join(cacheDir, "spirv", "00000000000000010000000000000002.spv"))
	if !aotCachePopulated(cacheDir) {
		t.Fatalf("expected cache with both translated/ and spirv/ to be populated")
	}
}
