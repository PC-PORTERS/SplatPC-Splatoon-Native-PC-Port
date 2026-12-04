package engine

import (
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"strings"

	"splatpc-builder/settings"
)

func OpenFolder(path string) error {
	var cmd *exec.Cmd
	switch runtime.GOOS {
	case "windows":
		cmd = exec.Command("explorer", path)
	case "darwin":
		cmd = exec.Command("open", path)
	default:
		cmd = exec.Command("xdg-open", path)
	}
	return cmd.Start()
}

// GameExecutable is the path of the built game in gameDir.
func GameExecutable(gameDir string) string {
	return filepath.Join(gameDir, exeName("Splatoon"))
}

func LaunchGame(gameDir string, cfg settings.Configuration, log func(string, ...interface{})) (*exec.Cmd, error) {
	exePath := GameExecutable(gameDir)

	if _, err := os.Stat(exePath); err != nil {
		return nil, fmt.Errorf("executable not found: %s", exePath)
	}

	// Persist latest settings.ini and mods/AtmosphereMod.ini before launching directly into the binary
	_ = settings.WriteSettingsIni(cfg, gameDir)
	_ = settings.WriteAtmosphereIni(cfg, gameDir)

	cmd := exec.Command(exePath)
	cmd.Dir = gameDir

	plaza60Val := "0"
	if cfg.Plaza60FPS {
		plaza60Val = "1"
	}

	// Inherit process environment and pass game configuration
	cmd.Env = os.Environ()
	cmd.Env = append(cmd.Env,
		fmt.Sprintf("SPLATPORT_PLAYER_NAME=%s", cfg.PlayerName),
		fmt.Sprintf("SPLATPORT_MII_NAME=%s", cfg.PlayerName),
		fmt.Sprintf("SPLATPORT_CONSOLE_LANGUAGE=%d", cfg.LanguageID),
		fmt.Sprintf("SPLATPORT_CONSOLE_REGION=%s", settings.RegionMask(cfg.ConsoleRegion)),
		fmt.Sprintf("SPLATPORT_PLAZA_60FPS=%s", plaza60Val),
	)

	if cfg.UpscaleTextures {
		dumpDir := filepath.Join(gameDir, "texture-dump")
		_ = os.MkdirAll(dumpDir, 0755)
		cmd.Env = append(cmd.Env, fmt.Sprintf("SPLAT_TEXTURE_DUMP=%s", dumpDir))
	}

	if cfg.EnableOnline && strings.TrimSpace(cfg.OnlineServer) != "" {
		server := strings.TrimSpace(cfg.OnlineServer)
		cmd.Env = append(cmd.Env,
			fmt.Sprintf("SPLATPORT_ONLINE_SERVER=%s", server),
			fmt.Sprintf("SPLATPORT_PSEUDO=%s", cfg.PlayerName),
		)
		if log != nil {
			log("Online multiplayer active: server %s (pseudo: '%s')", server, cfg.PlayerName)
		}
	}

	if log != nil {
		log("Launching game: %s with nickname '%s'", exePath, cfg.PlayerName)
	}

	if err := cmd.Start(); err != nil {
		return nil, fmt.Errorf("failed to launch game: %w", err)
	}

	return cmd, nil
}
