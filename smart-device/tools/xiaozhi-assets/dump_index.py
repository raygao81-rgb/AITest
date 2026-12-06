# Print index.json, emoji image specs and trailing bytes of an assets image.
# Usage: python dump_index.py <merged-or-assets.bin> [start_hex] [size_bytes]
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
    info = parse(blob)
    files = {f["name"]: f for f in info["files"]}
    print("magic ok for all:", all(f["magic_ok"] for f in info["files"]))
    print(files["index.json"]["data"].decode("utf-8"))
    for name, f in files.items():
        if name.endswith(".png"):
            im = Image.open(io.BytesIO(f["data"]))
            print("%-16s %s %s %s" % (name, im.size, im.mode, im.format))
    last = info["files"][-1]
    payload = blob[12:12 + info["length"]]
    table_end = ENTRY.size * info["count"]
    tail_start = table_end + last["offset"] + 2 + last["size"]
    tail = payload[tail_start:]
    print("trailing bytes: %d" % len(tail))
    print(tail[:96].hex())
    print(repr(tail[:200]))
    print("trailing distinct bytes:", len(set(tail)))
    print("padding after payload (first 32):", blob[12 + info["length"]:12 + info["length"] + 32].hex())
    print("rest all 0xFF:", set(blob[12 + info["length"] + 4096:]) == {0xFF})


if __name__ == "__main__":
    os.chdir(os.path.dirname(os.path.abspath(__file__)))
    main()
