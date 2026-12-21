#!/bin/bash
# ---------------------------------------------------------------------------
#  build_portable_zig.sh - single-file Windows x64 portable build
#
#    ./tools/build_portable_zig.sh
#      -> ../../..//Echoes-of-the-Sunken-Spire-windows-x64.zip  (repo root)
#
#  The asset tree is not in git; this script recovers it from the shipped zip
#  (tools/extract_embedded_assets.py) and bakes it back in, so the release can
#  always be rebuilt from the repository alone.
#
#  Toolchain: Zig from PyPI (`pip install ziglang`), which ships clang + lld +
#  mingw-w64 headers/import libs with no system install. Needs a normal Linux
#  box with g++/binutils (GNU ld makes the blob object) — no mingw-w64, no
#  Wine, no X11. Verified with zig 0.13.0.
#
#  Notes that matter:
#    * -Wl,--subsystem,windows  - zig drops the gcc-style -mwindows flag, so
#      the subsystem must be set at the link step or double-clicking opens a
#      console window.
#    * src/playthrough.cpp has its own main() and must stay out of this build.
#    * the Universal CRT is imported via api-ms-win-crt-*.dll, i.e. the floor
#      is Windows 10 (kept in sync with the README.txt shipped in the zip).
# ---------------------------------------------------------------------------
set -euo pipefail
cd "$(dirname "$0")/.."               # echoes-of-the-sunken-spire/native
NATIVE="$(pwd)"
ROOT="$(cd ../.. && pwd)"             # repository root
ZIP="$ROOT/Echoes-of-the-Sunken-Spire-windows-x64.zip"
OUT="$ROOT/.tooling"
EMBED="$OUT/embed"
ASSETS="$OUT/assets"

# ---- 1. zig from PyPI -----------------------------------------------------
if [ -d "$OUT/zigpy/ziglang" ]; then
  export PYTHONPATH="$OUT/zigpy${PYTHONPATH:+:$PYTHONPATH}"
elif ! python3 -c 'import ziglang' 2>/dev/null; then
  echo "== installing ziglang (PyPI) =="
  python3 -m pip install --quiet --target "$OUT/zigpy" "ziglang==0.13.0"
  export PYTHONPATH="$OUT/zigpy"
fi
zig() { python3 -m ziglang "$@"; }

# ---- 2. assets: recover from the shipped exe if missing -------------------
if [ ! -d "$ASSETS/characters" ]; then
  echo "== extracting assets from $ZIP =="
  python3 "$NATIVE/tools/extract_embedded_assets.py" --zip "$ZIP" --out "$ASSETS"
fi

# ---- 3. pack blob + index + icon/version/manifest resources ---------------
echo "== embedding assets =="
rm -rf "$EMBED"; mkdir -p "$EMBED"
python3 "$NATIVE/tools/embed_assets.py" --assets "$ASSETS" --game spire --out "$EMBED"
# blob -> COFF object; relative path keeps the symbol names clean
( cd "$EMBED" && ld -m i386pep -r -b binary assets_blob.bin -o assets_blob_win.o )
echo "== resources =="
( cd "$NATIVE/win" && zig rc "/fo$EMBED/app.res" spire.rc )

# ---- 4. compile + link ----------------------------------------------------
echo "== linking Echoes-of-the-Sunken-Spire.exe =="
SOURCES=$(ls "$NATIVE/src"/*.cpp | grep -v playthrough.cpp | grep -v assets_index.cpp)
zig c++ -target x86_64-windows-gnu -std=c++17 -O2 -w \
  -D_CRT_SECURE_NO_WARNINGS -DKAYKIT_EMBEDDED_ASSETS \
  -Wl,--subsystem,windows \
  -I "$NATIVE/src" \
  $SOURCES \
  "$EMBED/assets_index.cpp" "$EMBED/assets_blob_win.o" "$EMBED/app.res" \
  -luser32 -lgdi32 -lxinput9_1_0 -static \
  -o "$OUT/Echoes-of-the-Sunken-Spire.exe"

# ---- 5. repackage the zip (exe + README + licences) -----------------------
echo "== packaging =="
python3 - "$ZIP" "$OUT/Echoes-of-the-Sunken-Spire.exe" <<'PY'
import os, sys, zipfile
zip_path, exe_path = sys.argv[1], sys.argv[2]
old = zipfile.ZipFile(zip_path)
readme = old.read("Echoes-of-the-Sunken-Spire/README.txt")
data = open(exe_path, "rb").read()
tmp = zip_path + ".new"
with zipfile.ZipFile(tmp, "w", zipfile.ZIP_DEFLATED) as z:
    z.writestr("Echoes-of-the-Sunken-Spire/", b"")
    z.writestr("Echoes-of-the-Sunken-Spire/README.txt", readme)
    z.writestr("Echoes-of-the-Sunken-Spire/Echoes-of-the-Sunken-Spire.exe", data)
    for n in old.namelist():
        if n.startswith("Echoes-of-the-Sunken-Spire/licences/") and not n.endswith("/"):
            z.writestr(n, old.read(n))
os.replace(tmp, zip_path)
print("wrote", zip_path, "(%d bytes)" % os.path.getsize(zip_path))
PY
echo "OK"
