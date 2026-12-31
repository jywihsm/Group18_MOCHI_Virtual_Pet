import math
import os
import random
import struct
import wave

RATE = 16000
OUT_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), "sounds")


def envelope(i, n, attack, release):
    a = int(attack * RATE)
    r = int(release * RATE)
    if i < a:
        return i / max(a, 1)
    if i > n - r:
        return max(0.0, (n - i) / max(r, 1))
    return 1.0


def voiced(f0_curve, duration, formants, vibrato=0.0, attack=0.01, release=0.05):
    n = int(duration * RATE)
    out = []
    phase = 0.0
    for i in range(n):
        t = i / n
        f0 = f0_curve(t) * (1.0 + vibrato * math.sin(2 * math.pi * 6 * i / RATE))
        phase += 2 * math.pi * f0 / RATE
        s = 0.0
        for k in range(1, 12):
            fk = f0 * k
            if fk > RATE / 2:
                break
            gain = 0.0
            for fc, bw, g in formants:
                gain += g / (1.0 + ((fk - fc) / bw) ** 2)
            s += gain * math.sin(k * phase) / k
        out.append(s * envelope(i, n, attack, release))
    return out


def noise_burst(duration, lowpass, seed):
    rnd = random.Random(seed)
    n = int(duration * RATE)
    out = []
    y = 0.0
    for i in range(n):
        x = rnd.uniform(-1, 1)
        y += lowpass * (x - y)
        out.append(y * envelope(i, n, 0.004, duration * 0.7))
    return out


def silence(duration):
    return [0.0] * int(duration * RATE)


def normalize(samples, peak=0.8):
    m = max(abs(s) for s in samples) or 1.0
    return [s * peak / m for s in samples]


def write_wav(name, samples):
    os.makedirs(OUT_DIR, exist_ok=True)
    path = os.path.join(OUT_DIR, name + ".wav")
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        frames = b"".join(struct.pack("<h", int(max(-1, min(1, s)) * 32767)) for s in samples)
        w.writeframes(frames)
    print("%-12s %5d samples  %.2f s" % (name, len(samples), len(samples) / RATE))


def main():
    vowel_i = [(300, 120, 1.0), (2300, 300, 0.6), (3000, 400, 0.3)]
    vowel_u = [(320, 100, 1.0), (800, 200, 0.5), (2200, 400, 0.15)]
    vowel_a = [(750, 150, 1.0), (1200, 200, 0.7), (2600, 400, 0.2)]

    happy = voiced(lambda t: 520 + 260 * t, 0.12, vowel_i, 0.0, 0.005, 0.03)
    happy += silence(0.03)
    happy += voiced(lambda t: 700 - 250 * t + 300 * t * t, 0.20, vowel_u, 0.02, 0.005, 0.08)
    write_wav("voice_happy", normalize(happy))

    sad = voiced(lambda t: 420 - 180 * t, 0.45, vowel_u, 0.03, 0.02, 0.15)
    write_wav("voice_sad", normalize(sad, 0.7))

    angry = voiced(lambda t: 180 + 40 * math.sin(t * 9), 0.30, vowel_a, 0.08, 0.01, 0.08)
    write_wav("voice_angry", normalize(angry, 0.85))

    munch = []
    for k in range(2):
        munch += noise_burst(0.07, 0.35, 10 + k)
        munch += silence(0.06)
    write_wav("munch", normalize(munch, 0.6))

    boing = []
    n = int(0.35 * RATE)
    phase = 0.0
    for i in range(n):
        t = i / n
        f = 180 + 420 * math.exp(-6 * t) * (1 + 0.5 * math.sin(2 * math.pi * 14 * t))
        phase += 2 * math.pi * f / RATE
        boing.append(math.sin(phase) * envelope(i, n, 0.003, 0.15))
    write_wav("boing", normalize(boing, 0.7))


if __name__ == "__main__":
    main()
