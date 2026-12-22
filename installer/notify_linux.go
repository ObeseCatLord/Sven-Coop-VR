package main

import (
	"os"
	"os/exec"
	"strings"
)

func interactive() bool {
	name, _ := os.Readlink("/proc/self/fd/0")
	return strings.HasPrefix(name, "/dev/pts/") || strings.HasPrefix(name, "/dev/tty")
}
func notify(message string, failed bool) {
	if interactive() || (os.Getenv("DISPLAY") == "" && os.Getenv("WAYLAND_DISPLAY") == "") {
		return
	}
	kind, qt := "--info", "--msgbox"
	if failed {
		kind, qt = "--error", "--error"
	}
	for _, args := range [][]string{
		{"zenity", kind, "--no-markup", "--title=Sven Co-op VR", "--text=" + message},
		{"kdialog", "--title", "Sven Co-op VR", qt, message},
		{"notify-send", "Sven Co-op VR", message},
		{"xmessage", "-center", message},
	} {
		if path, err := exec.LookPath(args[0]); err == nil {
			if err := exec.Command(path, args[1:]...).Run(); err == nil {
				return
			} else if exit, ok := err.(*exec.ExitError); ok && args[0] == "zenity" && exit.ExitCode() == 1 {
				return // Dismissed with Escape or the close button.
			}
		}
	}
}
