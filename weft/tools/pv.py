# SPDX-License-Identifier: MPL-2.0
"""Short names for Chapmania's sound parameters, for the preset scripts (revoice.py, more_presets.py).

A sound is a dict of short keys; sound_pairs() turns it into (C parameter, C value) pairs in a fixed order.
  t1 p1 s1 semi1 fine1          oscillator 1: TABLE (an int or a table name), POSITION, SCAN, SEMI, FINE
  t2 p2 s2 semi2 fine2          oscillator 2
  w3 semi3 fine3                oscillator 3: WAVE (SINE TRI SAW SQUARE), SEMI, FINE
  ncol                          the noise's COLOUR
  m1 a1 msrc1 m2 a2 msrc2       mutators: MODE (SYNC BEND PWM MIRROR FM FOLD CRUSH), AMOUNT, FM SRC (OTHER OSC3)
  o1 o2 o3 nz ring drv spr      mixer: levels, ring, drive, spread
  ft cut res fenv fkey flfo fvel  filter 1 (LP12 LP24 BP HP NOTCH LADDER)
  f2t f2cut f2res f2env f2key   filter 2 (OFF LP BP HP)
  lvl vel pan                   amp
  e1..e4 = (attack, decay, sustain, release); e1h.. hold; e1d.. delay; e3dst e3amt, e4dst e4amt (D_ names)
  l1..l4 = (shape, rate, dest, depth); l1dly l1fade l1key l1ph
  vm glide bend drift voices trans
  arp amode adiv aoct agate atempo alatch aswing aratch achance alen avel   (adiv 0..5: 1/4 1/8 1/8T 1/16 1/16T 1/32)
  ch chr chd chm                chorus mix, rate, depth, mode (CHORUS ENSEMBLE FLANGE VIBRATO)
  ph phr phd phf                phaser
  dl dlt dlf dlto dlm           delay mix, time (0..7: 1/16 1/8T 1/8 1/8D 1/4 1/4T 1/4D 1/2), feedback, tone, mode
                                (PING STEREO MONO DIFFUSE WIDE REVERSE TAPE DUB)
  wow flut sat                  tape
  rv rvs rvt rvm rvtype shim pre locut freeze   reverb (HALL ROOM CHAMBER PLATE CATHEDRAL CLOUD BLOOM DARK INFINITE
                                SPRING GATED)
  bits dec eql eqm eqf eqh width duck
  mo mor mod                    motion (TREMOLO PAN PULSE)
  press pressamt                pressure's destination and amount
  x1 x2 x3 = (type, a, b, c, mix)   (0.19.9) insert slots: LP HP WAH DRIVE FOLD RING SHIFT COMP RESO SLICER DOUBLER
  mt = [(source, dest, amount), ...]   matrix slots (MS_ names without MS_, D_ names without D_)
  mac = [values]                macros 1..
"""

TABLES = ["BASIC", "PWM", "VOCAL", "DIGI", "GROWL", "GLASS", "CHOIR", "ORGAN", "BOWED", "TINE", "SOFT", "HALO",
          "BRASS", "REED", "WARM", "CHIME"]
XTABLES = ["AIR", "TUBE", "SYNC", "FOLD", "HOLLOW", "SPECTRA", "FLUTE", "SWEEP"]


def table(v):
    if isinstance(v, int):
        return str(v)
    if v in TABLES:
        return str(TABLES.index(v))
    if v in XTABLES:
        return "ENG_X1 + %d" % XTABLES.index(v)
    raise ValueError(v)


def en(prefix, v):
    return v if isinstance(v, int) else prefix + v


SIMPLE = [  # key, C parameter, enum prefix (None: a number)
    ("t1", "P_O1_TABLE", "T"), ("p1", "P_O1_POS", None), ("s1", "P_O1_SCAN", None), ("semi1", "P_O1_SEMI", None),
    ("fine1", "P_O1_FINE", None),
    ("t2", "P_O2_TABLE", "T"), ("p2", "P_O2_POS", None), ("s2", "P_O2_SCAN", None), ("semi2", "P_O2_SEMI", None),
    ("fine2", "P_O2_FINE", None),
    ("w3", "P_O3_WAVE", "O3_"), ("semi3", "P_O3_SEMI", None), ("fine3", "P_O3_FINE", None), ("ncol", "P_NOISE_COL", None),
    ("m1", "P_M1_MODE", "MUT_"), ("a1", "P_M1_AMT", None), ("msrc1", "P_M1_SRC", "MSRC_"),
    ("m2", "P_M2_MODE", "MUT_"), ("a2", "P_M2_AMT", None), ("msrc2", "P_M2_SRC", "MSRC_"),
    ("o1", "P_MX_O1", None), ("o2", "P_MX_O2", None), ("o3", "P_MX_O3", None), ("nz", "P_MX_NOISE", None),
    ("ring", "P_MX_RING", None), ("drv", "P_MX_DRIVE", None), ("spr", "P_MX_SPREAD", None),
    ("ft", "P_F1_TYPE", "F1_"), ("cut", "P_F1_CUT", None), ("res", "P_F1_RES", None), ("fenv", "P_F1_ENV", None),
    ("fkey", "P_F1_KEY", None), ("flfo", "P_F1_LFO", None), ("fvel", "P_F1_VEL", None),
    ("f2t", "P_F2_TYPE", "F2_"), ("f2cut", "P_F2_CUT", None), ("f2res", "P_F2_RES", None), ("f2env", "P_F2_ENV", None),
    ("f2key", "P_F2_KEY", None),
    ("lvl", "P_AMP_LVL", None), ("vel", "P_AMP_VEL", None), ("pan", "P_AMP_PAN", None),
    ("vm", "P_V_MODE", "VM_"), ("glide", "P_V_GLIDE", None), ("bend", "P_V_BEND", None), ("drift", "P_V_DRIFT", None),
    ("voices", "P_V_VOICES", None), ("trans", "P_V_TRANS", None),
    ("arp", "P_A_ON", None), ("amode", "P_A_MODE", "AM_"), ("adiv", "P_A_DIV", None), ("aoct", "P_A_OCT", None),
    ("agate", "P_A_GATE", None), ("atempo", "P_A_TEMPO", None), ("alatch", "P_A_LATCH", None),
    ("aswing", "P_A_SWING", None), ("aratch", "P_A_RATCH", None), ("achance", "P_A_CHANCE", None),
    ("alen", "P_A_LEN", None), ("avel", "P_A_VEL", "AV_"),
    ("ch", "P_CH_MIX", None), ("chr", "P_CH_RATE", None), ("chd", "P_CH_DEPTH", None), ("chm", "P_CH_MODE", "CHM_"),
    ("ph", "P_PH_MIX", None), ("phr", "P_PH_RATE", None), ("phd", "P_PH_DEPTH", None), ("phf", "P_PH_FB", None),
    ("dl", "P_DL_MIX", None), ("dlt", "P_DL_TIME", None), ("dlf", "P_DL_FB", None), ("dlto", "P_DL_TONE", None),
    ("dlm", "P_DL_MODE", "DLM_"),
    ("wow", "P_TP_WOW", None), ("flut", "P_TP_FLUT", None), ("sat", "P_TP_SAT", None),
    ("rv", "P_RV_MIX", None), ("rvs", "P_RV_SIZE", None), ("rvt", "P_RV_TONE", None), ("rvm", "P_RV_MOD", None),
    ("rvtype", "P_RV_TYPE", "RVT_"), ("shim", "P_RV_SHIM", None), ("pre", "P_RV_PRE", None),
    ("locut", "P_RV_LOCUT", None), ("freeze", "P_RV_FREEZE", None),
    ("bits", "P_LO_BITS", None), ("dec", "P_LO_RATE", None), ("eql", "P_EQ_LOW", None), ("eqm", "P_EQ_MID", None),
    ("eqf", "P_EQ_FREQ", None), ("eqh", "P_EQ_HIGH", None), ("width", "P_WIDTH", None), ("duck", "P_DUCK", None),
    ("mo", "P_MO_MODE", "MOM_"), ("mor", "P_MO_RATE", None), ("mod", "P_MO_DEPTH", None),
    ("press", "P_PRESS_DST", "D_"), ("pressamt", "P_PRESS_AMT", None),
]
MOM = {"PAN": "MOM_PAN"}
KEYS = {k for k, _, _ in SIMPLE} | {"e1", "e2", "e3", "e4", "l1", "l2", "l3", "l4", "mt", "mac", "name", "x1", "x2", "x3"} | \
    {"e%d%s" % (n, s) for n in range(1, 5) for s in ("h", "d", "dst", "amt")} | \
    {"l%d%s" % (n, s) for n in range(1, 5) for s in ("dly", "fade", "key", "ph")}


def sound_pairs(s):
    """[(C parameter, C value)], each parameter once, in a fixed order"""
    bad = set(s) - KEYS
    if bad:
        raise KeyError("unknown keys %s" % sorted(bad))
    out = []
    for k, p, pre in SIMPLE:
        if k in s:
            v = s[k]
            if pre == "T":
                out.append((p, table(v)))
            elif pre and not isinstance(v, int):
                out.append((p, MOM.get(v, pre + v) if pre == "MOM_" else pre + v))
            else:
                out.append((p, str(v)))
    for n in range(1, 5):
        e = "P_E%d" % n
        if "e%d" % n in s:
            a, d, su, r = s["e%d" % n]
            for f, v in (("E_ATK", a), ("E_DEC", d), ("E_SUS", su), ("E_REL", r)):
                if v is not None:
                    out.append(("%s + %s" % (e, f), str(v)))
        for suf, f in (("h", "E_HOLD"), ("d", "E_DLY"), ("amt", "E_AMT")):
            if "e%d%s" % (n, suf) in s:
                out.append(("%s + %s" % (e, f), str(s["e%d%s" % (n, suf)])))
        if "e%ddst" % n in s:
            out.append(("%s + E_DEST" % e, "D_" + s["e%ddst" % n]))
    for n in range(1, 5):
        l = "P_L%d" % n
        if "l%d" % n in s:
            sh, rate, dst, dep = s["l%d" % n]
            out += [(l + " + L_SHAPE", "LS_" + sh), (l + " + L_RATE", str(rate)), (l + " + L_DEST", "D_" + dst),
                    (l + " + L_DEPTH", str(dep))]
        for suf, f in (("dly", "L_DLY"), ("fade", "L_FADE"), ("key", "L_KEY"), ("ph", "L_PHASE")):
            if "l%d%s" % (n, suf) in s:
                out.append(("%s + %s" % (l, f), str(s["l%d%s" % (n, suf)])))
    for n in range(3):
        if "x%d" % (n + 1) in s:
            ty, a, b, c, mix = s["x%d" % (n + 1)]
            base = "P_FXS + %d" % (5 * n)
            out += [(base, "SLT_" + ty), (base + " + 1", str(a)), (base + " + 2", str(b)), (base + " + 3", str(c)),
                    (base + " + 4", str(mix))]
    for k, (src, dst, amt) in enumerate(s.get("mt", [])):
        b = "P_MT + %d" % (4 * k)
        out += [(b + " + MT_SRC", "MS_" + src), (b + " + MT_DST", "D_" + dst), (b + " + MT_AMT", str(amt))]
    for k, v in enumerate(s.get("mac", [])):
        out.append(("P_MAC + %d" % k, str(v)))
    return out
