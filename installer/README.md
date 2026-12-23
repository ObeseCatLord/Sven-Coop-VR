# Sven Co-op VR installer

Open the installer to install or update the Steam game. The installer discovers Steam libraries, verifies the game build, and checks the public GitHub releases for the highest supported version, including previews. It checks the size and SHA-256 digest reported by GitHub before unpacking a newer client. If the release list is unreachable, the embedded client is available offline. An older installer will refuse to downgrade a newer installation.

On Linux, the installer saves the verified game launcher as `svencoop.svenvr-original.sh` beside the game and adds a wrapper that selects VR. On Windows it backs up SDL2.dll before installing the adapter. Uninstall restores the stock files. Game updates or Steam verification can restore the stock launcher or SDL library. Open the installer again to repair it.

## Commands

- Launch without arguments for one-click setup. Make Linux downloads executable first.
- Use `status` to compare versions or `--offline` to skip the network check.
- Use `--game PATH` to select a specific Steam copy.
- Use `install --dry-run` to check a proposed installation, or `install --yes` for scripts.
- Use `uninstall` to restore stock startup and remove the files recorded in the receipt. Add `--yes` to skip confirmation.

## Build

Use Go and Python 3 from the repository root. Keep the client archive names below and upload them with the installers so earlier versions can update.

```sh
python3 scripts/build-installers.py \
  --version 0.1.0-preview.6 \
  --linux /path/to/svenvr-linux-i386.tar.gz \
  --windows /path/to/svenvr-windows-x86.zip \
  --arm-probe /path/to/svenvr-frame-probe-arm64-preview.tar.gz \
  --output build-installers
```

Run `(cd installer && go test ./...)` and `scripts/run-isolated-test.sh -- bash "$PWD/tests/one-click-installer.sh" /absolute/path/to/installer "/absolute/path/to/Sven Co-op"`. For the Windows installer, run `scripts/run-isolated-test.sh --x11 -- bash "$PWD/tests/one-click-installer-windows.sh" /absolute/path/to/installer.exe /absolute/path/to/depot_225842`, which uses Wine and the Windows x86 Steam depot.

The update workflow follows the [Serious Sam 2 VR installer](https://github.com/ObeseCatLord/Serious-Sam-2-VR/tree/v1.0.0/installer).
