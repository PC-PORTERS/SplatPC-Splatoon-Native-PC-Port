package settings

import (
	"fmt"
	"os"
	"path/filepath"
	"strconv"
	"strings"
)

// LoadSettingsIni reads an existing settings.ini file and populates Configuration fields.
func LoadSettingsIni(filePath string, cfg *Configuration) error {
	data, err := os.ReadFile(filePath)
	if err != nil {
		return err
	}

	lines := strings.Split(string(data), "\n")
	for _, rawLine := range lines {
		line := strings.TrimSpace(rawLine)
		if line == "" || strings.HasPrefix(line, "#") {
			continue
		}
		eqIdx := strings.Index(line, "=")
		if eqIdx < 0 {
			continue
		}
		key := strings.TrimSpace(line[:eqIdx])
		val := strings.TrimSpace(line[eqIdx+1:])

		switch key {
		case "player_name":
			if val != "" {
				cfg.PlayerName = val
			}
		case "resolution":
			if val != "" {
				cfg.Resolution = val
			}
		case "plaza_60fps":
			cfg.Plaza60FPS = (val != "0")
		case "frame_rate":
			if n, err := strconv.Atoi(val); err == nil {
				cfg.FrameRate = n
			}
		case "gsync":
			cfg.GSync = (val != "0")
		case "fullscreen":
			cfg.Fullscreen = (val != "0")
		case "fps_overlay":
			cfg.FPSOverlay = (val != "0")
		case "gyro":
			cfg.Gyro = (val != "0")
		case "gyro_sensitivity":
			if n, err := strconv.Atoi(val); err == nil {
				cfg.GyroSensitivity = n
			}
		case "gyro_invert_pitch":
			cfg.GyroInvertPitch = (val != "0")
		case "mouse_sensitivity":
			if n, err := strconv.Atoi(val); err == nil {
				cfg.MouseSensitivity = n
			}
		case "mouse_direct":
			cfg.MouseDirect = (val != "0")
		case "disable_auto_pitch":
			cfg.DisableAutoPitch = (val != "0")
		case "volume":
			if n, err := strconv.Atoi(val); err == nil {
				cfg.Volume = n
			}
		case "anisotropic_filtering":
			if n, err := strconv.Atoi(val); err == nil {
				cfg.AnisotropicFiltering = n
			}
		case "console_language", "language":
			if n, err := strconv.Atoi(val); err == nil && n >= 0 && n <= 11 {
				cfg.LanguageID = n
			}
		case "console_region", "region":
			if val != "" {
				cfg.ConsoleRegion = val
			}
		case "hd_textures", "upscale_textures":
			cfg.UpscaleTextures = (val != "0")
		case "online_server":
			cfg.OnlineServer = val
			cfg.EnableOnline = (val != "")
		case "online_account":
			cfg.OnlineAccount = val
		case "online_boss":
			cfg.OnlineBoss = val
		case "pseudo":
			if val != "" {
				cfg.PlayerName = val
			}
		}
	}
	return nil
}

func updateExistingSettingsIni(filePath string, data []byte, managedValues map[string]string) error {
	existingLines := strings.Split(string(data), "\n")
	updatedLines := make([]string, 0, len(existingLines)+len(managedValues))
	seenKeys := make(map[string]bool)

	for _, rawLine := range existingLines {
		line := strings.TrimRight(rawLine, "\r")
		trimmed := strings.TrimSpace(line)
		if trimmed == "" || strings.HasPrefix(trimmed, "#") {
			updatedLines = append(updatedLines, line)
			continue
		}

		eqIdx := strings.Index(line, "=")
		if eqIdx < 0 {
			updatedLines = append(updatedLines, line)
			continue
		}

		key := strings.TrimSpace(line[:eqIdx])
		if newVal, ok := managedValues[key]; ok {
			updatedLines = append(updatedLines, fmt.Sprintf("%s=%s", key, newVal))
			seenKeys[key] = true
		} else {
			// Preserve existing non-default and custom entries (keybindings, pad bindings, look presets, etc.)
			updatedLines = append(updatedLines, line)
		}
	}

	// Append any managed keys that were not originally present in the existing file
	for key, val := range managedValues {
		if !seenKeys[key] {
			updatedLines = append(updatedLines, fmt.Sprintf("%s=%s", key, val))
		}
	}

	outputContent := strings.Join(updatedLines, "\n")
	if !strings.HasSuffix(outputContent, "\n") {
		outputContent += "\n"
	}
	return os.WriteFile(filePath, []byte(outputContent), 0644)
}

// WriteSettingsIni writes configuration to settings.ini.
// If an existing file is present, it preserves comments, custom keybindings, looks,
// and all other non-default/unmanaged settings while updating only the managed keys.
func WriteSettingsIni(cfg Configuration, outFolder string) error {
	filePath := filepath.Join(outFolder, "settings.ini")
	onlineServerVal := ""
	online := map[string]string{"online_account": "", "online_boss": ""}
	if cfg.EnableOnline {
		onlineServerVal = strings.TrimSpace(cfg.OnlineServer)
		online["online_account"] = strings.TrimSpace(cfg.OnlineAccount)
		online["online_boss"] = strings.TrimSpace(cfg.OnlineBoss)
	}

	managedValues := map[string]string{
		"player_name":           cfg.PlayerName,
		"pseudo":                cfg.PlayerName,
		"language":              strconv.Itoa(cfg.LanguageID),
		"online_server":         onlineServerVal,
		"resolution":            cfg.Resolution,
		"plaza_60fps":           strconv.Itoa(boolToInt(cfg.Plaza60FPS)),
		"frame_rate":            strconv.Itoa(cfg.FrameRate),
		"gsync":                 strconv.Itoa(boolToInt(cfg.GSync)),
		"fullscreen":            strconv.Itoa(boolToInt(cfg.Fullscreen)),
		"fps_overlay":           strconv.Itoa(boolToInt(cfg.FPSOverlay)),
		"gyro":                  strconv.Itoa(boolToInt(cfg.Gyro)),
		"gyro_sensitivity":      strconv.Itoa(cfg.GyroSensitivity),
		"gyro_invert_pitch":     strconv.Itoa(boolToInt(cfg.GyroInvertPitch)),
		"mouse_sensitivity":     strconv.Itoa(cfg.MouseSensitivity),
		"mouse_direct":          strconv.Itoa(boolToInt(cfg.MouseDirect)),
		"disable_auto_pitch":    strconv.Itoa(boolToInt(cfg.DisableAutoPitch)),
		"hd_textures":           strconv.Itoa(boolToInt(cfg.UpscaleTextures)),
		"volume":                strconv.Itoa(cfg.Volume),
		"anisotropic_filtering": strconv.Itoa(cfg.AnisotropicFiltering),
	}
	for key, val := range online {
		managedValues[key] = val
	}

	if data, err := os.ReadFile(filePath); err == nil {
		return updateExistingSettingsIni(filePath, data, managedValues)
	}

	// No existing file: create standard default configuration
	content := fmt.Sprintf(`# Splatoon PC port settings (ESC menu)
# Configured via SplatPC Builder
player_name=%s
pseudo=%s
language=%d
online_server=%s
resolution=%s
plaza_60fps=%d
frame_rate=%d
gsync=%d
fullscreen=%d
fps_overlay=%d
simple_overlay=0
gyro=%d
gyro_sensitivity=%d
gyro_invert_pitch=%d
mouse_sensitivity=%d
anisotropic_filtering=%d
mouse_direct=%d
disable_auto_pitch=%d
hd_textures=%d
volume=%d
bindings=2
`,
		cfg.PlayerName,
		cfg.PlayerName,
		cfg.LanguageID,
		onlineServerVal,
		cfg.Resolution,
		boolToInt(cfg.Plaza60FPS),
		cfg.FrameRate,
		boolToInt(cfg.GSync),
		boolToInt(cfg.Fullscreen),
		boolToInt(cfg.FPSOverlay),
		boolToInt(cfg.Gyro),
		cfg.GyroSensitivity,
		boolToInt(cfg.GyroInvertPitch),
		cfg.MouseSensitivity,
		cfg.AnisotropicFiltering,
		boolToInt(cfg.MouseDirect),
		boolToInt(cfg.DisableAutoPitch),
		boolToInt(cfg.UpscaleTextures),
		cfg.Volume,
	)

	for _, key := range []string{"online_account", "online_boss"} {
		if online[key] != "" {
			content += key + "=" + online[key] + "\n"
		}
	}
	return os.WriteFile(filePath, []byte(content), 0644)
}

// regionMasks are the Cafe region bits the game reads from SPLATPORT_CONSOLE_REGION
var regionMasks = map[string]string{"JPN": "0x1", "USA": "0x2", "EUR": "0x4"}

// RegionMask turns a region name into the number the game expects. The game
// quits at startup on a name like "EUR" an empty value lets it use the
// region of the games own meta.xml
func RegionMask(region string) string {
	region = strings.ToLower(strings.TrimSpace(region))
	if mask, ok := regionMasks[strings.ToUpper(region)]; ok {
		return mask
	}
	// A number is passed as is: decimal or hex with 0x like the game reads it
	if _, err := strconv.ParseUint(region, 0, 32); err == nil {
		return region
	}
	return ""
}

func boolToInt(b bool) int {
	if b {
		return 1
	}
	return 0
}
