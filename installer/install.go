package main

import (
	"archive/zip"
	"bytes"
	"crypto/sha256"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"io/fs"
	"os"
	"os/signal"
	"path/filepath"
	"runtime"
	"sort"
	"strings"
	"syscall"
)

const receiptName = "svenvr/install-receipt.json"
const windowsBackup = "svenvr_stock_sdl2.dll"

var stockSDL = "8965a1e0981d8b43cf6e619d941c24d3405c3e41c7e7e00b7a481e6316adb2dd"

type receipt struct {
	Launcher string            `json:"launcher,omitempty"`
	Version  string            `json:"version"`
	Files    map[string]string `json:"files"`
}

type change struct {
	name string
	data []byte // nil removes an owned file
	mode fs.FileMode
}

func stockPresent(game string) bool {
	name := "svencoop_linux"
	if runtime.GOOS == "windows" {
		name = "svencoop.exe"
	}
	info, err := os.Stat(filepath.Join(game, name))
	return err == nil && info.Mode().IsRegular()
}

var windowsStock = map[string]string{
	"svencoop.exe":                "72565be5631cd3349b908557fad17fc997b8c95b14963c0dfc026c6ea6843478",
	"hw.dll":                      "e3c7f374b70845fb6f45c05906e4b5fe3dc9f394ab37bb653501d3b6a3282596",
	"svencoop/cl_dlls/client.dll": "f40e74b7a703d193188d628066660ff0ac4be2b09613ae4b7f8d2c671991e7d6",
}

func verifyStock(game string) error {
	if !stockPresent(game) {
		return fmt.Errorf("the stock game executable was not found in %s", game)
	}
	expected := map[string]string{
		"svencoop/cl_dlls/client.so": "50580344e1c59b3c77e8e4e52ed9f185fcec7da2da936873ec122f12c735a022",
		"hw.so":                      "8cead76a51204a4ba1036c85cc2099b7c3542950d924846a9aa2ccf619df7dfd",
	}
	if runtime.GOOS == "windows" {
		expected = windowsStock
	}
	for name, hash := range expected {
		data, err := os.ReadFile(filepath.Join(game, filepath.FromSlash(name)))
		if err != nil || digest(data) != hash {
			return fmt.Errorf("%s does not match the supported Sven Co-op 5.26 build", name)
		}
	}
	return nil
}

func digest(data []byte) string { return fmt.Sprintf("%x", sha256.Sum256(data)) }

func ownedName(name string) bool {
	if !fs.ValidPath(name) || strings.ContainsAny(name, "\\:") || name == receiptName {
		return false
	}
	if strings.HasPrefix(name, "svenvr/") {
		return true
	}
	if runtime.GOOS == "windows" {
		switch name {
		case "SDL2.dll", "openxr_loader.dll", "svenvr_openvr_api.dll", "svenvr_xr_info.exe":
			return true
		}
	}
	return false
}

func checkPath(game, name string) error {
	parts := strings.Split(name, "/")
	path := game
	for i, part := range parts {
		path = filepath.Join(path, part)
		info, err := os.Lstat(path)
		if os.IsNotExist(err) {
			return nil
		}
		if err != nil {
			return err
		}
		if (i < len(parts)-1 && !info.IsDir()) || (i == len(parts)-1 && !info.Mode().IsRegular()) {
			return fmt.Errorf("unexpected file type at %s", path)
		}
	}
	return nil
}

func readReceipt(game string) (receipt, error) {
	var current receipt
	if err := checkPath(game, receiptName); err != nil {
		return current, err
	}
	data, err := os.ReadFile(filepath.Join(game, receiptName))
	if os.IsNotExist(err) {
		return current, nil
	}
	if err != nil {
		return current, err
	}
	if err := json.Unmarshal(data, &current); err != nil || current.Version == "" || len(current.Files) == 0 {
		return current, fmt.Errorf("invalid install receipt %s", receiptName)
	}
	adapter := "svenvr/libsvenvr.so"
	if runtime.GOOS == "windows" {
		adapter = "SDL2.dll"
	}
	if _, ok := current.Files[adapter]; !ok {
		return current, fmt.Errorf("install receipt is missing %s", adapter)
	}
	for name, hash := range current.Files {
		if !ownedName(name) || len(hash) != 64 {
			return current, fmt.Errorf("invalid receipt entry %q", name)
		}
	}
	return current, nil
}

func unpack() ([]change, error) {
	archive, err := zip.NewReader(bytes.NewReader(payload), int64(len(payload)))
	if err != nil {
		return nil, fmt.Errorf("installer payload is missing or corrupt: %w", err)
	}
	files := make([]change, 0, len(archive.File))
	seen := make(map[string]bool)
	for _, file := range archive.File {
		key := strings.ToLower(file.Name)
		if !ownedName(file.Name) || seen[key] || !file.Mode().IsRegular() || file.UncompressedSize64 > 32<<20 {
			return nil, fmt.Errorf("unexpected bundled file %q", file.Name)
		}
		seen[key] = true
		input, err := file.Open()
		if err != nil {
			return nil, err
		}
		data, readErr := io.ReadAll(io.LimitReader(input, (32<<20)+1))
		closeErr := input.Close()
		if readErr != nil || closeErr != nil || uint64(len(data)) != file.UncompressedSize64 {
			return nil, fmt.Errorf("could not verify bundled file %q", file.Name)
		}
		files = append(files, change{file.Name, data, file.Mode().Perm()})
	}
	requiredFiles := []string{"svenvr/libsvenvr.so", "svenvr/steam-entry-linux.sh", "svenvr/launch-linux.sh", "svenvr/libopenxr_loader.so.1", "svenvr/svenvr_xr_info"}
	if runtime.GOOS == "windows" {
		requiredFiles = []string{"sdl2.dll", "openxr_loader.dll"}
	} else if runtime.GOARCH == "arm64" {
		requiredFiles = append(requiredFiles, "svenvr/frame-arm64/svenvr_xr_info", "svenvr/frame-arm64/libopenxr_loader.so.1")
	}
	for _, name := range requiredFiles {
		if !seen[name] {
			return nil, fmt.Errorf("installer payload is missing %s", name)
		}
	}
	return files, nil
}

func checkedRead(game, name string) ([]byte, error) {
	if err := checkPath(game, name); err != nil {
		return nil, err
	}
	return os.ReadFile(filepath.Join(game, filepath.FromSlash(name)))
}

// Deleting the svenvr folder loses the receipt. The verified stock backup and
// the adapter's own log prefix still identify the files beside the game.
func orphanedWindowsInstall(game string) bool {
	saved, err := checkedRead(game, windowsBackup)
	if err != nil || digest(saved) != stockSDL {
		return false
	}
	proxy, err := checkedRead(game, "SDL2.dll")
	return err == nil && bytes.Contains(proxy, []byte("SvenVR: "))
}

func plan(game string, current receipt, install bool) ([]change, error) {
	if install {
		if newer(current.Version, version) {
			return nil, fmt.Errorf("installed version %s is newer than %s, refusing to downgrade", current.Version, version)
		}
		if err := verifyStock(game); err != nil {
			return nil, err
		}
	} else if current.Version == "" {
		return nil, errors.New("this game has no recorded Sven VR installation")
	}
	for name, hash := range current.Files {
		data, err := checkedRead(game, name)
		// Steam Verify can restore the original proxy target between installs.
		if runtime.GOOS == "windows" && name == "SDL2.dll" && err == nil && digest(data) == stockSDL {
			continue
		}
		// A deleted file has nothing to preserve. Install restores it.
		if os.IsNotExist(err) {
			continue
		}
		if err != nil || digest(data) != hash {
			return nil, fmt.Errorf("%s changed after installation; leaving the game untouched", name)
		}
	}

	var files []change
	orphaned := runtime.GOOS == "windows" && current.Version == "" && orphanedWindowsInstall(game)
	if runtime.GOOS == "windows" {
		stockName := windowsBackup
		if current.Version == "" && !orphaned {
			stockName = "SDL2.dll"
		}
		stock, err := checkedRead(game, stockName)
		if err != nil || digest(stock) != stockSDL {
			return nil, fmt.Errorf("%s is not the original Sven SDL2.dll", stockName)
		}
		if current.Version == "" {
			// Deleting the svenvr folder loses the receipt but leaves this backup.
			saved, err := checkedRead(game, windowsBackup)
			if !os.IsNotExist(err) && (err != nil || digest(saved) != stockSDL) {
				return nil, fmt.Errorf("%s already exists; leaving the game untouched", windowsBackup)
			}
			files = append(files, change{windowsBackup, stock, 0644})
		} else if !install {
			files = append(files, change{"SDL2.dll", stock, 0644}, change{name: windowsBackup})
		}
	}

	next := receipt{Version: version, Files: make(map[string]string)}
	if install {
		bundled, err := unpack()
		if err != nil {
			return nil, err
		}
		for _, file := range bundled {
			_, installed := current.Files[file.name]
			if !installed && !orphaned && !(runtime.GOOS == "windows" && file.name == "SDL2.dll") {
				existing, err := checkedRead(game, file.name)
				if !os.IsNotExist(err) && (err != nil || !bytes.Equal(existing, file.data)) {
					return nil, fmt.Errorf("%s already exists; leaving the game untouched", file.name)
				}
			}
			next.Files[file.name] = digest(file.data)
		}
		files = append(files, bundled...)
	}
	var removed []string
	for name := range current.Files {
		if _, keep := next.Files[name]; !keep && (install || name != "SDL2.dll") {
			removed = append(removed, name)
		}
	}
	sort.Strings(removed)
	for _, name := range removed {
		files = append(files, change{name: name})
	}
	launch, err := launchChanges(game, current, &next, install)
	if err != nil {
		return nil, err
	}
	files = append(files, launch...)
	var data []byte
	if install {
		data, _ = json.MarshalIndent(next, "", "  ")
	}
	return append(files, change{receiptName, data, 0644}), nil
}

func installTransaction(game string, install bool) error {
	lock := filepath.Join(game, ".svenvr-installer.lock")
	file, err := os.OpenFile(lock, os.O_CREATE|os.O_EXCL|os.O_WRONLY, 0600)
	if err != nil {
		if os.IsExist(err) {
			return fmt.Errorf("installer lock exists at %s. If no installer is running, check for unfinished .svenvr-install-* recovery folders before removing the lock", lock)
		}
		return fmt.Errorf("could not lock the game directory for install: %w", err)
	}
	defer os.Remove(lock)
	if err := file.Close(); err != nil {
		return err
	}

	current, err := readReceipt(game)
	if err != nil {
		return err
	}
	files, err := plan(game, current, install)
	if err != nil {
		return err
	}
	return apply(game, files)
}

func writeSynced(path string, data []byte, mode fs.FileMode) error {
	file, err := os.OpenFile(path, os.O_CREATE|os.O_EXCL|os.O_WRONLY, mode)
	if err != nil {
		return err
	}
	_, err = file.Write(data)
	return errors.Join(err, file.Sync(), file.Close())
}

func apply(game string, changes []change) error {
	stage, err := os.MkdirTemp(game, ".svenvr-install-")
	if err != nil {
		return err
	}
	keep := false
	defer func() {
		if !keep {
			if err := os.RemoveAll(stage); err != nil {
				// Windows keeps a loaded DLL in place until the game exits.
				fmt.Printf("Could not remove temporary files. Close the game, then delete %s\n", stage)
			}
		}
	}()
	for i, file := range changes {
		if err := checkPath(game, file.name); err != nil {
			return err
		}
		if file.data != nil {
			path := filepath.Join(stage, fmt.Sprintf("new-%d", i))
			if err := writeSynced(path, file.data, file.mode); err != nil {
				return err
			}
			if runtime.GOOS == "linux" && (file.name == launcher || file.name == backup) {
				if err := os.Chmod(path, file.mode); err != nil {
					return err
				}
			}
		}
	}
	// An interrupted rename sequence would leave the game without its launcher.
	signal.Ignore(os.Interrupt, syscall.SIGTERM, syscall.SIGHUP)
	defer signal.Reset(os.Interrupt, syscall.SIGTERM, syscall.SIGHUP)
	var done []int
	rollback := func(cause error) error {
		for i := len(done) - 1; i >= 0; i-- {
			index := done[i]
			dest := filepath.Join(game, filepath.FromSlash(changes[index].name))
			if err := os.Remove(dest); err != nil && !os.IsNotExist(err) {
				keep = true
				continue
			}
			old := filepath.Join(stage, fmt.Sprintf("old-%d", index))
			if err := os.Rename(old, dest); err != nil && !os.IsNotExist(err) {
				keep = true
			}
		}
		if keep {
			return fmt.Errorf("%w; recovery files are in %s", cause, stage)
		}
		return cause
	}
	for i, file := range changes {
		dest := filepath.Join(game, filepath.FromSlash(file.name))
		if err := os.MkdirAll(filepath.Dir(dest), 0755); err != nil {
			return rollback(err)
		}
		old := filepath.Join(stage, fmt.Sprintf("old-%d", i))
		if err := os.Rename(dest, old); err != nil && !os.IsNotExist(err) {
			return rollback(err)
		}
		done = append(done, i)
		if file.data != nil {
			if err := os.Rename(filepath.Join(stage, fmt.Sprintf("new-%d", i)), dest); err != nil {
				return rollback(err)
			}
		}
	}
	return nil
}
