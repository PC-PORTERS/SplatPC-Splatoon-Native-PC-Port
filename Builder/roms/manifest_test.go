package roms

import (
	"crypto/sha256"
	"encoding/hex"
	"fmt"
	"os"
	"path/filepath"
	"strings"
	"testing"
)

func TestSelectManifestExactAndSizeOnly(t *testing.T) {
	dir := t.TempDir()
	manifestDir := filepath.Join(dir, "Manifest")
	if err := os.MkdirAll(manifestDir, 0755); err != nil {
		t.Fatal(err)
	}

	payload := []byte("fake-rpx-v16-payload")
	sum := sha256.Sum256(payload)
	shaHex := hex.EncodeToString(sum[:])

	manifestText := fmt.Sprintf(`[manifest]
id = gambit-eur-v16

[identity]
title_id = 0x0005000010176A00
title_version = 0x0010
app_version = 16
region = EUR
product_code = WUP-P-AGMP
image_size = 0x%X
image_sha256 = %s
`, len(payload), shaHex)

	if err := os.WriteFile(filepath.Join(manifestDir, "Gambit_v16.manifest"), []byte(manifestText), 0644); err != nil {
		t.Fatal(err)
	}

	dumpDir := filepath.Join(dir, "dump")
	if err := os.MkdirAll(filepath.Join(dumpDir, "code"), 0755); err != nil {
		t.Fatal(err)
	}
	rpxPath := filepath.Join(dumpDir, "code", "Gambit.rpx")
	if err := os.WriteFile(rpxPath, payload, 0644); err != nil {
		t.Fatal(err)
	}

	got, err := SelectManifest(manifestDir, rpxPath)
	if err != nil {
		t.Fatalf("SelectManifest exact match failed: %v", err)
	}
	if got.ID != "gambit-eur-v16" || got.AppVersion != "16" {
		t.Fatalf("unexpected manifest info: %+v", got)
	}

	// Same size but different bytes should fall back to size-only match.
	altPayload := []byte(strings.Repeat("x", len(payload)))
	if err := os.WriteFile(rpxPath, altPayload, 0644); err != nil {
		t.Fatal(err)
	}
	got, err = SelectManifest(manifestDir, rpxPath)
	if err != nil {
		t.Fatalf("SelectManifest size-only fallback failed: %v", err)
	}
	if got.ID != "gambit-eur-v16" {
		t.Fatalf("unexpected size-only manifest info: %+v", got)
	}

	// Different size should fail cleanly.
	if err := os.WriteFile(rpxPath, []byte("short"), 0644); err != nil {
		t.Fatal(err)
	}
	if _, err := SelectManifest(manifestDir, rpxPath); err == nil {
		t.Fatalf("expected error for unsupported RPX size")
	}
}

func TestSelectManifestDisambiguatesV288Regions(t *testing.T) {
	dir := t.TempDir()
	manifestDir := filepath.Join(dir, "Manifest")
	if err := os.MkdirAll(manifestDir, 0755); err != nil {
		t.Fatal(err)
	}

	payload := []byte("shared-v288-rpx-binary-content")
	sum := sha256.Sum256(payload)
	shaHex := hex.EncodeToString(sum[:])

	writeM := func(file, id, tid, reg, prod string) {
		txt := fmt.Sprintf(`[manifest]
id = %s

[identity]
title_id = %s
title_version = 0x0120
app_version = 288
region = %s
product_code = %s
image_size = 0x%X
image_sha256 = %s
`, id, tid, reg, prod, len(payload), shaHex)
		if err := os.WriteFile(filepath.Join(manifestDir, file), []byte(txt), 0644); err != nil {
			t.Fatal(err)
		}
	}
	writeM("Gambit_v288.manifest", "gambit-eur-v288", "0x0005000E10176A00", "EUR", "WUP-P-AGMP")
	writeM("Gambit_usa_v288.manifest", "gambit-usa-v288", "0x0005000E10176900", "USA", "WUP-P-AGME")
	writeM("Gambit_jpn_v288.manifest", "gambit-jpn-v288", "0x0005000E10162B00", "JPN", "WUP-P-AGMJ")

	dumpDir := filepath.Join(dir, "dump-usa")
	if err := os.MkdirAll(filepath.Join(dumpDir, "code"), 0755); err != nil {
		t.Fatal(err)
	}
	if err := os.MkdirAll(filepath.Join(dumpDir, "meta"), 0755); err != nil {
		t.Fatal(err)
	}
	rpxPath := filepath.Join(dumpDir, "code", "Gambit.rpx")
	if err := os.WriteFile(rpxPath, payload, 0644); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(filepath.Join(dumpDir, "code", "app.xml"),
		[]byte("<app><title_id>0005000E10176900</title_id><title_version>120</title_version></app>"), 0644); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(filepath.Join(dumpDir, "meta", "meta.xml"),
		[]byte("<menu><product_code>WUP-P-AGME</product_code><region>00000002</region></menu>"), 0644); err != nil {
		t.Fatal(err)
	}

	got, err := SelectManifest(manifestDir, rpxPath)
	if err != nil {
		t.Fatalf("SelectManifest USA disambiguation failed: %v", err)
	}
	if got.ID != "gambit-usa-v288" {
		t.Fatalf("expected gambit-usa-v288, got %s", got.ID)
	}
}

func TestSelectManifestParsesRepoManifests(t *testing.T) {
	manifestDir := filepath.Join("..", "..", "Manifest")
	if _, err := os.Stat(manifestDir); err != nil {
		t.Skip("Manifest directory not present")
	}
	for _, name := range []string{"Gambit_v16.manifest", "Gambit_v288.manifest", "Gambit_usa_v288.manifest", "Gambit_jpn_v288.manifest"} {
		info, err := parseManifestInfo(filepath.Join(manifestDir, name))
		if err != nil {
			t.Fatalf("parseManifestInfo(%s): %v", name, err)
		}
		if info.ID == "" || !info.HasImageSize || info.ImageSHA256 == "" || info.AppVersion == "" {
			t.Fatalf("incomplete parsed identity in %s: %+v", name, info)
		}
	}
}
