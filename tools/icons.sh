#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
D=build/AuroraMarkdown.iconset
mkdir -p "$D"
for size in 16 32 128 256 512; do
    for scale in 1 2; do
        n=$((size * scale))
        suffix=""
        if [ "$scale" = 2 ]; then suffix="@2x"; fi
        sips -z "$n" "$n" assets/AuroraMarkdown.png --out "$D/icon_${size}x${size}${suffix}.png" >/dev/null
    done
done
iconutil -c icns "$D" -o assets/AuroraMarkdown.icns
for n in 24 48 64; do
    sips -z "$n" "$n" assets/AuroraMarkdown.png --out "build/icon_$n.png" >/dev/null
done
python3 - <<'ICON'
import struct
from pathlib import Path

sizes = (16, 24, 32, 48, 64, 128, 256)
directory = bytearray(struct.pack('<HHH', 0, 1, len(sizes)))
images = bytearray()
offset = 6 + 16 * len(sizes)
for size in sizes:
    path = (Path(f'build/icon_{size}.png') if size in (24, 48, 64) else
            Path(f'build/AuroraMarkdown.iconset/icon_{size}x{size}.png'))
    png = path.read_bytes()
    # A zero dimension in ICONDIRENTRY encodes 256 pixels.
    directory.extend(struct.pack('<BBBBHHII', size % 256, size % 256,
                                 0, 0, 1, 32, len(png), offset + len(images)))
    images.extend(png)
Path('assets/AuroraMarkdown.ico').write_bytes(directory + images)
ICON
