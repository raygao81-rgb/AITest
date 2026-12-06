# Find the "assets" partition (label) in an ESP-IDF partition table dump.
# Usage: python find_assets_partition.py <partition-table.bin>
# Prints: <offset_hex> <size_bytes>
import struct
import sys


def main():
    with open(sys.argv[1], "rb") as fh:
        data = fh.read()
    pos = 0
    while pos + 32 <= len(data):
        # ESP-IDF entry (32 bytes): magic b"\xaa\x50" (stored as bytes, not little-endian),
        # type u8, subtype u8, offset u32, size u32, label[16], flags u16, then 2 unused bytes.
        magic, _, _, offset, size, label, _ = struct.unpack_from("<2sBBII16sH", data, pos)
        pos += 32
        if magic != b"\xaa\x50":
            continue
        name = label.split(b"\0", 1)[0].decode("ascii", "replace")
        if name == "assets":
            print("0x%x %d" % (offset, size))
            return
    sys.exit("assets partition not found in partition table")


if __name__ == "__main__":
    main()
