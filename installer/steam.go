package main

import (
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"runtime"
	"strings"
)

var vdfLeaf = regexp.MustCompile(`(?m)^\s*"([^"\r\n]+)"\s+"((?:[^"\\\r\n]|\\.)*)"`)

func vdfValues(file, key string) []string {
	data, err := os.ReadFile(file)
	if err != nil {
		return nil
	}
	var values []string
	decode := strings.NewReplacer(`\\`, `\`, `\"`, `"`)
	for _, match := range vdfLeaf.FindAllStringSubmatch(string(data), -1) {
		if strings.EqualFold(match[1], key) {
			values = append(values, decode.Replace(match[2]))
		}
	}
	return values
}

func steamLibraries() []string {
	var roots []string
	home, _ := os.UserHomeDir()
	if runtime.GOOS == "windows" {
		for _, name := range []string{"ProgramFiles(x86)", "ProgramFiles", "ProgramW6432"} {
			if dir := os.Getenv(name); dir != "" {
				roots = append(roots, filepath.Join(dir, "Steam"))
			}
		}
		if output, err := exec.Command("reg", "query", `HKCU\Software\Valve\Steam`, "/v", "SteamPath").Output(); err == nil {
			if _, path, ok := strings.Cut(string(output), "REG_SZ"); ok {
				roots = append(roots, strings.TrimSpace(path))
			}
		}
	} else if home != "" {
		for _, dir := range []string{".local/share/Steam", ".steam/steam", ".steam/root", ".var/app/com.valvesoftware.Steam/.local/share/Steam"} {
			roots = append(roots, filepath.Join(home, dir))
		}
	}
	libraries := append([]string(nil), roots...)
	for _, root := range roots {
		libraries = append(libraries, vdfValues(filepath.Join(root, "steamapps", "libraryfolders.vdf"), "path")...)
	}
	seen := map[string]bool{}
	var result []string
	for _, library := range libraries {
		path, err := filepath.EvalSymlinks(library)
		if err != nil || !filepath.IsAbs(path) {
			continue
		}
		key := path
		if runtime.GOOS == "windows" {
			key = strings.ToLower(key)
		}
		if !seen[key] {
			result = append(result, path)
			seen[key] = true
		}
	}
	return result
}
