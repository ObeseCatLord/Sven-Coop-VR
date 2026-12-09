package main

import (
	"bufio"
	"flag"
	"fmt"
	"os"
	"path/filepath"
	"runtime"
	"strings"
)

var version = "development"

func main() {
	if err := run(); err != nil {
		fmt.Fprintln(os.Stderr, "Sven VR:", err)
		if runtime.GOOS == "windows" && len(os.Args) == 1 {
			fmt.Print("Press Enter to close.")
			bufio.NewReader(os.Stdin).ReadString('\n')
		}
		os.Exit(1)
	}
}

func run() error {
	flags := flag.NewFlagSet("svenvr-installer", flag.ContinueOnError)
	folder := flags.String("game", "", "Sven Co-op game directory")
	yes := flags.Bool("yes", false, "apply without prompting")
	dry := flags.Bool("dry-run", false, "verify files and show the action without changing them")
	args := os.Args[1:]
	action := ""
	if len(args) != 0 && !strings.HasPrefix(args[0], "-") {
		action, args = args[0], args[1:]
	}
	if err := flags.Parse(args); err != nil {
		if err == flag.ErrHelp {
			fmt.Println("Commands: install, uninstall, status, version")
			return nil
		}
		return err
	}
	if flags.NArg() != 0 {
		return fmt.Errorf("unexpected arguments: %v", flags.Args())
	}
	if action == "version" {
		fmt.Println(version)
		return nil
	}
	in := bufio.NewReader(os.Stdin)
	game, err := findGame(*folder)
	if err != nil && action == "" && *folder == "" {
		fmt.Printf("%v\nEnter the Sven Co-op folder: ", err)
		line, _ := in.ReadString('\n')
		if strings.TrimSpace(line) == "" {
			return err
		}
		game, err = findGame(strings.Trim(strings.TrimSpace(line), "\""))
	}
	if err != nil {
		return err
	}
	current, err := readReceipt(game)
	if err != nil {
		return err
	}
	fmt.Printf("Game: %s\nAvailable: %s\n", game, version)
	if current.Version == "" {
		fmt.Println("Installed: none")
	} else {
		fmt.Println("Installed:", current.Version)
	}
	if action == "" {
		fmt.Print("1) Install or update  2) Uninstall  3) Quit\n> ")
		line, _ := in.ReadString('\n')
		switch strings.TrimSpace(line) {
		case "1":
			action = "install"
		case "2":
			action = "uninstall"
		default:
			return nil
		}
	}
	if action == "status" {
		return nil
	}
	if action != "install" && action != "uninstall" {
		return fmt.Errorf("unknown command %q", action)
	}
	install := action == "install"
	_, err = plan(game, current, install)
	if err != nil {
		return err
	}
	if *dry {
		fmt.Printf("Verified game and files for %s. No files changed.\n", action)
		return nil
	}
	if !*yes {
		fmt.Printf("Apply %s? [y/N] ", action)
		line, _ := in.ReadString('\n')
		if answer := strings.ToLower(strings.TrimSpace(line)); answer != "y" && answer != "yes" {
			return nil
		}
	}
	if err := installTransaction(game, install); err != nil {
		return err
	}
	if runtime.GOOS == "linux" {
		if !install {
			fmt.Println("Remove the Sven VR prefix from the game's Steam launch options to restore stock launch.")
		} else {
			options := "GAMEEXE=svenvr/steam-entry-linux.sh %command%"
			if runtime.GOARCH == "arm64" {
				options = "SVENVR_FRAME_MODE=play " + options
			}
			fmt.Printf("Steam → Sven Co-op → Properties → Launch Options:\n%s\n", options)
		}
	}
	fmt.Println("Finished", action, "in", game)
	return nil
}

func findGame(explicit string) (string, error) {
	if explicit != "" {
		game, err := filepath.Abs(explicit)
		if err != nil {
			return "", err
		}
		return filepath.EvalSymlinks(game)
	}
	var candidates []string
	for _, library := range steamLibraries() {
		steamapps := filepath.Join(library, "steamapps")
		if _, err := os.Stat(filepath.Join(steamapps, "appmanifest_225840.acf")); err != nil {
			continue
		}
		name := "Sven Co-op"
		if dirs := vdfValues(filepath.Join(steamapps, "appmanifest_225840.acf"), "installdir"); len(dirs) == 1 {
			if dirs[0] != filepath.Base(dirs[0]) || dirs[0] == ".." || dirs[0] == "." {
				continue
			}
			name = dirs[0]
		}
		game, err := filepath.EvalSymlinks(filepath.Join(steamapps, "common", name))
		if err == nil && stockPresent(game) {
			candidates = append(candidates, game)
		}
	}
	switch len(candidates) {
	case 1:
		return candidates[0], nil
	case 0:
		return "", fmt.Errorf("install Sven Co-op through Steam (App 225840), then run the installer")
	default:
		return "", fmt.Errorf("multiple copies found: %s. Select one with --game", strings.Join(candidates, ", "))
	}
}
