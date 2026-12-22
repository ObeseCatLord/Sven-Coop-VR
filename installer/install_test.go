package main

import (
	"os"
	"path/filepath"
	"runtime"
	"testing"
)

func TestInstallThenUninstallOwnedFiles(t *testing.T) {
	if runtime.GOOS == "windows" {
		t.Skip("Windows restoration needs the verified stock SDL2.dll")
	}
	game := t.TempDir()
	file := "svenvr/libsvenvr.so"
	config := filepath.Join(game, "svenvr", "settings.cfg")
	if err := os.MkdirAll(filepath.Dir(config), 0755); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(config, []byte("user settings"), 0644); err != nil {
		t.Fatal(err)
	}
	contents := []byte("adapter")
	var receipt = []byte(`{"version":"test","files":{"svenvr/libsvenvr.so":"` + digest(contents) + `"}}`)
	if err := apply(game, []change{{file, contents, 0644}, {receiptName, receipt, 0644}}); err != nil {
		t.Fatal(err)
	}
	installed := filepath.Join(game, filepath.FromSlash(file))
	if err := os.WriteFile(installed, []byte("edited"), 0644); err != nil {
		t.Fatal(err)
	}
	if err := installTransaction(game, false); err == nil {
		t.Fatal("uninstall accepted an edited adapter")
	}
	if err := os.WriteFile(installed, contents, 0644); err != nil {
		t.Fatal(err)
	}
	if err := installTransaction(game, false); err != nil {
		t.Fatal(err)
	}
	if _, err := os.Stat(installed); !os.IsNotExist(err) {
		t.Fatalf("adapter still present: %v", err)
	}
	if data, err := os.ReadFile(config); err != nil || string(data) != "user settings" {
		t.Fatalf("uninstall changed user settings: %q %v", data, err)
	}
}

func TestRejectPartialReceipt(t *testing.T) {
	game := t.TempDir()
	file := "svenvr/svenvr_xr_info"
	if runtime.GOOS == "windows" {
		file = "openxr_loader.dll"
	}
	if !ownedName(file) {
		t.Fatal("expected a valid non-adapter entry")
	}
	data := []byte(`{"version":"test","files":{"` + file + `":"` + digest(nil) + `"}}`)
	if err := apply(game, []change{{receiptName, data, 0644}}); err != nil {
		t.Fatal(err)
	}
	if _, err := readReceipt(game); err == nil {
		t.Fatal("accepted receipt without adapter")
	}
}

func TestUninstallToleratesMissingFile(t *testing.T) {
	if runtime.GOOS == "windows" {
		t.Skip("Windows restoration needs the verified stock SDL2.dll")
	}
	game := t.TempDir()
	hash := digest([]byte("x"))
	data := []byte(`{"version":"test","files":{"svenvr/libsvenvr.so":"` + hash + `","svenvr/README.md":"` + hash + `"}}`)
	if err := apply(game, []change{{"svenvr/libsvenvr.so", []byte("x"), 0644}, {receiptName, data, 0644}}); err != nil {
		t.Fatal(err)
	}
	if err := installTransaction(game, false); err != nil {
		t.Fatal(err)
	}
	if _, err := os.Stat(filepath.Join(game, "svenvr", "libsvenvr.so")); !os.IsNotExist(err) {
		t.Fatalf("adapter still present: %v", err)
	}
}
