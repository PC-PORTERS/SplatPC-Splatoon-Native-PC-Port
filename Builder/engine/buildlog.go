package engine

import (
	"fmt"
	"os"
	"path/filepath"
	"regexp"
	"slices"
	"strings"
	"sync"
)

// buildLog sends each line to the UI and to build/build.log, so a failed
// build can be shared without copying the console by hand.
type buildLog struct {
	mu   sync.Mutex
	file *os.File
	sink func(string)
}

func openBuildLog(path string, sink func(string)) *buildLog {
	l := &buildLog{sink: sink}
	if err := os.MkdirAll(filepath.Dir(path), 0755); err == nil {
		l.file, _ = os.Create(path)
	}
	return l
}

func (l *buildLog) printf(format string, args ...interface{}) {
	msg := fmt.Sprintf(format, args...)
	l.mu.Lock()
	defer l.mu.Unlock()
	if l.file != nil {
		fmt.Fprintln(l.file, SanitizeLogLine(msg))
	}
	if l.sink != nil {
		l.sink(msg)
	}
}

func (l *buildLog) close() {
	l.mu.Lock()
	defer l.mu.Unlock()
	if l.file != nil {
		_ = l.file.Close()
		l.file = nil
	}
}

var ansiEscapePattern = regexp.MustCompile(
	`\x1b\][^\x07\x1b]*(?:\x07|\x1b\\)` + // OSC sequences (titles, hyperlinks)
		`|\x1b\[[0-?]*[ -/]*[@-~]` + // CSI sequences (colors, cursor, erase)
		`|\x1b[()][A-Za-z0-9]` + // Character set selection
		`|\x1b[@-Z\\-_]`, // Other 2-byte ESC sequences
)

func needsSanitize(s string) bool {
	for i := 0; i < len(s); i++ {
		b := s[i]
		if (b < 0x20 && b != '\t' && b != '\n') || b == 0x7f {
			return true
		}
	}
	return false
}

// SanitizeLogLine strips ANSI escape sequences, resolves carriage-return
// overwrites, and removes stray control characters so plain-text log views
// render colored tool output cleanly.
func SanitizeLogLine(line string) string {
	if !needsSanitize(line) {
		return line
	}

	line = ansiEscapePattern.ReplaceAllString(line, "")

	if strings.ContainsRune(line, '\r') {
		parts := strings.Split(line, "\r")
		line = ""
		for i := len(parts) - 1; i >= 0; i-- {
			if parts[i] != "" {
				line = parts[i]
				break
			}
		}
	}

	return strings.Map(func(r rune) rune {
		if (r >= 0 && r < 0x20 && r != '\t' && r != '\n') || r == 0x7f {
			return -1
		}
		return r
	}, line)
}

// cleanBuildDir empties buildDir but keeps the downloaded archives, which
// never change, so --clean does not download everything again.
func cleanBuildDir(buildDir string) error {
	entries, err := os.ReadDir(buildDir)
	if os.IsNotExist(err) {
		return nil
	}
	if err != nil {
		return err
	}
	keep := []string{"downloads"}
	for _, entry := range entries {
		if slices.Contains(keep, entry.Name()) {
			continue
		}
		if err := os.RemoveAll(filepath.Join(buildDir, entry.Name())); err != nil {
			return err
		}
	}
	return nil
}
