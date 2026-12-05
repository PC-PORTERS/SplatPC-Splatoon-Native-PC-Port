package embedded

import (
	"archive/zip"
	"bytes"
	"crypto/sha256"
	"embed"
	"encoding/hex"
	"fmt"
	"io"
	"io/fs"
	"os"
	"path/filepath"
	"runtime"
	"sort"
	"strings"
)

//go:embed *
var embeddedFS embed.FS

// GetAssetsZip returns the raw bytes of embedded assets.zip, or nil if not bundled.
func GetAssetsZip() []byte {
	data, err := embeddedFS.ReadFile("assets.zip")
	if err != nil {
		return nil
	}
	return data
}

// HasEmbeddedAssets returns true if bundled assets are embedded into the binary.
func HasEmbeddedAssets() bool {
	return len(GetAssetsZip()) > 1024
}

// IsRepoRoot returns true if the directory contains the essential SplatPC files.
func IsRepoRoot(path string) bool {
	if path == "" {
		return false
	}
	manifestDir := filepath.Join(path, "Manifest")
	engineCMake := filepath.Join(path, "SplatPortEngine", "CMakeLists.txt")
	licensesDir := filepath.Join(path, "LICENSES")

	return fileExists(manifestDir) && fileExists(engineCMake) && fileExists(licensesDir)
}

func fileExists(p string) bool {
	s, err := os.Stat(p)
	return err == nil && (s.IsDir() || s.Mode().IsRegular())
}

// GetBuildEnvDir returns the user-level persistent cache directory for building.
func GetBuildEnvDir() (string, error) {
	// Short name: CMake object paths repeat this path and Windows caps paths at 260 characters.
	if data := os.Getenv("RECOMPLAUNCHER_DATA"); data != "" {
		return filepath.Join(data, "b"), nil
	}
	if runtime.GOOS == "windows" {
		localAppData := os.Getenv("LOCALAPPDATA")
		if localAppData == "" {
			home := os.Getenv("USERPROFILE")
			if home == "" {
				var err error
				home, err = os.UserHomeDir()
				if err != nil {
					return "", err
				}
			}
			localAppData = filepath.Join(home, "AppData", "Local")
		}
		return filepath.Join(localAppData, "SplatPC", "build-env"), nil
	}

	// Linux / macOS / Unix: follow XDG specification
	cacheHome := os.Getenv("XDG_CACHE_HOME")
	if cacheHome == "" {
		home := os.Getenv("HOME")
		if home == "" {
			var err error
			home, err = os.UserHomeDir()
			if err != nil {
				return "", err
			}
		}
		cacheHome = filepath.Join(home, ".cache")
	}
	return filepath.Join(cacheHome, "splatpc", "build-env"), nil
}

// ExtractEmbeddedAssets unpacks embedded assets into targetDir if not already up to date.
func ExtractEmbeddedAssets(targetDir string) error {
	assetsZip := GetAssetsZip()
	if len(assetsZip) <= 1024 {
		return fmt.Errorf("no embedded assets in builder")
	}
	return extractAssetsZip(assetsZip, targetDir)
}

func extractAssetsZip(assetsZip []byte, targetDir string) error {
	hash := sha256.Sum256(assetsZip)
	hashStr := hex.EncodeToString(hash[:])
	hashFile := filepath.Join(targetDir, ".assets_hash")

	// Fast path if already extracted and matching hash.
	if currentHash, err := os.ReadFile(hashFile); err == nil {
		if strings.TrimSpace(string(currentHash)) == hashStr && IsRepoRoot(targetDir) {
			return nil
		}
	}

	if err := os.MkdirAll(targetDir, 0755); err != nil {
		return fmt.Errorf("creating directory %s: %w", targetDir, err)
	}

	zipReader, err := zip.NewReader(bytes.NewReader(assetsZip), int64(len(assetsZip)))
	if err != nil {
		return fmt.Errorf("reading embedded zip archive: %w", err)
	}

	seenFiles := make(map[string]struct{}, len(zipReader.File))
	managedRoots := make(map[string]struct{})

	for _, f := range zipReader.File {
		cleanName := filepath.Clean(f.Name)
		if cleanName == "." || strings.HasPrefix(cleanName, "..") || filepath.IsAbs(cleanName) {
			continue
		}

		slashRel := filepath.ToSlash(cleanName)
		if idx := strings.IndexByte(slashRel, '/'); idx > 0 {
			managedRoots[slashRel[:idx]] = struct{}{}
		} else if f.FileInfo().IsDir() && slashRel != "" {
			managedRoots[slashRel] = struct{}{}
		}

		destPath := filepath.Join(targetDir, cleanName)
		if f.FileInfo().IsDir() {
			if err := os.MkdirAll(destPath, 0755); err != nil {
				return fmt.Errorf("creating directory %s: %w", destPath, err)
			}
			continue
		}

		seenFiles[slashRel] = struct{}{}

		if err := os.MkdirAll(filepath.Dir(destPath), 0755); err != nil {
			return fmt.Errorf("creating parent directory for %s: %w", destPath, err)
		}

		rc, err := f.Open()
		if err != nil {
			return fmt.Errorf("opening file inside zip: %w", err)
		}
		data, readErr := io.ReadAll(rc)
		rc.Close()
		if readErr != nil {
			return fmt.Errorf("reading file %s inside zip: %w", cleanName, readErr)
		}

		mode := f.Mode()
		if mode == 0 {
			mode = 0644
		}
		// Ensure executability for Python helper tools.
		if strings.HasSuffix(cleanName, ".py") {
			mode |= 0755
		}

		// Preserve existing file mtime when contents are byte-identical so incremental
		// CMake/Ninja/MSBuild builds do not recompile unchanged sources across releases.
		if info, statErr := os.Lstat(destPath); statErr == nil && info.Mode().IsRegular() && info.Size() == int64(len(data)) {
			if existing, err := os.ReadFile(destPath); err == nil && bytes.Equal(existing, data) {
				if runtime.GOOS != "windows" && strings.HasSuffix(cleanName, ".py") && info.Mode().Perm()&0111 == 0 {
					_ = os.Chmod(destPath, mode)
				}
				continue
			}
		}

		if err := os.WriteFile(destPath, data, mode); err != nil {
			return fmt.Errorf("writing file %s: %w", destPath, err)
		}
		_ = os.Chmod(destPath, mode)
	}

	if err := pruneRemovedManagedFiles(targetDir, managedRoots, seenFiles); err != nil {
		return fmt.Errorf("pruning removed assets: %w", err)
	}

	if err := os.WriteFile(hashFile, []byte(hashStr), 0644); err != nil {
		return fmt.Errorf("writing assets hash: %w", err)
	}

	return nil
}

func pruneRemovedManagedFiles(targetDir string, managedRoots, seenFiles map[string]struct{}) error {
	roots := make([]string, 0, len(managedRoots))
	for root := range managedRoots {
		roots = append(roots, root)
	}
	sort.Strings(roots)

	for _, root := range roots {
		rootPath := filepath.Join(targetDir, root)
		if _, err := os.Stat(rootPath); os.IsNotExist(err) {
			continue
		}
		var dirs []string
		err := filepath.WalkDir(rootPath, func(p string, d fs.DirEntry, walkErr error) error {
			if walkErr != nil {
				return walkErr
			}
			if d.IsDir() {
				dirs = append(dirs, p)
				return nil
			}
			rel, relErr := filepath.Rel(targetDir, p)
			if relErr != nil {
				return relErr
			}
			if _, ok := seenFiles[filepath.ToSlash(rel)]; !ok {
				if rmErr := os.Remove(p); rmErr != nil && !os.IsNotExist(rmErr) {
					return rmErr
				}
			}
			return nil
		})
		if err != nil {
			return err
		}
		// Remove empty directories bottom-up while preserving root itself if needed.
		for i := len(dirs) - 1; i >= 0; i-- {
			if entries, readErr := os.ReadDir(dirs[i]); readErr == nil && len(entries) == 0 {
				_ = os.Remove(dirs[i])
			}
		}
	}
	return nil
}

// ResolveRepoRoot determines whether to use a local repository or extract embedded assets.
// Returns the repository root path, a boolean indicating if it is standalone mode, and an error if any.
func ResolveRepoRoot() (string, bool, error) {
	checkHierarchy := func(startDir string) (string, bool) {
		curr := startDir
		for {
			if IsRepoRoot(curr) {
				return curr, true
			}
			parent := filepath.Dir(curr)
			if parent == curr {
				break
			}
			curr = parent
		}
		return "", false
	}

	// 1. Check current working directory
	if cwd, err := os.Getwd(); err == nil {
		if root, ok := checkHierarchy(cwd); ok {
			return root, false, nil
		}
	}

	// 2. Check executable directory
	if exe, err := os.Executable(); err == nil {
		if root, ok := checkHierarchy(filepath.Dir(exe)); ok {
			return root, false, nil
		}
	}

	// 3. Fallback to embedded assets
	if HasEmbeddedAssets() {
		buildEnvDir, err := GetBuildEnvDir()
		if err != nil {
			return "", false, fmt.Errorf("resolving cache build directory: %w", err)
		}
		if err := ExtractEmbeddedAssets(buildEnvDir); err != nil {
			return "", false, fmt.Errorf("extracting embedded sources to %s: %w", buildEnvDir, err)
		}
		return buildEnvDir, true, nil
	}

	// 4. Default fallback
	return ".", false, nil
}
