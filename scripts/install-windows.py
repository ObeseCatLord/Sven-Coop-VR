"""Stage SvenVR in an isolated copy of Sven Co-op 5.26."""
import argparse
import hashlib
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

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game", type=Path, help="isolated Windows game copy")
    parser.add_argument("adapter", type=Path, help="built SvenVR SDL2.dll")
    parser.add_argument("loader", type=Path, help="32-bit OpenXR SDK openxr_loader.dll")
    parser.add_argument("--probe", type=Path, help="built i386 svenvr_xr_info.exe")
    args = parser.parse_args()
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
    with tempfile.TemporaryDirectory(dir=game) as directory:
        staging = Path(directory)
        shutil.copyfile(args.adapter, staging / "SDL2.dll")
        shutil.copyfile(args.loader, staging / "openxr_loader.dll")
        if probe:
            shutil.copyfile(probe, staging / "svenvr_xr_info.exe")
        if not backup.exists():
            shutil.copyfile(stock, staging / backup.name)
            (staging / backup.name).replace(backup)
        (staging / "openxr_loader.dll").replace(game / "openxr_loader.dll")
        if probe:
            (staging / "svenvr_xr_info.exe").replace(game / "svenvr_xr_info.exe")
        (staging / "SDL2.dll").replace(existing)
    print(f"SvenVR installed in {game}")

if __name__ == "__main__":
    main()
