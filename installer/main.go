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

var summary string

func main() {
	if err := run(); err != nil {
		fmt.Fprintln(os.Stderr, "Sven VR:", err)
		if len(os.Args) == 1 {
			notify(err.Error(), true)
		}
		os.Exit(1)
	}
	if len(os.Args) == 1 && summary != "" {
		notify(summary, false)
	}
}

func run() error {
	flags := flag.NewFlagSet("svenvr-installer", flag.ContinueOnError)
	offline := flags.Bool("offline", false, "use the included version without contacting GitHub")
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
	if err != nil && action == "" && *folder == "" && interactive() {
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
	if action == "" {
		action = "install"
		*yes = true
	}
	warning := ""
	if !*offline && (action == "install" || action == "status") {
		fmt.Println("Checking GitHub for Sven Co-op VR updates…")
		r, err := latest()
		if err != nil {
			warning = "Could not check GitHub. Using the bundled version."
			fmt.Println(warning)
		} else if newer(r.Tag, version) {
			if action == "install" {
				fmt.Println("Downloading", r.Tag)
				data, err := r.bundle()
				if err != nil {
					// The bundled client is already verified. One bad release
					// or a slow connection should not prevent an install.
					warning = fmt.Sprintf("Could not download %s (%v). Using the bundled version.", r.Tag, err)
					fmt.Println(warning)
				} else {
					payload = data
					version = strings.TrimPrefix(r.Tag, "v")
				}
			} else {
				version = strings.TrimPrefix(r.Tag, "v")
			}
		}
	}
	installed := current.Version
	if installed == "" {
		installed = "none"
	}
	fmt.Printf("Game: %s\nAvailable: %s\nInstalled: %s\n", game, version, installed)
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
	if install {
		summary = fmt.Sprintf("Sven Co-op VR %s is installed.\n\nStart Sven Co-op from Steam to play in VR.\n%s", version, game)
		if warning != "" {
			summary += "\n\n" + warning
		}
	} else {
		summary = "Sven Co-op VR removed."
		if runtime.GOOS == "linux" {
			summary += " Remove any manually configured Sven VR Steam launch options."
		}
	}
	fmt.Println(summary)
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
			if !containsGame(candidates, game) {
				candidates = append(candidates, game)
			}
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

func containsGame(games []string, game string) bool {
	for _, other := range games {
		if game == other || (runtime.GOOS == "windows" && strings.EqualFold(other, game)) {
			return true
		}
	}
	return false
}
