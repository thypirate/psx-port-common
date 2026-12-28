#!/usr/bin/env bash
# Draws every page of the shared menu looks, their save states and their launcher pictures without a game:
# tests/menu_preview.sh <recomp-ui checkout> <psxrecomp checkout> <out dir>
# Needs a C and C++ compiler (CC, CXX; default clang) and python3 (PYTHON). Writes <out dir>/*.png.
set -euo pipefail
here="$(cd "$(dirname "$0")/.." && pwd)"; ui="$1"; psx="$2"; out="$3"; mkdir -p "$out"
py="${PYTHON:-python3}"
"$py" - "$here/menu/fonts" "$out/font.c" <<'PY'
import glob, os, sys
with open(sys.argv[2], 'w') as o:
    for p in sorted(glob.glob(os.path.join(sys.argv[1], '*.ttf'))):
        n = os.path.basename(p)[:-4].lower().replace('-regular', '').replace('-', '_')  # as cmake/menu.cmake names it
        d = open(p, 'rb').read()
        o.write('const unsigned char port_menu_font_%s[]={%s};\nconst unsigned port_menu_font_%s_size=%d;\n' % (n, ','.join(map(str, d)), n, len(d)))
PY
inc=(-I"$here/menu" -I"$ui/src" -I"$ui/src/third_party/imgui" -I"$psx/runtime/include")
jobs=()
for f in "$out/font.c" "$ui/src/common/recomp_runtime_ui.c" "$ui/src/common/launcher_theme_overrides.c" "$ui/src/common/recomp_runtime_settings.c"; do
  "${CC:-clang}" -O1 -I"$ui/src" -c "$f" -o "$out/$(basename "$f" .c).o" & jobs+=($!)
done
for f in "$here"/tests/menu_preview.cpp "$here"/menu/menu_*.cpp "$here"/menu/look_*.cpp; do
  "${CXX:-clang++}" -std=c++17 -O2 -Wall -Wextra "${inc[@]}" -c "$f" -o "$out/$(basename "$f" .cpp).o" & jobs+=($!)
done
for j in "${jobs[@]}"; do wait "$j"; done
"${CXX:-clang++}" "$out"/*.o -o "$out/menu_preview.exe"
"$out/menu_preview.exe" "$out"
"$py" - "$out" <<'PY'
import glob, os, struct, sys, zlib
for p in glob.glob(os.path.join(sys.argv[1], '*.ppm')):
    d = open(p, 'rb').read(); _, wh, _, px = d.split(b'\n', 3); w, h = map(int, wh.split())
    raw = b''.join(b'\0' + px[y * w * 3:(y + 1) * w * 3] for y in range(h))
    c = lambda t, b: struct.pack('>I', len(b)) + t + b + struct.pack('>I', zlib.crc32(t + b))
    open(p[:-3] + 'png', 'wb').write(b'\x89PNG\r\n\x1a\n' + c(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)) + c(b'IDAT', zlib.compress(raw)) + c(b'IEND', b''))
    os.remove(p)
PY
