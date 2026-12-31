import argparse
import os
import re
import struct
import wave


def read_wav(path):
    with wave.open(path, "rb") as w:
        ch = w.getnchannels()
        width = w.getsampwidth()
        rate = w.getframerate()
        raw = w.readframes(w.getnframes())
    if width == 2:
        vals = list(struct.unpack("<%dh" % (len(raw) // 2), raw))
    elif width == 1:
        vals = [(b - 128) << 8 for b in raw]
    elif width == 3:
        vals = []
        for i in range(0, len(raw), 3):
            v = int.from_bytes(raw[i:i + 3], "little", signed=True)
            vals.append(v >> 8)
    else:
        raise ValueError("unsupported sample width %d" % width)
    mono = []
    for i in range(0, len(vals), ch):
        mono.append(sum(vals[i:i + ch]) / ch)
    return mono, rate


def resample(samples, src_rate, dst_rate):
    if src_rate == dst_rate:
        return samples
    n = int(len(samples) * dst_rate / src_rate)
    out = []
    for i in range(n):
        pos = i * src_rate / dst_rate
        j = int(pos)
        frac = pos - j
        a = samples[j]
        b = samples[min(j + 1, len(samples) - 1)]
        out.append(a + (b - a) * frac)
    return out


def c_name(path):
    base = os.path.splitext(os.path.basename(path))[0]
    return re.sub(r"[^0-9a-zA-Z_]", "_", base).lower()


def main():
    ap = argparse.ArgumentParser(description="Convert WAV files to 16-bit mono PCM C arrays")
    ap.add_argument("output_header")
    ap.add_argument("wavs", nargs="+")
    ap.add_argument("--rate", type=int, default=16000)
    args = ap.parse_args()

    out = ["#pragma once", "", "#include <stdint.h>", "", "#define PCM_SAMPLE_RATE %d" % args.rate, ""]
    total = 0
    for path in args.wavs:
        samples, rate = read_wav(path)
        samples = resample(samples, rate, args.rate)
        ints = [max(-32768, min(32767, int(round(s)))) for s in samples]
        name = c_name(path)
        total += len(ints) * 2
        out.append("static const int16_t pcm_%s[%d] = {" % (name, len(ints)))
        for i in range(0, len(ints), 12):
            out.append("    " + ", ".join(str(v) for v in ints[i:i + 12]) + ",")
        out.append("};")
        out.append("#define PCM_%s_LEN %d" % (name.upper(), len(ints)))
        out.append("")
    with open(args.output_header, "w", newline="\n") as fp:
        fp.write("\n".join(out) + "\n")
    print("%d files, %d bytes -> %s" % (len(args.wavs), total, args.output_header))


if __name__ == "__main__":
    main()
