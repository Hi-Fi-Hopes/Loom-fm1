#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""(0.21) 40 sounds built on the 0.19.9 effects (insert slots, REVERSE / TAPE / DUB / STEREO delays, SPRING and GATED
reverbs), each in the place of a preset that sounded too like another one (found by rendering every preset with the
same chord and comparing spectrum, envelope, movement and the settings themselves; tools outside the repository).
A replaced preset keeps its number, so program changes, favourites and saved sounds keep pointing where they did;
each new sound is close to the bank it sits in (keys where keys were, bells where bells were).

NEW[index] = (name, sound): pv.py's short keys from the defaults. loom_presets.py takes the ones under 128 (Loom's
places), more_presets.py and this file's header (weft/new_presets.h, NEWP_<index> rows that app.c's FACTORY uses in
the places they replace) the rest. LEVEL: AMP LEVEL, measured so each sits at its bank's loudness. Run from the
repository's root (after it, loom_presets.py and more_presets.py)."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from pv import sound_pairs

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

def S(**kw): return kw
def vib(rate=72, depth=3, dly=50, fade=60, n=1):
    return {"l%d" % n: ("SINE", rate, "PITCH", depth), "l%ddly" % n: dly, "l%dfade" % n: fade}

KEYS = (0, 92, 30, 85)        # an electric piano's envelope
PLUCK = (0, 80, 0, 80)
BELL = (0, 100, 0, 100)
PAD = (90, 95, 120, 100)

# slot knobs, for reading: RESO PITCH 0 C2, 32 C3, 50 G3, 64 C4; CHORD 0 OCT, 16 FIFTHS, 32 MAJOR, 48 MINOR, 64 SUS4,
# 80 MAJ7, 96 MIN7, 112 CLUSTER. SLICER PATTERN 8 a step (0 on-off, 8 3+1, 16 2+2, 24 4+4, 32 3-3-2 ...), RATE 0 1/4,
# 32 1/8, 50 1/8T, 70 1/16, 95 1/16T. SHIFT 64 none, 66 +1 Hz, 70 +9 Hz, 58 -9 Hz, 80 +64 Hz
NEW = {
    # PADS 4
    52: ("SLICED HALO", S(t1="HALO", p1=70, t2="CHOIR", p2=40, o2=60, fenv=0, cut=82, e1=PAD, chm="ENSEMBLE", ch=50,
                          x1=("SLICER", 16, 32, 70, 70), rvtype="CLOUD", rv=70, rvs=100)),
    # KEYS
    65: ("SPRING RHODES", S(t1="TINE", p1=30, t2="SOFT", p2=20, o2=45, cut=74, fenv=20, fvel=40, e1=KEYS,
                            e2=(0, 80, 20, 70), x1=("DRIVE", 35, 70, 10, 70), chm="CHORUS", ch=45,
                            rvtype="SPRING", rv=45, rvs=60)),
    69: ("REVERSE KEYS", S(t1="WARM", p1=50, t2="TINE", p2=40, o2=60, cut=70, fenv=15, e1=KEYS, dl=60, dlt=4, dlf=55,
                           dlm="REVERSE", rvtype="HALL", rv=55, rvs=95)),
    74: ("COMB MALLET", S(t1="CHIME", p1=40, t2="SOFT", p2=0, o2=40, cut=90, fenv=0, e1=PLUCK,
                          x1=("RESO", 32, 80, 48, 60), rvtype="PLATE", rv=50)),
    78: ("DUB KEYS", S(t1="TINE", p1=60, t2="HOLLOW", p2=40, o2=50, cut=68, fenv=20, e1=KEYS,
                       x1=("HP", 45, 20, 0, 127), dl=55, dlt=3, dlf=105, dlm="DUB", rvtype="ROOM", rv=35)),
    # BELLS
    82: ("SHIFTED BELLS", S(t1="CHIME", p1=70, t2="GLASS", p2=50, semi2=12, o2=45, cut=100, fenv=0, e1=BELL,
                            x1=("SHIFT", 66, 80, 60, 55), rvtype="CATHEDRAL", rv=75, rvs=105)),
    # LEADS
    96: ("TAPE FLUTE", S(t1="FLUTE", p1=20, o2=0, nz=35, ncol=50, cut=70, fenv=0, flut=40, sat=30, vm="LEGATO", glide=25, voices=1,
                         e1=(40, 95, 118, 70), dl=45, dlt=3, dlf=60, dlm="TAPE", wow=30, rvtype="HALL", rv=45,
                         **vib(72, 3, 55, 60))),
    97: ("DOUBLED WHISTLE", S(t1="SOFT", p1=0, semi1=12, o2=0, cut=95, fenv=0, vm="LEGATO", glide=30, voices=1,
                              e1=(35, 95, 118, 70), x1=("DOUBLER", 60, 70, 110, 90), dl=35, dlt=4, dlm="STEREO",
                              rvtype="PLATE", rv=45, **vib(75, 2, 60, 60))),
    99: ("WAH SAW LEAD", S(t1="BASIC", p1=127, t2="BASIC", p2=127, fine2=-10, o2=70, cut=90, fenv=0, vm="MONO",
                           glide=20, voices=1, e1=(5, 95, 110, 60), x1=("WAH", 80, 75, 90, 127), dl=35, dlt=3,
                           dlm="PING", rvtype="ROOM", rv=35)),
    # DRONES
    119: ("RESONANT DRONE", S(t1="SOFT", p1=60, o1=90, o2=0, o3=70, nz=90, ncol=40, drv=30, cut=85, fenv=0,
                              e1=(100, 95, 127, 110), x1=("RESO", 37, 110, 16, 90), x2=("LP", 88, 30, 40, 127), rvtype="CATHEDRAL", rv=70,
                              rvs=110)),
    127: ("FREQ SPIRAL", S(t1="HALO", p1=60, t2="CHOIR", p2=50, o2=60, cut=80, fenv=0, e1=(100, 95, 127, 110),
                           x1=("SHIFT", 67, 100, 50, 70), rvtype="CLOUD", rv=75, rvs=105)),
    # CHAPMANIA
    131: ("WORN CASSETTE", S(t1="TINE", p1=40, t2="WARM", p2=30, o2=50, cut=66, fenv=10, e1=KEYS, wow=60, flut=50,
                             sat=40, x1=("COMP", 70, 50, 55, 127), dl=40, dlt=4, dlm="TAPE", rvtype="ROOM", rv=35)),
    136: ("FOLDED GLASS", S(t1="GLASS", p1=80, t2="CHIME", p2=40, semi2=12, o2=40, cut=100, fenv=0, e1=BELL,
                            x1=("FOLD", 55, 64, 90, 90), rvtype="SPRING", rv=55, rvs=70)),
    160: ("NYLON ECHOES", S(t1="TINE", p1=10, t2="SOFT", p2=60, semi2=12, o2=40, cut=70, fenv=30, fvel=40,
                            e1=(0, 95, 0, 90), e2=(0, 60, 0, 60), dl=55, dlt=4, dlf=50, dlm="REVERSE", rvtype="HALL", rv=55)),
    163: ("DULCIMER SPRING", S(t1="CHIME", p1=60, t2="TINE", p2=70, fine2=9, o2=60, cut=90, fenv=15, e1=PLUCK,
                               x1=("DOUBLER", 30, 40, 90, 60), rvtype="SPRING", rv=60, rvs=75)),
    165: ("HANDPAN RINGS", S(t1="HALO", p1=40, o1=127, t2="SOFT", p2=0, o2=60, drv=30, cut=80, fenv=10,
                             e1=(0, 95, 0, 95), x1=("RESO", 45, 90, 64, 70), rvtype="CLOUD", rv=70, rvs=100)),
    169: ("BREATH COMBS", S(o1=20, o2=0, nz=127, ncol=50, cut=90, fenv=0, e1=(95, 95, 120, 105),
                            x1=("RESO", 32, 118, 80, 110), l1=("DRIFT", 30, "NOISE", 30), rvtype="CATHEDRAL", rv=75)),
    170: ("KALIMBA DUB", S(t1="CHIME", p1=20, t2="SOFT", p2=10, semi2=12, o2=30, cut=85, fenv=0, e1=PLUCK, dl=55,
                           dlt=2, dlf=100, dlm="DUB", rvtype="ROOM", rv=40)),
    173: ("GATED BELLS", S(t1="CHIME", p1=90, t2="GLASS", p2=70, semi2=12, o2=40, cut=100, fenv=0, e1=BELL, arp=1,
                           amode="RANDOM", adiv=3, aoct=2, agate=50, rvtype="GATED", rv=90, rvs=40)),
    177: ("SAW RIVER", S(t1=19, p1=80, o2=0, cut=70, fenv=0, e1=PAD, x1=("LP", 75, 45, 30, 127),
                         x2=("DOUBLER", 45, 60, 110, 70), rvtype="CATHEDRAL", rv=70, rvs=110)),
    178: ("DRIVEN BRASS", S(t1="BRASS", p1=80, t2="BRASS", p2=60, fine2=-8, o2=70, cut=65, fenv=25,
                            e2=(40, 90, 60, 80), e1=(45, 95, 115, 80), x1=("DRIVE", 60, 60, 30, 110),
                            x2=("LP", 85, 20, 0, 127), rvtype="HALL", rv=45)),
    181: ("CHIP SLICER", S(t1="DIGI", p1=30, t2="DIGI", p2=60, semi2=12, o2=40, cut=95, fenv=0, e1=PAD,
                           x1=("SLICER", 40, 70, 10, 127), dl=40, dlt=2, dlm="PING", rvtype="HALL", rv=45)),
    185: ("RING TINES", S(t1="TINE", p1=50, o1=127, o2=0, drv=25, cut=80, fenv=15, e1=KEYS, x1=("RING", 45, 30, 40, 35),
                          chm="CHORUS", ch=40, rvtype="PLATE", rv=50)),
    186: ("DUSTY SPRING", S(t1="TINE", p1=20, t2="WARM", p2=50, o2=50, cut=64, fenv=10, e1=KEYS, bits=45, dec=20,
                            x1=("COMP", 60, 60, 60, 127), rvtype="SPRING", rv=50, rvs=65)),
    191: ("WOOD RESONANCE", S(t1="SOFT", p1=60, t2="CHIME", p2=10, o2=40, cut=75, fenv=20, e1=(0, 75, 0, 75),
                              x1=("RESO", 32, 60, 0, 60), rvtype="CHAMBER", rv=45)),
    200: ("REVERSE RAIN", S(t1="GLASS", p1=90, t2="CHIME", p2=60, semi2=24, o2=50, cut=95, fenv=0, e1=PLUCK, arp=1,
                            amode="RANDOM", adiv=3, aoct=2, agate=50, dl=60, dlt=4, dlf=60, dlm="REVERSE",
                            rvtype="CLOUD", rv=70)),
    209: ("WAH ORGAN", S(t1="ORGAN", p1=60, t2="ORGAN", p2=30, semi2=12, o2=50, cut=85, fenv=0, e1=(30, 90, 120, 70),
                         x1=("WAH", 50, 60, 70, 100), x2=("DOUBLER", 35, 50, 100, 60), rvtype="CHAMBER", rv=45)),
    211: ("SHIFTING CHOIR", S(t1="CHOIR", p1=70, t2="VOCAL", p2=40, o2=60, cut=78, fenv=0, e1=PAD,
                              x1=("SHIFT", 62, 60, 100, 60), rvtype="CATHEDRAL", rv=75, rvs=110)),
    # STRINGS
    225: ("TAPE CELLOS", S(t1="BOWED", p1=80, t2="BOWED", p2=50, fine2=-9, o2=80, ft="LP24", cut=60, fenv=0,
                           e1=(80, 95, 120, 95), wow=45, x1=("COMP", 50, 40, 40, 127), dl=35, dlt=4, dlm="TAPE",
                           rvtype="HALL", rv=55, **vib(70, 2, 60, 60))),
    234: ("SLICED STRINGS", S(t1="BOWED", p1=70, t2="BOWED", p2=40, semi2=12, o2=55, ft="LP24", cut=72, fkey=80,
                              fenv=0, e1=(60, 95, 118, 90), x1=("SLICER", 32, 50, 40, 100), chm="ENSEMBLE", ch=50,
                              rvtype="HALL", rv=60)),
    # TEXTURES
    246: ("DUB UNDERTOW", S(t1="WARM", p1=60, t2="GROWL", p2=30, semi2=-12, o2=50, cut=55, fenv=0,
                            e1=(90, 95, 120, 110), l1=("SINE", 20, "CUT1", 20), dl=60, dlt=6, dlf=115, dlm="DUB",
                            rvtype="DARK", rv=70)),
    # KEYS 2
    263: ("SPRING HARMONIUM", S(t1="REED", p1=60, t2="ORGAN", p2=40, o2=60, cut=75, fenv=0, e1=(25, 90, 118, 60),
                                x1=("DRIVE", 25, 60, 20, 60), rvtype="SPRING", rv=50, rvs=70)),
    265: ("REVERSE GRAND", S(t1="TINE", p1=80, t2="SOFT", p2=40, semi2=12, o2=40, cut=78, fenv=20, fvel=40,
                             e1=(0, 105, 10, 95), dl=50, dlt=6, dlf=50, dlm="REVERSE", rvtype="CATHEDRAL", rv=65)),
    267: ("HARP DOUBLER", S(t1="SOFT", p1=70, t2="GLASS", p2=30, semi2=12, o2=40, cut=85, fenv=10, e1=PLUCK, arp=1,
                            amode="UP", adiv=3, aoct=2, agate=60, x1=("DOUBLER", 40, 60, 120, 80), dl=40, dlt=4,
                            dlm="STEREO", rvtype="HALL", rv=60)),
    270: ("RUSTED PIANO", S(t1="TINE", p1=90, t2="CHIME", p2=50, semi2=7, o2=40, cut=80, fenv=15, e1=(0, 90, 0, 80),
                            x1=("FOLD", 35, 50, 70, 60), x2=("RING", 70, 0, 30, 25), rvtype="SPRING", rv=50)),
    # BELLS 2
    278: ("GATED CARILLON", S(t1="CHIME", p1=100, t2="CHIME", p2=60, semi2=-12, o2=60, cut=95, fenv=0, e1=BELL,
                              rvtype="GATED", rv=100, rvs=60, dl=30, dlt=4, dlm="PING")),
    280: ("GAMELAN SHIFT", S(t1="SPECTRA", p1=50, t2="HOLLOW", p2=60, semi2=7, o2=50, cut=95, fenv=0, e1=BELL,
                             x1=("SHIFT", 72, 30, 100, 60), dl=40, dlt=5, dlm="PING", rvtype="HALL", rv=60)),
    # LEADS 2
    297: ("DOUBLED GLASS", S(t1="GLASS", p1=70, t2="SOFT", p2=0, semi2=12, o2=40, cut=95, fenv=0, vm="LEGATO",
                             glide=25, voices=1, e1=(20, 95, 110, 75), x1=("DOUBLER", 50, 60, 110, 90), dl=40, dlt=4,
                             dlm="TAPE", rvtype="PLATE", rv=55)),
    # PULSES
    334: ("SLICER PULSE", S(t1="SOFT", p1=70, t2="HALO", p2=50, o2=60, cut=80, fenv=0, e1=PAD,
                            x1=("SLICER", 88, 70, 20, 127), dl=35, dlt=2, dlm="PING", rvtype="HALL", rv=55)),
    335: ("DUB STABS", S(t1="TINE", p1=60, o1=127, t2="WARM", p2=50, semi2=12, o2=60, cut=75, fenv=30,
                         e2=(0, 60, 0, 50), e1=(0, 78, 0, 60), x1=("HP", 25, 20, 0, 127), dl=60, dlt=3, dlf=100, dlm="DUB",
                         rvtype="ROOM", rv=35)),
}

LEVEL = {"SLICED HALO": 127, "SPRING RHODES": 93, "REVERSE KEYS": 78, "COMB MALLET": 127, "DUB KEYS": 127, "SHIFTED BELLS": 111, "TAPE FLUTE": 39, "DOUBLED WHISTLE": 49, "WAH SAW LEAD": 30, "RESONANT DRONE": 127, "FREQ SPIRAL": 127, "WORN CASSETTE": 63, "FOLDED GLASS": 56, "NYLON ECHOES": 115, "DULCIMER SPRING": 82, "HANDPAN RINGS": 127, "BREATH COMBS": 127, "KALIMBA DUB": 127, "GATED BELLS": 45, "SAW RIVER": 115, "DRIVEN BRASS": 76, "CHIP SLICER": 84, "RING TINES": 127, "DUSTY SPRING": 127, "WOOD RESONANCE": 127, "REVERSE RAIN": 97, "WAH ORGAN": 84, "SHIFTING CHOIR": 127, "TAPE CELLOS": 91, "SLICED STRINGS": 80, "DUB UNDERTOW": 96, "SPRING HARMONIUM": 49, "REVERSE GRAND": 83, "HARP DOUBLER": 76, "RUSTED PIANO": 111, "GATED CARILLON": 88, "GAMELAN SHIFT": 127, "DOUBLED GLASS": 57, "SLICER PULSE": 75, "DUB STABS": 113}   # name: AMP LEVEL (measured; 100 where none)


def pairs(i):
    name, s = NEW[i]
    p = sound_pairs(s)
    if name in LEVEL:
        p.append(("P_AMP_LVL", str(LEVEL[name])))
    return name, p


def main():
    out = ["/* generated by weft/tools/new_presets.py: do not edit */",
           "/* (0.21) FACTORY rows for the places whose sound was replaced (NEWP_<preset number>) */"]
    for i in sorted(NEW):
        name, p = pairs(i)
        assert len(name) <= 16, name
        if i < 128:
            continue                     # (Loom's places: loom_presets.py)
        assert len(p) <= 31, (name, len(p))
        out.append('#define NEWP_%d {"%s", {%s, END}}' % (i, name, ", ".join("%s, %s" % kv for kv in p)))
    out.append("")
    open(os.path.join(ROOT, "weft", "new_presets.h"), "w").write("\n".join(out))
    names = [NEW[i][0] for i in NEW]
    assert len(set(names)) == len(names)
    print("%d sounds" % len(NEW))


if __name__ == "__main__":
    main()
