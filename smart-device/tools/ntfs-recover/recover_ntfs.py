#!/usr/bin/env python3
"""Raw NTFS undelete for files whose MFT records are still intact.

Reads the volume directly (needs administrator), walks the MFT, finds records whose parent
directory has a given name (or whose own name matches), and dumps their $DATA extents to
an output directory on another drive. Read-only on the source volume.

Usage (administrator):
    python recover_ntfs.py \\\\.\\D: firmware-backup C:/recovery/out [prefix-of-names]
"""
import ctypes
import os
import struct
import sys
from ctypes import wintypes

GENERIC_READ = 0x80000000
FILE_SHARE_READ, FILE_SHARE_WRITE = 1, 2
OPEN_EXISTING = 3
k32 = ctypes.windll.kernel32
k32.CreateFileW.restype = wintypes.HANDLE
k32.CreateFileW.argtypes = [wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD, wintypes.LPVOID,
                            wintypes.DWORD, wintypes.DWORD, wintypes.HANDLE]
k32.ReadFile.argtypes = [wintypes.HANDLE, wintypes.LPVOID, wintypes.DWORD,
                         ctypes.POINTER(wintypes.DWORD), wintypes.LPVOID]


class OVERLAPPED(ctypes.Structure):
    _fields_ = [("Internal", ctypes.c_size_t), ("InternalHigh", ctypes.c_size_t),
                ("Offset", wintypes.DWORD), ("OffsetHigh", wintypes.DWORD), ("hEvent", wintypes.HANDLE)]


class Volume:
    def __init__(self, path):
        self.h = k32.CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, None,
                                 OPEN_EXISTING, 0, None)
        if self.h == wintypes.HANDLE(-1).value:
            raise ctypes.WinError(ctypes.get_last_error())

    def read(self, offset, size):  # offset and size must be sector aligned
        buf = ctypes.create_string_buffer(size)
        got = wintypes.DWORD(0)
        ov = OVERLAPPED()
        ov.Offset = offset & 0xFFFFFFFF
        ov.OffsetHigh = (offset >> 32) & 0xFFFFFFFF
        if not k32.ReadFile(self.h, buf, size, ctypes.byref(got), ctypes.byref(ov)):
            err = k32.GetLastError()
            if err not in (38,):  # ERROR_HANDLE_EOF
                raise OSError(err, f"ReadFile failed at {offset:#x} size {size}")
        return buf.raw[:got.value]


def fixup(rec):
    if rec[:4] != b"FILE":
        return None
    usa_off, usa_cnt = struct.unpack_from("<HH", rec, 4)
    usn = rec[usa_off:usa_off + 2]
    for i in range(1, usa_cnt):
        pos = i * 512 - 2
        if rec[pos:pos + 2] != usn:
            return None
        rec[pos:pos + 2] = rec[usa_off + i * 2:usa_off + i * 2 + 2]
    return rec


def attrs(rec):
    off = struct.unpack_from("<H", rec, 0x14)[0]
    while off < len(rec) - 4:
        typ, length = struct.unpack_from("<II", rec, off)
        if typ == 0xFFFFFFFF or length == 0 or length > len(rec) - off:
            break
        yield off, rec[off:off + length]
        off += length


def runs_to_extents(runlist, bps, spc):
    """Return [(lcn, clusters)], lcn=None for sparse."""
    out, i, lcn = [], 0, 0
    while i < len(runlist) and runlist[i]:
        hdr = runlist[i]
        len_bytes, off_bytes = hdr & 0x0F, hdr >> 4
        i += 1
        ln = int.from_bytes(runlist[i:i + len_bytes], "little")
        i += len_bytes
        if off_bytes:
            raw = runlist[i:i + off_bytes]
            val = int.from_bytes(raw, "little", signed=True)
            lcn += val
            i += off_bytes
            out.append((lcn, ln))
        else:
            out.append((None, ln))
    return out


def main():
    vol_path, dir_name, out_dir = sys.argv[1], sys.argv[2], sys.argv[3]
    prefix = sys.argv[4] if len(sys.argv) > 4 else ""
    os.makedirs(out_dir, exist_ok=True)
    v = Volume(vol_path)
    bs = bytearray(v.read(0, 512))
    bps = struct.unpack_from("<H", bs, 0x0B)[0]
    spc = bs[0x0D]
    mft_lcn = struct.unpack_from("<Q", bs, 0x30)[0]
    csize = bps * spc
    v40 = bs[0x40] - 256 if bs[0x40] > 127 else bs[0x40]
    rec_size = v40 * csize if v40 > 0 else 1 << -v40
    total = struct.unpack_from("<Q", bs, 0x28)[0]
    print(f"bytes/sector={bps} sectors/cluster={spc} cluster={csize} mft_lcn={mft_lcn} "
          f"record={rec_size} total_sectors={total}")
    # $MFT record 0 gives the real size of the MFT
    mft0 = fixup(bytearray(v.read(mft_lcn * csize, rec_size)))
    mft_bytes = None
    for off, a in attrs(mft0):
        if a[:4] == b"\x80\x00\x00\x00" and a[8] == 1:
            mft_bytes = struct.unpack_from("<Q", a, 0x30)[0]
    print("record0 sig", mft0[:4], "attrs", [(a[:4].hex(), a[8]) for _, a in attrs(mft0)][:8])
    print(f"$MFT size={mft_bytes} records={mft_bytes // rec_size}")
    nrec = mft_bytes // rec_size
    chunk = 4 << 20
    targets = []  # (index, names, rec)
    parent_ids = set()
    round_ = 0
    while round_ < 2:
        targets = []
        parent_ids = set()
        for base in range(0, mft_bytes, chunk):
            data = v.read(mft_lcn * csize + base, min(chunk, mft_bytes - base))
            for ro in range(0, len(data) - rec_size + 1, rec_size):
                raw = bytearray(data[ro:ro + rec_size])
                rec = fixup(raw)
                if rec is None:
                    continue
                idx = (base + ro) // rec_size
                flags = struct.unpack_from("<H", rec, 0x16)[0]
                in_use = bool(flags & 1)
                is_dir = bool(flags & 2)
                names = []
                for off, a in attrs(rec):
                    if a[:4] == b"\x30\x00\x00\x00" and a[8] == 0:
                        clen, coff = struct.unpack_from("<IH", a, 0x10)
                        c = a[coff:coff + clen]
                        if len(c) < 0x42:
                            continue
                        parent = struct.unpack_from("<Q", c, 0)[0] & 0xFFFFFFFFFFFF
                        nlen = c[0x40]
                        nm = c[0x42:0x42 + nlen * 2].decode("utf-16-le", "replace")
                        names.append((parent, nm))
                if round_ == 0:
                    if is_dir and any(nm == dir_name for _, nm in names):
                        parent_ids.add(idx)
                        print(f"dir '{dir_name}' = MFT {idx} in_use={in_use}")
                else:
                    for parent, nm in names:
                        if parent in parent_ids and nm.lower().startswith(prefix.lower()):
                            targets.append((idx, nm, bytes(rec)))
                            print(f"  MFT {idx}: {nm} in_use={in_use} dir={is_dir}")
        if round_ == 0 and parent_ids:
            round_ = 1
            continue
        break
    print(f"{len(targets)} candidate records; recovering to {out_dir}")
    for idx, nm, rec in targets:
        ext = []
        size = 0
        for off, a in attrs(rec):
            if a[:4] == b"\x80\x00\x00\x00" and a[8] == 1 and (a[9] == 0 or a[10] == 0x40):
                start_vcn, last_vcn = struct.unpack_from("<QQ", a, 0x10)
                run_off = struct.unpack_from("<H", a, 0x20)[0]
                size = max(size, last_vcn + 1)
                ext.append((start_vcn, runs_to_extents(a[run_off:], bps, spc)))
        if not ext:
            print(f"  {nm}: no non-resident data (small/resident or reused record), skipped")
            continue
        nclusters = size
        out = bytearray(nclusters * csize)
        ext.sort()
        for start_vcn, rr in ext:
            vcn = start_vcn
            for lcn, ln in rr:
                if lcn is not None:
                    out[vcn * csize:(vcn + ln) * csize] = v.read(lcn * csize, ln * csize)
                vcn += ln
        real = 0
        for off, a in attrs(rec):
            if a[:4] == b"\x80\x00\x00\x00" and a[8] == 1 and (a[9] == 0 or a[10] == 0x40):
                start_vcn = struct.unpack_from("<Q", a, 0x10)[0]
                real = max(real, start_vcn + struct.unpack_from("<Q", a, 0x30)[0])
        out = out[:real]
        dst = os.path.join(out_dir, nm)
        with open(dst, "wb") as f:
            f.write(out)
        print(f"  wrote {dst} ({len(out)} bytes, {sum(len(r) for _, r in ext)} runs)")


if __name__ == "__main__":
    main()
