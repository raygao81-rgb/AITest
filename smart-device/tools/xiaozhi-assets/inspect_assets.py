# Inspect an xiaozhi assets partition image: list files, show index.json, emoji image specs.
# Usage: python inspect_assets.py <merged-or-assets.bin> [start_hex] [size_bytes]
import io
import json
import os
import sys

from PIL import Image

from mmap_assets import ENTRY, HEADER, parse


def main():
    src = sys.argv[1]
    start = int(sys.argv[2], 0) if len(sys.argv) > 2 else 0x800000
    size = int(sys.argv[3], 0) if len(sys.argv) > 3 else 8 * 1024 * 1024
    with open(src, "rb") as fh:
        fh.seek(start)
        blob = fh.read(size)
    count, chk, length = HEADER.unpack_from(blob, 0)
    table_end = 12 + ENTRY.size * count
    print("header: files=%d checksum=0x%04x length=%d table_end=0x%x" % (count, chk, length, table_end))
    print("bytes at table end:", blob[table_end:table_end + 16].hex())
    info = parse(blob)
    print("checksum actual=0x%04x" % info["checksum_actual"])
    for f in info["files"]:
        print("%-32s off=0x%07x size=%-8d gap_before=%d head=%s" % (
            f["name"], f["offset"], f["size"], f["gap_before"], f["data"][:12].hex()))
    files = {f["name"]: f for f in info["files"]}
    for shift in (0, 2, -2):
        data = blob[table_end + files["index.json"]["offset"] + shift:
                    table_end + files["index.json"]["offset"] + shift + 40]
        print("index.json with shift %+d: %r" % (shift, data))
    print("after payload all 0xFF:", set(blob[12 + length:]) == {0xFF})


if __name__ == "__main__":
    os.chdir(os.path.dirname(os.path.abspath(__file__)))
    main()
