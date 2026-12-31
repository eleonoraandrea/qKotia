#!/usr/bin/env python3
"""Verify the imports of the actual NSIS payload, including Qt plugins."""

import re
import sys
from pathlib import Path

import pefile


SYSTEM = set("""
advapi32 authz bcrypt comctl32 comdlg32 crypt32 d3d11 d3d12 d3d9 dnsapi
dwmapi dwrite dxgi gdi32 imm32 iphlpapi kernel32 mpr msvcrt ncrypt netapi32
ntdll ole32 oleaut32 rpcrt4 secur32 setupapi shcore shell32 shlwapi user32
userenv usp10 uxtheme version winhttp winmm ws2_32 wtsapi32
""".split())


def check(payload):
    installer = Path(__file__).resolve().parents[2] / "share/qkotia-win64.nsi"
    files = re.findall(r'!insertmacro \$\{action\} "([^"]+)" "([^"]+)"',
                       installer.read_text(encoding="utf-8"))
    exports = {}
    imports = []
    for folder, name in files:
        if not name.lower().endswith((".exe", ".dll")):
            continue
        path = payload / folder.replace("\\", "/") / name
        # Qt6Gui and Qt6Widgets exceed pefile's default 8192 exports.
        with pefile.PE(str(path), fast_load=True, max_symbol_exports=65536) as pe:
            if pe.FILE_HEADER.Machine != pefile.MACHINE_TYPE["IMAGE_FILE_MACHINE_AMD64"]:
                sys.exit(f"{path}: expected Windows x64")
            pe.parse_data_directories(directories=[
                pefile.DIRECTORY_ENTRY["IMAGE_DIRECTORY_ENTRY_" + key]
                for key in ("EXPORT", "IMPORT", "DELAY_IMPORT")
            ])
            if folder == "." and hasattr(pe, "DIRECTORY_ENTRY_EXPORT"):
                exports[name.lower()] = {
                    key for symbol in pe.DIRECTORY_ENTRY_EXPORT.symbols
                    for key in (symbol.name, symbol.ordinal) if key is not None
                }
            for table in ("DIRECTORY_ENTRY_IMPORT", "DIRECTORY_ENTRY_DELAY_IMPORT"):
                for entry in getattr(pe, table, []):
                    imports.append((name, entry.dll.decode("ascii").lower(),
                                    {s.name or s.ordinal for s in entry.imports}))

    if not imports or not exports:
        sys.exit("No Windows imports or exports found; check the NSIS manifest")
    errors = []
    for name, dll, required in imports:
        if dll not in exports:
            if dll.removesuffix(".dll") in SYSTEM or dll.startswith("api-ms-win-"):
                continue
            errors.append(f"{name}: missing provider {dll}")
            continue
        for symbol in required - exports[dll]:
            errors.append(f"{name}: {dll} does not export {symbol!r}")
    if errors:
        sys.exit("\n".join(errors))
    print("Windows x64: bundled imports resolved")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit("Usage: check-win64.py PAYLOAD")
    check(Path(sys.argv[1]))
