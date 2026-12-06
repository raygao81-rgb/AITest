# Parser / builder for xiaozhi-esp32 "mmap" assets.bin (partitions v2, label "assets").
# Layout (little endian):
#   header 12 bytes: file_count u32, checksum u32 (sum of all bytes after header, & 0xFFFF), payload_len u32
#   table: file_count entries x 44 bytes: name[32], size u32, offset u32 (from payload start), width u16, height u16
#   data: file contents, placed at offset
# All comments are in English on purpose (avoid encoding issues on Windows consoles).
import json
import struct
import zlib

HEADER = struct.Struct("<III")
ENTRY = struct.Struct("<32sIIHH")


def checksum(data: bytes) -> int:
    return sum(data) & 0xFFFF


def parse(blob: bytes):
    count, chk, length = HEADER.unpack_from(blob, 0)
    payload = blob[12:12 + length]
    actual = checksum(payload)
    files = []
    table_size = ENTRY.size * count
    prev_end = 0
    for i in range(count):
        name, size, offset, w, h = ENTRY.unpack_from(payload, i * ENTRY.size)
        files.append({
            "name": name.split(b"\0", 1)[0].decode("utf-8"),
            "size": size,
            "offset": offset,
            "gap_before": offset - prev_end,
            "width": w,
            "height": h,
            "data": payload[table_size + offset + 2:table_size + offset + 2 + size],
            "magic_ok": payload[table_size + offset:table_size + offset + 2] == b"ZZ",
        })
        prev_end = offset + size + 2
    return {"count": count, "checksum": chk, "checksum_actual": actual, "length": length, "files": files}


def build(files, order=None) -> bytes:
    """files: list of dict(name, data, width=0, height=0). Keeps original offsets when order is given."""
    names = order or [f["name"] for f in files]
    by_name = {f["name"]: f for f in files}
    table_size = ENTRY.size * len(names)
    entries = []
    payload = bytearray(table_size)
    for name in names:
        f = by_name[name]
        # Offsets are relative to the end of the table; every file is "ZZ" + content.
        off = len(payload) - table_size
        payload += b"ZZ" + f["data"]
        entries.append(ENTRY.pack(f["name"].encode("utf-8"), len(f["data"]), off,
                                  f.get("width", 0), f.get("height", 0)))
    payload[:table_size] = b"".join(entries)
    header = HEADER.pack(len(names), checksum(bytes(payload)), len(payload))
    out = header + bytes(payload)
    pad = (-len(out)) % 4096
    return out + b"\xff" * pad


if __name__ == "__main__":
    import sys
    src = sys.argv[1]
    start = int(sys.argv[2], 0) if len(sys.argv) > 2 else 0x800000
    size = int(sys.argv[3], 0) if len(sys.argv) > 3 else 8 * 1024 * 1024
    with open(src, "rb") as fh:
        fh.seek(start)
        blob = fh.read(size)
    info = parse(blob)
    print("files=%d checksum=0x%04x actual=0x%04x length=%d" % (info["count"], info["checksum"], info["checksum_actual"], info["length"]))
    for f in info["files"]:
        print("%-40s off=0x%06x size=%-8d %dx%d" % (f["name"], f["offset"], f["size"], f["width"], f["height"]))
