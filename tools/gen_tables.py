#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Loom's wavetables: each table is NFRAMES single-cycle frames of N samples, built additively from harmonic
spectra, and stored at NMIP band limits (harmonics 128, 64, ... 4) so high notes don't alias.
Writes wavetables.h (int16 tables in flash)."""
import math, sys

N, NFRAMES = 256, 8
MIPS = [128, 64, 32, 16, 8, 4]

def basic(f, h):          # sine -> triangle -> saw -> square across the frames
    t = f / (NFRAMES - 1) * 3.0
    sine = 1.0 if h == 1 else 0.0
    tri = (8 / math.pi**2) / h**2 * (-1) ** ((h - 1) // 2) if h % 2 else 0.0
    saw = 2 / (math.pi * h)
    sq = 4 / (math.pi * h) if h % 2 else 0.0
    shapes = [sine, tri, saw, sq]
    i = min(int(t), 2)
    u = t - i
    return shapes[i] * (1 - u) + shapes[i + 1] * u, 0.0

def pwm(f, h):            # pulse width 50 % -> 6 %
    w = 0.5 - 0.44 * f / (NFRAMES - 1)
    return 2 / (math.pi * h) * math.sin(math.pi * h * w), 0.0

def formant(f, h):        # a saw through a moving vocal-like formant pair
    c1 = 3 + f * 2.2
    c2 = 9 + f * 3.5
    g = math.exp(-((h - c1) / 2.2) ** 2) + 0.6 * math.exp(-((h - c2) / 3.5) ** 2) + 0.04
    return g / h ** 0.3, 0.0

def digi(f, h):           # sparse, bright spectra that open up
    keep = [1, 2, 3, 5, 8, 13, 21, 34, 55, 89]
    lim = 2 + f * 12
    if h in keep and h <= lim:
        return 1.0 / (1 + 0.15 * keep.index(h)), 0.0
    return 0.0, 0.0

def growl(f, h):          # a saw with a sweeping comb of notches
    d = 2.0 + f * 1.3
    return (2 / (math.pi * h)) * abs(math.cos(math.pi * h / d)), 0.0

def glass(f, h):          # odd harmonics with a bell-like tilt, more upper partials per frame
    if h % 2 == 0 and h > 2:
        return 0.0, 0.0
    tilt = 1.6 - f * 0.17
    return 1.0 / h ** tilt * (1.0 if h < 6 + f * 6 else 0.25), math.pi / 3 * h

# --- softer tables for pads, keys and bells ---
VOWELS = [(300, 870, 2240), (400, 800, 2600), (530, 1000, 2500), (660, 1100, 2400),   # oo, o, aw, ah
          (730, 1090, 2440), (530, 1840, 2480), (390, 1990, 2550), (270, 2290, 3010)]  # a, eh, ih, ee

def choir(f, h):          # a soft voice moving through vowels (formants placed for a note near C4)
    f1, f2, f3 = VOWELS[f]
    hz = 262.0 * h
    g = (math.exp(-((hz - f1) / 110.0) ** 2) + 0.5 * math.exp(-((hz - f2) / 160.0) ** 2)
         + 0.25 * math.exp(-((hz - f3) / 220.0) ** 2))
    return (g + 0.02) / h ** 0.8, 0.0

DRAWBARS = [  # drawbar levels 0..8 for harmonics 1, 2, 3, 4, 6, 8, 10, 12, 16 (and the sub-octave left out)
    [8, 0, 0, 0, 0, 0, 0, 0, 0], [8, 8, 0, 0, 0, 0, 0, 0, 0], [8, 6, 8, 0, 0, 0, 0, 0, 0], [8, 8, 8, 4, 0, 0, 0, 0, 0],
    [6, 8, 4, 6, 3, 2, 0, 0, 0], [8, 8, 8, 8, 4, 4, 2, 0, 0], [8, 4, 6, 4, 6, 4, 4, 3, 2], [8, 8, 8, 8, 8, 8, 6, 6, 6]]
DB_H = [1, 2, 3, 4, 6, 8, 10, 12, 16]

def organ(f, h):          # drawbar registrations, from a flute to full
    if h in DB_H:
        lv = DRAWBARS[f][DB_H.index(h)]
        return (10 ** ((lv - 8) * 3 / 20.0) if lv else 0.0), 0.0
    return 0.0, 0.0

def bowed(f, h):          # a bowed string: a saw with body resonances, the bow pressing harder across the frames
    tilt = 1.6 - f * 0.08
    body = 1.0 + 0.8 * math.exp(-((h - 3) / 1.5) ** 2) + 0.5 * math.exp(-((h - 9) / 3.0) ** 2)
    return body / h ** tilt * (0.7 if h % 2 == 0 else 1.0), 0.0

def tine(f, h):           # an electric-piano tine: the fundamental, a bright cluster that fades across the frames
    base = 1.0 / h ** 2.2
    cl = (1.0 - f / (NFRAMES - 1)) * 0.5 * math.exp(-((h - 7) / 1.8) ** 2)
    hi = (1.0 - f / (NFRAMES - 1)) * 0.2 * math.exp(-((h - 14) / 2.5) ** 2)
    return base + cl + hi, 0.0

def soft(f, h):           # sine, then a gentle octave, fifth and hollow odd harmonics
    sets = [{1: 1}, {1: 1, 2: 0.3}, {1: 1, 2: 0.25, 3: 0.2}, {1: 1, 3: 0.33, 5: 0.12},
            {1: 1, 2: 0.5, 4: 0.25}, {1: 1, 3: 0.5, 5: 0.3, 7: 0.15}, {1: 1, 2: 0.4, 3: 0.3, 5: 0.15, 8: 0.08},
            {1: 0.6, 2: 0.6, 3: 0.4, 4: 0.3, 6: 0.15}]
    return sets[f].get(h, 0.0), 0.0

def halo(f, h):           # airy: scattered upper partials, different in each frame, so moving through them shimmers
    import random
    r = random.Random(1000 * f + h)
    band = math.exp(-((math.log2(h) - (2.5 + f * 0.45)) / 1.1) ** 2)
    return (0.6 if h == 1 else 0.0) + band * r.uniform(0.2, 1.0) * 0.5, r.uniform(0, 2 * math.pi)

def brass(f, h):          # a horn opening up: the brighter it blows, the more harmonics come through
    bright = 1.5 + f * 0.9
    return math.exp(-(h - 1) / bright) * (1.0 + 0.4 * math.exp(-((h - 4) / 2.0) ** 2)), 0.0

def reed(f, h):           # a clarinet-like reed: odd harmonics, the even ones creeping in across the frames
    ev = f / (NFRAMES - 1) * 0.5
    return (1.0 if h % 2 else ev) / h ** 1.1 * math.exp(-h / (10 + f * 4)), 0.0

def warm(f, h):           # a saw through a gentle, slowly opening low-pass: tape-warm
    fc = 2.0 + f * 2.5
    return (2 / (math.pi * h)) / math.sqrt(1 + (h / fc) ** 4), 0.0

def chime(f, h):          # sparse partials at 3, 6, 10, 15, 21 over the fundamental, dimming across the frames
    tri = [3, 6, 10, 15, 21, 28]
    if h == 1:
        return 1.0, 0.0
    if h in tri:
        return (0.7 - 0.08 * f) / (1 + tri.index(h)) ** 0.6, 0.3 * h
    return 0.0, 0.0

TABLES = [("BASIC", basic), ("PWM", pwm), ("VOCAL", formant), ("DIGI", digi), ("GROWL", growl), ("GLASS", glass),
          ("CHOIR", choir), ("ORGAN", organ), ("BOWED", bowed), ("TINE", tine), ("SOFT", soft), ("HALO", halo),
          ("BRASS", brass), ("REED", reed), ("WARM", warm), ("CHIME", chime)]

def frame(fn, f, hmax):
    s = [0.0] * N
    for h in range(1, hmax + 1):
        a, ph = fn(f, h)
        if a == 0.0:
            continue
        for i in range(N):
            s[i] += a * math.sin(2 * math.pi * h * i / N + ph)
    return s

def main(out):
    lines = ["/* generated by tools/gen_tables.py: do not edit */",
             "#define WT_N %d" % N, "#define WT_FRAMES %d" % NFRAMES, "#define WT_MIPS %d" % len(MIPS),
             "#define WT_TABLES %d" % len(TABLES),
             "static const uint8_t WT_MIP_H[WT_MIPS] = {%s};" % ", ".join(map(str, MIPS)),
             "static const char *const WT_NAME[WT_TABLES] = {%s};" % ", ".join('"%s"' % n for n, _ in TABLES),
             "static const int16_t WT[WT_TABLES][WT_MIPS][WT_FRAMES][WT_N] = {"]
    for name, fn in TABLES:
        full = [frame(fn, f, MIPS[0]) for f in range(NFRAMES)]
        peaks = [max(1e-9, max(abs(x) for x in fr)) for fr in full]
        lines.append(" {")
        for hmax in MIPS:
            lines.append("  {")
            for f in range(NFRAMES):
                fr = frame(fn, f, hmax)
                v = [max(-32767, min(32767, round(x / peaks[f] * 32000))) for x in fr]
                lines.append("   {" + ",".join(map(str, v)) + "},")
            lines.append("  },")
        lines.append(" },")
    lines.append("};")
    open(out, "w").write("\n".join(lines) + "\n")

if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else "wavetables.h")
