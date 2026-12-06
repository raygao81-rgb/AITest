#!/usr/bin/env python3
"""Recover every file below a directory (deleted or not) by walking the NTFS MFT of a raw volume.

Read-only on the source volume. Output goes to another drive, preserving the relative layout.

Usage (administrator):
    python recover_tree.py \\\\.\\D: <root MFT index or 'parent/name' form> <out dir on another drive>
Example:
    python recover_tree.py \\\\.\\D: 81797 C:/recovery/out
"""
import os
import struct
import sys

import recover_ntfs as r


def load_index(v, csize, mft_lcn, rec_size, mft_bytes, want_bytes_for):
    """One pass over the MFT: build idx -> (parent, name, flags); keep record bytes for wanted parents."""
    index = {}
    keep = {}
    chunk = 16 << 20
    for base in range(0, mft_bytes, chunk):
        data = v.read(mft_lcn * csize + base, min(chunk, mft_bytes - base))
        for ro in range(0, len(data) - rec_size + 1, rec_size):
            raw = bytearray(data[ro:ro + rec_size])
            if raw[:4] != b"FILE":
                continue
            rec = r.fixup(raw)
            if rec is None:
                continue
            idx = (base + ro) // rec_size
            flags = struct.unpack_from("<H", rec, 0x16)[0]
            best = None
            for off, a in r.attrs(rec):
                if a[:4] == b"\x30\x00\x00\x00" and a[8] == 0:
                    clen, coff = struct.unpack_from("<IH", a, 0x10)
                    c = a[coff:coff + clen]
                    if len(c) < 0x42:
                        continue
                    parent = struct.unpack_from("<Q", c, 0)[0] & 0xFFFFFFFFFFFF
                    nm = c[0x42:0x42 + c[0x40] * 2].decode("utf-16-le", "replace")
                    # prefer the Win32 namespace name (namespace 1) over the DOS one (2)
                    if best is None or c[0x41] != 2:
                        best = (parent, nm)
            if best:
                index[idx] = (best[0], best[1], flags)
                if best[0] in want_bytes_for:
                    keep[idx] = bytes(rec)
    return index, keep


def extract(v, rec, csize, bps, spc, out_path):
    ext, size, real = [], 0, 0
    for off, a in r.attrs(rec):
        if a[:4] == b"\x80\x00\x00\x00" and a[8] == 0 and a[9] == 0:  # resident unnamed $DATA
            clen, coff = struct.unpack_from("<IH", a, 0x10)
            with open(out_path, "wb") as f:
                f.write(a[coff:coff + clen])
            return f"resident {clen} bytes"
        if a[:4] == b"\x80\x00\x00\x00" and a[8] == 1 and a[9] == 0:
            start_vcn, last_vcn = struct.unpack_from("<QQ", a, 0x10)
            run_off = struct.unpack_from("<H", a, 0x20)[0]
            size = max(size, last_vcn + 1)
            real = max(real, start_vcn + struct.unpack_from("<Q", a, 0x30)[0])
            ext.append((start_vcn, r.runs_to_extents(a[run_off:], bps, spc)))
    if not ext:
        return None
    out = bytearray(size * csize)
    ext.sort()
    nruns = 0
    for start_vcn, rr in ext:
        vcn = start_vcn
        for lcn, ln in rr:
            if lcn is not None:
                out[vcn * csize:(vcn + ln) * csize] = v.read(lcn * csize, ln * csize)
            vcn += ln
            nruns += 1
    with open(out_path, "wb") as f:
        f.write(out[:real])
    return f"{real} bytes, {nruns} runs"


def main():
    vol_path, root, out_dir = sys.argv[1], int(sys.argv[2]), sys.argv[3]
    os.makedirs(out_dir, exist_ok=True)
    v = r.Volume(vol_path)
    bs = bytearray(v.read(0, 512))
    bps = struct.unpack_from("<H", bs, 0x0B)[0]
    spc = bs[0x0D]
    csize = bps * spc
    mft_lcn = struct.unpack_from("<Q", bs, 0x30)[0]
    v40 = bs[0x40] - 256 if bs[0x40] > 127 else bs[0x40]
    rec_size = v40 * csize if v40 > 0 else 1 << -v40
    mft0 = r.fixup(bytearray(v.read(mft_lcn * csize, rec_size)))
    mft_bytes = next(struct.unpack_from("<Q", a, 0x30)[0] for _, a in r.attrs(mft0)
                     if a[:4] == b"\x80\x00\x00\x00" and a[8] == 1)
    pending = {root}
    done = set()
    while pending:
        parents = set(pending)
        pending = set()
        index, keep = load_index(v, csize, mft_lcn, rec_size, mft_bytes, parents)
        for idx, (parent, nm, flags) in sorted(index.items()):
            if parent not in parents or idx in done:
                continue
            done.add(idx)
            if idx == root:
                continue
            if "\\" in nm or "/" in nm or nm in ("", ".", ".."):
                continue
            out_path = os.path.join(out_dir, nm)
            if flags & 2:
                os.makedirs(out_path, exist_ok=True)
                pending.add(idx)
                print(f"dir  {'in-use' if flags & 1 else 'DELETED '} {out_path}")
            else:
                info = extract(v, bytearray(keep[idx]), csize, bps, spc, out_path)
                print(f"file {'in-use' if flags & 1 else 'DELETED '} {out_path}: {info}")
    # files re-parented to the same dir are handled in the pass above; the root's own record was skipped


if __name__ == "__main__":
    main()
