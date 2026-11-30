#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Loom's factory sounds: 8 banks of 16. Each sound is INIT with the parameters it names changed.
Writes presets.h (FACTORY[NPRESET], BANK_NAME[NBANK]) and, with --list, prints the banks."""
import sys

# the synth's parameters in loom.h order (P_A_WAVE .. P_L_DEPTH), with INIT's values
ORDER = ["a_wave", "a_pos", "a_warp", "a_amt", "b_wave", "b_pos", "b_warp", "b_amt",
         "a_lvl", "b_lvl", "b_semi", "b_fine", "sub", "noise", "drive", "glide",
         "ftype", "cutoff", "res", "fenv", "aa", "ad", "as_", "ar", "fa", "fd", "fs", "fr",
         "lrate", "lshape", "ldest", "ldepth",
         "chorus", "dly_mix", "dly_time", "dly_fb", "rev_mix", "rev_size", "rev_tone", "drift"]
INIT = dict(a_wave=0, a_pos=90, a_warp=0, a_amt=0, b_wave=0, b_pos=90, b_warp=0, b_amt=0,
            a_lvl=100, b_lvl=70, b_semi=0, b_fine=12, sub=30, noise=0, drive=10, glide=0,
            ftype=0, cutoff=68, res=40, fenv=24, aa=2, ad=55, as_=80, ar=30, fa=0, fd=45, fs=10, fr=35,
            lrate=40, lshape=1, ldest=0, ldepth=0,
            chorus=0, dly_mix=0, dly_time=4, dly_fb=50, rev_mix=0, rev_size=70, rev_tone=70, drift=0)
RANGE = dict(a_wave=(0, 15), b_wave=(0, 15), dly_time=(0, 7), a_warp=(0, 5), b_warp=(0, 5), b_semi=(-24, 24), b_fine=(-50, 50),
             ftype=(0, 2), fenv=(-64, 63), lshape=(0, 4), ldest=(0, 4))

# names for the enums
(BASIC, PWM, VOCAL, DIGI, GROWL, GLASS, CHOIR, ORGAN, BOWED, TINE, SOFT, HALO,
 BRASS, REED, WARM, CHIME) = range(16)
D16, D8T, D8, D8D, D4, D4T, D4D, D2 = range(8)
OFF, SYNC, BEND, PWMW, MIRROR, FM = range(6)
LP, BP, HP = range(3)
SINE, TRI, SAW, SQUARE, SH = range(5)
POS_A, POS_B, POS_AB, CUTOFF, PITCH = range(5)

def P(name, **kw):
    return (name, kw)

def T(base, name, kw):
    d = dict(base)
    d.update(kw)
    return (name, d)

# the templates each bank starts from (a sound names only what it changes)
PAD = dict(a_lvl=95, b_lvl=75, b_fine=8, sub=0, drive=0, fenv=0, aa=95, ad=95, as_=115, ar=105, fd=90, fs=100, fr=100,
           cutoff=85, res=12, lrate=18, lshape=SINE, ldest=POS_A, chorus=25, rev_mix=60, rev_size=95, rev_tone=55,
           drift=25)
KEY = dict(a_lvl=100, b_lvl=50, b_fine=0, sub=0, drive=0, fenv=20, aa=0, ad=88, as_=25, ar=80, fd=70, fs=20, fr=70,
           cutoff=75, res=10, chorus=15, rev_mix=40, rev_size=80, rev_tone=60, drift=10)
BELL = dict(a_lvl=100, b_lvl=0, b_fine=0, sub=0, drive=0, fenv=0, aa=0, ad=100, as_=0, ar=100, fd=80, fs=0, fr=80,
            cutoff=110, res=5, rev_mix=50, rev_size=100, rev_tone=75)
LEAD = dict(a_lvl=100, b_lvl=50, b_fine=6, sub=0, drive=10, glide=25, fenv=10, aa=15, ad=70, as_=100, ar=60, fd=60,
            fs=60, fr=50, cutoff=85, res=20, lrate=70, lshape=SINE, ldest=PITCH, dly_mix=35, dly_time=D4D, dly_fb=50,
            rev_mix=40, rev_size=85)
DRONE = dict(a_lvl=95, b_lvl=80, b_fine=10, sub=10, drive=0, fenv=0, aa=105, ad=100, as_=120, ar=115, fd=100, fs=100,
             fr=110, cutoff=70, res=20, lrate=8, lshape=SINE, chorus=20, rev_mix=70, rev_size=110, rev_tone=45, drift=50)
BASS = dict(a_lvl=100, b_lvl=50, b_fine=6, sub=60, drive=20, fenv=20, aa=2, ad=70, as_=100, ar=40, fd=60, fs=30, fr=40,
            cutoff=55, res=20)

def pad(name, **kw): return T(PAD, name, kw)
def key(name, **kw): return T(KEY, name, kw)
def bell(name, **kw): return T(BELL, name, kw)
def lead(name, **kw): return T(LEAD, name, kw)
def drone(name, **kw): return T(DRONE, name, kw)
def bass(name, **kw): return T(BASS, name, kw)

BANKS = [
    ("PADS 1", [   # slow swells: bowed, brass, tape
        pad("LID SWELL", a_wave=BOWED, a_pos=40, b_wave=WARM, b_pos=60, aa=110, ar=115, cutoff=72, res=10, ldest=CUTOFF, lrate=10, ldepth=15, chorus=20, rev_mix=85, rev_size=115, rev_tone=45, drift=40),
        pad("TAPE HYMN", a_wave=WARM, a_pos=30, b_wave=WARM, b_pos=50, b_semi=12, b_lvl=50, b_fine=-6, noise=8, cutoff=70, chorus=40, rev_mix=70, rev_size=100, rev_tone=40, drift=70),
        pad("BRASS DAWN", a_wave=BRASS, a_pos=20, b_wave=BRASS, b_pos=40, b_semi=-12, b_lvl=60, aa=100, cutoff=60, res=20, fenv=20, fa=105, fd=110, fs=110, rev_mix=75, rev_size=110),
        pad("CHOIR MIST", a_wave=CHOIR, a_pos=10, b_wave=CHOIR, b_pos=90, b_fine=10, cutoff=95, lshape=TRI, lrate=12, ldepth=70, chorus=50, rev_mix=80),
        pad("GLASS AIR", a_wave=HALO, a_pos=50, b_wave=SOFT, b_pos=20, b_semi=12, b_lvl=55, cutoff=105, ldepth=60, lrate=25, rev_mix=90, rev_size=120, rev_tone=80, dly_mix=25, dly_time=D4D, dly_fb=60),
        pad("ORGAN LOFT", a_wave=ORGAN, a_pos=20, b_wave=ORGAN, b_pos=70, b_semi=7, b_lvl=40, aa=70, cutoff=80, ldest=PITCH, lshape=TRI, lrate=55, ldepth=2, chorus=60, rev_mix=70),
        pad("REED FOG", a_wave=REED, a_pos=50, b_wave=REED, b_pos=20, b_semi=-12, noise=15, ftype=BP, cutoff=80, res=30, rev_mix=75, rev_tone=40),
        pad("VOX PAD", a_wave=VOCAL, a_pos=30, b_wave=VOCAL, b_pos=70, b_warp=MIRROR, b_amt=40, b_lvl=80, b_fine=12, sub=20, noise=10, aa=72, ar=95, cutoff=90, res=20, lshape=TRI, lrate=25, ldest=POS_AB, ldepth=80, chorus=0, rev_mix=45, rev_size=80),
        pad("PWM STRGS", a_wave=PWM, a_pos=20, b_wave=PWM, b_pos=60, b_lvl=90, b_fine=14, aa=70, ar=90, cutoff=80, res=15, lshape=TRI, lrate=30, ldest=POS_AB, ldepth=90, chorus=70, rev_mix=50, rev_size=80, drift=15),
        pad("MIRRORPAD", a_pos=60, a_warp=MIRROR, a_amt=80, b_wave=VOCAL, b_pos=50, b_warp=PWMW, b_amt=60, b_semi=7, b_fine=10, sub=10, noise=5, aa=75, ar=100, cutoff=85, res=25, lrate=20, ldepth=60, chorus=35, rev_mix=55),
        pad("SLOW CELLO", a_wave=BOWED, a_pos=70, b_lvl=0, sub=25, aa=100, cutoff=65, res=18, ldest=PITCH, lrate=60, ldepth=2, chorus=0, rev_mix=65, rev_size=105, rev_tone=40, drift=35),
        pad("DUST CHOIR", a_wave=CHOIR, a_pos=60, b_wave=CHOIR, b_pos=30, b_semi=12, b_lvl=40, noise=30, ftype=BP, cutoff=88, res=20, lshape=SH, lrate=30, ldepth=25, chorus=30, rev_mix=80, rev_tone=35, drift=60),
        pad("HALO DRIFT", a_wave=HALO, a_pos=20, b_wave=HALO, b_pos=80, b_fine=-9, cutoff=98, lshape=SAW, lrate=6, ldest=POS_AB, ldepth=100, chorus=0, rev_mix=85, rev_size=118, rev_tone=75, drift=100),
        pad("SOFT WARMTH", a_wave=SOFT, a_pos=60, b_wave=SOFT, b_pos=20, b_semi=12, b_lvl=60, b_fine=5, aa=80, cutoff=75, chorus=30, rev_mix=50, rev_size=80),
        pad("FROSTED", a_wave=GLASS, a_pos=70, b_wave=GLASS, b_pos=30, b_warp=SYNC, b_amt=30, b_semi=12, ftype=HP, cutoff=45, res=20, chorus=40, rev_mix=90, rev_size=112, rev_tone=95),
        pad("TIDE", a_wave=WARM, a_pos=80, b_wave=BASIC, b_pos=70, b_fine=15, cutoff=60, res=45, ldest=CUTOFF, lrate=10, ldepth=55, chorus=35, rev_mix=60),
    ]),
    ("PADS 2", [   # shimmer and air
        pad("SHIMMER", a_wave=HALO, a_pos=90, b_wave=GLASS, b_pos=60, b_semi=19, b_lvl=40, cutoff=110, ldepth=40, lrate=30, dly_mix=40, dly_time=D8D, dly_fb=75, rev_mix=95, rev_size=122, rev_tone=100, drift=20),
        pad("NORTHERN", a_wave=GLASS, a_pos=20, b_wave=HALO, b_pos=40, b_semi=7, b_fine=4, cutoff=96, lshape=TRI, lrate=14, ldest=POS_B, ldepth=90, chorus=55, rev_mix=80, rev_size=110, rev_tone=85),
        pad("SNOWFIELD", a_wave=SOFT, a_pos=100, b_wave=HALO, b_pos=10, b_semi=24, b_lvl=35, noise=12, ftype=HP, cutoff=30, res=5, aa=105, rev_mix=95, rev_size=125, rev_tone=110),
        pad("CLOUD BANK", a_wave=WARM, a_pos=60, a_warp=MIRROR, a_amt=30, b_wave=CHOIR, b_pos=50, b_semi=-12, b_lvl=55, cutoff=82, lshape=TRI, lrate=9, ldest=POS_AB, ldepth=50, chorus=70, rev_mix=75, rev_size=110),
        pad("AURORA", a_wave=DIGI, a_pos=30, a_warp=BEND, a_amt=40, b_wave=HALO, b_pos=70, b_semi=12, b_fine=6, cutoff=90, res=25, lshape=SINE, lrate=16, ldest=POS_A, ldepth=110, chorus=40, rev_mix=85, rev_size=115, rev_tone=80, drift=35),
        pad("WHITE ROOM", a_wave=SOFT, a_pos=40, b_wave=HALO, b_pos=110, b_semi=12, b_lvl=60, b_fine=3, cutoff=100, aa=60, chorus=0, rev_mix=100, rev_size=100, rev_tone=110, drift=5),
        pad("STARLIGHT", a_wave=CHIME, a_pos=30, b_wave=HALO, b_pos=60, b_semi=12, b_lvl=50, aa=75, cutoff=104, dly_mix=45, dly_time=D4, dly_fb=70, rev_mix=80, rev_size=120, rev_tone=90),
        pad("SILK", a_wave=PWM, a_pos=60, a_warp=PWMW, a_amt=50, b_wave=SOFT, b_pos=60, b_fine=20, cutoff=88, ldest=POS_A, lshape=TRI, lrate=22, ldepth=70, chorus=90, rev_mix=50, rev_size=85),
        pad("GLASSHOUSE", a_wave=GLASS, a_pos=100, a_warp=FM, a_amt=20, b_wave=SOFT, b_pos=0, b_semi=12, b_lvl=60, ftype=BP, cutoff=95, res=20, drive=25, lrate=12, ldest=CUTOFF, ldepth=30, rev_mix=85, rev_tone=95),
        pad("HIGH NOON", a_wave=BRASS, a_pos=90, b_wave=HALO, b_pos=90, b_semi=12, ftype=HP, cutoff=55, res=15, aa=85, chorus=45, rev_mix=70, rev_size=100, rev_tone=100),
        pad("ANGEL VOX", a_wave=CHOIR, a_pos=110, b_wave=CHOIR, b_pos=80, b_semi=12, b_lvl=50, b_fine=-7, cutoff=105, ldest=POS_AB, lshape=TRI, lrate=11, ldepth=35, chorus=60, rev_mix=90, rev_size=118, rev_tone=85, dly_mix=20, dly_time=D2, dly_fb=40),
        pad("SUNMOTE", a_wave=HALO, a_pos=60, b_wave=DIGI, b_pos=20, b_semi=12, b_lvl=60, drive=30, cutoff=100, lshape=SH, lrate=20, ldest=POS_A, ldepth=80, dly_mix=30, dly_time=D8, dly_fb=55, rev_mix=70, rev_size=105, rev_tone=90),
        pad("ICE SHEET", a_wave=GLASS, a_pos=0, b_wave=GLASS, b_pos=127, b_semi=-12, b_fine=2, ftype=HP, cutoff=38, res=40, aa=115, ar=120, ldest=CUTOFF, lrate=5, ldepth=40, rev_mix=95, rev_size=127, rev_tone=100, chorus=10),
        pad("BRIGHTSIDE", a_wave=BASIC, a_pos=80, b_wave=BASIC, b_pos=90, b_fine=-14, cutoff=92, res=10, aa=70, ar=95, chorus=100, rev_mix=55, rev_size=90, rev_tone=80, drift=40),
        pad("PRISM FALL", a_wave=DIGI, a_pos=100, b_wave=CHIME, b_pos=40, b_semi=7, ldest=POS_AB, lshape=SAW, lrate=24, ldepth=120, cutoff=97, dly_mix=50, dly_time=D4T, dly_fb=65, rev_mix=75, rev_size=110, rev_tone=90),
        pad("HALF LIGHT", a_wave=SOFT, a_pos=80, b_wave=CHOIR, b_pos=20, b_lvl=60, cutoff=84, res=10, aa=100, ldest=CUTOFF, lshape=SINE, lrate=8, ldepth=25, chorus=40, rev_mix=80, rev_size=112, rev_tone=70),
    ]),
    ("PADS 3", [   # dark, low and deep
        pad("UNDERTOW", a_wave=WARM, a_pos=20, b_wave=BOWED, b_pos=30, b_semi=-12, b_lvl=70, sub=30, cutoff=55, res=30, ldest=CUTOFF, lrate=6, ldepth=40, rev_mix=70, rev_size=115, rev_tone=25, drift=45),
        pad("CATHEDRAL", a_wave=ORGAN, a_pos=110, b_wave=ORGAN, b_pos=50, b_semi=-12, b_lvl=70, b_fine=0, aa=90, cutoff=78, chorus=10, rev_mix=110, rev_size=127, rev_tone=50, drift=0),
        pad("DEEP BOWED", a_wave=BOWED, a_pos=100, b_wave=BOWED, b_pos=60, b_semi=-12, b_fine=12, cutoff=62, res=25, aa=110, fenv=12, fa=110, fd=115, fs=110, rev_mix=75, rev_size=120, rev_tone=35, drift=55),
        pad("NIGHT HORN", a_wave=BRASS, a_pos=50, b_wave=REED, b_pos=40, b_semi=-12, b_lvl=60, cutoff=58, res=15, ldest=PITCH, lrate=50, ldepth=1, chorus=20, rev_mix=80, rev_size=112, rev_tone=30, drift=30),
        pad("CAVERN", a_wave=VOCAL, a_pos=10, b_wave=WARM, b_pos=40, b_semi=-24, b_lvl=60, ftype=BP, cutoff=60, res=50, lshape=TRI, lrate=7, ldest=POS_A, ldepth=90, rev_mix=95, rev_size=125, rev_tone=20, dly_mix=30, dly_time=D2, dly_fb=60),
        pad("SMOKE", a_wave=REED, a_pos=10, b_wave=SOFT, b_pos=40, b_lvl=60, noise=40, cutoff=50, res=10, aa=110, ldest=CUTOFF, lshape=SH, lrate=10, ldepth=20, chorus=40, rev_mix=70, rev_size=105, rev_tone=25, drift=70),
        pad("MOTHERSHIP", a_pos=100, a_warp=SYNC, a_amt=20, b_wave=GROWL, b_pos=20, b_semi=-12, b_lvl=50, sub=40, cutoff=48, res=60, ldest=CUTOFF, lrate=4, ldepth=50, rev_mix=60, rev_size=110, rev_tone=30),
        pad("BLACK SEA", a_wave=WARM, a_pos=110, b_wave=WARM, b_pos=110, b_fine=-20, sub=35, noise=20, cutoff=45, res=35, ldest=CUTOFF, lrate=3, ldepth=60, chorus=30, rev_mix=80, rev_size=118, rev_tone=15, drift=80),
        pad("MONOLITH", a_wave=BOWED, a_pos=127, b_wave=BRASS, b_pos=100, b_semi=7, b_lvl=55, sub=20, cutoff=66, res=20, fenv=25, fa=120, fd=120, fs=100, aa=115, ar=120, chorus=0, rev_mix=85, rev_size=124, rev_tone=35, drift=20),
        pad("OLD FILM", a_wave=WARM, a_pos=50, b_wave=ORGAN, b_pos=30, b_semi=12, b_lvl=35, noise=25, ftype=BP, cutoff=75, res=15, ldest=PITCH, lshape=SINE, lrate=35, ldepth=3, chorus=50, rev_mix=55, rev_size=90, rev_tone=35, drift=110),
        pad("HOLLOW HILL", a_wave=SOFT, a_pos=50, b_wave=REED, b_pos=60, b_semi=-12, b_lvl=50, b_fine=0, cutoff=60, res=10, aa=90, chorus=15, rev_mix=60, rev_size=100, rev_tone=40),
        pad("SLOW STORM", a_wave=GROWL, a_pos=30, b_wave=WARM, b_pos=70, b_fine=18, noise=20, cutoff=52, res=40, ldest=CUTOFF, lshape=TRI, lrate=5, ldepth=80, rev_mix=75, rev_size=118, rev_tone=30, drift=50),
        pad("PEAT", a_wave=VOCAL, a_pos=60, b_wave=BOWED, b_pos=20, b_semi=-12, b_lvl=55, cutoff=54, res=20, ldest=POS_A, lshape=SINE, lrate=9, ldepth=60, chorus=35, rev_mix=60, rev_size=100, rev_tone=25),
        pad("DEPTHS", a_wave=SOFT, a_pos=10, b_wave=HALO, b_pos=30, b_semi=-12, b_lvl=50, sub=50, cutoff=70, aa=110, ar=120, chorus=0, rev_mix=90, rev_size=125, rev_tone=30, dly_mix=25, dly_time=D2, dly_fb=70),
        pad("GREY CHOIR", a_wave=CHOIR, a_pos=40, b_wave=CHOIR, b_pos=40, b_semi=-12, b_fine=15, ftype=LP, cutoff=58, res=25, lshape=TRI, lrate=8, ldest=POS_AB, ldepth=40, chorus=50, rev_mix=85, rev_size=120, rev_tone=25, drift=40),
        pad("EMBERS", a_wave=WARM, a_pos=100, a_warp=BEND, a_amt=30, b_wave=BRASS, b_pos=10, b_lvl=50, drive=25, cutoff=50, res=45, fenv=15, fa=100, fd=110, fs=90, chorus=25, rev_mix=60, rev_size=100, rev_tone=35),
    ]),
    ("PADS 4", [   # moving, rhythmic and strange
        pad("PULSE GLOW", a_wave=PWM, a_pos=40, b_wave=SOFT, b_pos=50, b_semi=12, b_lvl=40, cutoff=80, ldest=CUTOFF, lshape=TRI, lrate=55, ldepth=35, dly_mix=40, dly_time=D8D, dly_fb=60, rev_mix=60),
        pad("TIDEPOOL", a_wave=DIGI, a_pos=60, b_wave=GLASS, b_pos=40, b_semi=7, ldest=POS_AB, lshape=SH, lrate=50, ldepth=90, cutoff=92, dly_mix=45, dly_time=D8, dly_fb=65, rev_mix=70, rev_tone=80),
        pad("BREATHING", a_wave=CHOIR, a_pos=50, b_wave=WARM, b_pos=40, b_lvl=50, noise=20, cutoff=70, res=30, ldest=CUTOFF, lshape=SINE, lrate=20, ldepth=70, chorus=30, rev_mix=70),
        pad("MORPHOSIS", a_wave=VOCAL, a_pos=0, b_wave=DIGI, b_pos=0, b_semi=12, b_lvl=45, ldest=POS_AB, lshape=TRI, lrate=14, ldepth=127, cutoff=90, chorus=40, rev_mix=65, rev_size=100),
        pad("TREMOLO", a_wave=ORGAN, a_pos=60, b_wave=SOFT, b_pos=60, b_semi=12, b_lvl=50, cutoff=75, res=30, ldest=CUTOFF, lshape=SINE, lrate=75, ldepth=45, chorus=50, rev_mix=60),
        pad("GATED SUN", a_wave=BRASS, a_pos=70, b_wave=HALO, b_pos=50, b_lvl=55, cutoff=82, res=30, ldest=CUTOFF, lshape=SQUARE, lrate=58, ldepth=40, dly_mix=35, dly_time=D4, dly_fb=45, rev_mix=55),
        pad("WARP FIELD", a_pos=30, a_warp=FM, a_amt=40, b_wave=SOFT, b_pos=0, b_semi=7, b_lvl=60, cutoff=88, lshape=SINE, lrate=12, ldest=POS_A, ldepth=50, chorus=30, rev_mix=75, rev_size=108, drift=60),
        pad("SYNC SWELL", a_wave=WARM, a_pos=60, a_warp=SYNC, a_amt=10, b_wave=WARM, b_pos=60, b_semi=-12, b_lvl=50, fenv=30, fa=110, fd=110, fs=60, cutoff=60, res=25, aa=100, rev_mix=70, drift=30),
        pad("ROTOR", a_wave=ORGAN, a_pos=90, b_wave=ORGAN, b_pos=40, b_semi=12, b_lvl=45, b_fine=-5, cutoff=86, ldest=PITCH, lshape=SINE, lrate=80, ldepth=1, chorus=110, rev_mix=45, rev_size=80, drift=10),
        pad("DIGI RAIN", a_wave=DIGI, a_pos=80, b_wave=CHIME, b_pos=20, b_semi=24, b_lvl=30, ldest=POS_A, lshape=SH, lrate=70, ldepth=110, cutoff=100, dly_mix=55, dly_time=D16, dly_fb=70, rev_mix=60, rev_tone=90),
        pad("LUNAR TIDE", a_wave=HALO, a_pos=40, b_wave=BOWED, b_pos=50, b_semi=-12, b_lvl=55, ldest=CUTOFF, lshape=SAW, lrate=4, ldepth=70, cutoff=66, res=35, rev_mix=85, rev_size=120, rev_tone=60, drift=60),
        pad("FLUTTER", a_wave=REED, a_pos=80, b_wave=SOFT, b_pos=30, b_semi=12, b_lvl=50, ldest=PITCH, lshape=SH, lrate=95, ldepth=1, cutoff=85, chorus=30, rev_mix=55, drift=90),
        pad("HEARTBEAT", a_wave=SOFT, a_pos=90, b_wave=WARM, b_pos=30, b_semi=-12, b_lvl=60, sub=30, ldest=CUTOFF, lshape=SQUARE, lrate=35, ldepth=30, cutoff=60, res=20, dly_mix=30, dly_time=D4, dly_fb=30, rev_mix=50),
        pad("SPIRAL", a_wave=GROWL, a_pos=60, b_wave=HALO, b_pos=60, b_semi=7, b_lvl=50, ldest=POS_AB, lshape=SAW, lrate=30, ldepth=80, cutoff=78, res=30, chorus=60, dly_mix=30, dly_time=D4T, dly_fb=55, rev_mix=70),
        pad("WAVERING", a_wave=BOWED, a_pos=50, b_wave=BOWED, b_pos=50, b_fine=-25, ldest=PITCH, lshape=TRI, lrate=20, ldepth=2, cutoff=72, chorus=20, rev_mix=65, rev_size=105, drift=100),
        pad("FAR SIGNAL", a_wave=VOCAL, a_pos=90, b_wave=DIGI, b_pos=50, b_semi=19, b_lvl=35, ftype=BP, cutoff=90, res=30, drive=30, ldest=CUTOFF, lshape=SH, lrate=25, ldepth=30, noise=15, dly_mix=50, dly_time=D4D, dly_fb=80, rev_mix=80, rev_size=115, rev_tone=60),
    ]),
    ("KEYS", [
        key("TINE EP", a_wave=TINE, a_pos=20, b_wave=SOFT, b_pos=0, b_lvl=40, fenv=15, cutoff=85, ad=95, ar=75, ldest=CUTOFF, lshape=SINE, lrate=70, ldepth=8, chorus=35),
        key("ROUND EP", a_wave=TINE, a_pos=70, b_wave=SOFT, b_pos=20, b_semi=12, b_lvl=20, cutoff=72, ad=92, as_=40, ar=80, chorus=60, rev_mix=50),
        key("GLASS KEY", a_wave=GLASS, a_pos=40, b_wave=GLASS, b_pos=80, b_warp=FM, b_amt=30, b_semi=12, fenv=0, cutoff=95, res=20, ad=85, as_=30, ar=70, fd=60, fs=40, fr=60),
        key("MUSIC BOX", a_wave=CHIME, a_pos=0, b_wave=SOFT, b_pos=0, b_semi=24, b_lvl=30, fenv=0, cutoff=110, ad=80, as_=0, ar=85, rev_mix=55, rev_size=90, rev_tone=90, dly_mix=20, dly_time=D8D, dly_fb=40),
        key("CELESTA", a_wave=GLASS, a_pos=90, a_warp=FM, a_amt=20, b_wave=SOFT, b_pos=0, b_semi=12, b_lvl=50, fenv=0, cutoff=105, ad=86, as_=0, ar=80, rev_mix=50, rev_tone=80),
        key("WARM KEYS", a_wave=WARM, a_pos=40, b_wave=WARM, b_pos=40, b_fine=7, cutoff=50, res=15, fenv=35, fd=75, fs=10, ad=90, as_=40, ar=75, chorus=40),
        key("FELT PIANO", a_wave=SOFT, a_pos=70, b_wave=TINE, b_pos=80, b_lvl=30, noise=10, cutoff=60, fenv=25, fd=60, ad=92, as_=0, ar=78, rev_mix=50, rev_tone=45, drift=15),
        key("ORGAN KEY", a_wave=ORGAN, a_pos=50, b_wave=ORGAN, b_pos=90, b_lvl=40, fenv=0, cutoff=90, ad=70, as_=100, ar=50, ldest=PITCH, lrate=85, ldepth=1, chorus=80),
        key("HARP", a_wave=DIGI, a_pos=20, b_wave=SOFT, b_pos=30, b_semi=12, b_lvl=30, cutoff=70, fenv=40, fd=70, ad=90, as_=0, ar=85, rev_mix=55, rev_size=95),
        key("KALIMBA", a_wave=TINE, a_pos=0, b_wave=SOFT, b_pos=0, b_semi=24, b_lvl=25, cutoff=88, fenv=10, ad=78, as_=0, ar=72, dly_mix=25, dly_time=D8, dly_fb=35, rev_mix=40),
        key("MALLET", a_wave=SOFT, a_pos=0, a_warp=FM, a_amt=35, b_wave=SOFT, b_pos=0, b_semi=12, b_lvl=0, fenv=0, cutoff=100, ad=84, as_=0, ar=78, rev_mix=45),
        key("DREAM PNO", a_wave=TINE, a_pos=40, b_wave=GLASS, b_pos=20, b_semi=12, b_lvl=25, cutoff=80, fenv=20, ad=96, as_=10, ar=90, chorus=45, dly_mix=40, dly_time=D4D, dly_fb=60, rev_mix=70, rev_size=110, rev_tone=60, drift=20),
        key("LOFI KEYS", a_wave=WARM, a_pos=70, b_wave=TINE, b_pos=50, b_lvl=50, noise=18, cutoff=58, fenv=10, ad=88, as_=30, ar=70, chorus=70, rev_mix=35, drift=90),
        key("VIBES", a_wave=SOFT, a_pos=20, b_wave=CHIME, b_pos=80, b_semi=12, b_lvl=30, cutoff=80, fenv=0, ad=95, as_=0, ar=88, ldest=CUTOFF, lshape=SINE, lrate=72, ldepth=30, res=25, rev_mix=50),
        key("HOLLOW KEY", a_wave=REED, a_pos=30, b_wave=SOFT, b_pos=40, b_lvl=40, cutoff=70, fenv=30, fd=72, ad=88, as_=20, ar=75, rev_mix=45),
        key("PLUCK", a_wave=DIGI, a_pos=50, b_pos=60, b_lvl=40, b_fine=6, sub=20, cutoff=40, res=55, fenv=45, ad=62, as_=0, ar=55, fd=55, fs=0, fr=40, rev_mix=30, chorus=0, drift=0),
    ]),
    ("BELLS", [
        bell("FM BELL", a_pos=0, a_warp=FM, a_amt=70, b_pos=0, b_semi=19, ad=88, ar=85, fd=70, fr=70, rev_mix=40, rev_size=85),
        bell("CHIME BELL", a_wave=CHIME, a_pos=10, ad=104, ar=104),
        bell("TEMPLE", a_wave=CHIME, a_pos=40, b_wave=SOFT, b_pos=0, b_semi=-12, b_lvl=40, ad=112, ar=112, rev_mix=75, rev_size=120, rev_tone=55),
        bell("SHIMR BELL", a_wave=HALO, a_pos=100, b_wave=CHIME, b_pos=0, b_semi=12, b_lvl=70, drive=30, ad=100, ar=100, dly_mix=45, dly_time=D8D, dly_fb=70, rev_mix=80, rev_size=118, rev_tone=100),
        bell("GLASS BELL", a_wave=GLASS, a_pos=60, a_warp=FM, a_amt=45, ad=96, ar=96, rev_tone=95),
        bell("BOWL", a_wave=SOFT, a_pos=0, b_wave=SOFT, b_pos=0, b_semi=7, b_fine=13, b_lvl=70, aa=30, ad=118, ar=118, ldest=PITCH, lrate=30, ldepth=1, rev_mix=70, rev_size=115, rev_tone=60),
        bell("WIND CHIME", a_wave=CHIME, a_pos=0, b_wave=CHIME, b_pos=50, b_semi=24, b_lvl=50, ftype=HP, cutoff=60, ad=95, ar=95, rev_mix=65, rev_tone=110, dly_mix=30, dly_time=D16, dly_fb=40),
        bell("CRYSTAL", a_wave=GLASS, a_pos=127, b_wave=DIGI, b_pos=80, b_semi=24, b_lvl=30, ad=90, ar=92, rev_mix=60, rev_tone=110),
        bell("CATHEDRAL B", a_wave=CHIME, a_pos=80, b_wave=CHIME, b_pos=20, b_semi=-12, b_fine=4, b_lvl=50, ad=118, ar=120, rev_mix=110, rev_size=127, rev_tone=50),
        bell("DARK BELL", a_pos=0, a_warp=FM, a_amt=40, b_semi=12, cutoff=70, res=10, ad=108, ar=108, rev_mix=60, rev_size=110, rev_tone=30),
        bell("BELL PAD", a_wave=CHIME, a_pos=50, b_wave=HALO, b_pos=40, b_semi=12, b_lvl=50, aa=55, ad=110, as_=70, ar=110, chorus=40, rev_mix=75, rev_size=110),
        bell("TUBULAR", a_wave=CHIME, a_pos=20, a_warp=FM, a_amt=15, b_wave=ORGAN, b_pos=0, b_lvl=30, ad=110, ar=108, rev_mix=55, rev_size=95),
        bell("GAMELAN", a_wave=SOFT, a_pos=30, a_warp=FM, a_amt=55, b_wave=CHIME, b_pos=30, b_semi=5, b_fine=30, b_lvl=40, ad=98, ar=98, rev_mix=45, rev_size=90),
        bell("ICE DROPS", a_wave=DIGI, a_pos=20, b_wave=GLASS, b_pos=100, b_semi=12, b_lvl=40, ad=80, ar=82, dly_mix=50, dly_time=D8T, dly_fb=60, rev_mix=60, rev_tone=110),
        bell("STAR DUST", a_wave=HALO, a_pos=127, b_wave=SOFT, b_pos=0, b_semi=24, b_lvl=40, ftype=HP, cutoff=50, ad=86, ar=90, dly_mix=45, dly_time=D4T, dly_fb=65, rev_mix=85, rev_size=120, rev_tone=110),
        bell("ECHO BELL", a_wave=TINE, a_pos=0, a_warp=FM, a_amt=25, b_wave=SOFT, b_pos=0, b_lvl=60, drive=20, ad=94, ar=94, dly_mix=60, dly_time=D8D, dly_fb=85, rev_mix=50),
    ]),
    ("LEADS", [
        lead("FLUTE", a_wave=SOFT, a_pos=20, b_lvl=0, noise=12, cutoff=90, ldepth=2, lrate=72),
        lead("OCARINA", a_wave=SOFT, a_pos=0, b_wave=SOFT, b_pos=30, b_semi=12, b_lvl=20, noise=6, cutoff=95, ldepth=2, lrate=65, rev_mix=55),
        lead("WHISTLER", a_wave=SOFT, a_pos=0, b_lvl=0, cutoff=100, res=10, noise=25, glide=40, ldepth=3, dly_mix=45, dly_time=D4T, rev_mix=60),
        lead("SOFT SAW", a_wave=WARM, a_pos=50, b_wave=WARM, b_pos=50, b_fine=10, cutoff=72, res=15, glide=35, chorus=40),
        lead("BRASS LEAD", a_wave=BRASS, a_pos=60, b_lvl=40, b_semi=-12, fenv=25, fa=40, fd=80, fs=60, cutoff=68, ldepth=1, rev_mix=50),
        lead("REED LEAD", a_wave=REED, a_pos=60, b_lvl=0, cutoff=80, ldepth=2, lrate=68, chorus=10),
        lead("VOX LEAD", a_wave=CHOIR, a_pos=80, b_wave=CHOIR, b_pos=30, b_semi=12, b_lvl=30, cutoff=95, ldest=POS_A, lshape=TRI, lrate=25, ldepth=60, rev_mix=60, rev_size=100),
        lead("GLASS LEAD", a_wave=GLASS, a_pos=80, b_wave=GLASS, b_pos=20, b_semi=12, b_lvl=40, cutoff=100, ldepth=1, dly_mix=45, rev_mix=55, rev_tone=90),
        lead("ECHO LEAD", a_wave=BASIC, a_pos=30, b_wave=SOFT, b_pos=20, b_semi=12, b_lvl=30, cutoff=80, dly_mix=60, dly_time=D4D, dly_fb=75, rev_mix=60, rev_size=105),
        lead("SYNC LEAD", a_pos=75, a_warp=SYNC, a_amt=50, b_wave=PWM, b_pos=10, b_semi=12, b_fine=5, drive=20, glide=30, res=35, fenv=15, aa=0, fd=50, fs=50, fr=30, lrate=75, ldepth=3, dly_mix=25),
        lead("PWM LEAD", a_wave=PWM, a_pos=40, b_wave=PWM, b_pos=80, b_fine=-8, ldest=POS_AB, lshape=TRI, lrate=30, ldepth=50, cutoff=80, chorus=30),
        lead("ROUND LEAD", a_pos=30, b_lvl=0, sub=30, cutoff=60, res=35, fenv=20, glide=45, ldepth=2, dly_mix=30),
        lead("HALO LEAD", a_wave=HALO, a_pos=70, b_wave=SOFT, b_pos=0, b_lvl=50, cutoff=100, ldepth=2, dly_mix=50, dly_time=D8D, dly_fb=65, rev_mix=70, rev_size=110, rev_tone=90),
        lead("FIFTH LEAD", a_wave=SOFT, a_pos=10, b_wave=SOFT, b_pos=40, b_semi=7, b_lvl=45, cutoff=110, res=0, glide=50, ldepth=3, lrate=60, dly_mix=40, dly_time=D2, dly_fb=55, rev_mix=55),
        lead("BOWED LEAD", a_wave=BOWED, a_pos=90, b_lvl=0, aa=40, cutoff=75, ldepth=3, lrate=64, rev_mix=60, rev_size=100, drift=30),
        lead("DIGI ARP", a_wave=DIGI, a_pos=30, b_wave=DIGI, b_pos=70, b_warp=BEND, b_amt=50, b_semi=12, b_fine=4, glide=0, aa=0, ad=60, as_=40, ar=40, fd=55, fs=20, fr=40, fenv=20, res=30, lrate=70, lshape=SH, ldest=POS_A, ldepth=90, dly_mix=35, dly_time=D8, rev_mix=30),
    ]),
    ("DRONES", [   # textures, drones and a few warm basses
        drone("WIND", a_lvl=0, b_lvl=0, sub=0, noise=127, ftype=BP, cutoff=74, res=45, ldest=CUTOFF, lshape=TRI, lrate=10, ldepth=70, rev_mix=60),
        drone("OCEAN", a_lvl=0, b_lvl=0, sub=0, noise=127, cutoff=60, res=10, ldest=CUTOFF, lshape=SINE, lrate=14, ldepth=90, rev_mix=50, chorus=0),
        drone("LOW HUM", a_wave=BOWED, a_pos=60, b_wave=BOWED, b_pos=40, b_semi=-12, cutoff=55, res=25, ldest=CUTOFF, ldepth=25),
        drone("TAPE LOOP", a_wave=WARM, a_pos=60, b_wave=CHOIR, b_pos=40, b_semi=7, b_lvl=50, noise=30, cutoff=62, drift=127, chorus=60, ldest=PITCH, lshape=SINE, lrate=30, ldepth=2),
        drone("RADIO", a_wave=DIGI, a_pos=40, b_wave=VOCAL, b_pos=40, b_lvl=60, noise=40, ftype=BP, cutoff=85, res=70, ldest=POS_AB, lshape=SH, lrate=40, ldepth=100, rev_mix=50, dly_mix=30, dly_time=D8T, dly_fb=60),
        drone("HAUNT", a_wave=VOCAL, a_pos=100, b_wave=CHOIR, b_pos=100, b_semi=-12, ftype=BP, cutoff=70, res=55, ldest=POS_AB, lshape=TRI, lrate=6, ldepth=80, rev_mix=90, rev_size=125, rev_tone=35),
        drone("DEEP SPACE", a_wave=HALO, a_pos=30, b_wave=SOFT, b_pos=0, b_semi=-24, b_lvl=60, ldest=POS_A, lshape=SAW, lrate=3, ldepth=127, cutoff=80, rev_mix=110, rev_size=127, rev_tone=55, dly_mix=35, dly_time=D2, dly_fb=80),
        drone("ORGAN HUM", a_wave=ORGAN, a_pos=10, b_wave=ORGAN, b_pos=60, b_semi=-12, b_lvl=60, b_fine=0, cutoff=70, ldest=CUTOFF, ldepth=15, chorus=60),
        drone("BREATH", a_wave=REED, a_pos=0, b_lvl=0, noise=70, ftype=BP, cutoff=78, res=40, ldest=CUTOFF, lrate=16, ldepth=50, rev_mix=65),
        drone("STATIC", a_wave=GROWL, a_pos=100, b_wave=DIGI, b_pos=100, b_semi=12, noise=50, ftype=HP, cutoff=70, res=30, ldest=CUTOFF, lshape=SH, lrate=60, ldepth=40, rev_mix=55, drift=80),
        drone("GROWL", a_wave=GROWL, a_pos=60, a_warp=BEND, a_amt=40, b_wave=GROWL, b_pos=80, b_fine=10, sub=40, drive=60, cutoff=70, res=60, fenv=10, aa=0, ad=70, as_=100, ar=25, fd=60, fs=40, fr=30, lrate=55, ldest=POS_AB, ldepth=70, chorus=0, rev_mix=20, drift=0),
        bass("WARM BASS", a_wave=WARM, a_pos=40, b_wave=WARM, b_pos=40, b_semi=-12, cutoff=50, fenv=25),
        bass("SOFT BASS", a_wave=SOFT, a_pos=30, b_lvl=0, sub=50, drive=10, cutoff=70, res=5, fenv=0, ar=50),
        bass("REESE", b_lvl=90, b_fine=25, sub=60, drive=30, cutoff=55, res=30, fenv=5, aa=5, as_=110, ar=35, ldest=CUTOFF, lrate=20, ldepth=30),
        bass("SUB BASS", a_pos=0, b_pos=0, b_lvl=0, b_fine=0, sub=100, drive=30, glide=10, cutoff=70, res=10, fenv=0, as_=110, ar=30),
        P("INIT"),
    ]),
]

def values(kw):
    v = dict(INIT)
    for k, x in kw.items():
        if k not in v:
            raise SystemExit("unknown parameter " + k)
        v[k] = x
    out = []
    for k in ORDER:
        x = v[k]
        lo, hi = RANGE.get(k, (0, 127))
        if not lo <= x <= hi:
            raise SystemExit("%s out of range: %d" % (k, x))
        out.append(x)
    return out

def main():
    assert len(BANKS) == 8
    names = set()
    rows = []
    for bank, sounds in BANKS:
        if len(sounds) > 16:
            raise SystemExit(bank + ": more than 16 sounds")
        for i in range(16):
            name, kw = sounds[i] if i < len(sounds) else ("INIT", {})
            if len(name) > 11:
                raise SystemExit("name too long: " + name)
            if name != "INIT" and name in names:
                raise SystemExit("name twice: " + name)
            names.add(name)
            rows.append('    {"%s", {%s}},' % (name, ", ".join(map(str, values(kw)))))
    if "--list" in sys.argv:
        for bank, sounds in BANKS:
            print(bank + ": " + ", ".join(n for n, _ in sounds))
        return
    out = ["/* generated by tools/presets.py: do not edit */",
           "static const char *const BANK_NAME[NBANK] = {%s};" % ", ".join('"%s"' % b for b, _ in BANKS),
           "static const preset_t FACTORY[NPRESET] = {"] + rows + ["};", ""]
    open("presets.h", "w").write("\n".join(out))

main()
