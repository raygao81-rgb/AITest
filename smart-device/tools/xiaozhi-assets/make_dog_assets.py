# Build a xiaozhi assets.bin whose 21 emotion emojis all point to one custom picture.
#
# The source assets image (official firmware merged binary or a partition dump) is parsed,
# every *.png entry is dropped, the custom picture is added once, index.json is rewritten so
# that all emotion names reference it. Wake word model and text font bytes are kept untouched.
#
# Usage:
#   python make_dog_assets.py <source.bin> <picture.png> <out.bin> [start_hex] [emoji_px]
import io
import json
import os
import sys

from PIL import Image, ImageDraw

from mmap_assets import parse, build

EMOTIONS = [
    "confident", "kissy", "embarrassed", "confused", "silly", "angry", "cool", "loving",
    "funny", "delicious", "surprised", "happy", "relaxed", "sad", "laughing", "sleepy",
    "winking", "thinking", "neutral", "shocked", "crying",
]


def make_card(src_path, px, radius=12):
    """Resize to px x px and round the corners with alpha. Keeps every pixel of the original
    (including any AI-generated label) inside the rounded area."""
    im = Image.open(src_path).convert("RGBA")
    if im.size != (px, px):
        im = im.resize((px, px), Image.LANCZOS)
    mask = Image.new("L", (px, px), 0)
    ImageDraw.Draw(mask).rounded_rectangle((0, 0, px - 1, px - 1), radius=radius, fill=255)
    out = Image.new("RGBA", (px, px), (0, 0, 0, 0))
    out.paste(im, (0, 0), mask)
    return out


def main():
    src, pic, out = sys.argv[1], sys.argv[2], sys.argv[3]
    start = int(sys.argv[4], 0) if len(sys.argv) > 4 else 0x800000
    px = int(sys.argv[5]) if len(sys.argv) > 5 else 320
    asset_name = os.path.splitext(os.path.basename(pic))[0].lower().replace("-", "_")[:24] + ".png"

    with open(src, "rb") as fh:
        fh.seek(start)
        blob = fh.read(8 * 1024 * 1024)
    info = parse(blob)
    assert info["checksum"] == info["checksum_actual"], "source checksum mismatch"
    assert all(f["magic_ok"] for f in info["files"]), "bad magic in source"

    keep = [f for f in info["files"] if not f["name"].lower().endswith(".png")]
    kept_names = [f["name"] for f in keep]
    assert "index.json" in kept_names and "srmodels.bin" in kept_names, "unexpected source layout"

    index = json.loads(next(f for f in keep if f["name"] == "index.json")["data"].decode("utf-8"))
    old = [e["name"] for e in index.get("emoji_collection", [])]
    print("old emotions:", len(old), "old files:", len(info["files"]))
    index["emoji_collection"] = [{"name": n, "file": asset_name} for n in EMOTIONS]
    new_index = json.dumps(index, ensure_ascii=False, indent=4).encode("utf-8")

    card = make_card(pic, px)
    buf = io.BytesIO()
    card.save(buf, format="PNG", optimize=True)
    png = buf.getvalue()
    preview = os.path.join(os.path.dirname(os.path.abspath(out)), "emoji_preview.png")
    card.save(preview)

    files = []
    for f in keep:
        files.append({"name": f["name"], "data": new_index if f["name"] == "index.json" else f["data"]})
    files.append({"name": asset_name, "data": png})
    order = kept_names + [asset_name]
    blob_out = build(files, order)

    # Round-trip verification.
    back = parse(blob_out)
    assert back["checksum"] == back["checksum_actual"], "rebuilt checksum mismatch"
    by = {f["name"]: f for f in back["files"]}
    for f in keep:
        if f["name"] != "index.json":
            assert by[f["name"]]["data"] == f["data"], "data changed: " + f["name"]
    im = Image.open(io.BytesIO(by[asset_name]["data"]))
    assert im.size == (px, px) and im.format == "PNG"
    assert json.loads(by["index.json"]["data"])["emoji_collection"][0]["file"] == asset_name

    with open(out, "wb") as fh:
        fh.write(blob_out)
    print("source payload: %d bytes, new payload: %d bytes (limit 8MB)" % (info["length"], back["length"]))
    print("new files:", [f["name"] for f in back["files"]])
    print("emoji: %s %dx%d %d bytes -> preview %s" % (asset_name, px, px, len(png), preview))
    print("written:", out, len(blob_out), "bytes")


if __name__ == "__main__":
    os.chdir(os.path.dirname(os.path.abspath(__file__)))
    main()
