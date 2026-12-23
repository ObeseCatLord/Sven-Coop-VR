package main

import (
	"archive/zip"
	"bytes"
	"os"
	"path/filepath"
	"testing"
)

// Only the test process substitutes the stock hashes. The installer executable
// always requires the original Steam game files.
func TestWindowsSteamInstall(t *testing.T) {
	oldStock, oldSDL, oldPayload, oldVersion := windowsStock, stockSDL, payload, version
	defer func() { windowsStock, stockSDL, payload, version = oldStock, oldSDL, oldPayload, oldVersion }()
	game := t.TempDir()
	write := func(name, content string) {
		file := filepath.Join(game, name)
		if err := os.MkdirAll(filepath.Dir(file), 0755); err != nil {
			t.Fatal(err)
		}
		if err := os.WriteFile(file, []byte(content), 0644); err != nil {
			t.Fatal(err)
		}
	}
	check := func(name, want string) {
		data, err := os.ReadFile(filepath.Join(game, name))
		if err != nil || string(data) != want {
			t.Fatalf("%s: %q %v", name, data, err)
		}
	}
	windowsStock = map[string]string{}
	for name := range oldStock {
		write(name, name)
		windowsStock[name] = digest([]byte(name))
	}
	stockSDL = digest([]byte("original"))
	write("SDL2.dll", "original")
	for _, v := range []string{"0.1.0-preview.3", "0.1.0-preview.4"} {
		version = v
		var data bytes.Buffer
		z := zip.NewWriter(&data)
		for _, name := range []string{"SvenVR/SDL2.dll", "SvenVR/openxr_loader.dll", "SvenVR/README.md"} {
			w, err := z.Create(name)
			if err != nil {
				t.Fatal(err)
			}
			if _, err = w.Write([]byte(v)); err != nil {
				t.Fatal(err)
			}
		}
		if err := z.Close(); err != nil {
			t.Fatal(err)
		}
		mockRelease(t, data.Bytes())
		r := release{Tag: "v" + v, Assets: []asset{{"svenvr-windows-x86.zip", "sha256:" + digest(data.Bytes()), int64(data.Len())}}}
		var err error
		payload, err = r.bundle()
		if err != nil {
			t.Fatal(err)
		}
		if err = installTransaction(game, true); err != nil {
			t.Fatal(err)
		}
		check(windowsBackup, "original")
		check("SDL2.dll", v)
	}
	write("SDL2.dll", "custom")
	if err := installTransaction(game, true); err == nil {
		t.Fatal("replaced another mod")
	}
	check("SDL2.dll", "custom")
	write("SDL2.dll", "original")
	if err := installTransaction(game, true); err != nil {
		t.Fatal(err)
	}
	check("SDL2.dll", version)
	// Recover after the svenvr folder, and its receipt, was deleted.
	if err := os.RemoveAll(filepath.Join(game, "svenvr")); err != nil {
		t.Fatal(err)
	}
	write("SDL2.dll", "original")
	if err := installTransaction(game, true); err != nil {
		t.Fatal(err)
	}
	check("SDL2.dll", version)
	check(windowsBackup, "original")
	// The same without a Steam verification leaves an older adapter in place.
	if err := os.RemoveAll(filepath.Join(game, "svenvr")); err != nil {
		t.Fatal(err)
	}
	write("SDL2.dll", "another mod")
	if err := installTransaction(game, true); err == nil {
		t.Fatal("replaced another mod without a receipt")
	}
	check("SDL2.dll", "another mod")
	write("SDL2.dll", "SvenVR: older adapter")
	write("openxr_loader.dll", "older loader")
	if err := installTransaction(game, true); err != nil {
		t.Fatal(err)
	}
	check("SDL2.dll", version)
	check("openxr_loader.dll", version)
	check(windowsBackup, "original")
	if err := installTransaction(game, false); err != nil {
		t.Fatal(err)
	}
	check("SDL2.dll", "original")
}
