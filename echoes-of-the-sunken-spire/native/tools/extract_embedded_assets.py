#!/usr/bin/env python3
"""Recover the assets/ tree from a shipped portable build.

The KayKit asset tree is not committed to this repository (licensing keeps it
out of git), so a portable executable is the canonical source: every model,
texture, animation and game text is baked into it by tools/embed_assets.py.
This tool reverses that packing.

    # from the release zip
    python3 tools/extract_embedded_assets.py \
        --zip ../../Echoes-of-the-Sunken-Spire-windows-x64.zip --out ../assets

    # from a bare .exe
    python3 tools/extract_embedded_assets.py \
        --exe Echoes-of-the-Sunken-Spire.exe --out ../assets

It parses the PE (COFF symbol table + the generated kEntries[] table), then
writes every entry back to disk. Keys are stored lower-case — the game's vfs
suffix-matches case-insensitively, so that is lossless. A root-level game.txt
is created by embed_assets.py itself, so it is not written here (passing a
tree that already contains game.txt makes a second embed fail with
"duplicate asset key").
"""
import argparse
import os
import shutil
import struct
import sys
import zipfile


def load_pe(blob: bytes):
    e = struct.unpack_from("<I", blob, 0x3C)[0]
    if blob[e:e + 4] != b"PE\0\0":
        raise SystemExit("not a PE file")
    coff = e + 4
    machine, nsec, _, ptrsym, nsym, optsz, _ = struct.unpack_from(
        "<HHIIIHH", blob, coff)
    if machine != 0x8664:
        raise SystemExit("expected an x64 image (machine=0x8664)")
    opt = e + 24
    if struct.unpack_from("<H", blob, opt)[0] != 0x20B:
        raise SystemExit("expected PE32+")
    imagebase = struct.unpack_from("<Q", blob, opt + 24)[0]
    secs = []
    so = opt + optsz
    for i in range(nsec):
        o = so + 40 * i
        name = blob[o:o + 8].rstrip(b"\0").decode("ascii", "replace")
        vsize, va, rsize, raw = struct.unpack_from("<IIII", blob, o + 8)
        secs.append((name, va, vsize, raw, rsize))

    def rva2off(rva):
        for _, va, vsize, raw, rsize in secs:
            if va <= rva < va + max(vsize, rsize):
                return raw + (rva - va)
        return None

    # ---- COFF symbols ----
    strtab_off = ptrsym + 18 * nsym

    def sym_name(rec):
        if rec[0:4] == b"\0\0\0\0":
            off = struct.unpack_from("<I", rec, 4)[0]
            end = blob.index(b"\0", strtab_off + off)
            return blob[strtab_off + off:end].decode()
        return rec[0:8].rstrip(b"\0").decode("ascii", "replace")

    syms = []
    i = 0
    while i < nsym:
        o = ptrsym + 18 * i
        rec = blob[o:o + 18]
        value, secnum, _, _, naux = struct.unpack_from("<IHHbb", blob, o + 8)
        syms.append((sym_name(rec), value, secnum))
        i += 1 + naux
    return blob, imagebase, secs, rva2off, syms


def extract(blob: bytes, out_root: str) -> None:
    blob, imagebase, secs, rva2off, syms = load_pe(blob)

    starts = [s for s in syms if s[0] == "_binary_assets_blob_bin_start"]
    if not starts:
        raise SystemExit("_binary_assets_blob_bin_start not found — "
                         "not an embedded-assets build?")
    _, bval, bsec = starts[0]
    blob_off = rva2off(secs[bsec - 1][1] + bval)
    if blob is None or not blob[blob_off:blob_off + 9] == b"game.txt\n":
        raise SystemExit("blob does not start with game.txt")

    kent = [s for s in syms if "kEntries" in s[0]]
    if not kent:
        raise SystemExit("kEntries table not found")
    _, kval, ksec = kent[0]
    k_off = rva2off(secs[ksec - 1][1] + kval)

    entries = []
    n = 0
    while True:
        o = k_off + 16 * n
        keyptr, off, size = struct.unpack_from("<QII", blob, o)
        if keyptr < imagebase or off > 64 << 20 or size > 64 << 20:
            break
        ko = rva2off(keyptr - imagebase)
        if ko is None:
            break
        end = blob.index(b"\0", ko)
        key = blob[ko:end].decode()
        if not key or len(key) > 260 or not key.isprintable():
            break
        entries.append((key, off, size))
        n += 1
    if not entries:
        raise SystemExit("no kEntries parsed")

    # game.txt is added by embed_assets.py at pack time; writing it into the
    # tree would collide on the next embed ("duplicate asset key")
    if os.path.exists(out_root):
        shutil.rmtree(out_root)
    os.makedirs(out_root)
    nfiles = ndirs = 0
    for key, off, size in entries:
        if key == "game.txt":
            continue
        path = os.path.join(out_root, key)
        if size == 0:
            os.makedirs(path, exist_ok=True)
            ndirs += 1
        else:
            os.makedirs(os.path.dirname(path) or out_root, exist_ok=True)
            with open(path, "wb") as f:
                f.write(blob[blob_off + off:blob_off + off + size])
            nfiles += 1
    print("%d files, %d dirs -> %s" % (nfiles, ndirs, out_root))


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    src = ap.add_mutually_exclusive_group(required=True)
    src.add_argument("--zip", help="portable release zip")
    src.add_argument("--exe", help="portable .exe")
    ap.add_argument("--out", required=True, help="assets output directory")
    ap.add_argument("--member", default="Echoes-of-the-Sunken-Spire/"
                    "Echoes-of-the-Sunken-Spire.exe",
                    help="exe member inside the zip")
    args = ap.parse_args()
    if args.zip:
        with zipfile.ZipFile(args.zip) as z:
            blob = z.read(args.member)
    else:
        with open(args.exe, "rb") as f:
            blob = f.read()
    extract(blob, args.out)


if __name__ == "__main__":
    main()
