package engine

import (
	"bytes"
	"context"
	"crypto/sha256"
	"encoding/hex"
	"fmt"
	"hash"
	"io"
	"os"
	"path/filepath"
	"sort"
	"strconv"
	"strings"
	"time"

	"splatpc-builder/proc"
	"splatpc-builder/roms"
)

const (
	cmakeConfigStampName  = ".cmake-config.stamp"
	codegenStampName      = ".codegen.stamp"
	manifestEmitStampName = ".manifest-emit.stamp"
	stagingStampName      = ".staging.stamp"
	aotStampName          = ".aot.stamp"
)

func stampMatches(stampPath, expected string) bool {
	if expected == "" {
		return false
	}
	data, err := os.ReadFile(stampPath)
	if err != nil {
		return false
	}
	return strings.TrimSpace(string(data)) == expected
}

func writeStamp(stampPath, value string) error {
	if err := os.MkdirAll(filepath.Dir(stampPath), 0755); err != nil {
		return err
	}
	return os.WriteFile(stampPath, []byte(value+"\n"), 0644)
}

func cmakeConfigFingerprint(sourceDir, generator string, defines []string) string {
	h := sha256.New()
	writeHashLine(h, "source", filepath.ToSlash(filepath.Clean(sourceDir)))
	writeHashLine(h, "generator", generator)
	writeHashLine(h, "config", buildConfig)
	for _, d := range defines {
		writeHashLine(h, "def", d)
	}
	return hex.EncodeToString(h.Sum(nil))
}

func cmakeNeedsConfigure(cmake cmakeProject, sourceDir, buildDir string, defines []string) bool {
	if _, err := os.Stat(filepath.Join(buildDir, "CMakeCache.txt")); err != nil {
		return true
	}
	if _, err := os.Stat(cmake.primaryBuildFile(buildDir)); err != nil {
		return true
	}
	fp := cmakeConfigFingerprint(sourceDir, cmake.generator, defines)
	return !stampMatches(filepath.Join(buildDir, cmakeConfigStampName), fp)
}

func ensureCMakeConfigured(ctx context.Context, cmake cmakeProject, sourceDir, buildDir string, defines []string, force bool, log logFunc) error {
	if !force && !cmakeNeedsConfigure(cmake, sourceDir, buildDir, defines) {
		if log != nil {
			log("CMake configuration up to date; skipping reconfigure.")
		}
		return nil
	}
	cmdCfg := proc.CommandContext(ctx, cmake.exe, cmake.configureArgs(sourceDir, buildDir, defines...)...)
	if err := runCmdWithLog(cmdCfg, log); err != nil {
		return fmt.Errorf("CMake configuration of SplatPortEngine failed: %w", err)
	}
	return writeStamp(filepath.Join(buildDir, cmakeConfigStampName), cmakeConfigFingerprint(sourceDir, cmake.generator, defines))
}

func listCppFiles(dir string) ([]string, error) {
	entries, err := os.ReadDir(dir)
	if err != nil {
		if os.IsNotExist(err) {
			return nil, nil
		}
		return nil, err
	}
	var files []string
	for _, entry := range entries {
		if entry.IsDir() {
			continue
		}
		ext := filepath.Ext(entry.Name())
		if strings.EqualFold(ext, ".c") || strings.EqualFold(ext, ".cpp") {
			files = append(files, entry.Name())
		}
	}
	sort.Strings(files)
	return files, nil
}

func fileExistsRegular(path string) bool {
	info, err := os.Stat(path)
	return err == nil && info.Mode().IsRegular()
}

func manifestSentinelsExist(genManifestDir string) bool {
	for _, name := range []string{"PltAutoRegister.cpp", "PltStubs.cpp", "GameRevision.hpp"} {
		info, err := os.Stat(filepath.Join(genManifestDir, name))
		if err != nil || !info.Mode().IsRegular() {
			return false
		}
	}
	return true
}

func codegenSentinelsExist(genManifestDir, genGambitDir string) bool {
	if !manifestSentinelsExist(genManifestDir) {
		return false
	}
	if !fileExistsRegular(filepath.Join(genGambitDir, "Gambit.h")) {
		return false
	}
	hasC := fileExistsRegular(filepath.Join(genGambitDir, "Gambit_data.c")) &&
		fileExistsRegular(filepath.Join(genGambitDir, "Gambit_register.c"))
	hasCpp := fileExistsRegular(filepath.Join(genGambitDir, "Gambit_data.cpp")) &&
		fileExistsRegular(filepath.Join(genGambitDir, "Gambit_register.cpp"))
	return hasC || hasCpp
}

func codegenFingerprint(recompilerExe, manifestDir, selectedManifest, rpxPath string) (string, error) {
	recompilerHash, err := fileHash(recompilerExe)
	if err != nil {
		return "", err
	}

	entries, err := os.ReadDir(manifestDir)
	if err != nil {
		return "", err
	}
	var manifestNames []string
	for _, entry := range entries {
		if !entry.IsDir() && strings.EqualFold(filepath.Ext(entry.Name()), ".manifest") {
			manifestNames = append(manifestNames, entry.Name())
		}
	}
	sort.Strings(manifestNames)

	h := sha256.New()
	writeHashLine(h, "recompiler", recompilerHash)
	writeHashLine(h, "selected", filepath.Base(selectedManifest))
	for _, name := range manifestNames {
		mh, err := fileHash(filepath.Join(manifestDir, name))
		if err != nil {
			return "", err
		}
		writeHashLine(h, "manifest", name+"="+mh)
	}
	if rpxPath != "" {
		rpxHash, err := fileHash(rpxPath)
		if err != nil {
			return "", err
		}
		writeHashLine(h, "rpx", rpxHash)
	}
	return hex.EncodeToString(h.Sum(nil)), nil
}

func stagingROMFingerprint(basePath string, overlays []roms.RomLayer) (string, error) {
	h := sha256.New()
	writeHashLine(h, "basePath", filepath.Clean(basePath))
	if err := hashDirectoryStatTree(h, basePath, "base", nil); err != nil {
		return "", err
	}
	for i, layer := range overlays {
		writeHashLine(h, "overlay", fmt.Sprintf("%d|%s|%s|%t", i, layer.Name, filepath.Clean(layer.Path), layer.IsV288))
		if err := hashDirectoryStatTree(h, layer.Path, fmt.Sprintf("overlay-%d", i), nil); err != nil {
			return "", err
		}
	}
	return hex.EncodeToString(h.Sum(nil)), nil
}

func aotCacheFingerprint(cacheToolExe, gameSourceDump string) (string, error) {
	toolHash, err := fileHash(cacheToolExe)
	if err != nil {
		return "", err
	}
	contentDir := filepath.Join(gameSourceDump, "content")
	if info, statErr := os.Stat(contentDir); statErr != nil || !info.IsDir() {
		contentDir = gameSourceDump
	}

	h := sha256.New()
	writeHashLine(h, "tool", toolHash)
	writeHashLine(h, "mode", "spirv-only")
	if err := hashDirectoryStatTree(h, contentDir, "content", isAOTShaderArchiveExt); err != nil {
		return "", err
	}
	return hex.EncodeToString(h.Sum(nil)), nil
}

func isAOTShaderArchiveExt(rel string) bool {
	switch strings.ToLower(filepath.Ext(rel)) {
	case ".pack", ".szs", ".sarc", ".bfres", ".gsh", ".sharcfb", ".ptcl":
		return true
	default:
		return false
	}
}

func aotCachePopulated(vulkanCacheDir string) bool {
	tlEntries, tlErr := os.ReadDir(filepath.Join(vulkanCacheDir, "translated"))
	spvEntries, spvErr := os.ReadDir(filepath.Join(vulkanCacheDir, "spirv"))
	return tlErr == nil && len(tlEntries) > 0 && spvErr == nil && len(spvEntries) > 0
}

func hashDirectoryStatTree(h hash.Hash, root, label string, filter func(rel string) bool) error {
	resolvedRoot, err := filepath.EvalSymlinks(root)
	if err != nil {
		return err
	}

	type fileRecord struct {
		rel   string
		size  int64
		mtime int64
	}
	var records []fileRecord
	active := map[string]bool{}

	var walk func(dir, rel string) error
	walk = func(dir, rel string) error {
		resolved, err := filepath.EvalSymlinks(dir)
		if err != nil {
			return err
		}
		if active[resolved] {
			return nil
		}
		active[resolved] = true
		defer delete(active, resolved)

		entries, err := os.ReadDir(dir)
		if err != nil {
			return err
		}
		for _, entry := range entries {
			full := filepath.Join(dir, entry.Name())
			entryRel := entry.Name()
			if rel != "" {
				entryRel = rel + "/" + entry.Name()
			}
			info, err := os.Stat(full)
			if err != nil {
				if entry.Type()&os.ModeSymlink != 0 {
					continue
				}
				return err
			}
			if info.IsDir() {
				if err := walk(full, entryRel); err != nil {
					return err
				}
				continue
			}
			if filter != nil && !filter(entryRel) {
				continue
			}
			records = append(records, fileRecord{
				rel:   entryRel,
				size:  info.Size(),
				mtime: info.ModTime().UnixNano(),
			})
		}
		return nil
	}

	if err := walk(resolvedRoot, ""); err != nil {
		return err
	}
	sort.Slice(records, func(i, j int) bool { return records[i].rel < records[j].rel })
	for _, rec := range records {
		writeHashLine(h, label, rec.rel+"|"+strconv.FormatInt(rec.size, 10)+"|"+strconv.FormatInt(rec.mtime, 10))
	}
	return nil
}

func writeHashLine(h hash.Hash, kind, value string) {
	_, _ = io.WriteString(h, kind)
	_, _ = io.WriteString(h, ":")
	_, _ = io.WriteString(h, value)
	_, _ = io.WriteString(h, "\n")
}

// copyFileIfDifferent copies src to dst only when dst does not exist or has
// different bytes, preserving dst's timestamp when identical.
func copyFileIfDifferent(src, dst string) (bool, error) {
	srcInfo, err := os.Stat(src)
	if err != nil {
		return false, err
	}
	if dstInfo, err := os.Stat(dst); err == nil && dstInfo.Mode().IsRegular() && dstInfo.Size() == srcInfo.Size() {
		same, cmpErr := filesEqualBytes(src, dst)
		if cmpErr == nil && same {
			return false, nil
		}
	}
	if err := copySingleFile(src, dst); err != nil {
		return false, err
	}
	return true, nil
}

func filesEqualBytes(aPath, bPath string) (bool, error) {
	fa, err := os.Open(aPath)
	if err != nil {
		return false, err
	}
	defer fa.Close()

	fb, err := os.Open(bPath)
	if err != nil {
		return false, err
	}
	defer fb.Close()

	const bufSize = 64 * 1024
	bufA := make([]byte, bufSize)
	bufB := make([]byte, bufSize)
	for {
		na, errA := io.ReadFull(fa, bufA)
		nb, errB := io.ReadFull(fb, bufB)
		if na != nb || !bytes.Equal(bufA[:na], bufB[:nb]) {
			return false, nil
		}
		if errA == io.EOF && errB == io.EOF {
			return true, nil
		}
		if (errA == io.EOF || errA == io.ErrUnexpectedEOF) && errA == errB {
			return true, nil
		}
		if errA != nil && errA != io.ErrUnexpectedEOF {
			return false, errA
		}
		if errB != nil && errB != io.ErrUnexpectedEOF {
			return false, errB
		}
	}
}

// copyDirectoryTreeIncrementalContext copies src into dst while skipping regular
// files whose size and second-precision mtime already match the destination.
func copyDirectoryTreeIncrementalContext(ctx context.Context, src, dst string) (copied int, skipped int, err error) {
	if ctx == nil {
		ctx = context.Background()
	}
	resolvedRoot, err := filepath.EvalSymlinks(src)
	if err != nil {
		return 0, 0, err
	}

	active := map[string]bool{}
	var walk func(curSrc, curDst string) error
	walk = func(curSrc, curDst string) error {
		if err := ctx.Err(); err != nil {
			return err
		}
		resolved, err := filepath.EvalSymlinks(curSrc)
		if err != nil {
			return err
		}
		if active[resolved] {
			return nil
		}
		active[resolved] = true
		defer delete(active, resolved)

		if err := os.MkdirAll(curDst, 0755); err != nil {
			return err
		}
		entries, err := os.ReadDir(curSrc)
		if err != nil {
			return err
		}
		for _, entry := range entries {
			if err := ctx.Err(); err != nil {
				return err
			}
			srcPath := filepath.Join(curSrc, entry.Name())
			dstPath := filepath.Join(curDst, entry.Name())
			info, err := os.Stat(srcPath)
			if err != nil {
				if entry.Type()&os.ModeSymlink != 0 {
					continue
				}
				return err
			}
			if info.IsDir() {
				if err := walk(srcPath, dstPath); err != nil {
					return err
				}
				continue
			}

			if dstInfo, statErr := os.Stat(dstPath); statErr == nil && dstInfo.Mode().IsRegular() &&
				dstInfo.Size() == info.Size() &&
				dstInfo.ModTime().Truncate(time.Second).Equal(info.ModTime().Truncate(time.Second)) {
				skipped++
				continue
			}

			if err := copySingleFile(srcPath, dstPath); err != nil {
				return err
			}
			_ = os.Chtimes(dstPath, info.ModTime(), info.ModTime())
			copied++
		}
		return nil
	}

	if err := walk(resolvedRoot, dst); err != nil {
		return copied, skipped, err
	}
	return copied, skipped, nil
}
