#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""(0.19.7) Chapmania's second 128 factory sounds, 8 banks of 16: writes weft/more_presets.h (FACTORY's rows after
the first 96, and the banks' names). Each sound is the defaults with the values named changed (pv.py's short keys),
at most 31 of them (factory_t's set[64]). LEVEL (at the end) sets each one's AMP LEVEL so the banks sit at the
same loudness; tools outside the repository measured it. Run from the repository's root."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from pv import sound_pairs
import new_presets

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

# envelopes (attack, decay, sustain, release) and LFOs (shape, rate, dest, depth) used a lot
def vib(rate=72, depth=3, dly=50, fade=60, n=1):   # a vibrato that comes in after the note starts
    return {"l%d" % n: ("SINE", rate, "PITCH", depth), "l%ddly" % n: dly, "l%dfade" % n: fade}

def S(**kw): return kw

BANKS = []

BANKS.append(("STRINGS", [
    ("SOLO VIOLA", S(t1="BOWED", p1=60, o2=0, ft="LP24", cut=72, fkey=90, res=15, fenv=0, e1=(75, 95, 118, 80),
                     eqm=14, eqf=55, rvtype="CHAMBER", rv=40, rvs=55, drift=15, **vib(75, 3, 45, 55))),
    ("CELLO SECTION", S(t1="BOWED", p1=80, t2="BOWED", p2=50, fine2=-9, o2=85, o3=25, ft="LP24", cut=62, fkey=70,
                        fenv=0, e1=(88, 95, 120, 95), chm="ENSEMBLE", ch=60, rvtype="HALL", rv=60, rvs=95,
                        **vib(70, 2, 60, 60))),
    ("FLAUTANDO", S(t1="SOFT", p1=50, t2="BOWED", p2=20, o2=70, nz=15, ncol=60, ft="LP24", cut=55, fenv=0,
                    e1=(95, 95, 115, 100), chm="ENSEMBLE", ch=50, rvtype="CLOUD", rv=70, rvs=105, drift=20)),
    ("PONTICELLO", S(t1="BOWED", p1=127, t2="GLASS", p2=90, semi2=12, o2=40, ft="HP", cut=40, res=25, fenv=0,
                     l1=("SH", 85, "O1_POS", 15), m1="FOLD", a1=15, e1=(60, 95, 115, 80), rvtype="PLATE", rv=50,
                     chm="ENSEMBLE", ch=40)),
    ("HARMONICS", S(t1="HALO", p1=90, semi1=12, t2="SOFT", p2=10, semi2=19, o2=35, cut=100, fenv=0,
                    e1=(90, 95, 115, 105), shim=50, rvtype="CATHEDRAL", rv=80, rvs=115, l1=("SINE", 60, "PITCH", 1))),
    ("PIZZ HALL", S(t1="BOWED", p1=40, t2="BOWED", p2=70, fine2=8, o2=60, ft="LP24", cut=50, fenv=30, fvel=40,
                    e1=(0, 70, 0, 75), e2=(0, 55, 0, 60), dl=25, dlt=3, dlm="PING", rvtype="HALL", rv=55)),
    ("CON SORDINO", S(t1="BOWED", p1=30, t2="REED", p2=30, o2=50, ft="LP24", cut=58, res=10, fenv=0,
                      e1=(85, 95, 118, 90), eqh=-14, chm="ENSEMBLE", ch=55, rvtype="ROOM", rv=35, **vib(65, 2, 70, 70))),
    ("SLOW CRESCENDO", S(t1="BOWED", p1=90, t2="BRASS", p2=30, o2=50, ft="LP24", cut=40, fenv=30,
                         e2=(115, 120, 110, 100), e1=(118, 100, 120, 100), chm="ENSEMBLE", ch=50, rvtype="HALL",
                         rv=70, rvs=110)),
    ("FROZEN BOWS", S(t1="BOWED", p1=70, t2="GLASS", p2=50, semi2=12, o2=40, ft="LP24", cut=70, fenv=0,
                      e1=(100, 95, 115, 118), rvtype="INFINITE", rv=60, shim=30, l1=("DRIFT", 15, "O1_POS", 40))),
    ("TAPE STRINGS", S(t1="BOWED", p1=55, t2="CHOIR", p2=30, o2=40, cut=70, fenv=0, e1=(30, 90, 115, 60),
                       wow=50, flut=35, sat=40, eqh=-12, eql=-10, rvtype="ROOM", rv=30)),
    ("OCTAVE STRINGS", S(t1="BOWED", p1=70, t2="BOWED", p2=30, semi2=12, o2=60, ft="LP24", cut=74, fkey=80,
                         fenv=0, e1=(70, 95, 118, 92), chm="CHORUS", ch=50, rvtype="HALL", rv=60)),
    ("BOWED GLASS", S(t1="GLASS", p1=60, t2="BOWED", p2=60, o2=80, cut=78, fenv=0, e1=(105, 95, 115, 110),
                      l1=("TRI", 15, "O2_POS", 50), rvtype="CLOUD", rv=80, shim=25)),
    ("COL LEGNO", S(t1="BOWED", p1=100, o1=127, t2="TINE", p2=40, semi2=12, o2=40, cut=85, res=15, fenv=45,
                    drv=30, e1=(0, 80, 0, 60), e2=(0, 40, 0, 40), nz=30, ncol=100, rvtype="CHAMBER", rv=40)),
    ("SPICCATO ARP", S(t1="BOWED", p1=80, t2="BOWED", p2=40, fine2=6, ft="LP24", cut=66, fenv=20, e1=(5, 60, 30, 40),
                       e2=(0, 50, 0, 40), arp=1, amode="UP", adiv=3, aoct=1, agate=45, dl=25, dlt=3, dlm="PING",
                       rvtype="HALL", rv=45)),
    ("SILVER STRINGS", S(t1="BASIC", p1=90, t2="BASIC", p2=90, fine2=14, o2=90, m1="PWM", a1=20, ft="LP24", cut=82,
                         fenv=10, e1=(65, 95, 118, 95), chm="ENSEMBLE", ch=90, shim=20, rvtype="HALL", rv=65)),
    ("ELEGY FIFTHS", S(t1="BOWED", p1=60, t2="BOWED", p2=80, semi2=7, o2=60, ft="LP24", cut=60, fenv=0,
                       e1=(100, 95, 118, 110), rvtype="DARK", rv=75, rvs=110, **vib(68, 2, 80, 70))),
]))

BANKS.append(("TEXTURES", [
    ("GLASS LUNG", S(t1="AIR", p1=60, t2="GLASS", p2=40, o2=60, nz=20, ncol=70, fenv=0, cut=84,
                     e1=(95, 95, 115, 105), l2=("SINE", 16, "LEVEL", 50), rvtype="CLOUD", rv=75)),
    ("REVERSE BLOOM", S(t1="WARM", p1=70, t2="HALO", p2=50, semi2=12, o2=50, fenv=0, cut=82,
                        e1=(110, 95, 127, 40), rvtype="BLOOM", rv=85, dl=30, dlt=6, dlm="DIFFUSE")),
    ("DUCKING TIDE", S(t1="SOFT", p1=80, t2="WARM", p2=40, o2=70, fenv=0, cut=76, e1=(70, 95, 120, 95),
                       mo="PULSE", mor=45, mod=80, rvtype="HALL", rv=55)),
    ("GRAIN CLOUD", S(t1="DIGI", p1=50, t2="CHOIR", p2=60, o2=70, fenv=0, cut=88, e1=(85, 95, 115, 105),
                      l1=("SH", 95, "O1_POS", 60), l2=("SH", 90, "O2_POS", 60), dl=40, dlt=0, dlf=55,
                      dlm="DIFFUSE", rvtype="CLOUD", rv=80)),
    ("VOWEL SHIFT", S(t1="VOCAL", p1=40, t2="VOCAL", p2=80, fine2=-8, cut=90, res=30, fenv=0, drv=40, o2=100,
                      e1=(80, 95, 115, 95), l1=("TRI", 20, "O1_POS", 120), l2=("TRI", 20, "CUT1", 20), rvtype="ROOM",
                      rv=40)),
    ("HOLLOW SKY", S(t1="HOLLOW", p1=60, t2="SOFT", p2=30, semi2=12, o2=40, ft="NOTCH", cut=70, res=40, fenv=0,
                     flfo=40, l1=("SINE", 12, "NONE", 0), e1=(95, 95, 115, 105), rvtype="PLATE", rv=75)),
    ("UNDERCURRENT", S(t1="SOFT", p1=30, t2="WARM", p2=20, semi2=-12, o2=60, o3=80, ft="LP24", cut=45, fenv=0,
                       e1=(100, 95, 120, 110), rvtype="DARK", rv=60, l2=("SINE", 8, "CUT1", 15))),
    ("CRYSTAL VEIL", S(t1="GLASS", p1=110, t2="CHIME", p2=50, semi2=24, o2=30, f2t="HP", f2cut=40, fenv=0, cut=110,
                       e1=(90, 95, 115, 110), shim=80, rvtype="CLOUD", rv=85)),
    ("RING HALO", S(t1="HALO", p1=50, t2="SOFT", p2=20, semi2=7, o2=30, ring=90, fenv=0, cut=86,
                    e1=(90, 95, 115, 105), rvtype="BLOOM", rv=75, chm="ENSEMBLE", ch=40)),
    ("PHASE GARDEN", S(t1="BASIC", p1=70, t2="PWM", p2=50, fine2=10, o2=80, fenv=0, cut=72, e1=(85, 95, 118, 100),
                       ph=90, phr=10, phd=100, phf=80, rvtype="HALL", rv=55)),
    ("WORN POLAROID", S(t1="WARM", p1=60, t2="SOFT", p2=60, semi2=12, o2=50, fenv=0, cut=70, e1=(80, 95, 115, 100),
                        wow=60, flut=20, bits=70, dec=40, eqh=-25, rvtype="ROOM", rv=40)),
    ("ORBITAL", S(t1="HALO", p1=40, t2="GLASS", p2=60, semi2=12, o2=60, fenv=0, cut=90, e1=(90, 95, 115, 105),
                  mo="PAN", mor=30, mod=90, l2=("DRIFT", 20, "PAN", 60), width=127, rvtype="HALL", rv=65)),
    ("OPEN FIFTHS", S(t1="WARM", p1=70, t2="WARM", p2=50, semi2=7, o2=70, o3=40, fenv=0, cut=74,
                      e1=(85, 95, 118, 100), rvtype="PLATE", rv=60, chm="ENSEMBLE", ch=40)),
    ("SLOW SWEEP", S(t1="SWEEP", p1=0, s1=30, t2="WARM", p2=50, o2=50, ft="LADDER", cut=40, res=45, fenv=30,
                     e2=(110, 120, 80, 110), e1=(90, 95, 118, 105), rvtype="HALL", rv=60)),
    ("SPECTRA FIELD", S(t1="SPECTRA", p1=40, s1=20, t2="SPECTRA", p2=80, s2=14, fine2=-7, fenv=0, cut=86,
                        e1=(95, 95, 115, 110), rvtype="CATHEDRAL", rv=80)),
    ("FLUTE CHOIR", S(t1="FLUTE", p1=40, t2="CHOIR", p2=50, o2=60, nz=15, ncol=80, fenv=0, cut=84,
                      e1=(80, 95, 115, 100), chm="ENSEMBLE", ch=50, rvtype="CHAMBER", rv=55)),
]))

BANKS.append(("KEYS 2", [
    ("FELT UPRIGHT", S(t1="TINE", p1=30, t2="SOFT", p2=10, o2=50, ft="LP24", cut=60, fenv=25, fvel=40,
                       e1=(0, 95, 0, 70), e2=(0, 70, 0, 60), nz=8, ncol=20, eqh=-15, rvtype="ROOM", rv=35)),
    ("NIGHT PIANO", S(t1="TINE", p1=40, t2="SOFT", p2=20, semi2=12, o2=40, ft="LP24", cut=64, fenv=20, fvel=50,
                      e1=(0, 100, 10, 85), e2=(0, 80, 10, 70), rvtype="HALL", rv=50)),
    ("GLASS RHODES", S(t1="TINE", p1=60, t2="GLASS", p2=50, o2=40, m1="FM", a1=20, fenv=15, cut=80,
                       e1=(0, 95, 25, 80), e2=(0, 75, 20, 70), ch=50, mo="PAN", mor=40, mod=40, rvtype="PLATE", rv=40)),
    ("WURLY DUSK", S(t1="REED", p1=40, t2="TUBE", p2=50, o2=50, drv=40, fenv=20, cut=70, e1=(0, 90, 30, 60),
                     e2=(0, 70, 20, 60), mo="TREMOLO", mor=55, mod=35, rvtype="ROOM", rv=35)),
    ("TOY PIANO", S(t1="CHIME", p1=40, o1=127, t2="DIGI", p2=20, semi2=12, o2=30, cut=100, res=20, fenv=0,
                    e1=(0, 75, 0, 60), rvtype="ROOM", rv=40, dl=20, dlt=2)),
    ("HARPSI MIST", S(t1="PWM", p1=100, o1=127, t2="BASIC", p2=90, semi2=12, o2=60, f2t="HP", f2cut=35, fenv=30,
                      e1=(0, 80, 0, 55), e2=(0, 45, 0, 40), rvtype="CHAMBER", rv=50, ch=30)),
    ("DULCITONE", S(t1="SOFT", p1=0, t2="CHIME", p2=30, semi2=24, o2=25, fenv=0, cut=100, e1=(0, 105, 0, 95),
                    rvtype="PLATE", rv=50)),
    ("PUMP ORGAN", S(t1="REED", p1=60, t2="ORGAN", p2=40, o2=60, nz=10, ncol=50, fenv=0, cut=72,
                     e1=(25, 90, 120, 50), wow=15, rvtype="ROOM", rv=40)),
    ("CELESTE MOON", S(t1="CHIME", p1=50, t2="GLASS", p2=60, semi2=12, o2=40, fenv=0, cut=100, e1=(0, 92, 0, 90),
                       dl=30, dlt=6, dlm="DIFFUSE", rvtype="CATHEDRAL", rv=70)),
    ("AMBIENT GRAND", S(t1="TINE", p1=50, t2="WARM", p2=40, o2=50, ft="LP24", cut=70, fenv=20, fvel=40,
                        e1=(0, 105, 20, 105), e2=(0, 90, 20, 90), shim=25, rvtype="CLOUD", rv=70)),
    ("LOFI EP", S(t1="TINE", p1=30, t2="SOFT", p2=30, o2=40, fenv=15, cut=66, e1=(0, 92, 25, 70), e2=(0, 70, 20, 60),
                  bits=55, dec=30, wow=40, ch=50, rvtype="ROOM", rv=35)),
    ("HARP RIVER", S(t1="TINE", p1=80, t2="SOFT", p2=20, semi2=12, o2=40, fenv=25, cut=70, e1=(0, 85, 0, 80),
                     e2=(0, 50, 0, 50), arp=1, amode="UPDOWN", adiv=4, aoct=2, agate=60, dl=30, dlt=3,
                     dlm="PING", rvtype="HALL", rv=60)),
    ("SANTOOR", S(t1="TINE", p1=100, t2="CHIME", p2=60, semi2=12, o2=40, m1="FM", a1=25, fine2=6, cut=95,
                  res=10, fenv=0, e1=(0, 85, 0, 80), ch=40, rvtype="CHAMBER", rv=45)),
    ("BALAFON DUSK", S(t1="SOFT", p1=20, o1=127, t2="TINE", p2=20, semi2=24, o2=40, fenv=0, cut=72, e1=(0, 62, 0, 60),
                       e3=(0, 30, 0, 30), e3dst="PITCH", e3amt=6, rvtype="ROOM", rv=40, dl=20, dlt=4)),
    ("PREPARED PIANO", S(t1="TINE", p1=45, t2="SOFT", p2=0, semi2=-5, o2=0, ring=45, fenv=20, cut=72,
                         e1=(0, 90, 0, 80), e2=(0, 60, 0, 60), rvtype="CHAMBER", rv=45)),
    ("DISSOLVING KEYS", S(t1="TINE", p1=50, t2="HALO", p2=50, semi2=12, o2=40, fenv=10, cut=76,
                          e1=(0, 100, 30, 115), rvtype="BLOOM", rv=80, shim=40, dl=40, dlt=4, dlm="DIFFUSE", dlf=60)),
]))

BANKS.append(("BELLS 2", [
    ("BOWL RISE", S(t1="GLASS", p1=40, t2="CHIME", p2=50, semi2=19, o2=40, ring=20, fenv=0, cut=96,
                    e1=(60, 110, 60, 115), l1=("SINE", 30, "PITCH", 1), rvtype="CATHEDRAL", rv=75)),
    ("TEMPLE GONG", S(t1="GROWL", p1=60, t2="CHIME", p2=40, semi2=-12, o2=50, m1="FM", a1=40, fenv=0, cut=70,
                      e1=(0, 118, 0, 118), e3=(0, 70, 0, 60), e3dst="PITCH", e3amt=-4, rvtype="DARK", rv=75)),
    ("TUBULAR NIGHT", S(t1="CHIME", p1=70, t2="HALO", p2=60, semi2=19, o2=40, fenv=0, cut=100, e1=(0, 112, 0, 110),
                        rvtype="HALL", rv=70, rvs=110)),
    ("GLASS RAIN", S(t1="GLASS", p1=100, o1=127, t2="CHIME", p2=50, semi2=24, o2=40, fenv=0, cut=104, e1=(0, 60, 0, 70),
                     arp=1, amode="RANDOM", adiv=5, aoct=2, agate=40, dl=35, dlt=2, dlm="DIFFUSE", rvtype="CLOUD", rv=80)),
    ("ICE BELLS", S(t1="GLASS", p1=127, t2="GLASS", p2=80, semi2=24, o2=40, f2t="HP", f2cut=45, fenv=0, cut=110,
                    e1=(0, 100, 0, 100), shim=50, rvtype="PLATE", rv=70)),
    ("FM DREAM BELL", S(t1="SOFT", p1=0, m1="FM", a1=45, msrc1="OSC3", w3="SINE", semi3=19, o3=0, t2="CHIME",
                        p2=30, o2=30, fenv=0, cut=100, e1=(0, 105, 0, 100), e3=(0, 90, 0, 80), e3dst="MUT1",
                        e3amt=-30, rvtype="HALL", rv=65)),
    ("CARILLON", S(t1="CHIME", p1=90, t2="BRASS", p2=40, semi2=-12, o2=40, ring=25, fenv=0, cut=96,
                   e1=(0, 115, 0, 115), rvtype="CATHEDRAL", rv=80, rvs=120)),
    ("WIND-UP BOX", S(t1="CHIME", p1=20, semi1=12, t2="SOFT", p2=0, semi2=24, o2=30, fenv=0, cut=110,
                      e1=(0, 75, 0, 70), wow=30, flut=20, rvtype="ROOM", rv=40)),
    ("GAMELAN DUSK", S(t1="CHIME", p1=50, t2="TINE", p2=70, semi2=7, fine2=14, o2=60, ring=70, cut=90,
                       res=20, fenv=0, e1=(0, 95, 0, 95), rvtype="HALL", rv=60)),
    ("HANDBELLS", S(t1="CHIME", p1=30, t2="SOFT", p2=10, semi2=12, o2=40, fenv=0, cut=96, e1=(0, 98, 0, 95),
                    chm="CHORUS", ch=40, rvtype="CHAMBER", rv=55)),
    ("CRYSTAL BOWLS", S(t1="GLASS", p1=30, t2="GLASS", p2=30, fine2=3, o2=90, fenv=0, cut=90,
                        e1=(40, 115, 80, 118), rvtype="INFINITE", rv=60)),
    ("STAR CHIMES", S(t1="CHIME", p1=60, t2="HALO", p2=80, semi2=12, o2=40, fenv=0, cut=106, e1=(0, 80, 0, 85),
                      arp=1, amode="RANDOM", adiv=2, aoct=3, agate=50, shim=60, rvtype="CLOUD", rv=85)),
    ("BELL DRONE", S(t1="CHIME", p1=40, t2="GLASS", p2=60, semi2=12, o2=50, ring=30, fenv=0, cut=92,
                     e1=(0, 127, 60, 120), mo="PAN", mor=15, mod=60, rvtype="HALL", rv=70)),
    ("HOLLOW BELL", S(t1="HOLLOW", p1=100, t2="CHIME", p2=40, semi2=12, o2=40, ft="NOTCH", cut=80, res=30, fenv=0,
                      e1=(0, 105, 0, 105), rvtype="CHAMBER", rv=60)),
    ("DEW DROPS", S(t1="SOFT", p1=0, o1=127, semi1=24, t2="GLASS", p2=60, semi2=12, o2=50, fenv=0, cut=110,
                    e1=(0, 60, 0, 55), dl=45, dlt=3, dlf=60, dlm="PING", rvtype="PLATE", rv=55)),
    ("REVERSE BELL", S(t1="CHIME", p1=50, t2="GLASS", p2=50, semi2=12, o2=40, fenv=0, cut=100,
                       e1=(95, 50, 0, 50), rvtype="BLOOM", rv=80)),
]))

BANKS.append(("LEADS 2", [
    ("GLASS FLUTE", S(t1="FLUTE", p1=50, o2=0, nz=15, ncol=80, fenv=0, cut=90, e1=(30, 95, 115, 70), vm="LEGATO",
                      glide=20, dl=30, dlt=6, rvtype="ROOM", rv=45, **vib(70, 3, 50, 50))),
    ("BREATH WHISTLE", S(t1="SOFT", p1=0, semi1=12, o2=0, nz=35, ncol=90, cut=85, res=20, fenv=0,
                         e1=(25, 95, 115, 60), rvtype="PLATE", rv=50, **vib(78, 3, 40, 50))),
    ("SOFT SAW LEAD", S(t1="BASIC", p1=90, t2="BASIC", p2=90, fine2=8, o2=60, ft="LP24", cut=68, fenv=15,
                        e1=(10, 95, 115, 70), vm="LEGATO", glide=25, dl=35, dlt=6, rvtype="HALL", rv=45)),
    ("DUDUK DUSK", S(t1="REED", p1=70, o1=127, t2="TUBE", p2=40, o2=40, ft="BP", cut=72, res=30, fenv=0,
                     e1=(40, 95, 115, 70), vm="LEGATO", glide=30, rvtype="DARK", rv=55, **vib(60, 4, 60, 70))),
    ("THEREMIN", S(t1="SOFT", p1=0, o2=0, fenv=0, cut=100, e1=(35, 95, 120, 80), vm="LEGATO", glide=60,
                   l1=("SINE", 76, "PITCH", 4), rvtype="HALL", rv=50)),
    ("OCARINA NIGHT", S(t1="FLUTE", p1=20, t2="SOFT", p2=0, semi2=12, o2=25, nz=8, ncol=60, fenv=0, cut=84,
                        e1=(15, 95, 110, 60), rvtype="CHAMBER", rv=50, dl=20, dlt=4, **vib(74, 2, 40, 40))),
    ("SYNC SINGER", S(t1="SYNC", p1=20, o1=127, o2=0, fenv=0, cut=84, e1=(20, 95, 115, 70),
                      e3=(60, 100, 40, 80), e3dst="O1_POS", e3amt=40, vm="LEGATO", glide=25, rvtype="HALL", rv=45)),
    ("CHOIR SOLO", S(t1="VOCAL", p1=60, o1=127, t2="CHOIR", p2=40, o2=60, fenv=0, cut=86, e1=(45, 95, 115, 80),
                     l1=("TRI", 18, "O1_POS", 50), vm="LEGATO", glide=15, rvtype="CATHEDRAL", rv=60, **vib(70, 2, 60, 60, 2))),
    ("ERHU", S(t1="BOWED", p1=90, o1=127, o2=0, cut=78, res=35, fenv=0, e1=(30, 95, 115, 70), vm="LEGATO",
               glide=35, rvtype="ROOM", rv=45, **vib(70, 5, 30, 40))),
    ("GLASS HARP LEAD", S(t1="GLASS", p1=70, t2="HALO", p2=60, semi2=12, o2=40, fenv=0, cut=96,
                          e1=(10, 95, 110, 85), shim=40, rvtype="CLOUD", rv=65, dl=30, dlt=4)),
    ("PORTA FIFTHS", S(t1="BASIC", p1=80, t2="BASIC", p2=80, semi2=7, o2=60, ft="LP24", cut=66, fenv=20,
                       e1=(5, 95, 115, 60), vm="MONO", glide=50, dl=30, dlt=5, rvtype="HALL", rv=40)),
    ("HORN SOLO", S(t1="BRASS", p1=50, o1=127, o2=0, ft="LP24", cut=62, fenv=25, e2=(50, 90, 60, 70), e1=(40, 95, 115, 70),
                    vm="LEGATO", glide=20, rvtype="ROOM", rv=45, **vib(68, 2, 60, 60))),
    ("PAN PIPES", S(t1="FLUTE", p1=70, t2="AIR", p2=40, o2=40, nz=20, ncol=70, fenv=0, cut=86,
                    e1=(20, 90, 100, 60), e3=(0, 30, 0, 30), e3dst="NOISE", e3amt=40, rvtype="HALL", rv=50)),
    ("TUBE LEAD", S(t1="TUBE", p1=60, t2="TUBE", p2=30, fine2=6, o2=50, drv=40, ft="LP24", cut=70, fenv=15,
                    e1=(5, 95, 115, 60), vm="LEGATO", glide=20, dl=30, dlt=3, rvtype="PLATE", rv=40)),
    ("SPECTRAL LEAD", S(t1="SPECTRA", p1=30, o1=127, s1=25, o2=0, fenv=0, cut=90, e1=(15, 95, 115, 75), vm="LEGATO",
                        glide=20, dl=35, dlt=6, dlm="DIFFUSE", rvtype="CLOUD", rv=55)),
    ("ECHO WHISTLE", S(t1="SOFT", p1=10, semi1=12, o2=0, nz=10, ncol=80, fenv=0, cut=100, e1=(20, 95, 110, 60),
                       dl=60, dlt=4, dlf=70, dlm="DIFFUSE", rvtype="HALL", rv=55, **vib(76, 2, 40, 40))),
]))

BANKS.append(("ATMOSPHERES", [
    ("NORTH SEA WIND", S(o1=0, o2=0, nz=127, ncol=50, ft="BP", cut=66, res=20, drv=50, fenv=0, l1=("DRIFT", 30, "CUT1", 40),
                         l2=("DRIFT", 20, "PAN", 60), e1=(100, 95, 120, 110), rvtype="HALL", rv=70)),
    ("SLOW TIDES", S(t1="WARM", p1=50, t2="WARM", p2=80, semi2=-12, o2=70, o3=50, fenv=0, ft="LP24", cut=55,
                     l2=("SINE", 6, "LEVEL", 60), e1=(110, 95, 120, 118), rvtype="DARK", rv=70)),
    ("CATHEDRAL AIR", S(t1="AIR", p1=50, t2="AIR", p2=90, semi2=12, o2=50, fenv=0, cut=90, e1=(105, 95, 120, 118),
                        rvtype="CATHEDRAL", rv=110, rvs=127)),
    ("DUSK MACHINE", S(t1="GROWL", p1=40, t2="WARM", p2=60, semi2=-12, o2=60, ft="LADDER", cut=46, res=55, fenv=0,
                       l1=("TRI", 8, "CUT1", 15), ph=60, phr=5, e1=(100, 95, 120, 110), rvtype="DARK", rv=65)),
    ("LIGHTHOUSE", S(t1="BRASS", p1=40, t2="WARM", p2=40, semi2=-12, o2=60, ft="LP24", cut=50, fenv=0,
                     mo="TREMOLO", mor=12, mod=80, e1=(105, 95, 120, 110), rvtype="HALL", rv=70, rvs=115)),
    ("MOTH WINGS", S(t1="AIR", p1=80, t2="GLASS", p2=50, semi2=12, o2=40, fenv=0, cut=96,
                     l1=("SH", 90, "O1_POS", 25), mo="TREMOLO", mor=95, mod=30, e1=(90, 95, 115, 100),
                     rvtype="CLOUD", rv=70)),
    ("DEEP OCEAN", S(t1="SOFT", p1=10, o2=0, o3=60, nz=40, ncol=10, ft="LP24", cut=46, res=20, fenv=0,
                     l1=("SINE", 5, "CUT1", 20), l2=("SINE", 9, "NOISE", 60), e1=(110, 95, 120, 118), rvtype="DARK", rv=75)),
    ("ARCTIC", S(t1="GLASS", p1=90, t2="AIR", p2=100, semi2=12, o2=50, ft="HP", cut=50, res=30, nz=20, ncol=127,
                 fenv=0, e1=(105, 95, 115, 118), rvtype="INFINITE", rv=70)),
    ("SOLAR WIND", S(t1="SWEEP", p1=20, s1=50, t2="HALO", p2=60, semi2=12, o2=40, fenv=0, cut=90,
                     l1=("DRIFT", 25, "PITCH", 1), shim=40, e1=(100, 95, 115, 112), rvtype="CLOUD", rv=80)),
    ("SINGING WIRES", S(t1="HOLLOW", p1=90, t2="GLASS", p2=90, semi2=19, o2=0, ring=50, fenv=0, cut=96,
                        l1=("DRIFT", 30, "PITCH", 2), e1=(95, 95, 115, 110), rvtype="HALL", rv=70, width=110)),
    ("ENDLESS HYMN", S(t1="CHOIR", p1=40, t2="ORGAN", p2=30, semi2=12, o2=40, fenv=0, cut=76,
                       e1=(118, 95, 120, 122), rvtype="INFINITE", rv=70, chm="ENSEMBLE", ch=50)),
    ("DREAM MACHINE", S(t1="PWM", p1=50, o1=127, t2="PWM", p2=70, fine2=-12, o2=80, m1="PWM", a1=40, drv=40, fenv=0, cut=74,
                        ph=60, phr=12, wow=35, mo="PAN", mor=20, mod=50, e1=(90, 95, 118, 105), rvtype="HALL", rv=60)),
    ("RUST", S(t1="GROWL", p1=80, m1="FOLD", a1=40, t2="BRASS", p2=60, semi2=-12, o2=50, ft="LADDER", cut=45, res=50,
               fenv=0, sat=60, l1=("DRIFT", 20, "MUT1", 40), e1=(90, 95, 118, 105), rvtype="DARK", rv=60)),
    ("MOONLIT LAKE", S(t1="SOFT", p1=60, t2="HALO", p2=40, semi2=12, o2=50, fenv=0, cut=80, e1=(95, 95, 115, 110),
                       dl=40, dlt=7, dlf=60, dlm="DIFFUSE", rvtype="BLOOM", rv=75)),
    ("THRESHOLD", S(t1="WARM", p1=80, t2="BOWED", p2=60, semi2=1, o2=70, ft="LP24", cut=56, fenv=0,
                    e1=(105, 95, 120, 115), l1=("DRIFT", 10, "O2_PITCH", 1), mo="PAN", mor=14, mod=50,
                    rvtype="CATHEDRAL", rv=75)),
    ("HELD BREATH", S(t1="CHOIR", p1=70, t2="AIR", p2=50, o2=60, nz=15, ncol=60, fenv=0, cut=80,
                      e1=(127, 95, 120, 120), rvtype="CLOUD", rv=80)),
]))

BANKS.append(("PULSES", [
    ("DREAM ARP", S(t1="SOFT", p1=40, t2="HALO", p2=50, semi2=12, o2=40, fenv=25, cut=70, e1=(0, 80, 20, 70),
                    e2=(0, 50, 0, 50), arp=1, amode="UPDOWN", adiv=3, aoct=2, agate=60, dl=40, dlt=3, dlm="PING",
                    rvtype="HALL", rv=60)),
    ("GLASS SEQUENCE", S(t1="GLASS", p1=70, t2="CHIME", p2=40, semi2=12, o2=40, fenv=0, cut=96, e1=(0, 70, 0, 60),
                         arp=1, amode="ORDER", adiv=1, aoct=1, agate=50, dl=35, dlt=3, rvtype="PLATE", rv=50)),
    ("SLOW MOTION ARP", S(t1="WARM", p1=60, t2="SOFT", p2=40, semi2=12, o2=50, fenv=0, cut=74, e1=(50, 95, 100, 90),
                          arp=1, amode="UP", adiv=0, aoct=1, agate=90, rvtype="CLOUD", rv=75)),
    ("RAIN MACHINE", S(t1="CHIME", p1=70, o1=127, t2="GLASS", p2=60, semi2=24, o2=30, fenv=0, cut=104, e1=(0, 60, 0, 60),
                       arp=1, amode="RANDOM", adiv=5, aoct=2, agate=40, achance=55, dl=30, dlt=0, dlm="DIFFUSE",
                       rvtype="HALL", rv=65)),
    ("PULSE CHORDS", S(t1="WARM", p1=60, t2="PWM", p2=50, fine2=10, o2=70, fenv=0, cut=74, e1=(40, 95, 118, 90),
                       mo="PULSE", mor=55, mod=100, rvtype="HALL", rv=50, dl=25, dlt=3)),
    ("TIDAL GATE", S(t1="HALO", p1=50, t2="WARM", p2=50, o2=70, fenv=0, cut=74, flfo=30, l1=("SINE", 25, "NONE", 0),
                     mo="PULSE", mor=35, mod=80, e1=(60, 95, 118, 95), rvtype="CLOUD", rv=60)),
    ("RATCHET DROPS", S(t1="SOFT", p1=20, semi1=12, o1=127, t2="GLASS", p2=40, o2=30, fenv=0, cut=100, e1=(0, 50, 0, 50),
                        arp=1, amode="RANDOM", adiv=1, aoct=1, aratch=2, achance=70, dl=35, dlt=3, dlm="PING",
                        rvtype="PLATE", rv=55)),
    ("SPIRAL ARP", S(t1="DIGI", p1=60, o1=127, t2="HALO", p2=40, semi2=12, o2=40, fenv=20, cut=80, e1=(0, 70, 10, 60),
                     e2=(0, 45, 0, 40), arp=1, amode="SPIRAL", adiv=4, aoct=3, agate=55, dl=30, dlt=4,
                     rvtype="CLOUD", rv=65)),
    ("STRUM HARP", S(t1="TINE", p1=70, t2="SOFT", p2=10, semi2=12, o2=40, fenv=20, cut=74, e1=(0, 90, 0, 85),
                     e2=(0, 50, 0, 50), arp=1, amode="STRUM", adiv=5, aoct=0, agate=100, rvtype="HALL", rv=60)),
    ("OCT ECHO", S(t1="BASIC", p1=80, t2="SOFT", p2=30, o2=40, ft="LP24", cut=62, fenv=30, e1=(0, 70, 20, 50),
                   e2=(0, 45, 0, 40), arp=1, amode="OCTECHO", adiv=3, aoct=2, agate=50, dl=35, dlt=3, dlm="PING",
                   rvtype="HALL", rv=50)),
    ("WALKING BELLS", S(t1="CHIME", p1=40, t2="TINE", p2=60, semi2=12, o2=40, fenv=0, cut=96, e1=(0, 80, 0, 80),
                        arp=1, amode="WALK", adiv=1, aoct=2, agate=70, rvtype="CHAMBER", rv=60)),
    ("SWING PULSE", S(t1="PWM", p1=50, m1="PWM", a1=40, t2="PWM", p2=70, o2=60, fenv=30, cut=72, e1=(0, 70, 30, 40),
                      e2=(0, 45, 0, 40), arp=1, amode="UP", adiv=3, aoct=1, agate=50, aswing=30, dl=25, dlt=3,
                      rvtype="ROOM", rv=45)),
    ("STUTTER PAD", S(t1="CHOIR", p1=60, t2="HALO", p2=60, semi2=12, o2=50, fenv=0, cut=84, e1=(60, 95, 118, 95),
                      mo="PULSE", mor=85, mod=60, rvtype="CLOUD", rv=60)),
    ("SLOW STROBE", S(t1="GLASS", p1=60, t2="WARM", p2=50, o2=60, fenv=0, cut=82, e1=(60, 95, 118, 95),
                      l1=("SQUARE", 50, "LEVEL", 60), rvtype="PLATE", rv=60)),
    ("CONVERGE", S(t1="GLASS", p1=40, t2="TINE", p2=40, semi2=12, o2=40, fenv=10, cut=88, e1=(0, 70, 0, 70),
                   arp=1, amode="CONVERGE", adiv=4, aoct=2, agate=60, dl=30, dlt=2, rvtype="HALL", rv=55)),
    ("SHUFFLE KEYS", S(t1="TINE", p1=40, t2="SOFT", p2=20, o2=40, fenv=20, cut=70, e1=(0, 75, 10, 60),
                       e2=(0, 50, 0, 50), arp=1, amode="SHUFFLE", adiv=3, aoct=1, agate=60, avel="RANDOM",
                       dl=30, dlt=3, dlm="PING", rvtype="ROOM", rv=45)),
]))

BANKS.append(("WEIRD", [
    ("HAUNTED BOX", S(t1="CHIME", p1=30, o1=127, semi1=12, t2="SOFT", p2=0, semi2=24, o2=30, fenv=0, cut=104,
                      e1=(0, 80, 0, 80), wow=110, flut=40, bits=40, rvtype="DARK", rv=70)),
    ("BROKEN RADIO", S(t1="VOCAL", p1=50, o1=127, t2="DIGI", p2=40, o2=50, ft="BP", cut=80, res=30, fenv=0,
                       drv=60, l1=("SH", 70, "CUT1", 30), bits=75, dec=60, nz=30, ncol=110, e1=(30, 95, 115, 70),
                       rvtype="ROOM", rv=35)),
    ("GLITCH BLOOM", S(t1="DIGI", p1=60, m1="CRUSH", a1=50, t2="HALO", p2=50, o2=50, fenv=0, cut=90,
                       l1=("SH", 100, "O1_POS", 80), dl=50, dlt=0, dlf=75, dlm="DIFFUSE", e1=(40, 95, 115, 95),
                       rvtype="BLOOM", rv=70)),
    ("WHALE SONG", S(t1="SOFT", p1=30, o1=127, t2="VOCAL", p2=30, o2=40, ft="BP", cut=55, res=50, fenv=0,
                     vm="LEGATO", glide=90, l1=("SINE", 30, "PITCH", 10), l2=("SINE", 12, "CUT1", 20),
                     e1=(70, 95, 120, 100), rvtype="DARK", rv=85)),
    ("BLACK HOLE", S(t1="WARM", p1=80, t2="GROWL", p2=40, o2=60, fenv=0, cut=70, e1=(60, 95, 120, 118),
                     e3=(127, 127, 127, 127), e3dst="PITCH", e3amt=-64, rvtype="INFINITE", rv=70)),
    ("INSECT CHOIR", S(t1="GLASS", p1=110, semi1=12, t2="DIGI", p2=80, semi2=5, o2=0, ring=100, fenv=0, cut=100,
                       l1=("SH", 110, "PITCH", 2), e1=(60, 95, 115, 90), rvtype="HALL", rv=55)),
    ("TIME STRETCH", S(t1="CHOIR", p1=50, t2="WARM", p2=60, o2=60, fenv=0, cut=76, l1=("SH", 60, "O1_POS", 70),
                       wow=127, flut=70, e1=(80, 95, 118, 100), rvtype="CLOUD", rv=70)),
    ("UNDERWATER KEYS", S(t1="TINE", p1=40, t2="SOFT", p2=30, o2=40, ft="LP24", cut=45, res=40, fenv=10,
                          l1=("SINE", 30, "CUT1", 25), chm="FLANGE", ch=60, wow=40, e1=(0, 95, 20, 90),
                          rvtype="DARK", rv=65)),
    ("ALIEN PRAYER", S(t1="VOCAL", p1=80, o1=127, m1="FOLD", a1=35, t2="CHOIR", p2=20, semi2=-5, o2=70, m2="SYNC", a2=40,
                       fenv=0, cut=80, l1=("DRIFT", 25, "MUT1", 40), e1=(90, 95, 118, 105), rvtype="CATHEDRAL", rv=75)),
    ("MAGNETIC TAPE", S(t1="WARM", p1=40, o2=0, nz=35, ncol=40, fenv=0, cut=70, wow=90, flut=90, sat=80,
                        bits=30, e1=(40, 95, 118, 80), rvtype="ROOM", rv=35)),
    ("FALLING STARS", S(t1="CHIME", p1=80, t2="GLASS", p2=60, semi2=12, o2=40, fenv=0, cut=104, e1=(0, 85, 0, 85),
                        e3=(0, 85, 0, 80), e3dst="PITCH", e3amt=-32, arp=1, amode="RANDOM", adiv=2, aoct=3,
                        agate=60, shim=50, rvtype="CLOUD", rv=80)),
    ("REVERSE WORLD", S(t1="HALO", p1=60, t2="CHOIR", p2=60, o2=60, fenv=0, cut=84, e1=(118, 95, 127, 30),
                        e3=(118, 95, 127, 0), e3dst="PITCH", e3amt=5, rvtype="BLOOM", rv=85)),
    ("GEIGER", S(o1=0, o2=0, nz=127, ncol=127, ft="BP", cut=90, res=30, drv=60, fenv=0, e1=(0, 45, 0, 30), arp=1, amode="RANDOM",
                 adiv=5, aoct=3, achance=40, agate=20, dl=30, dlt=0, dlm="PING", rvtype="ROOM", rv=40)),
    ("SINGING SAW", S(t1="SOFT", p1=10, t2="GLASS", p2=0, semi2=12, o2=20, fenv=0, cut=90, e1=(60, 95, 118, 90),
                      vm="LEGATO", glide=70, l1=("SINE", 62, "PITCH", 6), l1dly=60, l1fade=80, rvtype="HALL", rv=60)),
    ("DRUNK ORGAN", S(t1="ORGAN", p1=40, t2="ORGAN", p2=80, semi2=12, o2=50, fenv=0, cut=80, e1=(20, 90, 120, 60),
                      l2=("DRIFT", 30, "PITCH", 5), wow=50, chm="VIBRATO", ch=40, rvtype="CHAMBER", rv=45)),
    ("FRACTURED GLASS", S(t1="GLASS", p1=120, m1="FOLD", a1=60, t2="CHIME", p2=40, semi2=6, o2=40, ring=40, fenv=0,
                          cut=100, l1=("SH", 80, "MUT1", 40), e1=(0, 90, 20, 85), rvtype="PLATE", rv=60)),
]))

LEVEL = {"SOLO VIOLA": 72, "CELLO SECTION": 84, "FLAUTANDO": 97, "PONTICELLO": 127, "HARMONICS": 81, "PIZZ HALL": 111, "CON SORDINO": 109, "SLOW CRESCENDO": 127, "FROZEN BOWS": 94, "TAPE STRINGS": 63, "OCTAVE STRINGS": 92, "BOWED GLASS": 85, "COL LEGNO": 112, "SPICCATO ARP": 81, "SILVER STRINGS": 93, "ELEGY FIFTHS": 52, "GLASS LUNG": 82, "REVERSE BLOOM": 125, "DUCKING TIDE": 77, "VOWEL SHIFT": 127, "HOLLOW SKY": 78, "UNDERCURRENT": 112, "CRYSTAL VEIL": 127, "RING HALO": 127, "PHASE GARDEN": 98, "WORN POLAROID": 90, "ORBITAL": 127, "OPEN FIFTHS": 86, "SLOW SWEEP": 103, "SPECTRA FIELD": 79, "FLUTE CHOIR": 86, "FELT UPRIGHT": 81, "NIGHT PIANO": 110, "GLASS RHODES": 91, "WURLY DUSK": 57, "TOY PIANO": 114, "HARPSI MIST": 127, "DULCITONE": 74, "PUMP ORGAN": 60, "AMBIENT GRAND": 78, "LOFI EP": 113, "HARP RIVER": 78, "SANTOOR": 97, "BALAFON DUSK": 127, "PREPARED PIANO": 112, "DISSOLVING KEYS": 120, "BOWL RISE": 93, "TEMPLE GONG": 109, "TUBULAR NIGHT": 90, "GLASS RAIN": 124, "ICE BELLS": 127, "FM DREAM BELL": 68, "CARILLON": 77, "WIND-UP BOX": 127, "GAMELAN DUSK": 98, "HANDBELLS": 127, "CRYSTAL BOWLS": 66, "STAR CHIMES": 81, "BELL DRONE": 124, "HOLLOW BELL": 91, "DEW DROPS": 127, "REVERSE BELL": 110, "GLASS FLUTE": 76, "BREATH WHISTLE": 65, "SOFT SAW LEAD": 70, "DUDUK DUSK": 127, "THEREMIN": 52, "OCARINA NIGHT": 78, "SYNC SINGER": 103, "CHOIR SOLO": 91, "ERHU": 57, "GLASS HARP LEAD": 94, "PORTA FIFTHS": 78, "HORN SOLO": 105, "PAN PIPES": 125, "TUBE LEAD": 44, "SPECTRAL LEAD": 75, "ECHO WHISTLE": 62, "NORTH SEA WIND": 127, "SLOW TIDES": 76, "CATHEDRAL AIR": 127, "DUSK MACHINE": 125, "LIGHTHOUSE": 127, "MOTH WINGS": 127, "DEEP OCEAN": 109, "ARCTIC": 127, "SINGING WIRES": 127, "ENDLESS HYMN": 99, "DREAM MACHINE": 127, "RUST": 76, "MOONLIT LAKE": 97, "THRESHOLD": 94, "HELD BREATH": 127, "DREAM ARP": 67, "GLASS SEQUENCE": 94, "SLOW MOTION ARP": 68, "RAIN MACHINE": 110, "PULSE CHORDS": 80, "TIDAL GATE": 98, "RATCHET DROPS": 127, "SPIRAL ARP": 124, "STRUM HARP": 76, "OCT ECHO": 81, "WALKING BELLS": 101, "SWING PULSE": 127, "STUTTER PAD": 106, "SLOW STROBE": 68, "CONVERGE": 96, "SHUFFLE KEYS": 80, "HAUNTED BOX": 127, "BROKEN RADIO": 127, "GLITCH BLOOM": 97, "WHALE SONG": 87, "BLACK HOLE": 74, "INSECT CHOIR": 117, "TIME STRETCH": 97, "UNDERWATER KEYS": 99, "ALIEN PRAYER": 127, "MAGNETIC TAPE": 60, "FALLING STARS": 87, "REVERSE WORLD": 127, "GEIGER": 127, "SINGING SAW": 53, "DRUNK ORGAN": 127, "FRACTURED GLASS": 127}   # name: AMP LEVEL (measured; the default 100 where none)


def main():
    rows, names = [], []
    for bank, sounds in BANKS:
        assert len(sounds) == 16, bank
        for name, s in sounds:
            assert len(name) <= 16 and name not in names, name
            names.append(name)
            at = 224 + len(rows)
            if at in new_presets.NEW:     # (0.21) a new sound in this place: new_presets.h's row
                rows.append("    NEWP_%d," % at)
                continue
            p = sound_pairs(s)
            if name in LEVEL:
                p.append(("P_AMP_LVL", str(LEVEL[name])))
            assert len(p) <= 31, (name, len(p))
            rows.append('    {"%s", {%s, END}},' % (name, ", ".join("%s, %s" % kv for kv in p)))
    out = ["/* generated by weft/tools/more_presets.py: do not edit */",
           "/* (0.19.7) FACTORY's rows after the first 96: %d sounds, %d banks of 16 */" % (len(rows), len(BANKS))]
    out += ["#ifdef MORE_ROWS"] + rows + ["#else",
            "#define NMORE %d" % len(rows),
            "static const char *const MORE_BANK[NMORE / 16] = {%s};" % ", ".join('"%s"' % b for b, _ in BANKS),
            "#endif", ""]
    open(os.path.join(ROOT, "weft", "more_presets.h"), "w").write("\n".join(out))
    print("%d sounds" % len(rows))


if __name__ == "__main__":
    main()
