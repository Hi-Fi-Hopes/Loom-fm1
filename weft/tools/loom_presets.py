#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Loom's 128 factory sounds (tools/presets.py) as Weft sounds: writes weft/loom_presets.h.
Each Loom setting goes to the Weft value that sounds the same (the engines share the wavetables, the mutators, the
filter and the effects; the curves that differ are converted below). Run from the repository's root."""
import math, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from pv import sound_pairs
from revoice import REVOICE, RENAME
import new_presets

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
src = open(os.path.join(ROOT, "tools", "presets.py")).read().rsplit("\nmain()", 1)[0]
L = {}
exec(compile(src, "presets.py", "exec"), L)
INIT, BANKS = L["INIT"], L["BANKS"]

FTYPE = ["F1_LP12", "F1_BP", "F1_HP"]                       # Loom LP BP HP (12 dB state-variable)
LSHAPE = ["LS_SINE", "LS_TRI", "LS_SAWDN", "LS_SQUARE", "LS_SH"]   # Loom's saw falls
POS_A, POS_B, POS_AB, CUTOFF, PITCH = range(5)

def clamp(x, lo=0, hi=127): return max(lo, min(hi, int(round(x))))

def lfo_rate(v):                         # Loom 0.05 * 2^(u*9) Hz -> Weft 0.02 * 2^(u*10.5) Hz
    hz = 0.05 * 2 ** (v / 127 * 9)
    return clamp(math.log2(hz / 0.02) / 10.5 * 127)

def convert(kw):
    s = dict(INIT); s.update(kw)
    p = []
    def put(k, v): p.append((k, v))
    put("P_O1_TABLE", s["a_wave"]); put("P_O1_POS", s["a_pos"])
    put("P_O2_TABLE", s["b_wave"]); put("P_O2_POS", s["b_pos"])
    put("P_O2_SEMI", s["b_semi"]); put("P_O2_FINE", s["b_fine"])
    put("P_O3_WAVE", "O3_SINE"); put("P_O3_SEMI", -12)       # Loom's sub: a sine an octave down
    put("P_NOISE_COL", 0)                                    # Loom's noise is white
    put("P_M1_MODE", s["a_warp"]); put("P_M1_AMT", s["a_amt"])
    put("P_M2_MODE", s["b_warp"]); put("P_M2_AMT", s["b_amt"])
    put("P_MX_O1", s["a_lvl"]); put("P_MX_O2", s["b_lvl"]); put("P_MX_O3", s["sub"])
    put("P_MX_NOISE", s["noise"]); put("P_MX_DRIVE", s["drive"]); put("P_MX_SPREAD", 38)
    put("P_F1_TYPE", FTYPE[s["ftype"]]); put("P_F1_CUT", s["cutoff"]); put("P_F1_RES", s["res"])
    put("P_F1_ENV", clamp(s["fenv"] * 6 / 7, -64, 63))      # Loom +-6 octaves, Weft +-7
    put("P_F1_KEY", 0)                                       # Loom's cutoff does not follow the keys
    put("P_AMP_LVL", 127); put("P_AMP_VEL", 127)
    for e, (a, d, su, r) in (("P_E1", ("aa", "ad", "as_", "ar")), ("P_E2", ("fa", "fd", "fs", "fr"))):
        put(e + " + E_ATK", s[a]); put(e + " + E_DEC", s[d]); put(e + " + E_SUS", s[su]); put(e + " + E_REL", s[r])
    dest, depth = s["ldest"], s["ldepth"]
    put("P_L1 + L_SHAPE", LSHAPE[s["lshape"]]); put("P_L1 + L_RATE", lfo_rate(s["lrate"]))
    if dest == CUTOFF:                   # filter 1's own LFO amount: LFO 1, 4 octaves at full, as Loom's
        put("P_F1_LFO", depth); put("P_L1 + L_DEPTH", 0)
    else:
        put("P_L1 + L_DEST", {POS_A: "D_O1_POS", POS_B: "D_O2_POS", POS_AB: "D_O1_POS", PITCH: "D_PITCH"}[dest])
        put("P_L1 + L_DEPTH", depth)
        if dest == POS_AB:               # both tables: LFO 2 the same, on oscillator 2
            put("P_L2 + L_SHAPE", LSHAPE[s["lshape"]]); put("P_L2 + L_RATE", lfo_rate(s["lrate"]))
            put("P_L2 + L_DEST", "D_O2_POS"); put("P_L2 + L_DEPTH", depth)
    put("P_V_GLIDE", clamp(s["glide"] / 1.5)); put("P_V_DRIFT", s["drift"])
    put("P_A_TEMPO", 60)                 # 120 BPM, Loom's tempo: the delay's times as there
    ch = s["chorus"]
    put("P_CH_MIX", ch); put("P_CH_RATE", 34); put("P_CH_DEPTH", clamp((220 * ch / 127 - 40) / 400 * 127))
    put("P_DL_MIX", s["dly_mix"]); put("P_DL_TIME", s["dly_time"]); put("P_DL_FB", s["dly_fb"])
    put("P_DL_TONE", clamp(((0.25 + 0.6 * s["rev_tone"] / 127) - 0.15) / 0.8 * 127))
    put("P_RV_MIX", s["rev_mix"]); put("P_RV_SIZE", s["rev_size"]); put("P_RV_TONE", s["rev_tone"]); put("P_RV_MOD", 45)
    return p

def main():
    rows, most = [], 0
    for bank, sounds in BANKS:
        for i in range(16):
            name, kw = sounds[i] if i < len(sounds) else ("INIT", {})
            p = convert(kw)
            if len(rows) in new_presets.NEW:   # (0.21) a new sound in this place (the old one too like another)
                REVOICE.pop(name, None)
                name, p = new_presets.pairs(len(rows))
                most = max(most, len(p))
                rows.append('    {"%s", %d, {%s}},' % (name, len(p), ", ".join("{%s, %s}" % (k, v) for k, v in p)))
                continue
            if name in REVOICE:          # (0.19.7) Chapmania's own character for the sound: its values replace Loom's
                over = sound_pairs(REVOICE.pop(name))
                keys = [k for k, _ in p]
                for k, v in over:
                    if k in keys:
                        p[keys.index(k)] = (k, v)
                    else:
                        p.append((k, v))
            name = RENAME.get(name, name)
            most = max(most, len(p))
            rows.append('    {"%s", %d, {%s}},' % (name, len(p), ", ".join("{%s, %s}" % (k, v) for k, v in p)))
    out = ["/* generated by weft/tools/loom_presets.py from tools/presets.py and weft/tools/revoice.py: do not edit */",
           "#define NLOOM %d" % len(rows), "#define NLOOM_PAIRS %d" % most, "#define NLOOM_BANK %d" % len(BANKS),
           "typedef struct {", "    const char *name;", "    uint8_t n;", "    struct { uint8_t p; int8_t v; } pv[NLOOM_PAIRS];",
           "} loom_preset_t;",
           "static const char *const LOOM_BANK[NLOOM_BANK] = {%s};" % ", ".join('"%s"' % b for b, _ in BANKS),
           "static const loom_preset_t LOOM[NLOOM] = {"] + rows + ["};", ""]
    if REVOICE:
        raise SystemExit("revoice.py names sounds Loom has not: %s" % sorted(REVOICE))
    open(os.path.join(ROOT, "weft", "loom_presets.h"), "w").write("\n".join(out))
    print("%d sounds, at most %d values each" % (len(rows), most))

main()
