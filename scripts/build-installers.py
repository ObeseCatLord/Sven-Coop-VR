"""Build standalone client installers from the release archives."""
import argparse
import os
from pathlib import Path, PurePosixPath
import shutil
import stat
import subprocess
import tarfile
import tempfile
import zipfile


def store(archive, name, data, mode):
    path = PurePosixPath(name)
    if path.is_absolute() or ".." in path.parts or "\\" in name or ":" in name:
        raise ValueError(f"Invalid archive filename: {name}")
    if name in archive.namelist():
        raise ValueError(f"Duplicate archive filename: {name}")
    entry = zipfile.ZipInfo(name)
    entry.create_system = 3
    entry.external_attr = (stat.S_IFREG | mode) << 16
    archive.writestr(entry, data, compress_type=zipfile.ZIP_DEFLATED)


def add_tar(destination, source, root, target):
    with tarfile.open(source, "r:gz") as archive:
        for file in archive:
            if file.isdir():
                continue
            path = PurePosixPath(file.name)
            if not file.isfile() or path.parts[:1] != (root,):
                raise ValueError(f"Unexpected member of {source}: {file.name}")
            with archive.extractfile(file) as stream:
                store(destination, str(PurePosixPath(target, *path.parts[1:])),
                      stream.read(), 0o755 if file.mode & 0o111 else 0o644)


def add_windows(destination, source):
    game_files = {"SDL2.dll", "openxr_loader.dll", "svenvr_openvr_api.dll", "svenvr_xr_info.exe"}
    with zipfile.ZipFile(source) as archive:
        for file in archive.infolist():
            if file.is_dir():
                continue
            root, sep, name = file.filename.partition("/")
            if not sep or root != "SvenVR":
                raise ValueError(f"Unexpected member of {source}: {file.filename}")
            if name in game_files:
                store(destination, name, archive.read(file), 0o644)
            elif "LICENSE" in name or name == "README.md":
                store(destination, "svenvr/" + name, archive.read(file), 0o644)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--version", required=True)
    parser.add_argument("--linux", required=True, type=Path)
    parser.add_argument("--windows", required=True, type=Path)
    parser.add_argument("--arm-probe", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()
    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=True)
    sources = Path(__file__).resolve().parents[1] / "installer"
    with tempfile.TemporaryDirectory(prefix=".svenvr-installers-", dir=out) as temporary:
        stage = Path(temporary)
        for file in iter(sources.glob("*.go")):
            shutil.copy2(file, stage)
        shutil.copy2(sources / "go.mod", stage)
        built = []
        for os_name, arch, label in (("windows", "amd64", "windows-x86_64.exe"),
                                     ("linux", "amd64", "linux-x86_64"),
                                     ("linux", "arm64", "linux-arm64")):
            with zipfile.ZipFile(stage / "payload.zip", "w") as package:
                if os_name == "windows":
                    add_windows(package, args.windows)
                else:
                    add_tar(package, args.linux, "svenvr", "svenvr")
                    if arch == "arm64":
                        add_tar(package, args.arm_probe, "svenvr-frame-probe-arm64", "svenvr/frame-arm64")
            output = stage / ("svenvr-installer-" + label)
            subprocess.run(["go", "build", "-trimpath", "-tags", "release",
                            "-ldflags", f"-s -w -X main.version={args.version}", "-o", output, "."],
                           cwd=stage, env=os.environ | {"CGO_ENABLED": "0", "GOOS": os_name,
                                                        "GOARCH": arch}, check=True)
            built.append(output)
        for output in built:
            output.replace(out / output.name)
            print(out / output.name)


if __name__ == "__main__":
    main()
