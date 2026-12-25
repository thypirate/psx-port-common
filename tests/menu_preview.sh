#!/usr/bin/env bash
# Draws every page of the shared menu looks without a game: tests/menu_preview.sh <recomp-ui checkout> <out dir>
# Needs a C and C++ compiler (CC, CXX; default clang) and python3 (PYTHON). Writes <out dir>/*.png.
set -euo pipefail
here="$(cd "$(dirname "$0")/.." && pwd)"; ui="$1"; out="$2"; mkdir -p "$out"
py="${PYTHON:-python3}"
"$py" - "$here/menu/fonts/Michroma-Regular.ttf" "$out/font.c" <<'PY'
import sys
d = open(sys.argv[1], 'rb').read()
open(sys.argv[2], 'w').write('const unsigned char port_menu_font_michroma[]={%s};\nconst unsigned port_menu_font_michroma_size=%d;\n' % (','.join(map(str, d)), len(d)))
PY
for f in "$out/font.c" "$ui/src/common/recomp_runtime_ui.c" "$ui/src/common/launcher_theme_overrides.c" "$ui/src/common/recomp_runtime_settings.c"; do
  "${CC:-clang}" -O1 -I"$ui/src" -c "$f" -o "$out/$(basename "$f" .c).o"
done
"${CXX:-clang++}" -std=c++17 -O2 -Wall -Wextra -I"$here/menu" -I"$ui/src" -I"$ui/src/third_party/imgui" \
  "$here"/tests/menu_preview.cpp "$here"/menu/menu_*.cpp "$here"/menu/look_syphon_filter.cpp "$here"/menu/look_syphon_filter_style.cpp "$out"/*.o -o "$out/menu_preview.exe"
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
