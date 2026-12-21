#!/usr/bin/env python3
"""Minimal BMP -> PNG converter (stdlib only: zlib + struct).

Written because the sandbox has no Pillow; used to turn the playthrough
driver's writeBMP() screenshots into viewable PNGs.

  python3 bmp2png.py in.bmp [out.png]     # default: same name, .png
"""
import struct
import sys
import zlib


def convert(src: str, dst: str) -> None:
    with open(src, "rb") as f:
        data = f.read()
    if data[:2] != b"BM":
        raise SystemExit(f"{src}: not a BMP file")
    px_off = struct.unpack_from("<I", data, 10)[0]
    hdr_size = struct.unpack_from("<I", data, 14)[0]
    w, h = struct.unpack_from("<ii", data, 18)
    bpp = struct.unpack_from("<H", data, 28)[0]
    comp = struct.unpack_from("<I", data, 30)[0]
    if comp != 0 or bpp not in (24, 32):
        raise SystemExit(f"{src}: unsupported BMP (bpp={bpp}, comp={comp})")
    top_down = h < 0
    h = abs(h)
    stride = ((w * bpp // 8) + 3) & ~3

    # rows in PNG order (top-down); BMP rows are padded to 4 bytes
    rows = []
    for y in range(h):
        src_y = y if top_down else (h - 1 - y)
        off = px_off + src_y * stride
        row = data[off:off + w * (bpp // 8)]
        if bpp == 24:
            # BGR -> RGB
            rgb = bytearray(w * 3)
            for x in range(w):
                b, g, r = row[3 * x:3 * x + 3]
                rgb[3 * x] = r
                rgb[3 * x + 1] = g
                rgb[3 * x + 2] = b
            row = bytes(rgb)
        else:  # 32-bit BGRA (the engine writes 0xAABBGGRR)
            rgb = bytearray(w * 3)
            for x in range(w):
                b, g, r = row[4 * x:4 * x + 3]
                rgb[3 * x] = r
                rgb[3 * x + 1] = g
                rgb[3 * x + 2] = b
            row = bytes(rgb)
        rows.append(b"\x00" + row)  # filter type 0 (None)

    raw = b"".join(rows)
    def chunk(tag: bytes, payload: bytes) -> bytes:
        return (struct.pack(">I", len(payload)) + tag + payload +
                struct.pack(">I", zlib.crc32(tag + payload) & 0xFFFFFFFF))

    ihdr = struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)  # 8-bit RGB
    png = (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) +
           chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b""))
    with open(dst, "wb") as f:
        f.write(png)
    print(f"{src} -> {dst} ({w}x{h})")


if __name__ == "__main__":
    if len(sys.argv) < 2:
        raise SystemExit(__doc__)
    src = sys.argv[1]
    dst = sys.argv[2] if len(sys.argv) > 2 else src.rsplit(".", 1)[0] + ".png"
    convert(src, dst)
