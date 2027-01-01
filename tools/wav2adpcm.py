"""WAV（16-bit 單聲道）-> IMA ADPCM C 陣列。解碼器在 main/pet/adpcm.h。"""
import argparse
import os
import re
import wave
from array import array

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = open(os.path.join(HERE, "..", "main", "pet", "adpcm.h"), encoding="utf-8").read()
STEP = [int(v) for v in re.findall(r"\d+", re.search(r"ADPCM_STEP\[89\] = \{(.*?)\}", SRC, re.S).group(1))]
INDEX = [-1, -1, -1, -1, 2, 4, 6, 8]
assert len(STEP) == 89


def encode(samples):
    pred, idx, codes = 0, 0, []
    for s in samples:
        step = STEP[idx]
        d = s - pred
        code = 8 if d < 0 else 0
        d = abs(d)
        diff = step >> 3
        if d >= step:
            code |= 4
            d -= step
            diff += step
        if d >= step >> 1:
            code |= 2
            d -= step >> 1
            diff += step >> 1
        if d >= step >> 2:
            code |= 1
            diff += step >> 2
        pred = max(-32768, min(32767, pred - diff if code & 8 else pred + diff))
        idx = max(0, min(88, idx + INDEX[code & 7]))
        codes.append(code)
    if len(codes) & 1:
        codes.append(0)
    return bytes(codes[i] | codes[i + 1] << 4 for i in range(0, len(codes), 2))


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("output_header")
    ap.add_argument("wav")
    ap.add_argument("--name", required=True)
    a = ap.parse_args()
    with wave.open(a.wav, "rb") as w:
        if w.getnchannels() != 1 or w.getsampwidth() != 2 or w.getframerate() != 16000:
            raise SystemExit("need 16 kHz 16-bit mono WAV")
        samples = array("h", w.readframes(w.getnframes()))
    data = encode(samples)
    with open(a.output_header, "w", newline="\n") as fp:
        fp.write("#pragma once\n\n#include <stdint.h>\n\n#define ADPCM_%s_SAMPLES %d\n" % (a.name.upper(), len(samples)))
        fp.write("static const uint8_t adpcm_%s[%d] = {\n" % (a.name.lower(), len(data)))
        for i in range(0, len(data), 24):
            fp.write(",".join(str(b) for b in data[i:i + 24]) + ",\n")
        fp.write("};\n")
    print("%s: %.2f s, %d bytes" % (a.name, len(samples) / 16000, len(data)))


if __name__ == "__main__":
    main()
