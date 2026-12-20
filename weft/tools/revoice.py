# SPDX-License-Identifier: MPL-2.0
"""(0.19.7) Loom's pads and strings, each given a character of its own in Chapmania.

Loom's 64 pads came over with one envelope, one reverb, one chorus and Loom's single LFO, so many sounded alike.
Each entry here changes a Loom sound (by its name) after loom_presets.py has converted it: the values named replace
Loom's, the rest stay. Keys are pv.py's. The comment says what the sound is meant to be."""

REVOICE = {
    # ---- PADS 1: slow swells (bowed, brass, tape)
    "LID SWELL": dict(  # the slowest bowed swell: a long cathedral, tape-soft, the filter breathing
        e1=(112, 100, 120, 118), ft="LP24", cut=70, res=12, wow=22, flut=6, rvtype="CATHEDRAL", rv=80, rvs=118,
        rvt=40, pre=40, l2=("DRIFT", 14, "O1_POS", 35), ch=0),
    "TAPE HYMN": dict(  # a hymn on worn cassette: wow, saturation, a small plate, close
        e1=(78, 95, 112, 92), wow=75, flut=28, sat=45, eqh=-18, rvtype="PLATE", rv=42, rvs=70, ch=0, cut=66, drift=40),
    "BRASS DAWN": dict(  # brass rising out of the dark: the filter opens over seconds, the pitch settles from below
        ft="LP24", cut=48, res=28, fenv=34, e2=(112, 115, 105, 100), e3=(0, 88, 0, 60), e3dst="PITCH", e3amt=-3,
        drv=22, rvtype="HALL", rv=65, rvt=35),
    "CHOIR MIST": dict(  # a breathy choir in a cloud: vowels moving, air under it
        t2="AIR", p2=40, o2=60, nz=18, ncol=80, chm="ENSEMBLE", ch=55, rvtype="CLOUD", rv=78, rvs=110,
        l1=("TRI", 26, "O1_POS", 80)),
    "GLASS AIR": dict(  # thin, high and airy: low end cut, shimmer and a bright plate
        t2="AIR", p2=70, f2t="HP", f2cut=38, shim=35, rvtype="PLATE", rv=85, rvt=95, pre=60, e1=(100, 95, 115, 112)),
    "ORGAN LOFT": dict(  # a pipe organ in a stone church: quick to speak, full sustain, slow vibrato
        e1=(38, 80, 127, 92), chm="VIBRATO", ch=35, chr=20, rvtype="CATHEDRAL", rv=70, rvs=112, eql=10, l1=("TRI", 0, "NONE", 0)),
    "REED FOG": dict(  # a harmonium in fog: nasal band-pass, a tube, a dark room
        t2="TUBE", p2=40, res=42, l1=("DRIFT", 30, "CUT1", 20), rvtype="DARK", rv=70, wow=15, e1=(88, 95, 112, 100)),
    "VOX PAD": dict(  # close vowels, dry room, slow auto-pan
        rvtype="ROOM", rv=40, mo="PAN", mor=18, mod=55),
    "PWM STRGS": dict(  # the string machine: ensemble chorus, a slow phaser, pulse width moving
        m1="PWM", a1=40, m2="PWM", a2=45, chm="ENSEMBLE", ch=95, chd=70, ph=45, phr=18, phd=70, phf=30, ft="LP24",
        cut=76, e1=(62, 95, 115, 88), rvtype="HALL", rv=45),
    "MIRRORPAD": dict(  # mirror and pulse in a blooming reverb
        rvtype="BLOOM", rv=60, l2=("TRI", 22, "MUT1", 40)),
    "SLOW CELLO": dict(  # one cello, close: woody body, vibrato that comes in late, a small room
        ft="LP24", cut=60, fkey=70, o1=127, eqm=18, eqf=40, e1=(84, 95, 118, 85),
        l1=("SINE", 72, "PITCH", 3), l1dly=55, l1fade=70, rvtype="CHAMBER", rv=45, rvs=60, drift=15, o3=20),
    "DUST CHOIR": dict(  # an old record of a choir: crushed, crackling noise, stepping vowels
        bits=45, dec=25, nz=22, ncol=120, rvtype="DARK", rv=70),
    "HALO DRIFT": dict(  # halo tables falling forever: endless reverb, shimmer
        rvtype="INFINITE", rv=75, shim=40, e1=(100, 95, 115, 115)),
    "SOFT WARMTH": dict(  # small and warm: a low octave under it, round low-pass, a little room
        ft="LP24", cut=64, o3=40, chm="ENSEMBLE", ch=35, rvtype="ROOM", rv=35, e1=(70, 95, 118, 80)),
    "FROSTED": dict(  # frost: high-passed sync glass through a slow phaser
        ph=60, phr=10, phd=90, phf=60, rvtype="PLATE", rv=80),
    "TIDE": dict(  # waves: the level and the filter rise and fall together, surf noise
        l2=("SINE", 10, "LEVEL", 70), o3=35, nz=24, ncol=30, rvtype="HALL", rv=60, width=100, e1=(100, 95, 115, 110)),
    # ---- PADS 2: shimmer and air
    "SHIMMER": dict(rvtype="CLOUD", shim=60, rv=90),
    "NORTHERN": dict(  # two tables moving against each other, blooming, wide
        l2=("SINE", 20, "O1_POS", 70), rvtype="BLOOM", width=110, chm="ENSEMBLE"),
    "SNOWFIELD": dict(  # snow hiss over a high, cold drone; the tail never quite ends
        t2="AIR", nz=30, ncol=127, rvtype="INFINITE", rv=70, e1=(110, 95, 115, 118)),
    "CLOUD BANK": dict(rvtype="CLOUD", chm="ENSEMBLE", ft="LP24", cut=74),
    "AURORA": dict(  # bending light: the bend mutator drifts, the reverb blooms
        l2=("DRIFT", 18, "MUT1", 50), rvtype="BLOOM", rv=80),
    "WHITE ROOM": dict(  # bright, still, all reverb: a white plate with a long pre-delay
        rvtype="PLATE", rv=110, rvs=95, pre=80, eqh=12, e1=(50, 95, 120, 100)),
    "STARLIGHT": dict(dlm="DIFFUSE", rvtype="CLOUD"),
    "SILK": dict(  # smooth and wide: ensemble, a soft 24 dB filter, widened
        chm="ENSEMBLE", ft="LP24", cut=80, width=115),
    "GLASSHOUSE": dict(rvtype="CHAMBER", rv=70),
    "HIGH NOON": dict(  # brass in heat haze: quicker, a slow tremolo
        e1=(68, 95, 115, 95), mo="TREMOLO", mor=22, mod=30, rvtype="HALL"),
    "ANGEL VOX": dict(shim=45, rvtype="CATHEDRAL", f2t="HP", f2cut=30),
    "SUNMOTE": dict(dlm="PING"),
    "ICE SHEET": dict(  # cracking ice: spectral table, a resonant high-pass, endless tail
        t2="SPECTRA", p2=60, rvtype="INFINITE", rv=75),
    "BRIGHTSIDE": dict(  # the 80s poly pad: saws, a filter envelope, fast attack, a plate
        e1=(45, 95, 115, 90), ft="LP24", cut=70, fenv=22, e2=(30, 100, 60, 90), rvtype="PLATE", rv=50, chm="CHORUS"),
    "PRISM FALL": dict(dlm="DIFFUSE", shim=45, e1=(105, 95, 115, 112)),
    "HALF LIGHT": dict(  # dusk: very slow to arrive, a slow phaser, dark reverb
        e1=(112, 95, 115, 112), ph=40, phr=6, phd=80, rvtype="DARK", rv=78),
    # ---- PADS 3: dark, low and deep
    "UNDERTOW": dict(ft="LADDER", res=50, rvtype="DARK"),
    "CATHEDRAL": dict(rvtype="CATHEDRAL", e1=(60, 95, 120, 110)),
    "DEEP BOWED": dict(  # a low string section: ensemble, slow bow, a late vibrato
        chm="ENSEMBLE", ch=70, l1=("SINE", 70, "PITCH", 2), l1dly=70, l1fade=60, rvtype="HALL", rv=70, ft="LP24", cut=66),
    "NIGHT HORN": dict(  # a lone horn at night: close, saturated, quicker
        e1=(80, 95, 112, 95), sat=40, rvtype="ROOM", rv=50, rvs=80),
    "CAVERN": dict(pre=100, rvtype="CATHEDRAL"),
    "SMOKE": dict(flut=40, rvtype="DARK"),
    "MOTHERSHIP": dict(ft="LADDER", res=62, mo="PAN", mor=10, mod=60),
    "BLACK SEA": dict(ft="LP24", cut=42, rvtype="DARK"),
    "MONOLITH": dict(rvtype="INFINITE", rv=60, sat=30),
    "OLD FILM": dict(  # a film projector's sound: heavy wow and flutter, crushed, a small room
        wow=90, flut=60, bits=55, dec=30, rvtype="ROOM", rv=40),
    "HOLLOW HILL": dict(  # a hollow wind over the hill: hollow table, notch filter, chamber
        t1="HOLLOW", p1=50, ft="NOTCH", cut=70, res=40, l1=("SINE", 10, "CUT1", 0), flfo=30, rvtype="CHAMBER"),
    "SLOW STORM": dict(ph=50, phr=8, phd=90, phf=50),
    "PEAT": dict(ft="LP24", sat=50, rvtype="DARK"),
    "DEPTHS": dict(rvtype="INFINITE", rvt=20),
    "GREY CHOIR": dict(rvtype="CLOUD", chm="ENSEMBLE"),
    "EMBERS": dict(  # glowing: driven ladder, a fast-ish swell, the filter flickering
        ft="LADDER", res=60, drv=50, e1=(78, 95, 112, 95), l1=("DRIFT", 50, "CUT1", 0), flfo=18, sat=30, rvtype="ROOM", rv=45),
    # ---- PADS 4: moving, rhythmic and strange
    "PULSE GLOW": dict(mo="PULSE", mor=52, mod=55),
    "TIDEPOOL": dict(  # bubbles: a resonant filter stepping, the tables stepping, ping-pong echoes
        dlm="PING", e1=(40, 95, 110, 100), ft="LP12", res=55, l2=("SH", 50, "CUT1", 25)),
    "BREATHING": dict(l2=("SINE", 20, "LEVEL", 35)),
    "MORPHOSIS": dict(t2="SWEEP"),
    "TREMOLO": dict(  # a vibraphone-style tremolo and a warbling chorus
        l1=("SINE", 0, "NONE", 0), flfo=0, mo="TREMOLO", mor=60, mod=70, chm="VIBRATO"),
    "GATED SUN": dict(mo="PULSE", mor=58, mod=85),
    "WARP FIELD": dict(l2=("DRIFT", 25, "MUT1", 50), rvtype="BLOOM"),
    "SYNC SWELL": dict(e3=(105, 110, 40, 100), e3dst="MUT1", e3amt=40),
    "ROTOR": dict(  # a rotating speaker: vibrato chorus and a fast auto-pan
        chm="VIBRATO", mo="PAN", mor=75, mod=50),
    "DIGI RAIN": dict(dlm="PING", e1=(20, 90, 80, 100)),
    "LUNAR TIDE": dict(t2="SPECTRA", rvtype="CLOUD"),
    "FLUTTER": dict(flut=80),
    "HEARTBEAT": dict(mo="PULSE", mor=30, mod=60),
    "SPIRAL": dict(mo="PAN", mor=45, mod=60, ph=70, phr=30, phf=70, l1=("SAWUP", 40, "O1_POS", 80)),
    "WAVERING": dict(  # seasick bowed strings: a slow flanger, the pan wandering
        t2="HOLLOW", chm="FLANGE", ch=70, l2=("DRIFT", 25, "PAN", 50)),
    "FAR SIGNAL": dict(bits=40, dec=20, rvtype="CLOUD"),
}

RENAME = {}
