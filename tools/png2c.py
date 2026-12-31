import argparse
import os
import re
from PIL import Image


def load_bits(path, threshold):
    img = Image.open(path)
    if img.mode in ("RGBA", "LA") or (img.mode == "P" and "transparency" in img.info):
        rgba = img.convert("RGBA")
        bg = Image.new("RGBA", rgba.size, (0, 0, 0, 255))
        bg.alpha_composite(rgba)
        img = bg
    gray = img.convert("L")
    w, h = gray.size
    px = gray.load()
    stride = (w + 7) // 8
    data = bytearray(stride * h)
    for y in range(h):
        for x in range(w):
            if px[x, y] >= threshold:
                data[y * stride + x // 8] |= 0x80 >> (x % 8)
    return w, h, data


def c_name(filename):
    base = os.path.splitext(os.path.basename(filename))[0]
    name = re.sub(r"[^0-9a-zA-Z_]", "_", base).lower()
    if name[0].isdigit():
        name = "_" + name
    return name


def main():
    ap = argparse.ArgumentParser(description="Convert 1-bit PNG sprites to a C header")
    ap.add_argument("input_dir")
    ap.add_argument("output_header")
    ap.add_argument("--threshold", type=int, default=128)
    args = ap.parse_args()

    files = sorted(f for f in os.listdir(args.input_dir) if f.lower().endswith(".png"))
    out = []
    out.append("#pragma once")
    out.append("")
    out.append("#include <stdint.h>")
    out.append("")
    out.append("typedef struct {")
    out.append("    uint8_t w;")
    out.append("    uint8_t h;")
    out.append("    const uint8_t *data;")
    out.append("} sprite_t;")
    out.append("")
    total = 0
    names = []
    for f in files:
        w, h, data = load_bits(os.path.join(args.input_dir, f), args.threshold)
        name = c_name(f)
        names.append(name)
        total += len(data)
        out.append("static const uint8_t spr_%s_bits[%d] = {" % (name, len(data)))
        line = []
        for i, b in enumerate(data):
            line.append("0x%02X" % b)
            if len(line) == 16:
                out.append("    " + ", ".join(line) + ",")
                line = []
        if line:
            out.append("    " + ", ".join(line) + ",")
        out.append("};")
        out.append("static const sprite_t SPR_%s = { %d, %d, spr_%s_bits };" % (name.upper(), w, h, name))
        out.append("")
    with open(args.output_header, "w", newline="\n") as fp:
        fp.write("\n".join(out) + "\n")
    print("%d sprites, %d bytes -> %s" % (len(names), total, args.output_header))


if __name__ == "__main__":
    main()
