package engine

import (
	"os"
	"path/filepath"
	"testing"
)

func TestEnsureFflDatabasesSeedsEmptyBanks(t *testing.T) {
	dir := t.TempDir()
	noop := func(string, ...interface{}) {}
	if err := ensureFflDatabases(dir, noop); err != nil {
		t.Fatalf("ensureFflDatabases failed: %v", err)
	}
	for _, slot := range fflSaveSlots {
		cases := map[string]int64{
			"FFL_HDB.dat":     0xAC00,
			"FFL_ODB.dat":     0x43840,
			"FFL_ODB_OLD.dat": 0x43840,
		}
		for name, size := range cases {
			path := filepath.Join(dir, "mlc01/usr/save/00050010", slot, "user/common/db", name)
			data, err := os.ReadFile(path)
			if err != nil {
				t.Fatalf("missing %s: %v", path, err)
			}
			if int64(len(data)) != size {
				t.Fatalf("%s size = %d, want %d", path, len(data), size)
			}
		}
	}
	hdb, err := os.ReadFile(filepath.Join(dir, "mlc01/usr/save/00050010", fflSaveSlots[0], "user/common/db", "FFL_HDB.dat"))
	if err != nil {
		t.Fatal(err)
	}
	if string(hdb[:4]) != "FFHA" || hdb[4] != 0xFF || hdb[len(hdb)-2] != 0xA7 || hdb[len(hdb)-1] != 0x7A {
		t.Fatalf("bad empty HDB header/footer")
	}
	// Seeding must be idempotent and must not clobber existing banks.
	if err := ensureFflDatabases(dir, noop); err != nil {
		t.Fatalf("second ensureFflDatabases failed: %v", err)
	}
}
