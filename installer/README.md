# Sven Co-op VR installers

The installer model follows the Serious Sam 2 VR project. Each release
executable embeds one tested package, so installation and removal work from a
terminal or over SSH without a separate runtime or a GitHub login at install
time. Download a newer installer to update the mod. [Serious Sam 2 VR installer](https://github.com/ObeseCatLord/Serious-Sam-2-VR/tree/main/installer)

Build the three release executables with Go and Python 3 from the repository
root. Supply the Linux i386 client archive, Windows i386 package, and the
ARM64 probe archive with its `svenvr-frame-probe-arm64` root directory.

```sh
python3 scripts/build-installers.py \
  --version 0.1.0-preview.2 \
  --linux /path/to/svenvr-linux-i386.tar.gz \
  --windows /path/to/svenvr-windows-x86.zip \
  --arm-probe /path/to/svenvr-frame-probe-arm64.tar.gz \
  --output build-installers
```

Run the installer tests with `(cd installer && go test ./...)`.
