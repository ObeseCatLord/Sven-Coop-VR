package main

import (
	"bytes"
	"fmt"
	"io/fs"
	"os"
	"path/filepath"
	"runtime"
)

const stockScript = "e030ba96c85c57a90526e3abb9a998c9b647706ccd83926fcbe86244c310722b"
const launcher = "svencoop.sh"
const backup = "svencoop.svenvr-original.sh"

// Keep the original in the game root so its BASH_SOURCE-based paths still
// resolve. Explicit GAMEEXE overrides (including desktop play) take priority.
func wrapper() []byte {
	frame := ""
	if runtime.GOARCH == "arm64" {
		frame = "export SVENVR_FRAME_MODE=\"${SVENVR_FRAME_MODE:-play}\"\n"
	}
	return []byte("#!/usr/bin/env bash\n" + frame + `game=$(dirname -- "$0")
# Start the stock game if the svenvr folder was deleted by hand.
if [[ -z ${GAMEEXE:-} && -f $game/svenvr/steam-entry-linux.sh ]]; then
    export GAMEEXE=svenvr/steam-entry-linux.sh
fi
exec bash "$game/svencoop.svenvr-original.sh" "$@"
`)
}

// Wrappers written through preview.4, on x86-64 and ARM64. Recognize them
// when the receipt was deleted along with the svenvr folder.
func knownWrapper(script []byte) bool {
	const start, end = "#!/usr/bin/env bash\n", `export GAMEEXE="${GAMEEXE:-svenvr/steam-entry-linux.sh}"
exec bash "$(dirname -- "$0")/svencoop.svenvr-original.sh" "$@"
`
	const frame = "export SVENVR_FRAME_MODE=\"${SVENVR_FRAME_MODE:-play}\"\n"
	return bytes.Equal(script, wrapper()) || string(script) == start+end || string(script) == start+frame+end
}

func launchChanges(game string, old receipt, next *receipt, install bool) ([]change, error) {
	if runtime.GOOS != "linux" || (!install && old.Launcher == "") {
		return nil, nil
	}
	current, err := checkedRead(game, launcher)
	if err != nil {
		return nil, err
	}
	stock := digest(current) == stockScript
	if install && old.Launcher == "" {
		original, err := checkedRead(game, backup)
		if err == nil && digest(original) == stockScript && (stock || knownWrapper(current)) {
			old.Launcher = digest(current)
		}
	}
	if !stock && (old.Launcher == "" || digest(current) != old.Launcher) {
		return nil, fmt.Errorf("unrecognized svencoop.sh, leaving your launcher untouched")
	}
	var changes []change
	mode := fs.FileMode(0755)
	if old.Launcher == "" {
		if _, err := os.Lstat(filepath.Join(game, backup)); !os.IsNotExist(err) {
			return nil, fmt.Errorf("existing %s, leaving the game untouched", backup)
		}
		info, err := os.Stat(filepath.Join(game, launcher))
		if err != nil {
			return nil, err
		}
		mode = info.Mode().Perm()
		changes = append(changes, change{backup, current, mode})
	} else {
		original, err := checkedRead(game, backup)
		if err != nil || digest(original) != stockScript {
			return nil, fmt.Errorf("missing or changed Sven launcher backup")
		}
		if !install {
			info, err := os.Stat(filepath.Join(game, backup))
			if err != nil {
				return nil, err
			}
			if !stock {
				changes = append(changes, change{launcher, original, info.Mode().Perm()})
			}
			return append(changes, change{name: backup}), nil
		}
	}
	script := wrapper()
	next.Launcher = digest(script)
	if !bytes.Equal(current, script) {
		changes = append(changes, change{launcher, script, 0755})
	}
	return changes, nil
}
