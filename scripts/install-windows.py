"""Stage SvenVR in an isolated copy of Sven Co-op 5.26."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import struct
import tempfile

STOCK_FILES = {
    "svencoop.exe": "72565be5631cd3349b908557fad17fc997b8c95b14963c0dfc026c6ea6843478",
    "hw.dll": "e3c7f374b70845fb6f45c05906e4b5fe3dc9f394ab37bb653501d3b6a3282596",
    "svencoop/cl_dlls/client.dll": "f40e74b7a703d193188d628066660ff0ac4be2b09613ae4b7f8d2c671991e7d6",
    "SDL2.dll": "8965a1e0981d8b43cf6e619d941c24d3405c3e41c7e7e00b7a481e6316adb2dd",
}

def matches(file, digest):
    return file.is_file() and hashlib.sha256(file.read_bytes()).hexdigest() == digest

def is_i386_pe(path, *, dll):
    with path.open("rb") as file:
        dos = file.read(64)
        if len(dos) != 64 or dos[:2] != b"MZ":
            return False
        file.seek(struct.unpack_from("<I", dos, 60)[0])
        header = file.read(24)
        if len(header) != 24 or header[:6] != b"PE\0\0\x4c\x01":
            return False
        characteristics = struct.unpack_from("<H", header, 22)[0]
        return bool(characteristics & 0x0002) and bool(characteristics & 0x2000) == dll

def install_files(game, files):
    staging = Path(tempfile.mkdtemp(prefix=".svenvr-install-", dir=game))
    previous = staging / "previous"
    changed = []
    keep_staging = False
    try:
        previous.mkdir()
        for name, source in files.items():
            shutil.copyfile(source, staging / name)
            installed = game / name
            if installed.exists() or installed.is_symlink():
                shutil.copy2(installed, previous / name, follow_symlinks=False)
        for name in files:
            (staging / name).replace(game / name)
            changed.append(name)
    except OSError as error:
        failed = []
        for name in reversed(changed):
            saved = previous / name
            try:
                if saved.exists() or saved.is_symlink():
                    saved.replace(game / name)
                else:
                    (game / name).unlink(missing_ok=True)
            except OSError:
                failed.append(name)
        if failed:
            keep_staging = True
            raise OSError(f"{error}. Could not restore {', '.join(failed)}. "
                          f"Recovery files are in {staging}") from error
        raise
    finally:
        if not keep_staging:
            shutil.rmtree(staging, ignore_errors=True)

def install_verified(game, files):
    """Record adapter ownership atomically with the staged files."""
    receipt = game / ".svenvr-windows.json"
    if receipt.is_symlink():
        raise OSError(f"Unexpected symlink at {receipt}")
    previous = {}
    if receipt.exists():
        try:
            previous = json.loads(receipt.read_text(encoding="utf-8"))
        except ValueError as error:
            raise OSError(f"Invalid installation receipt at {receipt}") from error
        if not isinstance(previous, dict) or "SDL2.dll" not in previous:
            raise OSError(f"Incomplete installation receipt at {receipt}")
    owned = previous.copy()
    for name, source in files.items():
        target = game / name
        digest = hashlib.sha256(source.read_bytes()).hexdigest()
        if target.is_symlink() or (target.exists() and not (
                matches(target, digest) or matches(target, previous.get(name)) or
                (name == "SDL2.dll" and matches(target, STOCK_FILES[name])))):
            raise OSError(f"Refusing to replace unrecognized file {target}")
        owned[name] = digest
    with tempfile.TemporaryDirectory(prefix=".svenvr-receipt-", dir=game) as folder:
        manifest = Path(folder) / receipt.name
        manifest.write_text(json.dumps(owned, sort_keys=True), encoding="utf-8")
        install_files(game, {**files, receipt.name: manifest})

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game", type=Path, help="isolated Windows game copy")
    package = Path(__file__).resolve().parent
    parser.add_argument("adapter", nargs="?", type=Path, default=package / "SDL2.dll",
                        help="built SvenVR SDL2.dll (defaults to the packaged adapter)")
    parser.add_argument("loader", nargs="?", type=Path, default=package / "openxr_loader.dll",
                        help="32-bit OpenXR loader (defaults to the packaged loader)")
    parser.add_argument("--probe", type=Path, help="built i386 svenvr_xr_info.exe")
    args = parser.parse_args()
    openvr_loader = package / "svenvr_openvr_api.dll"
    if openvr_loader.exists() and not is_i386_pe(openvr_loader, dll=True):
        parser.error("Expected a 32-bit Windows DLL for the packaged OpenVR loader.")
    probe = args.probe or args.adapter.with_name("svenvr_xr_info.exe")
    if args.probe or probe.exists():
        if not probe.is_file() or not is_i386_pe(probe, dll=False):
            parser.error(f"Expected an i386 Windows probe executable: {probe}")
    else:
        probe = None
    game = args.game.resolve()
    existing = game / "SDL2.dll"
    backup = game / "svenvr_stock_sdl2.dll"
    stock = backup if backup.exists() else existing
    for name, digest in STOCK_FILES.items():
        if not matches(stock if name == "SDL2.dll" else game / name, digest):
            parser.error(f"{name} does not match the verified Windows Sven Co-op 5.26 depot.")
    for file in (args.adapter, args.loader):
        if not file.is_file():
            parser.error(f"File missing: {file}")
        if not is_i386_pe(file, dll=True):
            parser.error(f"Expected an i386 Windows DLL: {file}")
    if matches(args.adapter, STOCK_FILES["SDL2.dll"]):
        parser.error("Pass the built SvenVR DLL as the adapter.")
    files = {} if backup.exists() else {backup.name: stock}
    files["openxr_loader.dll"] = args.loader
    if openvr_loader.is_file():
        files[openvr_loader.name] = openvr_loader
    if probe:
        files["svenvr_xr_info.exe"] = probe
    files[existing.name] = args.adapter
    try:
        install_verified(game, files)
    except OSError as error:
        parser.exit(1, f"SvenVR installation failed: {error}\n")
    print(f"SvenVR installed in {game}")

if __name__ == "__main__":
    main()
