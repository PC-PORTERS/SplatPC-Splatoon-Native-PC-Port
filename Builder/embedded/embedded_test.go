package embedded

import (
	"archive/zip"
	"bytes"
	"os"
	"path/filepath"
	"testing"
	"time"

	"github.com/stretchr/testify/assert"
	"github.com/stretchr/testify/require"
)

func TestHasEmbeddedAssets(t *testing.T) {
	if !HasEmbeddedAssets() {
		t.Skip("assets.zip not generated yet (run scripts/bundle_builder_assets.py)")
	}
	assert.True(t, HasEmbeddedAssets(), "Builder must have embedded assets bundled")
}

func TestExtractEmbeddedAssets(t *testing.T) {
	if !HasEmbeddedAssets() {
		t.Skip("assets.zip not generated yet (run scripts/bundle_builder_assets.py)")
	}
	tmpDir, err := os.MkdirTemp("", "splatpc_test_extract_*")
	require.NoError(t, err)
	defer os.RemoveAll(tmpDir)

	err = ExtractEmbeddedAssets(tmpDir)
	require.NoError(t, err)

	assert.True(t, IsRepoRoot(tmpDir), "Extracted directory must be recognized as valid repo root")
	assert.FileExists(t, filepath.Join(tmpDir, "Manifest", "Gambit_v16.manifest"))
	assert.FileExists(t, filepath.Join(tmpDir, "SplatPortEngine", "CMakeLists.txt"))
	assert.FileExists(t, filepath.Join(tmpDir, "scripts", "hd_textures.py"))
	assert.FileExists(t, filepath.Join(tmpDir, ".assets_hash"))

	// Second extraction should succeed without re-writing everything
	err = ExtractEmbeddedAssets(tmpDir)
	require.NoError(t, err)
}

func TestIsRepoRoot(t *testing.T) {
	assert.False(t, IsRepoRoot(""))
	assert.False(t, IsRepoRoot(t.TempDir()))

	root := t.TempDir()
	require.NoError(t, os.MkdirAll(filepath.Join(root, "Manifest"), 0755))
	require.NoError(t, os.MkdirAll(filepath.Join(root, "SplatPortEngine"), 0755))
	require.NoError(t, os.WriteFile(filepath.Join(root, "SplatPortEngine", "CMakeLists.txt"), []byte("# test"), 0644))
	assert.False(t, IsRepoRoot(root), "missing LICENSES directory")

	require.NoError(t, os.MkdirAll(filepath.Join(root, "LICENSES"), 0755))
	assert.True(t, IsRepoRoot(root))
}

func TestResolveRepoRoot(t *testing.T) {
	root, isStandalone, err := ResolveRepoRoot()
	require.NoError(t, err)
	assert.NotEmpty(t, root)
	assert.True(t, IsRepoRoot(root))
	// In the test runner inside the workspace, it should detect the local repo
	assert.False(t, isStandalone)
}

func buildSyntheticAssetsZip(t *testing.T, files map[string]string) []byte {
	t.Helper()
	var buf bytes.Buffer
	zw := zip.NewWriter(&buf)
	for name, content := range files {
		w, err := zw.Create(name)
		require.NoError(t, err)
		_, err = w.Write([]byte(content))
		require.NoError(t, err)
	}
	require.NoError(t, zw.Close())
	return buf.Bytes()
}

func TestExtractAssetsZipIncrementalAndPrunesStaleFiles(t *testing.T) {
	root := t.TempDir()

	zipV1 := buildSyntheticAssetsZip(t, map[string]string{
		"Manifest/Gambit_v16.manifest":         "manifest-v1",
		"SplatPortEngine/CMakeLists.txt":       "cmake_minimum_required(VERSION 3.20)\n",
		"SplatPortEngine/Recompiler/Keep.cpp":  "// unchanged recompiler source\n",
		"SplatPortEngine/Runtime/Change.cpp":   "// v1\n",
		"SplatPortEngine/Runtime/OldDir/A.cpp": "// removed in v2\n",
		"LICENSES/license.txt":                 "MIT\n",
	})
	require.NoError(t, extractAssetsZip(zipV1, root))
	assert.True(t, IsRepoRoot(root))

	// Create unmanaged build directory files that must never be pruned on asset updates.
	unmanagedCache := filepath.Join(root, "build", "splatport", "CMakeCache.txt")
	require.NoError(t, os.MkdirAll(filepath.Dir(unmanagedCache), 0755))
	require.NoError(t, os.WriteFile(unmanagedCache, []byte("CACHE=1\n"), 0644))

	unchangedPath := filepath.Join(root, "SplatPortEngine", "Recompiler", "Keep.cpp")
	oldTime := time.Now().Add(-3 * time.Hour).Truncate(time.Second)
	require.NoError(t, os.Chtimes(unchangedPath, oldTime, oldTime))

	zipV2 := buildSyntheticAssetsZip(t, map[string]string{
		"Manifest/Gambit_v16.manifest":        "manifest-v1",
		"SplatPortEngine/CMakeLists.txt":      "cmake_minimum_required(VERSION 3.20)\n",
		"SplatPortEngine/Recompiler/Keep.cpp": "// unchanged recompiler source\n",
		"SplatPortEngine/Runtime/Change.cpp":  "// v2\n",
		"SplatPortEngine/Runtime/NewFile.cpp": "// new in v2\n",
		"LICENSES/license.txt":                "MIT\n",
	})
	require.NoError(t, extractAssetsZip(zipV2, root))

	info, err := os.Stat(unchangedPath)
	require.NoError(t, err)
	assert.True(t, info.ModTime().Truncate(time.Second).Equal(oldTime),
		"unchanged file mtime should be preserved (got %v, want %v)", info.ModTime(), oldTime)

	changedBytes, err := os.ReadFile(filepath.Join(root, "SplatPortEngine", "Runtime", "Change.cpp"))
	require.NoError(t, err)
	assert.Equal(t, "// v2\n", string(changedBytes))

	assert.FileExists(t, filepath.Join(root, "SplatPortEngine", "Runtime", "NewFile.cpp"))
	assert.NoFileExists(t, filepath.Join(root, "SplatPortEngine", "Runtime", "OldDir", "A.cpp"))
	_, oldDirErr := os.Stat(filepath.Join(root, "SplatPortEngine", "Runtime", "OldDir"))
	assert.True(t, os.IsNotExist(oldDirErr), "empty stale directory should be pruned")
	assert.FileExists(t, unmanagedCache)
}
