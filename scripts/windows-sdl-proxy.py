"""Generate MinGW import and forwarder definitions from Sven's installed SDL."""
import hashlib
import re
import subprocess
import sys
from pathlib import Path

STOCK_SHA256 = "8965a1e0981d8b43cf6e619d941c24d3405c3e41c7e7e00b7a481e6316adb2dd"
STOCK_MODULE = "svenvr_stock_sdl2"
WRAPPERS = {
    "SDL_InitSubSystem": "svenvr_sdl_init",
    "SDL_GL_SwapWindow": "svenvr_sdl_swap",
}

def main():
    objdump, dlltool, path, output = sys.argv[1:]
    dll = Path(path)
    if hashlib.sha256(dll.read_bytes()).hexdigest() != STOCK_SHA256:
        sys.exit("Expected SDL2.dll from the verified Sven Co-op 5.26 Windows depot.")
    listing = subprocess.check_output([objdump, "-p", str(dll)], text=True)
    exports = listing.split("[Ordinal/Name Pointer] Table", 1)[1].split("\n\n", 1)[0]
    names = re.findall(r"(?m)^\s*\[\s*\d+\]\s+\+base\[\s*(\d+)\]\s+[a-fA-F0-9]+\s+(SDL_\w+)\s*$", exports)
    if {int(ordinal) for ordinal, _ in names} != set(range(1, 846)) or len(names) != 845:
        sys.exit("Could not read all Sven SDL2 exports.")
    stock = f"LIBRARY {STOCK_MODULE}.dll\nEXPORTS\n"
    proxy = "LIBRARY SDL2.dll\nEXPORTS\n"
    for ordinal, name in names:
        stock += f"  {name} @{ordinal}\n"
        target = WRAPPERS.get(name, f"{STOCK_MODULE}.{name}")
        proxy += f"  {name} = {target} @{ordinal}\n"
    out = Path(output)
    stock_def = out / "svenvr-stock-sdl2.def"
    stock_def.write_text(stock)
    (out / "svenvr-sdl2.def").write_text(proxy)
    subprocess.run([dlltool, "-d", str(stock_def), "-l", str(out / "libsvenvr-stock-sdl2.a")], check=True)

if __name__ == "__main__":
    main()
