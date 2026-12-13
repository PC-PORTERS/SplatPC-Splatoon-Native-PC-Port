package engine

import (
	"context"
	"crypto/sha256"
	"encoding/hex"
	"errors"
	"fmt"
	"io"
	"net/http"
	"os"
	"path/filepath"
	"time"
)

var fontNames = []string{"CafeCn.ttf", "CafeKr.ttf", "CafeStd.ttf", "CafeTw.ttf"}
var fontSha256 = []string{
	"6afd751a9bb76bc788efb50a138c6f3765624ee84d8d8203be04d871ade40a6a",
	"c3c326f6ce1899e391dc4996b10a0c30558c5b8f36dfbaa418976862b3e2dffb",
	"59e2494727b8e7a7bbf48c8749f2dbc07d438c9fabeaa9847a08ec690f9888a1",
	"c8f9e16345dbc3b6e165fe12435486a748e730ebe6002b5d713efe73d171d51c",
}

const fontBaseURL = "https://raw.githubusercontent.com/cemu-project/Cemu/cc6fea125a5d4f559c662d13c5f4af0b6dd0876f/bin/resources/sharedFonts"

func InitializeWiiUFolders(gameFolder string) error {
	subfolders := []string{
		"save/common",
		"mlc01/sys",
		"mlc01/usr/title/00050000",
		"mlc01/usr/title/0005000c",
		"mlc01/usr/title/0005000e",
		"mlc01/usr/save/00050000",
		"mlc01/usr/boss",
		"mlc01/usr/save/00050010/1004a000/user/common/db",
		"mlc01/usr/save/00050010/1004a100/user/common/db",
		"mlc01/usr/save/00050010/1004a200/user/common/db",
		"mlc01/sys/title/0005001b/10042400/content",
		"mlc01/sys/title/0005001b/10056000/content",
		"mlc01/sys/title/0005001b/1005c000/content",
	}

	for _, sub := range subfolders {
		if err := os.MkdirAll(filepath.Join(gameFolder, sub), 0755); err != nil {
			return err
		}
	}
	return nil
}

func PrepareWiiUResources(gameFolder, repoRoot, cacheFolder string, log func(string, ...interface{})) error {
	return PrepareWiiUResourcesContext(context.Background(), gameFolder, repoRoot, cacheFolder, log)
}

func PrepareWiiUResourcesContext(ctx context.Context, gameFolder, repoRoot, cacheFolder string, log func(string, ...interface{})) error {
	if ctx == nil {
		ctx = context.Background()
	}
	if err := InitializeWiiUFolders(gameFolder); err != nil {
		return fmt.Errorf("initializing Wii U folders: %w", err)
	}

	fontDest := filepath.Join(gameFolder, "mlc01/sys/title/0005001b/10042400/content")
	if err := os.MkdirAll(fontDest, 0755); err != nil {
		return err
	}

	// Download fonts to cache folder if not present
	fontCache := filepath.Join(cacheFolder, "shared-fonts")
	if err := os.MkdirAll(fontCache, 0755); err != nil {
		return err
	}

	for i, name := range fontNames {
		if err := ctx.Err(); err != nil {
			return err
		}
		destFile := filepath.Join(fontCache, name)
		valid := false
		if _, err := os.Stat(destFile); err == nil {
			if h, err := fileHash(destFile); err == nil && h == fontSha256[i] {
				valid = true
			}
		}

		if !valid {
			log("Downloading Cemu replacement font: %s", name)
			url := fmt.Sprintf("%s/%s", fontBaseURL, name)
			if err := downloadFile(ctx, url, destFile); err != nil {
				return fmt.Errorf("error downloading %s: %w", name, err)
			}
			h, err := fileHash(destFile)
			if err != nil || h != fontSha256[i] {
				_ = os.Remove(destFile)
				return fmt.Errorf("integrity check failed for font %s", name)
			}
		}

		// Copy to game folder
		if _, err := copyFileIfDifferent(destFile, filepath.Join(fontDest, name)); err != nil {
			return err
		}
	}

	// Copy OFL license
	licenseSrc := filepath.Join(repoRoot, "LICENSES/cemu-shared-fonts-OFL-1.1.txt")
	licenseDestDir := filepath.Join(gameFolder, "licenses")
	_ = os.MkdirAll(licenseDestDir, 0755)
	if _, err := os.Stat(licenseSrc); err == nil {
		_, _ = copyFileIfDifferent(licenseSrc, filepath.Join(licenseDestDir, "cemu-shared-fonts-OFL-1.1.txt"))
	}

	if err := ensureFflDatabases(gameFolder, log); err != nil {
		return err
	}

	log("Replacement fonts and Wii U folder structure ready.")
	return nil
}

var fflSaveSlots = []string{"1004a000", "1004a100", "1004a200"}

func emptyFflHdb() []byte {
	buf := make([]byte, 0xAC00)
	copy(buf, []byte("FFHA"))
	for i := 4; i < 0x7D8; i++ {
		buf[i] = 0xFF
	}
	buf[len(buf)-2] = 0xA7
	buf[len(buf)-1] = 0x7A
	return buf
}

func emptyFflOdb() []byte {
	buf := make([]byte, 0x43840)
	copy(buf, []byte("FFOC"))
	buf[len(buf)-2] = 0x85
	buf[len(buf)-1] = 0x6D
	return buf
}

func ensureFflDatabases(gameFolder string, log func(string, ...interface{})) error {
	hdb := emptyFflHdb()
	odb := emptyFflOdb()
	for _, slot := range fflSaveSlots {
		dir := filepath.Join(gameFolder, "mlc01/usr/save/00050010", slot, "user/common/db")
		if err := os.MkdirAll(dir, 0755); err != nil {
			return err
		}
		files := map[string][]byte{
			"FFL_HDB.dat":     hdb,
			"FFL_ODB.dat":     odb,
			"FFL_ODB_OLD.dat": odb,
		}
		for name, want := range files {
			dst := filepath.Join(dir, name)
			if info, err := os.Stat(dst); err == nil && info.Mode().IsRegular() && info.Size() == int64(len(want)) {
				continue
			}
			if err := os.WriteFile(dst, want, 0644); err != nil {
				return err
			}
			if log != nil {
				log("Seeded empty Mii database: %s", dst)
			}
		}
	}
	return nil
}

const downloadMaxAttempts = 4

var downloadRetryDelay = time.Second

type permanentDownloadError struct {
	err error
}

func (e permanentDownloadError) Error() string { return e.err.Error() }
func (e permanentDownloadError) Unwrap() error { return e.err }

func isRetryableHTTPStatus(code int) bool {
	return code == http.StatusRequestTimeout || code == http.StatusTooManyRequests || code >= 500
}

func downloadFile(ctx context.Context, url, dest string) error {
	if ctx == nil {
		ctx = context.Background()
	}
	var lastErr error
	for attempt := range downloadMaxAttempts {
		if err := ctx.Err(); err != nil {
			return err
		}
		err := downloadFileOnce(ctx, url, dest)
		if err == nil {
			return nil
		}
		var perm permanentDownloadError
		if errors.As(err, &perm) || ctx.Err() != nil {
			return err
		}
		lastErr = err
		if attempt+1 == downloadMaxAttempts {
			break
		}
		select {
		case <-ctx.Done():
			return ctx.Err()
		case <-time.After(downloadRetryDelay << attempt):
		}
	}
	return lastErr
}

func downloadFileOnce(ctx context.Context, url, dest string) error {
	req, err := http.NewRequestWithContext(ctx, http.MethodGet, url, nil)
	if err != nil {
		return permanentDownloadError{err: err}
	}
	resp, err := http.DefaultClient.Do(req)
	if err != nil {
		return err
	}
	defer resp.Body.Close()
	if resp.StatusCode != http.StatusOK {
		httpErr := fmt.Errorf("HTTP error %s", resp.Status)
		if !isRetryableHTTPStatus(resp.StatusCode) {
			return permanentDownloadError{err: httpErr}
		}
		return httpErr
	}

	tmpFile := dest + ".part"
	out, err := os.Create(tmpFile)
	if err != nil {
		return permanentDownloadError{err: err}
	}

	if _, err := io.Copy(out, resp.Body); err != nil {
		out.Close()
		_ = os.Remove(tmpFile)
		return err
	}
	if err := out.Close(); err != nil {
		_ = os.Remove(tmpFile)
		return permanentDownloadError{err: err}
	}
	if err := ctx.Err(); err != nil {
		_ = os.Remove(tmpFile)
		return err
	}
	if err := os.Rename(tmpFile, dest); err != nil {
		return permanentDownloadError{err: err}
	}
	return nil
}

func fileHash(path string) (string, error) {
	f, err := os.Open(path)
	if err != nil {
		return "", err
	}
	defer f.Close()
	h := sha256.New()
	if _, err := io.Copy(h, f); err != nil {
		return "", err
	}
	return hex.EncodeToString(h.Sum(nil)), nil
}

func copySingleFile(src, dst string) error {
	if err := os.MkdirAll(filepath.Dir(dst), 0755); err != nil {
		return err
	}

	in, err := os.Open(src)
	if err != nil {
		return err
	}
	defer in.Close()

	out, err := os.Create(dst)
	if err != nil {
		return err
	}
	defer out.Close()

	_, err = io.Copy(out, in)
	return err
}
