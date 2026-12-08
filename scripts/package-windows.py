"""Build and zip a configured i686 SvenVR build with its OpenXR loader."""
import argparse
from pathlib import Path
import runpy
import shutil
import subprocess
import tempfile
from zipfile import ZIP_DEFLATED, ZipFile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path, help="configured i686 MinGW CMake build directory")
    parser.add_argument("loader", type=Path, help="matching OpenXR SDK's 32-bit loader DLL")
    parser.add_argument("sdk", type=Path, help="OpenXR SDK checkout for the loader's license files")
    parser.add_argument("output", type=Path, help="output ZIP path")
    parser.add_argument("--openvr-sdk", type=Path, help="OpenVR SDK checkout with the i386 loader and license")
    args = parser.parse_args()

    installer = runpy.run_path(str(Path(__file__).with_name("install-windows.py")))
    sdk_licenses = {
        "OpenXR-SDK-LICENSE": args.sdk / "LICENSE",
        "JsonCpp-LICENSE": args.sdk / "src/external/jsoncpp/LICENSE",
    }
    if not all(path.is_file() for path in sdk_licenses.values()):
        parser.error("Expected the OpenXR SDK LICENSE and bundled jsoncpp license files.")
    if not args.loader.is_file() or not installer["is_i386_pe"](args.loader, dll=True):
        parser.error("Expected a 32-bit Windows OpenXR loader DLL.")
    if any(installer["matches"](args.loader, digest) for digest in installer["STOCK_FILES"].values()):
        parser.error("The supplied loader is a stock Sven Co-op file.")
    if args.output.suffix.lower() != ".zip":
        parser.error("The output filename must end in .zip.")

    if args.openvr_sdk:
        openvr_headers = args.openvr_sdk.resolve() / "headers"
        openvr_loader = args.openvr_sdk / "bin/win32/openvr_api.dll"
        openvr_license = args.openvr_sdk / "LICENSE"
        if not (openvr_headers / "openvr_capi.h").is_file() or not openvr_license.is_file():
            parser.error("Expected the OpenVR header and license.")
        if not openvr_loader.is_file() or not installer["is_i386_pe"](openvr_loader, dll=True):
            parser.error("Expected OpenVR's 32-bit Windows loader DLL.")
        subprocess.run(["cmake", "-S", Path(__file__).resolve().parents[1], "-B", args.build,
                        f"-DSVENVR_OPENVR_HEADERS={openvr_headers}"], check=True)

    subprocess.run(["cmake", "--build", args.build, "--config", "Release",
                    "--target", "svenvr_win", "svenvr_xr_info"], check=True)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=".svenvr-package-", dir=args.output.parent) as temporary:
        root = Path(temporary).resolve()
        stage = root / "SvenVR"
        subprocess.run(["cmake", "--install", args.build, "--config", "Release",
                        "--component", "windows-steam", "--prefix", stage], check=True)
        adapter = stage / "SDL2.dll"
        probe = stage / "svenvr_xr_info.exe"
        for path, is_dll in ((adapter, True), (probe, False)):
            if not path.is_file() or not installer["is_i386_pe"](path, dll=is_dll):
                parser.error(f"Expected an i386 Windows build output: {path.name}")
        if installer["matches"](adapter, installer["STOCK_FILES"]["SDL2.dll"]):
            parser.error("The staged adapter is Sven's original SDL2.dll.")

        shutil.copyfile(args.loader, stage / "openxr_loader.dll")
        licenses = stage / "OpenXR-licenses"
        licenses.mkdir()
        for name, source in sdk_licenses.items():
            shutil.copyfile(source, licenses / name)
        if args.openvr_sdk:
            shutil.copyfile(openvr_loader, stage / "svenvr_openvr_api.dll")
            shutil.copyfile(openvr_license, stage / "OpenVR-LICENSE")

        archive = root / "package.zip"
        with ZipFile(archive, "w", compression=ZIP_DEFLATED, compresslevel=9) as package:
            for path in sorted(stage.rglob("*")):
                if path.is_file():
                    package.write(path, path.relative_to(root))
        archive.replace(args.output)
    print(f"Windows package written to {args.output.resolve()}")


if __name__ == "__main__":
    main()
