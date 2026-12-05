package roms

import (
	"crypto/sha256"
	"encoding/hex"
	"fmt"
	"io"
	"os"
	"path/filepath"
	"regexp"
	"sort"
	"strconv"
	"strings"
)

// ManifestInfo describes the identity header of a *.manifest file.
type ManifestInfo struct {
	Path         string
	ID           string
	AppVersion   string
	TitleID      string
	TitleVersion string
	Region       string
	ProductCode  string
	ImageSize    int64
	HasImageSize bool
	ImageSHA256  string
}

// SelectManifest finds the single manifest in manifestDir that matches rpxPath,
// mirroring SplatPortRecompiler's ManifestSelector (exact size+SHA256 first,
// size-only fallback, and sibling app.xml/meta.xml disambiguation).
func SelectManifest(manifestDir, rpxPath string) (ManifestInfo, error) {
	entries, err := os.ReadDir(manifestDir)
	if err != nil {
		return ManifestInfo{}, fmt.Errorf("reading manifest directory %s: %w", manifestDir, err)
	}

	var manifestPaths []string
	for _, entry := range entries {
		if entry.IsDir() {
			continue
		}
		if strings.EqualFold(filepath.Ext(entry.Name()), ".manifest") {
			manifestPaths = append(manifestPaths, filepath.Join(manifestDir, entry.Name()))
		}
	}
	sort.Strings(manifestPaths)
	if len(manifestPaths) == 0 {
		return ManifestInfo{}, fmt.Errorf("no *.manifest files found in %s", manifestDir)
	}

	stat, err := os.Stat(rpxPath)
	if err != nil {
		return ManifestInfo{}, fmt.Errorf("cannot stat image %s: %w", rpxPath, err)
	}
	imageSize := stat.Size()
	imageSHA, err := sha256FileHex(rpxPath)
	if err != nil {
		return ManifestInfo{}, fmt.Errorf("cannot hash image %s: %w", rpxPath, err)
	}

	type candidateMatch struct {
		info        ManifestInfo
		sizeMatches bool
		shaMatches  bool
	}

	var candidates []candidateMatch
	var parseProblems []string
	bestRank := 0
	for _, path := range manifestPaths {
		info, parseErr := parseManifestInfo(path)
		if parseErr != nil {
			parseProblems = append(parseProblems, fmt.Sprintf("%s: %v", path, parseErr))
			continue
		}
		sizeMatches := info.HasImageSize && info.ImageSize == imageSize
		shaMatches := info.ImageSHA256 != "" && strings.EqualFold(info.ImageSHA256, imageSHA)
		rank := 0
		if sizeMatches && shaMatches {
			rank = 2
		} else if sizeMatches {
			rank = 1
		}
		if rank > bestRank {
			bestRank = rank
		}
		candidates = append(candidates, candidateMatch{
			info:        info,
			sizeMatches: sizeMatches,
			shaMatches:  shaMatches,
		})
	}

	var winners []ManifestInfo
	for _, c := range candidates {
		if (bestRank == 2 && c.sizeMatches && c.shaMatches) || (bestRank == 1 && c.sizeMatches) {
			winners = append(winners, c.info)
		}
	}

	if len(winners) > 1 {
		winners = disambiguateWinners(rpxPath, winners)
	}
	if bestRank > 0 && len(winners) == 1 {
		return winners[0], nil
	}

	header := fmt.Sprintf("no manifest describes %s", rpxPath)
	if bestRank > 0 {
		header = fmt.Sprintf("multiple manifests describe %s", rpxPath)
	}
	var details []string
	details = append(details, header)
	for _, c := range candidates {
		details = append(details, fmt.Sprintf("  %s: %s size=%d sha256=%s",
			filepath.Base(c.info.Path), c.info.ID, c.info.ImageSize, c.info.ImageSHA256))
	}
	for _, p := range parseProblems {
		details = append(details, "  "+p)
	}
	return ManifestInfo{}, fmt.Errorf("%s", strings.Join(details, "\n"))
}

func parseManifestInfo(path string) (ManifestInfo, error) {
	data, err := os.ReadFile(path)
	if err != nil {
		return ManifestInfo{}, err
	}
	info := ManifestInfo{Path: path}
	section := ""
	for _, rawLine := range strings.Split(string(data), "\n") {
		line := strings.TrimSpace(rawLine)
		if line == "" || strings.HasPrefix(line, "#") {
			continue
		}
		if strings.HasPrefix(line, "[") && strings.HasSuffix(line, "]") {
			section = strings.ToLower(strings.TrimSpace(line[1 : len(line)-1]))
			continue
		}
		key, val, ok := strings.Cut(line, "=")
		if !ok {
			continue
		}
		key = strings.ToLower(strings.TrimSpace(key))
		if hashIdx := strings.IndexByte(val, '#'); hashIdx >= 0 {
			val = val[:hashIdx]
		}
		val = strings.TrimSpace(val)

		switch section {
		case "manifest":
			if key == "id" {
				info.ID = val
			}
		case "identity":
			switch key {
			case "title_id":
				info.TitleID = val
			case "title_version":
				info.TitleVersion = val
			case "app_version":
				info.AppVersion = val
			case "region":
				info.Region = val
			case "product_code":
				info.ProductCode = val
			case "image_size":
				if sz, err := strconv.ParseInt(val, 0, 64); err == nil {
					info.ImageSize = sz
					info.HasImageSize = true
				}
			case "image_sha256":
				info.ImageSHA256 = strings.ToLower(val)
			}
		}
	}
	return info, nil
}

func sha256FileHex(path string) (string, error) {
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

func disambiguateWinners(rpxPath string, winners []ManifestInfo) []ManifestInfo {
	derived := siblingDumpIdentity(rpxPath)
	if len(derived) == 0 {
		return winners
	}
	keys := []string{"title_id", "product_code", "region", "title_version", "app_version"}
	type scored struct {
		matches int
		info    ManifestInfo
	}
	var clean []scored
	bestMatches := 0
	for _, cand := range winners {
		matches := 0
		conflicts := 0
		for _, key := range keys {
			want, hasWant := derived[key]
			actual := manifestField(cand, key)
			if !hasWant || want == "" || actual == "" {
				continue
			}
			var same bool
			if key == "title_id" || key == "title_version" {
				same = normalizeHexAtom(want) == normalizeHexAtom(actual)
			} else {
				same = strings.EqualFold(want, actual)
			}
			if same {
				matches++
			} else {
				conflicts++
			}
		}
		if conflicts == 0 && matches > 0 {
			if matches > bestMatches {
				bestMatches = matches
			}
			clean = append(clean, scored{matches: matches, info: cand})
		}
	}
	var narrowed []ManifestInfo
	for _, s := range clean {
		if s.matches == bestMatches {
			narrowed = append(narrowed, s.info)
		}
	}
	if len(narrowed) == 1 {
		return narrowed
	}
	return winners
}

func manifestField(m ManifestInfo, key string) string {
	switch key {
	case "title_id":
		return m.TitleID
	case "product_code":
		return m.ProductCode
	case "region":
		return m.Region
	case "title_version":
		return m.TitleVersion
	case "app_version":
		return m.AppVersion
	default:
		return ""
	}
}

func normalizeHexAtom(v string) uint64 {
	v = strings.TrimSpace(v)
	if u, err := strconv.ParseUint(v, 0, 64); err == nil {
		return u
	}
	if u, err := strconv.ParseUint(v, 16, 64); err == nil {
		return u
	}
	return 0
}

func siblingDumpIdentity(rpxPath string) map[string]string {
	info := make(map[string]string)
	codeDir := filepath.Dir(rpxPath)
	appXml := filepath.Join(codeDir, "app.xml")
	metaXml := filepath.Join(filepath.Dir(codeDir), "meta", "meta.xml")

	if titleID, ok := readXmlField(appXml, "title_id"); ok && titleID != "" {
		if strings.HasPrefix(strings.ToLower(titleID), "0x") {
			info["title_id"] = titleID
		} else {
			info["title_id"] = "0x" + titleID
		}
	}
	if titleVer, ok := readXmlField(appXml, "title_version"); ok {
		if parsed, err := strconv.ParseUint(strings.TrimPrefix(strings.ToLower(titleVer), "0x"), 16, 32); err == nil {
			info["title_version"] = fmt.Sprintf("0x%04X", parsed)
			info["app_version"] = strconv.FormatUint(parsed, 10)
		}
	}
	if product, ok := readXmlField(metaXml, "product_code"); ok && product != "" {
		info["product_code"] = product
		if reg := regionFromProductCode(product); reg != "" {
			info["region"] = reg
		}
	}
	if info["region"] == "" {
		if maskStr, ok := readXmlField(metaXml, "region"); ok {
			if mask, err := strconv.ParseUint(strings.TrimPrefix(strings.ToLower(maskStr), "0x"), 16, 32); err == nil {
				switch mask {
				case 1:
					info["region"] = "JPN"
				case 2:
					info["region"] = "USA"
				case 4:
					info["region"] = "EUR"
				}
			}
		}
	}
	return info
}

func readXmlField(path, tag string) (string, bool) {
	data, err := os.ReadFile(path)
	if err != nil {
		return "", false
	}
	re := regexp.MustCompile(`(?is)<` + regexp.QuoteMeta(tag) + `(?:\s[^>]*)?>([^<]*)</` + regexp.QuoteMeta(tag) + `>`)
	matches := re.FindSubmatch(data)
	if len(matches) < 2 {
		return "", false
	}
	return strings.TrimSpace(string(matches[1])), true
}

func regionFromProductCode(product string) string {
	idx := strings.LastIndexByte(product, '-')
	suffix := product
	if idx >= 0 {
		suffix = product[idx+1:]
	}
	if suffix == "" {
		return ""
	}
	switch strings.ToUpper(suffix[len(suffix)-1:]) {
	case "J":
		return "JPN"
	case "E":
		return "USA"
	case "P":
		return "EUR"
	default:
		return ""
	}
}
