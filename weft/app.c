/* SPDX-License-Identifier: MPL-2.0 */
/* Weft's UI: the sound laid out as modules (oscillators, mutators, mixer, filters, amp, arpeggiator, envelopes, LFOs,
 * effects, voice), each a page of eight values in a 2 x 4 grid. A controller's 16 pads pick the module and its 8
 * encoders turn the 8 values; on the FM-1 alone, the buttons pick the module and K1..K4 turn one row of the grid.
 * Part of fm1-base's unity build, after the platform (gfx.c, announce.c, lib/touch.h in scope). The engine is engine.c.
 *
 * The FM-1's panel:
 *   keys          play
 *   HOME          OSC 1 > OSC 2 > OSC 3          EDIT   MUTATE 1 > 2         GLO   MIXER
 *   SEL           FILTER 1 > 2                   REC    AMP                  ARP   ARP
 *   ENV           ENV 1 > 2 > 3 > 4              LFO    LFO 1 > 2 > 3 > 4    FX    FX 1 > 2
 *   SELECT        every page in turn (MATRIX, MACROS and VOICE among them)
 *   SEQ           K1..K4 turn the top row or the bottom row of the grid
 *   K1..K4        that row's four values
 *   ALGO          filter 1's cutoff, always
 *   PRESET        the presets (16 factory, 16 the player's)
 *   PLAY          the arpeggiator on / off
 *   SAVE          tap: keep the sound; hold SAVE + white key 1..16: store it in USER 1..16 (or 17..32 etc. when a preset of that bank is on)
 *   OCT- OCT+     the octave
 *
 * MIDI (docs: weft/README.md; the Launchkey custom mode in docs/launchkey):
 *   channel 15    the controller: pads = notes (or CCs) 36..51 (held while held), encoders 1..8 = CC 21..28, relative (64 none,
 *                 65.. up, ..63 down) or absolute (0..127: the change counts). Weft sends the pads' colours back on it
 *   channel 15    encoder bank 2 = CC 52..59: PRESET, ALGO (cutoff), SELECT (pages), resonance, tempo, arp mode,
 *                 reverb mix, delay mix. MIDI start / stop (any channel): the arpeggiator on / off
 *   other channels  the keyboard: notes, pitch bend (the VOICE page's BEND range), CC 1 deepens LFO 1, CC 64 sustain,
 *                 pressure (a matrix source)
 *   any channel   program change = preset 1..32, CC 120 / 123 all notes off */
#include "fastmath.h"
#include "weft.h"
#define WEFT_VERSION "0.19.9"

/* ------------------------------------------------------------ the sound's parameters --- */
enum { K_NUM, K_SIGNED, K_TABLE, K_MUT, K_MSRC, K_O3, K_F1, K_F2, K_ROUTE, K_DEST, K_LSHAPE, K_ONOFF, K_KEY, K_VMODE,
       K_AMODE, K_ADIV, K_DTIME, K_TEMPO, K_OCT, K_SEMI, K_CENT, K_PCT, K_PHASE, K_VOICES,
       K_RATCH, K_CHANCE, K_STEPS, K_AVEL, K_CHMODE, K_DLMODE, K_WIDTH, K_EQF, K_BITS, K_MTSRC, K_VIS, K_HUE, K_RATIO, K_DRUM, K_DLVL, K_MIDICH, K_SCMODE, K_ROOT, K_SCALE, K_RVTYPE, K_MOMODE, K_LIGHTS, K_SLTYPE };
typedef struct {
    const char *name;
    int8_t lo, hi, def;
    uint8_t kind;
} pinfo_t;
#define ENV_PI(a, d, s, r)                                                                                                   \
    {"DELAY", 0, 127, 0, K_NUM}, {"ATTACK", 0, 127, a, K_NUM}, {"HOLD", 0, 127, 0, K_NUM}, {"DECAY", 0, 127, d, K_NUM},      \
    {"SUSTAIN", 0, 127, s, K_NUM}, {"RELEASE", 0, 127, r, K_NUM}, {"DEST", 0, ND - 1, D_NONE, K_DEST},                      \
    {"AMOUNT", -64, 63, 0, K_SIGNED}
#define LFO_PI(rate)                                                                                                         \
    {"SHAPE", 0, NLS - 1, LS_TRI, K_LSHAPE}, {"RATE", 0, 127, rate, K_NUM}, {"DELAY", 0, 127, 0, K_NUM},                    \
    {"FADE IN", 0, 127, 0, K_NUM}, {"KEY SYNC", 0, 1, 0, K_KEY}, {"PHASE", 0, 127, 0, K_PHASE},                             \
    {"DEST", 0, ND - 1, D_NONE, K_DEST}, {"DEPTH", 0, 127, 0, K_NUM}
#define MT_PI                                                                                                        \
    {"SOURCE", 0, NMS - 1, MS_NONE, K_MTSRC}, {"DEST", 0, ND - 1, D_NONE, K_DEST}, {"AMOUNT", -64, 63, 0, K_SIGNED},       \
    {"VIA", 0, NMS - 1, MS_NONE, K_MTSRC}
/* (0.19.9) an insert slot's values (the knobs' names and starting points follow its type: slot_knob), and the 12
 * spare ones after the slots (0.13-0.19.7's drum kit) */
#define SLOT_PI(n)                                                                                                   \
    {"SLOT " #n, 0, NSLT - 1, SLT_OFF, K_SLTYPE}, {"A", 0, 127, 64, K_NUM}, {"B", 0, 127, 40, K_NUM},                      \
    {"C", 0, 127, 0, K_NUM}, {"MIX", 0, 127, 127, K_PCT}
#define SPARE_PI {"-", 0, 0, 0, K_NUM}
/* (0.15) the keys' scales: a name and its notes (bit n: n semitones over the root) */
typedef struct { const char *name, *sh; uint16_t mask; } scale_t;   /* (sh: the grid's) */
static const scale_t SCALES[] = {
    {"MAJOR", "MAJOR", 0xAB5u},
    {"MINOR", "MINOR", 0x5ADu},
    {"HARM MINOR", "HARM MIN", 0x9ADu},
    {"MEL MINOR", "MEL MIN", 0xAADu},
    {"DORIAN", "DORIAN", 0x6ADu},
    {"PHRYGIAN", "PHRYGIAN", 0x5ABu},
    {"LYDIAN", "LYDIAN", 0xAD5u},
    {"MIXOLYDIAN", "MIXOLYD", 0x6B5u},
    {"LOCRIAN", "LOCRIAN", 0x56Bu},
    {"MAJ PENTA", "MAJ PENT", 0x295u},
    {"MIN PENTA", "MIN PENT", 0x4A9u},
    {"BLUES", "BLUES", 0x4E9u},
    {"MAJ BLUES", "MAJ BLUE", 0x29Du},
    {"WHOLE TONE", "WHOLE T", 0x555u},
    {"DIM HALF", "DIM HW", 0x6DBu},
    {"DIM WHOLE", "DIM WH", 0xB6Du},
    {"HUNGARIAN", "HUNGAR", 0x9CDu},
    {"DBL HARMONIC", "DBL HARM", 0x9B3u},
    {"PHRYG DOM", "PHR DOM", 0x5B3u},
    {"LYDIAN DOM", "LYD DOM", 0x6D5u},
    {"ALTERED", "ALTERED", 0x55Bu},
    {"NEAPOL MAJ", "NEAP MAJ", 0xAABu},
    {"NEAPOL MIN", "NEAP MIN", 0x9ABu},
    {"PERSIAN", "PERSIAN", 0x973u},
    {"ENIGMATIC", "ENIGMA", 0xD53u},
    {"BHAIRAV", "BHAIRAV", 0x9B3u},
    {"HIRAJOSHI", "HIRAJO", 0x18Du},
    {"IN SEN", "IN SEN", 0x4A3u},
    {"IWATO", "IWATO", 0x463u},
    {"KUMOI", "KUMOI", 0x28Du},
    {"PELOG", "PELOG", 0x18Bu},
    {"YO", "YO", 0x2A5u},
    {"EGYPTIAN", "EGYPTIAN", 0x4A5u},
    {"LYDIAN AUG", "LYD AUG", 0xB55u},
    {"PROMETHEUS", "PROMETH", 0x655u},
    {"MAJOR 6TH", "MAJ 6TH", 0xBB5u},
    {"MAJ TRIAD", "MAJ TRI", 0x091u},
    {"MIN TRIAD", "MIN TRI", 0x089u},
    {"SUS 2", "SUS 2", 0x085u},
    {"SUS 4", "SUS 4", 0x0A1u},
    {"MAJ 7TH", "MAJ 7TH", 0x891u},
    {"MIN 7TH", "MIN 7TH", 0x489u},
    {"ADD 9", "ADD 9", 0x095u},
    {"FIFTHS", "FIFTHS", 0x081u},
    {"OCTAVES", "OCTAVES", 0x001u},
    {"CHROMATIC", "CHROMA", 0xFFFu},
};
#define NSCALE ((int)(sizeof SCALES / sizeof SCALES[0]))
enum { SCM_OFF, SCM_SNAP, SCM_UP, SCM_DOWN, SCM_FILTER, SCM_EASY, SCM_ALL, NSCM };
static const char *const SCM_NAME[NSCM] = {"OFF", "SNAP", "SNAP UP", "SNAP DOWN", "FILTER", "EASY", "ALL KEYS"};
static const char *const ROOT_NAME[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

static const pinfo_t PI[NPARAM] = {
    {"TABLE", 0, NOSCT - 1, 0, K_TABLE}, {"POSITION", 0, 127, 0, K_NUM}, {"SCAN", 0, 127, 0, K_NUM},
    {"SEMI", -24, 24, 0, K_SEMI}, {"FINE", -50, 50, 0, K_CENT},
    {"TABLE", 0, NOSCT - 1, 10, K_TABLE}, {"POSITION", 0, 127, 40, K_NUM}, {"SCAN", 0, 127, 0, K_NUM},
    {"SEMI", -24, 24, 0, K_SEMI}, {"FINE", -50, 50, 7, K_CENT},
    {"WAVE", 0, NO3 - 1, O3_SINE, K_O3}, {"SEMI", -24, 24, -12, K_SEMI}, {"FINE", -50, 50, 0, K_CENT},
    {"COLOUR", 0, 127, 40, K_NUM},
    {"MODE", 0, NMUT - 1, MUT_OFF, K_MUT}, {"AMOUNT", 0, 127, 0, K_NUM}, {"FM SRC", 0, NMSRC - 1, MSRC_OTHER, K_MSRC},
    {"MODE", 0, NMUT - 1, MUT_OFF, K_MUT}, {"AMOUNT", 0, 127, 0, K_NUM}, {"FM SRC", 0, NMSRC - 1, MSRC_OTHER, K_MSRC},
    {"OSC 1", 0, 127, 100, K_NUM}, {"OSC 2", 0, 127, 70, K_NUM}, {"OSC 3", 0, 127, 0, K_NUM}, {"NOISE", 0, 127, 0, K_NUM},
    {"RING", 0, 127, 0, K_NUM}, {"DRIVE", 0, 127, 10, K_NUM}, {"SPREAD", 0, 127, 60, K_NUM},
    {"ROUTE", 0, NROUTE - 1, ROUTE_SERIES, K_ROUTE},
    {"TYPE", 0, NF1 - 1, F1_LP12, K_F1}, {"CUTOFF", 0, 127, 80, K_NUM}, {"RES", 0, 127, 20, K_NUM},
    {"ENV AMT", -64, 63, 16, K_SIGNED}, {"KEY TRACK", 0, 127, 64, K_PCT}, {"LFO AMT", 0, 127, 0, K_NUM},
    {"VEL AMT", 0, 127, 0, K_NUM},
    {"TYPE", 0, NF2 - 1, F2_OFF, K_F2}, {"CUTOFF", 0, 127, 20, K_NUM}, {"RES", 0, 127, 0, K_NUM},
    {"ENV AMT", -64, 63, 0, K_SIGNED}, {"KEY TRACK", 0, 127, 0, K_PCT},
    {"LEVEL", 0, 127, 100, K_NUM}, {"VEL SENS", 0, 127, 64, K_PCT}, {"PAN", -64, 63, 0, K_SIGNED},
    ENV_PI(20, 60, 100, 60), ENV_PI(10, 70, 40, 60), ENV_PI(60, 80, 0, 60), ENV_PI(60, 80, 0, 60),
    LFO_PI(40), LFO_PI(30), LFO_PI(20), LFO_PI(50),
    {"MODE", 0, NVM - 1, VM_POLY, K_VMODE}, {"GLIDE", 0, 127, 0, K_NUM}, {"BEND", 0, 12, 2, K_SEMI},
    {"DRIFT", 0, 127, 10, K_NUM}, {"VOICES", 1, NVOICE, 6, K_VOICES}, {"TRANSP", -24, 24, 0, K_SEMI},
    {"TUNE", -50, 50, 0, K_CENT},
    {"ARP", 0, 1, 0, K_ONOFF}, {"MODE", 0, NAM - 1, AM_UP, K_AMODE}, {"DIVISION", 0, NARP_DIV - 1, 3, K_ADIV},
    {"OCTAVES", 0, 3, 0, K_OCT}, {"GATE", 0, 127, 80, K_PCT}, {"TEMPO", 0, 127, 30, K_TEMPO}, {"LATCH", 0, 1, 0, K_ONOFF},
    {"SWING", 0, 60, 0, K_NUM},
    {"CHORUS", 0, 127, 0, K_NUM}, {"RATE", 0, 127, 30, K_NUM}, {"DEPTH", 0, 127, 60, K_NUM},
    {"DELAY", 0, 127, 0, K_NUM}, {"TIME", 0, NDLY_DIV - 1, 4, K_DTIME}, {"FEEDBACK", 0, 127, 50, K_NUM},
    {"TONE", 0, 127, 60, K_NUM},
    {"REVERB", 0, 127, 30, K_NUM}, {"SIZE", 0, 127, 70, K_NUM}, {"TONE", 0, 127, 60, K_NUM}, {"MOD", 0, 127, 40, K_NUM},
    {"FREEZE", 0, 1, 0, K_ONOFF},
    {"RATCHET", 0, 3, 0, K_RATCH}, {"CHANCE", 0, 100, 100, K_CHANCE}, {"LENGTH", 0, 16, 0, K_STEPS},
    {"VELOCITY", 0, NAV - 1, AV_KEY, K_AVEL},
    {"MODE", 0, NCHM - 1, CHM_CHORUS, K_CHMODE}, {"PHASER", 0, 127, 0, K_NUM}, {"RATE", 0, 127, 30, K_NUM},
    {"DEPTH", 0, 127, 80, K_NUM}, {"FEEDBACK", 0, 127, 40, K_NUM},
    {"MODE", 0, NDLM - 1, DLM_PING, K_DLMODE}, {"WOW", 0, 127, 0, K_NUM}, {"FLUTTER", 0, 127, 0, K_NUM},
    {"SATURATE", 0, 127, 0, K_NUM},
    {"SHIMMER", 0, 127, 0, K_NUM}, {"PRE-DELAY", 0, 127, 0, K_NUM}, {"LOW CUT", 0, 127, 0, K_NUM},
    {"BITS", 0, 127, 0, K_BITS}, {"DECIMATE", 0, 127, 0, K_NUM}, {"LOW", -64, 63, 0, K_SIGNED},
    {"MID", -64, 63, 0, K_SIGNED}, {"MID FREQ", 0, 127, 64, K_EQF}, {"HIGH", -64, 63, 0, K_SIGNED},
    {"WIDTH", 0, 127, 64, K_WIDTH},
    MT_PI, MT_PI, MT_PI, MT_PI, MT_PI, MT_PI, MT_PI, MT_PI,
    {"MACRO 1", 0, 127, 0, K_NUM}, {"MACRO 2", 0, 127, 0, K_NUM}, {"MACRO 3", 0, 127, 0, K_NUM},
    {"MACRO 4", 0, 127, 0, K_NUM}, {"MACRO 5", 0, 127, 0, K_NUM}, {"MACRO 6", 0, 127, 0, K_NUM},
    {"MACRO 7", 0, 127, 0, K_NUM}, {"MACRO 8", 0, 127, 0, K_NUM},
    {"VISUAL", 0, NVIS - 1, VIS_ORBIT, K_VIS}, {"COLOUR", 0, 127, 0, K_HUE}, {"GAIN", 0, 127, 64, K_NUM},
    {"SPEED", 0, 127, 50, K_NUM},
    {"MPE", 0, 1, 0, K_ONOFF}, {"MEMBERS", 1, 13, 13, K_NUM}, {"NOTE BEND", 0, 96, 48, K_NUM},
    {"PRESS TO", 0, ND - 1, D_CUT1, K_DEST}, {"PRESS AMT", -64, 63, 24, K_SIGNED},
    {"SLIDE TO", 0, ND - 1, D_O1_POS, K_DEST}, {"SLIDE AMT", -64, 63, 40, K_SIGNED},
    {"RATIO", 0, NRATIO - 1, 1, K_RATIO}, {"FEEDBACK", 0, 127, 0, K_NUM},
    {"RATIO", 0, NRATIO - 1, 1, K_RATIO}, {"FEEDBACK", 0, 127, 0, K_NUM},
    {"DECAY", 0, 127, 70, K_NUM}, {"PICK", 0, 127, 30, K_NUM}, {"TONE", 0, 127, 80, K_NUM},
    {"DECAY", 0, 127, 70, K_NUM}, {"PICK", 0, 127, 30, K_NUM}, {"TONE", 0, 127, 80, K_NUM},
    SLOT_PI(1), SLOT_PI(2), SLOT_PI(3),
    SPARE_PI, SPARE_PI, SPARE_PI, SPARE_PI, SPARE_PI, SPARE_PI, SPARE_PI, SPARE_PI, SPARE_PI, SPARE_PI, SPARE_PI, SPARE_PI,
    {"KEYS CH", 0, 16, 0, K_MIDICH}, {"CTRL CH", 1, 16, 15, K_NUM},
    {"KEY MODE", 0, NSCM - 1, 0, K_SCMODE}, {"ROOT", 0, 11, 0, K_ROOT}, {"SCALE", 0, NSCALE - 1, 0, K_SCALE},
    {"TYPE", 0, NRVT - 1, RVT_HALL, K_RVTYPE}, {"DUCK", 0, 127, 0, K_NUM},
    {"MOTION", 0, NMOM - 1, MOM_OFF, K_MOMODE}, {"RATE", 0, 127, 40, K_NUM}, {"DEPTH", 0, 127, 60, K_NUM},
    {"KEY LIGHTS", 0, NLT - 1, LT_NOTES, K_LIGHTS},
};
_Static_assert(sizeof PI / sizeof PI[0] == NPARAM, "a PI entry for every parameter");

static const char *const MUT_NAME[NMUT] = {"OFF", "SYNC", "BEND", "PWM", "MIRROR", "FM", "FOLD", "CRUSH"};
static const char *const MSRC_NAME[NMSRC] = {"OTHER", "OSC 3"};
static const char *const O3_NAME[NO3] = {"SINE", "TRI", "SAW", "SQUARE"};
static const char *const F1_NAME[NF1] = {"LP12", "LP24", "BP", "HP", "NOTCH", "LADDER"};
static const char *const F2_NAME[NF2] = {"OFF", "LP", "BP", "HP"};
static const char *const ROUTE_NAME[NROUTE] = {"SERIES", "PARALLEL"};
static const char *const D_NAME[ND] = {"NONE", "PITCH", "OSC1 PITCH", "OSC2 PITCH", "OSC1 POS", "OSC2 POS", "MUTATE 1",
                                       "MUTATE 2", "CUTOFF 1", "CUTOFF 2", "RES 1", "NOISE", "LEVEL", "PAN",
                                       "OSC1 LEVEL", "OSC2 LEVEL", "OSC3 LEVEL", "REVERB MIX", "DELAY MIX"};
static const char *const D_SHORT[ND] = {"NONE", "PITCH", "O1 PIT", "O2 PIT", "O1 POS", "O2 POS", "MUT 1", "MUT 2",
                                        "CUT 1", "CUT 2", "RES 1", "NOISE", "LEVEL", "PAN", "O1 LVL", "O2 LVL",
                                        "O3 LVL", "REVERB", "DELAY"};
static const char *const MS_NAME[NMS] = {"NONE", "LFO 1", "LFO 2", "LFO 3", "LFO 4", "ENV 1", "ENV 2", "ENV 3",
                                         "ENV 4", "VELOCITY", "KEY", "MOD WHEEL", "PRESSURE", "BEND", "RANDOM",
                                         "MACRO 1", "MACRO 2", "MACRO 3", "MACRO 4", "MACRO 5", "MACRO 6", "MACRO 7",
                                         "MACRO 8", "SLIDE"};
static const char *const MS_SHORT[NMS] = {"-", "LFO1", "LFO2", "LFO3", "LFO4", "ENV1", "ENV2", "ENV3", "ENV4", "VEL",
                                          "KEY", "WHEEL", "PRESS", "BEND", "RAND", "MAC1", "MAC2", "MAC3", "MAC4",
                                          "MAC5", "MAC6", "MAC7", "MAC8", "SLIDE"};
static const char *const LS_NAME[NLS] = {"SINE", "TRI", "SAW UP", "SAW DN", "SQUARE", "S+H", "DRIFT"};
static const char *const VM_NAME[NVM] = {"POLY", "MONO", "LEGATO"};
static const char *const AM_NAME[NAM] = {"UP", "DOWN", "UP DOWN", "ORDER", "RANDOM", "CHORD", "DOWN UP",
                                        "UP DOWN+", "REV ORDER", "WALK", "SHUFFLE", "CONVERGE", "DIVERGE", "PINKY",
                                        "THUMB", "SKIP", "CRAWL", "OCT ECHO", "BASS CHORD", "RAND OCT", "STRUM",
                                        "SPIRAL"};
static const char *const VIS_NAME[NVIS] = {"SCOPE", "ORBIT", "SPECTRUM", "RINGS", "WEAVE", "STARS"};
static const char *const AV_NAME[NAV] = {"PLAYED", "FIXED", "ACCENT", "RISE", "RANDOM"};
static const char *const CHM_NAME[NCHM] = {"CHORUS", "ENSEMBLE", "FLANGER", "VIBRATO"};
static const char *const DLM_NAME[NDLM] = {"PING", "STEREO", "MONO", "DIFFUSE", "WIDE", "REVERSE", "TAPE", "DUB"};
static const char *const RVT_NAME[NRVT] = {"HALL", "ROOM", "CHAMBER", "PLATE", "CATHEDRAL", "CLOUD", "BLOOM", "DARK",
                                           "INFINITE", "SPRING", "GATED"};
/* (0.19.9) the insert slots' types, their knobs' names and starting points (A, B, C, MIX) */
static const char *const SLT_NAME[NSLT] = {"OFF", "LOW PASS", "HIGH PASS", "AUTO-WAH", "DRIVE", "FOLD", "RING MOD",
                                           "FREQ SHIFT", "COMPRESS", "RESONATOR", "SLICER", "DOUBLER"};
static const char *const SLT_SHORT[NSLT] = {"OFF", "LOWPASS", "HIGHPASS", "AUTO-WAH", "DRIVE", "FOLD", "RING MOD",
                                            "SHIFTER", "COMPRESS", "COMBS", "SLICER", "DOUBLER"};   /* (the grid's) */
static const char *const SLT_KNOB[NSLT][3] = {
    {"-", "-", "-"}, {"CUTOFF", "RESO", "SWEEP"}, {"CUTOFF", "RESO", "SWEEP"}, {"SENS", "RESO", "RANGE"},
    {"DRIVE", "TONE", "ASYM"}, {"FOLD", "BIAS", "TONE"}, {"FREQ", "WOBBLE", "SPREAD"}, {"SHIFT", "FEEDBACK", "SPREAD"},
    {"SQUEEZE", "SPEED", "GAIN"}, {"PITCH", "DECAY", "CHORD"}, {"PATTERN", "RATE", "SMOOTH"}, {"TIME", "DETUNE", "SPREAD"}};
static const int8_t SLT_DEF[NSLT][4] = {{64, 40, 0, 127}, {70, 30, 0, 127}, {40, 30, 0, 127}, {70, 70, 80, 127},
                                        {50, 80, 0, 127}, {40, 64, 90, 100}, {60, 0, 0, 100}, {70, 0, 0, 127},
                                        {60, 60, 55, 127}, {32, 70, 0, 70}, {0, 64, 30, 127}, {40, 50, 100, 80}};
static const char *const LT_NAME[NLT] = {"PLAYED", "NOTES", "MARQUEE", "SPARKLE", "BOUNCE", "JACKPOT"};
static const char *const MOM_NAME[NMOM] = {"OFF", "TREMOLO", "AUTO-PAN", "PULSE"};
static const char *const ADIV_NAME[NARP_DIV] = {"1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32"};
static const char *const DT_NAME[NDLY_DIV] = {"1/16", "1/8T", "1/8", "1/8D", "1/4", "1/4T", "1/4D", "1/2"};

/* ------------------------------------------------------------ the pages --- */
/* the families' colours (the pads' too): oscillators, shaping and voice, filter and amp, modulators, matrix and
 * macros, effects and arp */
enum { FAM_OSC, FAM_SHAPE, FAM_FILT, FAM_MOD, FAM_MTX, FAM_FX, FAM_PAGE, NFAM };
static const uint16_t FAM_COL[NFAM] = {RGB(90, 150, 255), RGB(170, 120, 255), RGB(255, 160, 40), RGB(80, 220, 120),
                                       RGB(240, 200, 60), RGB(60, 210, 200), RGB(200, 200, 200)};
static const uint16_t FAM_DIM[NFAM] = {RGB(30, 50, 90), RGB(55, 40, 90), RGB(90, 55, 15), RGB(25, 75, 40),
                                       RGB(85, 70, 20), RGB(20, 72, 70), RGB(60, 60, 60)};
/* the Launchkey's palette, bright / dim (the custom mode's file: docs/launchkey/module-map.json) */
static const uint8_t FAM_PAD[NFAM][2] = {{45, 47}, {49, 51}, {9, 11}, {21, 23}, {13, 15}, {33, 35}, {3, 1}};

#define PX_NONE (-1)
#define PX_CPU (-2)                      /* VOICE: the audio's load, shown, not set */
#define PX_SOUNDING (-3)                 /* VOICE: the voices sounding */
#define PX_CODE (-4)                     /* MPE: (0.13.3) the sound's per-sample code from RAM or the flash (eng_code_ram) */
/* (0.16) the wave editor's cells: not the sound's parameters but the user waves (eng_uw), kept on their own */
#define PX_UW_SEL (-20)                  /* which user wave */
#define PX_UW_FRAME (-21)                /* A or B */
#define PX_UW_FROM (-22)                 /* a factory table to copy */
#define PX_UW_FPOS (-23)                 /* its position */
#define PX_UW_GRAB (-24)                 /* turn right: copy it into the frame */
#define PX_UW_SHAPE (-25)                /* turn: a starting shape into the frame */
#define PX_UW_ATOB (-26)                 /* turn right: frame A into B (left: B into A) */
#define PX_UW_USE (-27)                  /* turn right: oscillator 1 plays this wave (left: oscillator 2) */
#define PX_UH(k) (-100 - (k))            /* harmonic k+1's level */
enum { PIC_OSC, PIC_OSC3, PIC_MUT, PIC_MIX, PIC_FILT, PIC_ENV, PIC_LFO, PIC_ARP, PIC_FX, PIC_VOICE, PIC_MTX, PIC_MAC,
       PIC_VIS, PIC_SCALE, PIC_WAVE };
typedef struct {
    const char *title;
    uint8_t pad, fam, pic, inst;
    int16_t p[8];
} page_t;
#define EP(n) P_E##n + E_DLY, P_E##n + E_ATK, P_E##n + E_HOLD, P_E##n + E_DEC, P_E##n + E_SUS, P_E##n + E_REL, \
              P_E##n + E_DEST, P_E##n + E_AMT
#define LP(n) P_L##n + L_SHAPE, P_L##n + L_RATE, P_L##n + L_DLY, P_L##n + L_FADE, P_L##n + L_KEY, P_L##n + L_PHASE, \
              P_L##n + L_DEST, P_L##n + L_DEPTH
#define SLP(k) P_FXS + 5 * (k), P_FXS + 5 * (k) + 1, P_FXS + 5 * (k) + 2, P_FXS + 5 * (k) + 3, P_FXS + 5 * (k) + 4
#define MTP(k) P_MT + 4 * (k) + MT_SRC, P_MT + 4 * (k) + MT_DST, P_MT + 4 * (k) + MT_AMT, P_MT + 4 * (k) + MT_VIA
static const page_t PAGES[] = {
    {"OSC 1", 0, FAM_OSC, PIC_OSC, 0, {P_O1_TABLE, P_O1_POS, P_O1_SCAN, P_O1_SEMI, P_O1_FINE, P_M1_MODE, P_M1_AMT, P_MX_O1}},
    {"OSC 1 ENGINE", 0, FAM_OSC, PIC_OSC, 0, {P_O1_TABLE, P_O1_POS, P_O1_RATIO, P_O1_FB, P_O1_SEMI, P_O1_FINE, P_O1_SCAN, P_MX_O1}},
    {"OSC 2", 1, FAM_OSC, PIC_OSC, 1, {P_O2_TABLE, P_O2_POS, P_O2_SCAN, P_O2_SEMI, P_O2_FINE, P_M2_MODE, P_M2_AMT, P_MX_O2}},
    {"OSC 2 ENGINE", 1, FAM_OSC, PIC_OSC, 1, {P_O2_TABLE, P_O2_POS, P_O2_RATIO, P_O2_FB, P_O2_SEMI, P_O2_FINE, P_O2_SCAN, P_MX_O2}},
    {"OSC 3", 2, FAM_OSC, PIC_OSC3, 0, {P_O3_WAVE, P_O3_SEMI, P_O3_FINE, P_MX_O3, P_MX_NOISE, P_NOISE_COL, P_MX_RING, PX_NONE}},
    {"MUTATE 1", 3, FAM_SHAPE, PIC_MUT, 0, {P_M1_MODE, P_M1_AMT, P_M1_SRC, P_MX_O1, P_O1_TABLE, P_O1_POS, P_O1_SCAN, P_O1_FINE}},
    {"MUTATE 2", 3, FAM_SHAPE, PIC_MUT, 1, {P_M2_MODE, P_M2_AMT, P_M2_SRC, P_MX_O2, P_O2_TABLE, P_O2_POS, P_O2_SCAN, P_O2_FINE}},
    {"MIXER", 4, FAM_SHAPE, PIC_MIX, 0, {P_MX_O1, P_MX_O2, P_MX_O3, P_MX_NOISE, P_MX_RING, P_MX_DRIVE, P_MX_SPREAD, P_MX_ROUTE}},
    {"FILTER 1", 5, FAM_FILT, PIC_FILT, 0, {P_F1_TYPE, P_F1_CUT, P_F1_RES, P_MX_DRIVE, P_F1_ENV, P_F1_KEY, P_F1_LFO, P_F1_VEL}},
    {"FILTER 2", 5, FAM_FILT, PIC_FILT, 1, {P_F2_TYPE, P_F2_CUT, P_F2_RES, P_MX_ROUTE, P_F2_ENV, P_F2_KEY, PX_NONE, PX_NONE}},
    {"AMP", 6, FAM_FILT, PIC_ENV, 0, {P_AMP_LVL, P_AMP_VEL, P_AMP_PAN, P_MX_SPREAD, P_E1 + E_ATK, P_E1 + E_DEC, P_E1 + E_SUS,
                                      P_E1 + E_REL}},
    {"ARP", 7, FAM_FX, PIC_ARP, 0, {P_A_ON, P_A_MODE, P_A_DIV, P_A_OCT, P_A_GATE, P_A_TEMPO, P_A_LATCH, P_A_SWING}},
    {"ARP 2", 7, FAM_FX, PIC_ARP, 1, {P_A_RATCH, P_A_CHANCE, P_A_LEN, P_A_VEL, P_A_MODE, P_A_DIV, P_A_OCT, P_A_GATE}},
    {"ENV 1", 8, FAM_MOD, PIC_ENV, 0, {EP(1)}},
    {"ENV 2", 8, FAM_MOD, PIC_ENV, 1, {EP(2)}},
    {"ENV 3", 8, FAM_MOD, PIC_ENV, 2, {EP(3)}},
    {"ENV 4", 8, FAM_MOD, PIC_ENV, 3, {EP(4)}},
    {"LFO 1", 9, FAM_MOD, PIC_LFO, 0, {LP(1)}},
    {"LFO 2", 9, FAM_MOD, PIC_LFO, 1, {LP(2)}},
    {"LFO 3", 9, FAM_MOD, PIC_LFO, 2, {LP(3)}},
    {"LFO 4", 9, FAM_MOD, PIC_LFO, 3, {LP(4)}},
    {"MATRIX 1", 10, FAM_MTX, PIC_MTX, 0, {MTP(0), MTP(1)}},
    {"MATRIX 2", 10, FAM_MTX, PIC_MTX, 1, {MTP(2), MTP(3)}},
    {"MATRIX 3", 10, FAM_MTX, PIC_MTX, 2, {MTP(4), MTP(5)}},
    {"MATRIX 4", 10, FAM_MTX, PIC_MTX, 3, {MTP(6), MTP(7)}},
    {"MACROS", 11, FAM_MTX, PIC_MAC, 0, {P_MAC, P_MAC + 1, P_MAC + 2, P_MAC + 3, P_MAC + 4, P_MAC + 5, P_MAC + 6,
                                         P_MAC + 7}},
    {"FX 1", 12, FAM_FX, PIC_FX, 0, {P_CH_MIX, P_CH_RATE, P_CH_DEPTH, P_CH_MODE, P_PH_MIX, P_PH_RATE, P_PH_DEPTH, P_PH_FB}},
    {"FX 2", 12, FAM_FX, PIC_FX, 1, {P_DL_MIX, P_DL_TIME, P_DL_FB, P_DL_TONE, P_DL_MODE, P_TP_WOW, P_TP_FLUT, P_TP_SAT}},
    {"FX 3", 12, FAM_FX, PIC_FX, 2, {P_RV_MIX, P_RV_SIZE, P_RV_TONE, P_RV_MOD, P_RV_TYPE, P_RV_SHIM, P_RV_PRE,
                                     P_RV_LOCUT}},
    {"FX 4", 12, FAM_FX, PIC_FX, 3, {P_LO_BITS, P_LO_RATE, P_WIDTH, PX_NONE, P_EQ_LOW, P_EQ_MID, P_EQ_FREQ, P_EQ_HIGH}},
    {"VOICE", 13, FAM_SHAPE, PIC_VOICE, 0, {P_V_MODE, P_V_GLIDE, P_V_BEND, P_V_DRIFT, P_V_VOICES, P_V_TRANS, P_V_TUNE, PX_CPU}},
    {"VISUALS", 13, FAM_SHAPE, PIC_VIS, 1, {P_VIS_MODE, P_VIS_HUE, P_VIS_GAIN, P_VIS_SPEED, P_LIGHTS, PX_NONE, PX_NONE,
                                            PX_NONE}},
    {"MPE", 13, FAM_SHAPE, PIC_VOICE, 2, {P_MPE_ON, P_MPE_CHANS, P_MPE_RANGE, PX_CODE, P_PRESS_DST, P_PRESS_AMT,
                                          P_SLIDE_DST, P_SLIDE_AMT}},
    {"MIDI", 13, FAM_SHAPE, PIC_VOICE, 3, {P_MIDI_KEYS, P_MIDI_CTL, P_MPE_ON, P_MPE_CHANS, PX_NONE, PX_NONE, PX_NONE, PX_NONE}},   /* (0.19.2) MPE here too: its member channels play whatever KEYS CH says */
    {"SCALE", 7, FAM_FX, PIC_SCALE, 2, {P_SC_MODE, P_SC_ROOT, P_SC_SCALE, PX_NONE, PX_NONE, PX_NONE, PX_NONE, PX_NONE}},
    /* (0.16) the wave editor, on the OSC 3 pad */
    {"WAVE 1-8", 2, FAM_OSC, PIC_WAVE, 0, {PX_UH(0), PX_UH(1), PX_UH(2), PX_UH(3), PX_UH(4), PX_UH(5), PX_UH(6), PX_UH(7)}},
    {"WAVE 9-16", 2, FAM_OSC, PIC_WAVE, 1, {PX_UH(8), PX_UH(9), PX_UH(10), PX_UH(11), PX_UH(12), PX_UH(13), PX_UH(14),
                                           PX_UH(15)}},
    {"WAVE TOOLS", 2, FAM_OSC, PIC_WAVE, 2, {PX_UW_SEL, PX_UW_FRAME, PX_UW_FROM, PX_UW_FPOS, PX_UW_GRAB, PX_UW_SHAPE,
                                            PX_UW_ATOB, PX_UW_USE}},
    /* (0.18) more effects, on the FX pad */
    {"FX 5", 12, FAM_FX, PIC_FX, 4, {P_RV_FREEZE, P_DUCK, P_MO_MODE, P_MO_RATE, P_MO_DEPTH, P_RV_MIX, P_DL_MIX, P_WIDTH}},
    /* (0.19.9) the insert slots: type, its three knobs, mix; the other two slots' types beside */
    {"FX SLOT 1", 12, FAM_FX, PIC_FX, 5, {SLP(0), P_FXS + 5, P_FXS + 10, PX_NONE}},
    {"FX SLOT 2", 12, FAM_FX, PIC_FX, 6, {SLP(1), P_FXS, P_FXS + 10, PX_NONE}},
    {"FX SLOT 3", 12, FAM_FX, PIC_FX, 7, {SLP(2), P_FXS, P_FXS + 5, PX_NONE}},
};
#define NPAGE ((int)(sizeof PAGES / sizeof PAGES[0]))
#define NPAD 16
#define PAD_PREV 14
#define PAD_NEXT 15
static const uint8_t PAD_FAM[NPAD] = {FAM_OSC, FAM_OSC, FAM_OSC, FAM_SHAPE, FAM_SHAPE, FAM_FILT, FAM_FILT, FAM_FX,
                                      FAM_MOD, FAM_MOD, FAM_MTX, FAM_MTX, FAM_FX, FAM_SHAPE, FAM_PAGE, FAM_PAGE};
/* (0.18) the order TABLE turns through: the wavetables (Loom's 16, Chapmania's own), the engines, the user waves */
static const int8_t TAB_ORDER[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, ENG_X1, ENG_X1 + 1, ENG_X1 + 2,
                                   ENG_X1 + 3, ENG_X1 + 4, ENG_X1 + 5, ENG_X1 + 6, ENG_X1 + 7, ENG_FM, ENG_SAW, ENG_PD,
                                   ENG_CHIP, ENG_CHORD, ENG_ADD, ENG_VOX, ENG_U1, ENG_U2, ENG_U3, ENG_U4};
static const char *const SUB_TITLE[] = {"OSCILLATOR 1", "OSC 1: ITS ENGINE", "OSCILLATOR 2", "OSC 2: ITS ENGINE", "OSCILLATOR 3", "MUTATOR 1", "MUTATOR 2",
                                        "MIXER", "FILTER 1", "FILTER 2", "AMP", "ARPEGGIATOR", "ARP RHYTHM", "ENVELOPE 1 / AMP",
                                        "ENVELOPE 2 / FILTERS", "ENVELOPE 3", "ENVELOPE 4", "LFO 1 / FILTER 1",
                                        "LFO 2", "LFO 3", "LFO 4", "MATRIX SLOTS 1 AND 2",
                                        "MATRIX SLOTS 3 AND 4", "MATRIX SLOTS 5 AND 6", "MATRIX SLOTS 7 AND 8",
                                        "MACROS: MATRIX SOURCES", "CHORUS / PHASER",
                                        "DELAY / TAPE", "REVERB / SHIMMER", "LO-FI / EQ / WIDTH",
                                        "VOICE", "VISUALS", "MPE: PER-NOTE CONTROL", "MIDI CHANNELS", "SCALE: THE KEYS",
                                        "WAVE: HARMONICS 1-8", "WAVE: HARMONICS 9-16", "WAVE: TOOLS",
                                        "FREEZE / DUCK / MOTION", "INSERT 1 (BEFORE THE FX)",
                                        "INSERT 2 (AFTER 1)", "INSERT 3 (AFTER 2)"};
_Static_assert(sizeof SUB_TITLE / sizeof SUB_TITLE[0] == sizeof PAGES / sizeof PAGES[0], "a subtitle a page");

/* an engine page's knobs follow its oscillator's engine: FM's RATIO, FEEDBACK and SCAN, or the other engines'
 * own three (P_On_E1..3); their names too */
static int page_param(int pg, int k)
{
    int p = PAGES[pg].p[k], o, t;
    if (PAGES[pg].p[2] != P_O1_RATIO && PAGES[pg].p[2] != P_O2_RATIO)
        return p;
    o = PAGES[pg].p[2] == P_O2_RATIO;
    t = weft_p[o ? P_O2_TABLE : P_O1_TABLE];
    if (t == ENG_FM || t < WEFT_TABLES || t >= ENG_U1)
        return p;
    if (p == (o ? P_O2_RATIO : P_O1_RATIO))
        return o ? P_O2_E1 : P_O1_E1;
    if (p == (o ? P_O2_FB : P_O1_FB))
        return (o ? P_O2_E1 : P_O1_E1) + 1;
    if (p == (o ? P_O2_SCAN : P_O1_SCAN))
        return (o ? P_O2_E1 : P_O1_E1) + 2;
    return p;
}
static void eng_defaults(int p)           /* TABLE turned to an engine: its own three to their starting values */
{
    if (p >= P_FXS && p < P_FXS_END && (p - P_FXS) % SL_N == SL_TYPE) {   /* (0.19.9) a slot's new type: its knobs
                                                                          * from where that type starts */
        int k;
        for (k = 0; k < 4; k++)
            weft_p[p + 1 + k] = SLT_DEF[(uint32_t)weft_p[p] % NSLT][k];
        return;
    }
    static const int8_t D[ENG_U1 - ENG_PLUCK][3] = {{70, 30, 80}, {70, 30, 80}, {64, 0, 30}, {0, 0, 0}, {127, 0, 0},
                                                   {40, 0, 20}, {60, 50, 60}, {64, 0, 30}, {20, 64, 40},
                                                   {64, 64, 20}, {60, 50, 30}};
    int t, k;
    if (p != P_O1_TABLE && p != P_O2_TABLE)
        return;
    t = weft_p[p];
    if (t < ENG_PLUCK || t >= ENG_U1)
        return;
    for (k = 0; k < 3; k++)
        weft_p[(p == P_O2_TABLE ? P_O2_E1 : P_O1_E1) + k] = D[t - ENG_PLUCK][k];
}
static const char *pname(int p)
{
    static const char *const EN[ENG_U1 - ENG_PLUCK][3] = {
        {"DECAY", "PICK", "TONE"}, {"DECAY", "EXCITE", "BRIGHT"}, {"MIX", "SUB", "DRIFT"}, {"SHAPE", "FOLD", "SUB"},
        {"BITS", "ARP", "NOISE"}, {"WAVE", "SPREAD", "DETUNE"}, {"TINE", "BARK", "DECAY"},
        {"ODD/EVEN", "STRETCH", "SHIMMER"}, {"BREATH", "SIZE", "SOFT"}, {"DECAY", "SNAP", "HUMAN"},
        {"BREATH", "CHIFF", "FLUTTER"}};
    if (p >= P_O1_E1 && p <= P_O2_E3) {
        int o = p >= P_O2_E1, t = weft_p[o ? P_O2_TABLE : P_O1_TABLE];
        return t >= ENG_PLUCK && t < ENG_U1 ? EN[t - ENG_PLUCK][(p - P_O1_E1) % 3] : PI[p].name;
    }
    if (p >= P_FXS && p < P_FXS_END) {   /* (0.19.9) a slot's A, B, C: its type's names */
        int k = (p - P_FXS) % SL_N;
        if (k >= SL_A && k <= SL_C)
            return SLT_KNOB[(uint32_t)weft_p[p - k] % NSLT][k - SL_A];
    }
    return PI[p].name;
}

/* ------------------------------------------------------------ text helpers --- */
static void text_cat(char *d, const char *s)
{
    while (*d)
        d++;
    while (*s)
        *d++ = *s++;
    *d = 0;
}
static int text_len(const char *s)
{
    int n = 0;
    while (s[n])
        n++;
    return n;
}
static void int_text(int32_t v, char *b)
{
    char t[12];
    int n = 0;
    uint32_t u = (uint32_t)(v < 0 ? -v : v);
    do
        t[n++] = (char)('0' + u % 10u);
    while ((u /= 10u) && n < 11);
    if (v < 0)
        *b++ = '-';
    while (n)
        *b++ = t[--n];
    *b = 0;
}
static void signed_text(int v, char *b)
{
    b[0] = 0;
    if (v > 0)
        text_cat(b, "+");
    int_text(v, b + text_len(b));
}
static void param_text(int p, int v, char *b, int short_dest)
{
    b[0] = 0;
    if (p >= P_FXS && p < P_FXS_END) {   /* (0.19.9) a slot's knobs as its type reads them */
        int k = (p - P_FXS) % SL_N, t = (int)((uint32_t)weft_p[p - k] % NSLT);
        if (k == SL_A && t == SLT_RESO) {
            int n = eng_slot_note(v);
            text_cat(b, ROOT_NAME[n % 12]);
            int_text(n / 12 - 1, b + text_len(b));
            return;
        }
        if (k == SL_C && t == SLT_RESO) {
            text_cat(b, eng_slot_chord_name(v));
            return;
        }
        if (k == SL_A && t == SLT_SLICER) {
            int_text((v >> 3) + 1, b);
            return;
        }
        if (k == SL_B && t == SLT_SLICER) {
            text_cat(b, ADIV_NAME[eng_slot_div(v)]);
            return;
        }
        if (k == SL_A && t == SLT_SHIFT) {
            float hz = eng_slot_shift_hz(v);
            signed_text((int)(hz < 0.0f ? hz - 0.5f : hz + 0.5f), b);
            text_cat(b, " HZ");
            return;
        }
    }
    if ((p == P_O1_POS || p == P_O2_POS) && weft_p[p == P_O2_POS ? P_O2_TABLE : P_O1_TABLE] == ENG_CHORD) {
        text_cat(b, eng_chord_name((float)v / 127.0f));   /* CHORD's POSITION: the chord */
        return;
    }
    if (p >= P_O1_E1 && p <= P_O2_E3) {  /* PHASE's SHAPE and CHIP's ARP by name */
        int o = p >= P_O2_E1, t = weft_p[o ? P_O2_TABLE : P_O1_TABLE], k = (p - P_O1_E1) % 3;
        if (t == ENG_PD && k == 0) {
            text_cat(b, eng_pd_name(v));
            return;
        }
        if (t == ENG_CHIP && k == 1) {
            text_cat(b, eng_chip_arp_name(v));
            return;
        }
    }
    switch (PI[p].kind) {
    case K_TABLE: text_cat(b, eng_table_name(v)); break;
    case K_MUT: text_cat(b, MUT_NAME[(uint32_t)v % NMUT]); break;
    case K_MSRC: text_cat(b, MSRC_NAME[(uint32_t)v % NMSRC]); break;
    case K_O3: text_cat(b, O3_NAME[(uint32_t)v % NO3]); break;
    case K_F1: text_cat(b, F1_NAME[(uint32_t)v % NF1]); break;
    case K_F2: text_cat(b, F2_NAME[(uint32_t)v % NF2]); break;
    case K_ROUTE: text_cat(b, ROUTE_NAME[(uint32_t)v % NROUTE]); break;
    case K_DEST: text_cat(b, (short_dest ? D_SHORT : D_NAME)[(uint32_t)v % ND]); break;
    case K_LSHAPE: text_cat(b, LS_NAME[(uint32_t)v % NLS]); break;
    case K_ONOFF: text_cat(b, v ? "ON" : "OFF"); break;
    case K_SCMODE: text_cat(b, SCM_NAME[(uint32_t)v % NSCM]); break;
    case K_ROOT: text_cat(b, ROOT_NAME[(uint32_t)v % 12u]); break;
    case K_SCALE: text_cat(b, short_dest ? SCALES[(uint32_t)v % NSCALE].sh : SCALES[(uint32_t)v % NSCALE].name); break;
    case K_MIDICH: if (v) int_text(v, b + text_len(b)); else text_cat(b, "OMNI"); break;
    case K_KEY: text_cat(b, v ? "KEY" : "FREE"); break;
    case K_VMODE: text_cat(b, VM_NAME[(uint32_t)v % NVM]); break;
    case K_AMODE: text_cat(b, AM_NAME[(uint32_t)v % NAM]); break;
    case K_ADIV: text_cat(b, ADIV_NAME[(uint32_t)v % NARP_DIV]); break;
    case K_DTIME: text_cat(b, DT_NAME[(uint32_t)v % NDLY_DIV]); break;
    case K_TEMPO: int_text(60 + v, b); break;
    case K_OCT: int_text(v + 1, b); break;
    case K_VOICES: int_text(v, b); break;
    case K_SEMI: signed_text(v, b); break;
    case K_CENT: signed_text(v, b); break;
    case K_SIGNED: signed_text(v, b); break;
    case K_PCT:
        int_text((v * 100 + 63) / 127, b);
        text_cat(b, "%");
        break;
    case K_PHASE: int_text(v * 360 / 128, b); break;
    case K_RATCH: int_text(v + 1, b); text_cat(b, "X"); break;
    case K_CHANCE: int_text(v, b); text_cat(b, "%"); break;
    case K_STEPS:
        if (v)
            int_text(v, b);
        else
            text_cat(b, "FREE");
        break;
    case K_AVEL: text_cat(b, AV_NAME[(uint32_t)v % NAV]); break;
    case K_MTSRC: text_cat(b, MS_NAME[(uint32_t)v % NMS]); break;
    case K_VIS: text_cat(b, VIS_NAME[(uint32_t)v % NVIS]); break;
    case K_SLTYPE: text_cat(b, (short_dest ? SLT_SHORT : SLT_NAME)[(uint32_t)v % NSLT]); break;
    case K_RATIO: {                      /* 1.414 -> "1.41" */
        int32_t r = (int32_t)(ENG_RATIO[(uint32_t)v % NRATIO] * 100.0f + 0.5f);
        int_text(r / 100, b + text_len(b));
        if (r % 100) {
            text_cat(b, ".");
            if (r % 100 < 10)
                text_cat(b, "0");
            int_text(r % 10 ? r % 100 : r % 100 / 10, b + text_len(b));
        }
        break;
    }
    case K_HUE:
        if (v)
            int_text(v, b);
        else
            text_cat(b, "MODULES");
        break;
    case K_CHMODE: text_cat(b, CHM_NAME[(uint32_t)v % NCHM]); break;
    case K_DLMODE: text_cat(b, DLM_NAME[(uint32_t)v % NDLM]); break;
    case K_RVTYPE: text_cat(b, RVT_NAME[(uint32_t)v % NRVT]); break;
    case K_MOMODE: text_cat(b, MOM_NAME[(uint32_t)v % NMOM]); break;
    case K_LIGHTS: text_cat(b, LT_NAME[(uint32_t)v % NLT]); break;
    case K_WIDTH: int_text((v * 100 + 32) / 64, b); text_cat(b, "%"); break;
    case K_EQF: {                        /* 150 Hz .. 6.3 kHz, as the engine sets it */
        int hz = (int)(150.0f * fm_exp2f((float)v * (5.4f / 127.0f)));
        if (hz >= 1000) {
            int_text(hz / 1000, b);
            text_cat(b, ".");
            int_text(hz / 100 % 10, b + text_len(b));
            text_cat(b, "K");
        } else {
            int_text(hz, b);
        }
        break;
    }
    case K_BITS:
        if (v) {
            int_text(16 - (12 * v + 63) / 127, b);
            text_cat(b, " BIT");
        } else {
            text_cat(b, "OFF");
        }
        break;
    default: int_text(v, b); break;
    }
}

/* ------------------------------------------------------------ presets --- */
/* the factory's sounds (each the defaults with a few values changed) and 64 of the player's (SAVE + white key) */
#include "more_presets.h"                /* (0.19.7) 128 more, in 8 banks of their own (tools/more_presets.py) */
#define NFACTORY (96 + NMORE)
#define NUSER 64
/* the presets in turn: Loom's 128 (its 8 banks of 16; program change 0..127 picks them), Weft's own 16, the
 * player's 16 */
#include "loom_presets.h"
#define WEFT_BASE NLOOM
#define USER_BASE (NLOOM + NFACTORY)
#define NPRESET (USER_BASE + NUSER)
typedef struct {
    const char *name;
    int16_t set[64];                     /* param, value, ... , -1 */
} factory_t;
#define END -1
static const factory_t FACTORY[NFACTORY] = {
    {"INIT", {END}},
    {"SLOW HALO", {P_O1_TABLE, 11, P_O1_POS, 30, P_O1_SCAN, 25, P_O2_TABLE, 6, P_O2_POS, 60, P_O2_SCAN, 18, P_O2_FINE, 9,
                   P_MX_O2, 90, P_F1_TYPE, F1_LP24, P_F1_CUT, 70, P_F1_RES, 15, P_F1_ENV, 10, P_E1 + E_ATK, 80,
                   P_E1 + E_DEC, 90, P_E1 + E_SUS, 110, P_E1 + E_REL, 95, P_L1 + L_SHAPE, LS_DRIFT, P_L1 + L_RATE, 20,
                   P_L1 + L_DEST, D_O1_POS, P_L1 + L_DEPTH, 40, P_CH_MIX, 50, P_RV_MIX, 70, P_RV_SIZE, 105, P_DL_MIX, 25,
                   P_DL_TIME, 6, P_DL_FB, 60, P_V_DRIFT, 40, P_MO_MODE, MOM_PAN, P_MO_RATE, 10, P_MO_DEPTH, 50, END}},
    {"FROSTED BELL", {P_O1_TABLE, 5, P_O1_POS, 70, P_O2_TABLE, 15, P_O2_SEMI, 12, P_O2_FINE, 3, P_MX_O2, 60, P_M1_MODE,
                    MUT_FM, P_M1_AMT, 25, P_F1_CUT, 95, P_F1_ENV, 20, P_E1 + E_ATK, 0, P_E1 + E_DEC, 85, P_E1 + E_SUS, 0,
                    P_E1 + E_REL, 85, P_E2 + E_DEC, 70, P_E2 + E_SUS, 0, P_RV_MIX, 55, P_RV_SIZE, 95, P_DL_MIX, 30,
                    P_DL_TIME, 3, P_DL_FB, 45, END}},
    {"TAPE KEYS", {P_O1_TABLE, 9, P_O1_POS, 40, P_O2_TABLE, 14, P_MX_O2, 60, P_O2_FINE, 5, P_F1_CUT, 70, P_F1_ENV, 25,
                   P_F1_VEL, 50, P_E1 + E_ATK, 2, P_E1 + E_DEC, 75, P_E1 + E_SUS, 40, P_E1 + E_REL, 60, P_V_DRIFT, 60,
                   P_CH_MIX, 70, P_CH_RATE, 20, P_RV_MIX, 35, END}},
    {"BOWED DRONE", {P_O1_TABLE, 8, P_O1_SCAN, 15, P_O2_TABLE, 8, P_O2_SEMI, -12, P_O2_FINE, -6, P_O2_SCAN, 22, P_O3_SEMI,
                     -24, P_MX_O3, 50, P_F1_TYPE, F1_LP24, P_F1_CUT, 60, P_F1_RES, 30, P_L1 + L_SHAPE, LS_SINE,
                     P_L1 + L_RATE, 15, P_F1_LFO, 30, P_E1 + E_ATK, 90, P_E1 + E_SUS, 127, P_E1 + E_REL, 100, P_RV_MIX,
                     80, P_RV_SIZE, 115, P_RV_MOD, 70, P_RV_TYPE, RVT_DARK, END}},
    {"ASH CHOIR", {P_O1_TABLE, 6, P_O1_POS, 80, P_O1_SCAN, 30, P_O2_TABLE, 2, P_MX_O2, 60, P_O2_SCAN, 20, P_MX_NOISE, 30,
                    P_NOISE_COL, 90, P_F1_TYPE, F1_LP24, P_F1_CUT, 75, P_F2_TYPE, F2_HP, P_F2_CUT, 25, P_E1 + E_ATK, 70,
                    P_E1 + E_REL, 90, P_CH_MIX, 60, P_RV_MIX, 75, P_O2_SEMI, -12, P_F1_CUT, 64, P_AMP_LVL, 127, P_E1 + E_ATK, 105, P_E1 + E_REL, 110, P_RV_TYPE, RVT_CATHEDRAL, P_RV_MIX, 85, END}},
    {"CHAMBER STRINGS", {P_O1_TABLE, 1, P_M1_MODE, MUT_PWM, P_M1_AMT, 40, P_O2_TABLE, 1, P_O2_FINE, 12, P_M2_MODE, MUT_PWM,
                     P_M2_AMT, 60, P_L2 + L_RATE, 30, P_L2 + L_DEST, D_MUT1, P_L2 + L_DEPTH, 40, P_L3 + L_RATE, 25,
                     P_L3 + L_DEST, D_MUT2, P_L3 + L_DEPTH, 40, P_F1_TYPE, F1_LP24, P_F1_CUT, 70, P_F1_ENV, 15,
                     P_E1 + E_ATK, 60, P_E1 + E_REL, 80, P_CH_MIX, 80, P_RV_MIX, 50, P_O1_TABLE, 8, P_O1_POS, 50, P_O2_TABLE, 8, P_O2_POS, 80, P_E1 + E_ATK, 45, P_F1_KEY, 90, P_F1_CUT, 84, P_CH_MODE, CHM_ENSEMBLE, P_CH_MIX, 60, P_RV_TYPE, RVT_CHAMBER, P_RV_MIX, 55, END}},
    {"SOFT LEAD", {P_V_MODE, VM_LEGATO, P_V_GLIDE, 30, P_O1_TABLE, 10, P_O1_POS, 50, P_O2_TABLE, 0, P_O2_FINE, -8,
                   P_F1_CUT, 85, P_F1_RES, 25, P_F1_ENV, 20, P_L1 + L_SHAPE, LS_SINE, P_L1 + L_RATE, 60, P_L1 + L_DEST,
                   D_PITCH, P_L1 + L_DEPTH, 3, P_L1 + L_DLY, 60, P_L1 + L_FADE, 70, P_DL_MIX, 40, P_DL_TIME, 3,
                   P_RV_MIX, 40, END}},
    {"FOLD BELLS", {P_O1_TABLE, 9, P_M1_MODE, MUT_FOLD, P_M1_AMT, 40, P_E3 + E_ATK, 0, P_E3 + E_DEC, 50, P_E3 + E_SUS, 0,
                    P_E3 + E_DEST, D_MUT1, P_E3 + E_AMT, -40, P_E1 + E_ATK, 0, P_E1 + E_DEC, 80, P_E1 + E_SUS, 0,
                    P_E1 + E_REL, 80, P_MX_O2, 40, P_RV_MIX, 60, P_DL_MIX, 35, END}},
    {"ORGAN AIR", {P_O1_TABLE, 7, P_O2_TABLE, 13, P_O2_SEMI, 12, P_MX_O2, 50, P_F1_CUT, 100, P_E1 + E_ATK, 15,
                   P_E1 + E_SUS, 110, P_E1 + E_REL, 50, P_CH_MIX, 90, P_CH_RATE, 50, P_RV_MIX, 45, END}},
    {"GROWL PAD", {P_O1_TABLE, 4, P_O1_SCAN, 40, P_O1_POS, 20, P_O2_TABLE, 3, P_M2_MODE, MUT_CRUSH, P_M2_AMT, 30, P_MX_O2,
                   40, P_F1_TYPE, F1_LP24, P_F1_CUT, 55, P_F1_RES, 50, P_F1_ENV, 30, P_E2 + E_ATK, 70, P_E2 + E_DEC, 90,
                   P_E2 + E_SUS, 50, P_MX_DRIVE, 30, P_RV_MIX, 50, END}},
    {"ARP DREAM", {P_A_ON, 1, P_A_MODE, AM_UPDOWN, P_A_OCT, 1, P_A_GATE, 50, P_O1_TABLE, 5, P_O2_TABLE, 9, P_O2_SEMI, 12,
                   P_E1 + E_ATK, 0, P_E1 + E_DEC, 60, P_E1 + E_SUS, 0, P_E1 + E_REL, 50, P_F1_ENV, 30, P_DL_MIX, 45,
                   P_DL_TIME, 2, P_DL_FB, 60, P_RV_MIX, 60, END}},
    {"SUB SWELL", {P_O1_TABLE, 14, P_O3_SEMI, -12, P_MX_O3, 80, P_MX_O2, 0, P_F1_TYPE, F1_LP24, P_F1_CUT, 50, P_F1_ENV, 40,
                   P_E2 + E_ATK, 80, P_E2 + E_DEC, 100, P_E2 + E_SUS, 60, P_E1 + E_ATK, 70, P_E1 + E_REL, 70, END}},
    {"OCTAVE BLOOM", {P_O1_TABLE, 11, P_O1_POS, 100, P_O2_TABLE, 15, P_O2_SEMI, 19, P_MX_O2, 50, P_E1 + E_ATK, 50,
                 P_E1 + E_REL, 110, P_RV_MIX, 100, P_RV_SIZE, 120, P_RV_TONE, 90, P_RV_MOD, 80, P_DL_MIX, 40, P_DL_TIME,
                 6, P_DL_FB, 75, P_CH_MIX, 40, P_RV_TYPE, RVT_BLOOM, P_RV_SHIM, 70, END}},
    {"BRASS FADE", {P_O1_TABLE, 12, P_O2_TABLE, 12, P_O2_FINE, 10, P_F1_CUT, 60, P_F1_ENV, 35, P_E2 + E_ATK, 50,
                    P_E2 + E_DEC, 80, P_E2 + E_SUS, 50, P_E1 + E_ATK, 40, P_L1 + L_SHAPE, LS_DRIFT, P_L1 + L_RATE, 30,
                    P_F1_LFO, 20, P_RV_MIX, 40, END}},
    {"NEBULA", {P_O1_TABLE, 11, P_O1_SCAN, 20, P_O2_TABLE, 10, P_O2_SCAN, 12, P_O2_FINE, -9, P_F1_TYPE, F1_LP24,
                    P_F1_CUT, 65, P_E1 + E_ATK, 100, P_E1 + E_SUS, 127, P_E1 + E_REL, 115, P_RV_MIX, 110, P_RV_SIZE, 127,
                    P_RV_MOD, 90, P_RV_SHIM, 60, P_RV_PRE, 30, P_RV_LOCUT, 30, P_CH_MIX, 60, P_V_DRIFT, 50, P_RV_TYPE, RVT_CLOUD, P_MO_MODE, MOM_PAN, P_MO_RATE, 12, P_MO_DEPTH, 60, END}},
    /* (0.9) the FM engine and the ladder: 17-32 */
#define MT(k, s, d, amt) P_MT + 4 * (k) + MT_SRC, s, P_MT + 4 * (k) + MT_DST, d, P_MT + 4 * (k) + MT_AMT, amt
    {"FM E-PIANO", {P_O1_TABLE, ENG_FM, P_O1_POS, 55, P_O1_RATIO, 1, P_O2_TABLE, ENG_FM, P_O2_RATIO, 14, P_O2_POS, 30,
                    P_MX_O2, 25, P_E3 + E_ATK, 0, P_E3 + E_DEC, 60, P_E3 + E_SUS, 20, P_E3 + E_DEST, D_O1_POS,
                    P_E3 + E_AMT, 30, P_F1_VEL, 40, P_E1 + E_ATK, 0, P_E1 + E_DEC, 90, P_E1 + E_SUS, 30, P_E1 + E_REL, 60,
                    P_CH_MIX, 60, P_CH_RATE, 25, P_RV_MIX, 40, END}},
    {"FM GLASS PAD", {P_O1_TABLE, ENG_FM, P_O1_RATIO, 3, P_O1_POS, 40, P_O1_SCAN, 20, P_O2_TABLE, 5, P_O2_POS, 70,
                      P_MX_O2, 70, P_O2_FINE, 8, P_E1 + E_ATK, 85, P_E1 + E_SUS, 120, P_E1 + E_REL, 100, P_F1_CUT, 85,
                      P_RV_MIX, 85, P_RV_SIZE, 115, P_DL_MIX, 30, P_DL_TIME, 6, P_DL_FB, 55, P_V_DRIFT, 30, P_RV_TYPE, RVT_PLATE, P_DL_MODE, DLM_DIFFUSE, END}},
    {"DEEP BELLS", {P_O1_TABLE, ENG_FM, P_O1_RATIO, 16, P_O1_POS, 70, P_E3 + E_ATK, 0, P_E3 + E_DEC, 85, P_E3 + E_SUS, 0,
                    P_E3 + E_DEST, D_O1_POS, P_E3 + E_AMT, 35, P_O1_POS, 30, P_MX_O2, 0, P_E1 + E_ATK, 0, P_E1 + E_DEC, 105,
                    P_E1 + E_SUS, 0, P_E1 + E_REL, 105, P_RV_MIX, 80, P_RV_SIZE, 110, P_RV_SHIM, 40, P_DL_MIX, 25, END}},
    {"LADDER DRIFT", {P_O1_TABLE, 0, P_O1_POS, 100, P_O2_TABLE, 0, P_O2_POS, 100, P_O2_FINE, 14, P_MX_O2, 80,
                      P_F1_TYPE, F1_LADDER, P_F1_CUT, 50, P_F1_RES, 85, P_L1 + L_SHAPE, LS_DRIFT, P_L1 + L_RATE, 25,
                      P_F1_LFO, 35, P_E1 + E_ATK, 60, P_E1 + E_SUS, 115, P_E1 + E_REL, 90, P_RV_MIX, 65, P_CH_MIX, 40, END}},
    {"LADDER BLOOM", {P_O1_TABLE, 1, P_M1_MODE, MUT_PWM, P_M1_AMT, 30, P_O2_TABLE, 1, P_O2_FINE, -10, P_MX_O2, 80,
                      P_F1_TYPE, F1_LADDER, P_F1_CUT, 35, P_F1_RES, 70, P_F1_ENV, 35, P_E2 + E_ATK, 100, P_E2 + E_DEC, 110,
                      P_E2 + E_SUS, 70, P_E1 + E_ATK, 90, P_E1 + E_SUS, 120, P_E1 + E_REL, 100, P_RV_MIX, 75, P_RV_TYPE, RVT_BLOOM, END}},
    {"FM DRONE", {P_O1_TABLE, ENG_FM, P_O1_RATIO, 0, P_O1_POS, 50, P_O1_FB, 40, P_O2_TABLE, ENG_FM, P_O2_RATIO, 17,
                  P_O2_POS, 20, P_MX_O2, 40, P_L1 + L_SHAPE, LS_DRIFT, P_L1 + L_RATE, 12, P_L1 + L_DEST, D_O1_POS,
                  P_L1 + L_DEPTH, 50, P_L2 + L_RATE, 8, P_L2 + L_DEST, D_O2_POS, P_L2 + L_DEPTH, 40, P_E1 + E_ATK, 100,
                  P_E1 + E_SUS, 127, P_E1 + E_REL, 115, P_F1_CUT, 75, P_RV_MIX, 95, P_RV_SIZE, 120, P_RV_MOD, 70, END}},
    {"PRESSURE GLASS", {P_O1_TABLE, ENG_FM, P_O1_RATIO, 3, P_O1_POS, 20, P_O2_TABLE, 5, P_MX_O2, 50, P_PRESS_DST, D_O1_POS,
                        P_PRESS_AMT, 45, P_SLIDE_DST, D_CUT1, P_SLIDE_AMT, 35, P_F1_CUT, 70, P_E1 + E_ATK, 30,
                        P_E1 + E_SUS, 110, P_E1 + E_REL, 80, P_RV_MIX, 70, P_DL_MIX, 25, END}},
    {"FM CHOIR", {P_O1_TABLE, ENG_FM, P_O1_RATIO, 1, P_O1_POS, 25, P_O1_FB, 50, P_O2_TABLE, 6, P_O2_POS, 60, P_MX_O2, 70,
                  P_F1_TYPE, F1_LADDER, P_F1_CUT, 70, P_F1_RES, 20, P_E1 + E_ATK, 70, P_E1 + E_SUS, 115, P_E1 + E_REL, 85,
                  P_CH_MIX, 80, P_RV_MIX, 70, P_V_DRIFT, 40, END}},
    {"BREATH FLUTE", {P_O1_TABLE, ENG_FM, P_O1_RATIO, 1, P_O1_POS, 15, P_MX_O2, 0, P_MX_NOISE, 25, P_NOISE_COL, 70,
                      P_F1_TYPE, F1_LADDER, P_F1_CUT, 78, P_F1_RES, 20, P_L1 + L_SHAPE, LS_SINE, P_L1 + L_RATE, 55,
                      P_L1 + L_DEST, D_PITCH, P_L1 + L_DEPTH, 3, P_L1 + L_DLY, 70, P_L1 + L_FADE, 70, P_E1 + E_ATK, 35,
                      P_E1 + E_SUS, 110, P_E1 + E_REL, 55, P_RV_MIX, 55, P_V_MODE, VM_LEGATO, P_V_GLIDE, 20, END}},
    {"METAL RAIN", {P_A_ON, 1, P_A_MODE, AM_RANDOM, P_A_OCT, 2, P_A_GATE, 35, P_O1_TABLE, ENG_FM, P_O1_RATIO, 17,
                    P_O1_POS, 75, P_MX_O2, 0, P_E1 + E_ATK, 0, P_E1 + E_DEC, 55, P_E1 + E_SUS, 0, P_E1 + E_REL, 60,
                    P_DL_MIX, 55, P_DL_TIME, 2, P_DL_FB, 70, P_RV_MIX, 75, P_RV_SIZE, 110, END}},
    {"MACRO MORPH", {P_O1_TABLE, ENG_FM, P_O1_RATIO, 3, P_O1_POS, 10, P_O2_TABLE, 11, P_O2_POS, 20, P_MX_O2, 70,
                     MT(0, MS_MAC1, D_O1_POS, 50), MT(1, MS_MAC1, D_O2_POS, 50), MT(2, MS_MAC1, D_CUT1, 25), P_MAC, 30,
                     P_F1_TYPE, F1_LADDER, P_F1_CUT, 60, P_F1_RES, 40, P_E1 + E_ATK, 60, P_E1 + E_SUS, 120,
                     P_E1 + E_REL, 90, P_RV_MIX, 70, END}},
    {"SOFT ACID", {P_V_MODE, VM_LEGATO, P_V_GLIDE, 35, P_O1_TABLE, 0, P_O1_POS, 100, P_MX_O2, 0, P_F1_TYPE, F1_LADDER,
                   P_F1_CUT, 30, P_F1_RES, 105, P_F1_ENV, 45, P_E2 + E_ATK, 0, P_E2 + E_DEC, 60, P_E2 + E_SUS, 10,
                   P_E1 + E_SUS, 110, P_DL_MIX, 45, P_DL_TIME, 3, P_DL_FB, 60, P_RV_MIX, 40, END}},
    {"TINE STACK", {P_O1_TABLE, ENG_FM, P_O1_RATIO, 13, P_O1_POS, 35, P_E3 + E_ATK, 0, P_E3 + E_DEC, 35, P_E3 + E_SUS, 0,
                    P_E3 + E_DEST, D_MIX1, P_E3 + E_AMT, 40, P_MX_O1, 40, P_O2_TABLE, 9, P_O2_POS, 40, P_MX_O2, 90,
                    P_E1 + E_ATK, 0, P_E1 + E_DEC, 95, P_E1 + E_SUS, 20, P_E1 + E_REL, 75, P_CH_MIX, 50, P_RV_MIX, 50, END}},
    {"SLOW BLOOM", {P_O1_TABLE, ENG_FM, P_O1_RATIO, 5, P_O1_POS, 10, P_L2 + L_SHAPE, LS_SINE, P_L2 + L_RATE, 5,
                    P_L2 + L_DEST, D_O1_POS, P_L2 + L_DEPTH, 60, P_O2_TABLE, 10, P_MX_O2, 60, P_F1_TYPE, F1_LADDER,
                    P_F1_CUT, 65, P_F1_RES, 30, P_E1 + E_ATK, 110, P_E1 + E_SUS, 127, P_E1 + E_REL, 115, P_RV_MIX, 100,
                    P_RV_SIZE, 125, P_RV_SHIM, 55, P_RV_PRE, 25, P_RV_TYPE, RVT_BLOOM, END}},
    {"NIGHT KEYS", {P_O1_TABLE, ENG_FM, P_O1_RATIO, 2, P_O1_POS, 45, P_O1_FB, 20, P_O2_TABLE, 14, P_MX_O2, 50,
                    P_F1_TYPE, F1_LADDER, P_F1_CUT, 60, P_F1_RES, 40, P_F1_ENV, 20, P_F1_VEL, 40, P_E1 + E_ATK, 2,
                    P_E1 + E_DEC, 85, P_E1 + E_SUS, 40, P_E1 + E_REL, 70, P_CH_MIX, 60, P_DL_MIX, 35, P_DL_MODE, DLM_PING,
                    P_DL_TIME, 4, P_DL_FB, 50, P_RV_MIX, 55, END}},
    {"VAPOR VOX", {P_O1_TABLE, 2, P_O1_POS, 50, P_O2_TABLE, ENG_FM, P_O2_RATIO, 3, P_O2_POS, 30, P_MX_O2, 50,
                   MT(0, MS_RAND, D_O1_POS, 40), MT(1, MS_LFO3, D_O2_POS, 25), P_L3 + L_RATE, 20, P_F1_TYPE, F1_LADDER,
                   P_F1_CUT, 70, P_F1_RES, 25, P_E1 + E_ATK, 60, P_E1 + E_SUS, 115, P_E1 + E_REL, 90, P_CH_MIX, 70,
                   P_RV_MIX, 75, END}},
#undef MT
    /* (0.10) STRING and RESONATOR: 33-48 */
#define MT(k, s, d, amt) P_MT + 4 * (k) + MT_SRC, s, P_MT + 4 * (k) + MT_DST, d, P_MT + 4 * (k) + MT_AMT, amt
#define STR1(dec, pick, tone, pos) P_O1_TABLE, ENG_PLUCK, P_O1_E1, dec, P_O1_E2, pick, P_O1_E3, tone, P_O1_POS, pos
#define STR2(dec, pick, tone, pos) P_O2_TABLE, ENG_PLUCK, P_O2_E1, dec, P_O2_E2, pick, P_O2_E3, tone, P_O2_POS, pos
#define RES1(dec, exc, bri, pos) P_O1_TABLE, ENG_RESO, P_O1_E1, dec, P_O1_E2, exc, P_O1_E3, bri, P_O1_POS, pos
#define RES2(dec, exc, bri, pos) P_O2_TABLE, ENG_RESO, P_O2_E1, dec, P_O2_E2, exc, P_O2_E3, bri, P_O2_POS, pos
#define PLUCKED(r) P_E1 + E_ATK, 0, P_E1 + E_DEC, 110, P_E1 + E_SUS, 0, P_E1 + E_REL, r
    /* (0.17) wavetable rebuilds of the presets that used STRING, RESONATOR, DRUM KIT, WIND and E-PIANO (those engines
     * went to the second FM-1): plucks and mallets from a table's bright strike (envelope 3 on POSITION, envelope 2
     * on the filter); the drum kits' slots now hold wavetable sounds of their own */
#define W1(t, pos) P_O1_TABLE, t, P_O1_POS, pos
#define W2(t, pos, lvl) P_O2_TABLE, t, P_O2_POS, pos, P_MX_O2, lvl
#define PLK(dec, rel) P_E1 + E_ATK, 0, P_E1 + E_DEC, dec, P_E1 + E_SUS, 0, P_E1 + E_REL, rel
#define FENV(amt, dec) P_F1_ENV, amt, P_E2 + E_ATK, 0, P_E2 + E_DEC, dec, P_E2 + E_SUS, 0
#define PENV(dst, amt, dec) P_E3 + E_ATK, 0, P_E3 + E_DEC, dec, P_E3 + E_SUS, 0, P_E3 + E_DEST, dst, P_E3 + E_AMT, amt
#define PAD(a, r) P_E1 + E_ATK, a, P_E1 + E_SUS, 120, P_E1 + E_REL, r
#define WL(n, sh, rate, dst, dep) P_L1 + 8 * (n) + L_SHAPE, sh, P_L1 + 8 * (n) + L_RATE, rate, \
    P_L1 + 8 * (n) + L_DEST, dst, P_L1 + 8 * (n) + L_DEPTH, dep
    {"NYLON DUSK", {W1(14, 50), W2(9, 30, 40), P_O2_SEMI, 12, PLK(95, 60), P_F1_CUT, 55, FENV(30, 60), P_F1_VEL, 40, PENV(D_O1_POS, 25, 40), P_CH_MIX, 30, P_RV_MIX, 45, END}},
    {"HARP LIGHT", {W1(15, 40), W2(9, 60, 50), PLK(100, 80), P_F1_CUT, 75, FENV(20, 55), PENV(D_O1_POS, 30, 35), P_DL_MIX, 25, P_RV_MIX, 70, P_RV_SIZE, 100, END}},
    {"KOTO RAIN", {W1(9, 70), W2(3, 40, 35), P_O2_SEMI, 7, PLK(85, 50), P_F1_TYPE, F1_BP, P_F1_CUT, 75, P_F1_RES, 40, FENV(20, 45), P_DL_MIX, 35, P_DL_MODE, DLM_PING, P_RV_MIX, 50, END}},
    {"DULCIMER DRIFT", {W1(9, 55), W2(9, 55, 100), P_O2_FINE, 9, PLK(100, 75), P_F1_CUT, 70, FENV(25, 60), PENV(D_O1_POS, 20, 50), P_CH_MIX, 50, P_RV_MIX, 60, P_V_DRIFT, 30, END}},
    {"SOFT MARIMBA", {W1(10, 30), W2(15, 20, 40), P_O2_SEMI, 24, PLK(70, 40), P_F1_CUT, 60, FENV(25, 40), PENV(D_O2_POS, 40, 25), P_RV_MIX, 40, END}},
    {"HANDPAN DREAM", {W1(15, 60), W2(10, 20, 80), P_O2_SEMI, 12, PLK(105, 90), P_F1_CUT, 65, FENV(20, 70), PENV(D_O1_POS, -30, 60), P_CH_MIX, 40, P_RV_MIX, 85, P_RV_SIZE, 110, END}},
    {"TEMPLE BELLS", {W1(15, 90), W2(5, 70, 60), P_O2_SEMI, 19, PLK(115, 100), P_F1_CUT, 90, PENV(D_O1_POS, -40, 80), P_RV_MIX, 95, P_RV_SIZE, 120, P_RV_SHIM, 30, END}},
    {"GLASS HARMONICS", {W1(5, 80), W2(11, 60, 70), P_O2_SEMI, 12, PAD(40, 100), P_F1_CUT, 95, WL(0, LS_TRI, 15, D_O1_POS, 30), P_RV_MIX, 90, P_RV_SIZE, 115, END}},
    {"BOWED METAL", {W1(8, 70), W2(5, 90, 60), P_O2_FINE, -12, PAD(60, 90), P_M1_MODE, MUT_MIRROR, P_M1_AMT, 40, P_F1_TYPE, F1_BP, P_F1_CUT, 70, P_F1_RES, 50, WL(0, LS_DRIFT, 20, D_MUT1, 40), P_RV_MIX, 80, END}},
    {"BREATH PIPES", {W1(13, 40), W2(11, 30, 60), P_O2_SEMI, 12, PAD(50, 80), P_MX_NOISE, 30, P_NOISE_COL, 60, P_F1_CUT, 65, WL(0, LS_SINE, 40, D_O1_PITCH, 5), P_CH_MIX, 40, P_RV_MIX, 75, END}},
    {"THUMB PIANO", {W1(9, 85), W2(10, 10, 50), PLK(80, 45), P_F1_CUT, 70, FENV(25, 35), PENV(D_O1_POS, 35, 20), P_DL_MIX, 30, P_DL_TIME, 3, P_RV_MIX, 45, END}},
    {"STRING AND GLASS", {W1(8, 50), W2(5, 70, 70), P_O2_SEMI, 12, PAD(70, 100), P_F1_CUT, 70, WL(0, LS_TRI, 10, D_O2_POS, 40), P_CH_MIX, 60, P_RV_MIX, 90, P_RV_SIZE, 115, END}},
    {"PLUCK CASCADE", {P_A_ON, 1, P_A_MODE, AM_UP, P_A_OCT, 2, P_A_DIV, 4, W1(9, 60), W2(15, 40, 40), P_O2_SEMI, 12, PLK(80, 60), P_F1_CUT, 70, FENV(20, 40), P_DL_MIX, 45, P_DL_MODE, DLM_PING, P_DL_FB, 55, P_RV_MIX, 70, END}},
    {"BELL RAIN", {W1(15, 100), W2(5, 50, 50), P_O2_SEMI, 24, PLK(110, 90), P_F1_CUT, 95, PENV(D_O1_POS, -50, 70), P_DL_MIX, 40, P_DL_MODE, DLM_PING, P_RV_MIX, 85, P_RV_SIZE, 110, END}},
    {"TREMOLO STRINGS", {W1(8, 45), W2(8, 70, 90), P_O2_FINE, 10, PAD(80, 90), P_M1_MODE, MUT_PWM, P_M1_AMT, 30, P_F1_CUT, 62, WL(0, LS_SINE, 25, D_MUT1, 25), P_CH_MIX, 70, P_RV_MIX, 80, P_MO_MODE, MOM_TREMOLO, P_MO_RATE, 80, P_MO_DEPTH, 60, P_E1 + E_ATK, 55, P_CH_MODE, CHM_ENSEMBLE, END}},
    {"PRESSURE PANS", {W1(15, 50), W2(10, 30, 70), P_O2_SEMI, 12, PLK(105, 90), P_F1_CUT, 60, P_PRESS_DST, D_CUT1, P_PRESS_AMT, 50, PENV(D_O1_POS, 25, 50), P_RV_MIX, 80, END}},
#undef STR1
#undef STR2
#undef RES1
#undef RES2
#undef PLUCKED
#undef MT
    /* (0.11) SUPERSAW, PHASE, CHIP, CHORD, E-PIANO, ADDITIVE, FORMANT; a mono bass, mallets: 49-64 */
#define MT(k, s, d, amt) P_MT + 4 * (k) + MT_SRC, s, P_MT + 4 * (k) + MT_DST, d, P_MT + 4 * (k) + MT_AMT, amt
#define ENG1(t, a, b, c, pos) P_O1_TABLE, t, P_O1_E1, a, P_O1_E2, b, P_O1_E3, c, P_O1_POS, pos
#define ENG2(t, a, b, c, pos) P_O2_TABLE, t, P_O2_E1, a, P_O2_E2, b, P_O2_E3, c, P_O2_POS, pos
#define KEYS(d, s, r) P_E1 + E_ATK, 0, P_E1 + E_DEC, d, P_E1 + E_SUS, s, P_E1 + E_REL, r
#define SLOW(a, r) P_E1 + E_ATK, a, P_E1 + E_SUS, 120, P_E1 + E_REL, r
    {"DREAM SAWS", {ENG1(ENG_SAW, 70, 20, 60, 45), P_MX_O2, 0, P_F1_TYPE, F1_LADDER, P_F1_CUT, 62, P_F1_RES, 25,
                    P_F1_ENV, 15, SLOW(70, 95), P_CH_MIX, 50, P_RV_MIX, 80, P_RV_SIZE, 115, P_DL_MIX, 25, END}},
    {"SAW CATHEDRAL", {ENG1(ENG_SAW, 90, 40, 90, 70), ENG2(ENG_SAW, 60, 0, 70, 50), P_O2_SEMI, 12, P_MX_O2, 50,
                       P_F1_CUT, 70, SLOW(100, 115), P_RV_MIX, 105, P_RV_SIZE, 125, P_RV_SHIM, 50, P_RV_PRE, 30, END}},
    {"CZ BRASS", {ENG1(ENG_PD, 0, 0, 40, 20), P_MX_O2, 0, P_E3 + E_ATK, 40, P_E3 + E_DEC, 80, P_E3 + E_SUS, 60,
                  P_E3 + E_DEST, D_O1_POS, P_E3 + E_AMT, 45, SLOW(30, 60), P_CH_MIX, 40, P_RV_MIX, 45, END}},
    {"RESO SWEEP", {ENG1(ENG_PD, 64, 0, 50, 10), P_MX_O2, 0, P_L1 + L_SHAPE, LS_TRI, P_L1 + L_RATE, 10,
                    P_L1 + L_DEST, D_O1_POS, P_L1 + L_DEPTH, 60, SLOW(60, 90), P_DL_MIX, 35, P_DL_TIME, 5, P_DL_FB, 55,
                    P_RV_MIX, 70, END}},
    {"FOLD GLASS", {ENG1(ENG_PD, 0, 60, 0, 35), ENG2(ENG_FM, 0, 0, 0, 30), P_O2_RATIO, 16, P_MX_O2, 30, KEYS(95, 20, 90),
                    P_E3 + E_DEC, 70, P_E3 + E_SUS, 0, P_E3 + E_DEST, D_MUT1, P_RV_MIX, 70, P_DL_MIX, 30, END}},
    {"8-BIT LULLABY", {ENG1(ENG_CHIP, 127, 0, 0, 40), P_MX_O2, 0, KEYS(70, 50, 50), P_F1_CUT, 90, P_DL_MIX, 45,
                       P_DL_MODE, DLM_PING, P_DL_TIME, 4, P_DL_FB, 55, P_RV_MIX, 55, END}},
    {"CHIP ARPS", {ENG1(ENG_CHIP, 80, 70, 0, 60), P_MX_O2, 0, KEYS(60, 40, 40), P_F1_CUT, 95, P_DL_MIX, 35, P_DL_TIME, 3,
                   P_RV_MIX, 40, END}},
    {"CHORD MEMORY", {ENG1(ENG_CHORD, 70, 80, 30, 75), P_MX_O2, 0, P_F1_TYPE, F1_LADDER, P_F1_CUT, 55, P_F1_RES, 30,
                      P_F1_ENV, 30, P_E2 + E_DEC, 70, P_E2 + E_SUS, 20, KEYS(90, 60, 80), P_RV_MIX, 70, P_DL_MIX, 30,
                      END}},
    {"MINOR NINES PAD", {ENG1(ENG_CHORD, 20, 100, 50, 85), P_MX_O2, 0, SLOW(90, 110), P_CH_MIX, 70, P_RV_MIX, 95,
                         P_RV_SIZE, 120, P_V_DRIFT, 30, END}},
    /* (0.15.6, Dan asked) TINE PIANO and DUSTY RHODES rebuilt on the TINE and WARM wavetables (the E-PIANO engine
     * cost several times a wavetable voice on the FM-1): the strike's brightness from envelope 3 on the table's
     * position and envelope 2 on the filter, as the e-piano's own fading bark */
    {"TINE PIANO", {P_O1_TABLE, 9, P_O1_POS, 55, P_O2_TABLE, 14, P_O2_POS, 30, P_O2_FINE, 7, P_MX_O2, 45,
                    P_E3 + E_ATK, 0, P_E3 + E_DEC, 55, P_E3 + E_SUS, 0, P_E3 + E_DEST, D_O1_POS, P_E3 + E_AMT, 25,
                    P_F1_CUT, 70, P_F1_ENV, 20, P_F1_VEL, 40, P_E2 + E_ATK, 0, P_E2 + E_DEC, 65, P_E2 + E_SUS, 30,
                    KEYS(100, 30, 70), P_CH_MIX, 60, P_CH_RATE, 25, P_RV_MIX, 45, END}},
    {"DUSTY RHODES", {P_O1_TABLE, 9, P_O1_POS, 35, P_O2_TABLE, 14, P_O2_POS, 15, P_O2_FINE, -5, P_MX_O2, 50,
                      P_E3 + E_ATK, 0, P_E3 + E_DEC, 50, P_E3 + E_SUS, 0, P_E3 + E_DEST, D_O1_POS, P_E3 + E_AMT, 20,
                      P_F1_CUT, 60, P_F1_ENV, 18, P_F1_VEL, 50, P_E2 + E_ATK, 0, P_E2 + E_DEC, 60, P_E2 + E_SUS, 25,
                      KEYS(100, 25, 60), P_LO_BITS, 30, P_LO_RATE, 20,
                      P_TP_WOW, 40, P_TP_FLUT, 25, P_TP_SAT, 30, P_CH_MIX, 50, P_RV_MIX, 50, END}},
    {"ORGAN DRAWBARS", {ENG1(ENG_ADD, 64, 0, 10, 60), P_MX_O2, 0, P_E1 + E_ATK, 5, P_E1 + E_SUS, 127, P_E1 + E_REL, 20,
                        P_CH_MIX, 90, P_CH_RATE, 60, P_RV_MIX, 40, END}},
    /* (0.15.6) HOLLOW SHIMMER and HAZE CHOIR rebuilt on wavetables too (ADDITIVE and FORMANT were the heavy part):
     * HALO and CHIME an octave up, slowly moving; CHOIR and VOCAL, the vowel drifting */
    {"HOLLOW SHIMMER", {P_O1_TABLE, 11, P_O1_POS, 70, P_O2_TABLE, 15, P_O2_POS, 40, P_O2_SEMI, 12, P_MX_O2, 45,
                        P_L1 + L_SHAPE, LS_DRIFT, P_L1 + L_RATE, 12, P_L1 + L_DEST, D_O2_POS, P_L1 + L_DEPTH, 50,
                        P_F1_CUT, 85, SLOW(100, 115), P_RV_MIX, 100, P_RV_SIZE, 125,
                        P_RV_SHIM, 60, P_DL_MIX, 25, END}},
    {"HAZE CHOIR", {P_O1_TABLE, 6, P_O1_POS, 20, P_O2_TABLE, 2, P_O2_POS, 50, P_O2_FINE, -8, P_MX_O1, 127, P_MX_O2, 100,
                    P_L1 + L_SHAPE, LS_DRIFT, P_L1 + L_RATE, 10, P_L1 + L_DEST, D_O1_POS, P_L1 + L_DEPTH, 40,
                    P_F1_CUT, 75, SLOW(90, 105), P_CH_MIX, 70, P_RV_MIX, 95, P_RV_SIZE, 120, P_V_DRIFT, 25, P_MX_NOISE, 20, P_NOISE_COL, 70, P_CH_MODE, CHM_ENSEMBLE, P_RV_TYPE, RVT_CLOUD, END}},
    {"SOFT MONO BASS", {P_V_MODE, VM_LEGATO, P_V_GLIDE, 40, ENG1(ENG_SAW, 30, 90, 0, 15), P_MX_O2, 0, P_MX_O3, 70,
                        P_O3_SEMI, -12, P_F1_TYPE, F1_LADDER, P_F1_CUT, 35, P_F1_RES, 40, P_F1_ENV, 35, P_E2 + E_DEC, 60,
                        P_E2 + E_SUS, 20, P_E1 + E_SUS, 115, P_E1 + E_REL, 30, P_RV_MIX, 15, END}},
    {"WOODEN MALLETS", {W1(10, 20), W2(14, 40, 50), P_O2_SEMI, 12, PLK(65, 40), P_F1_CUT, 55, FENV(30, 30), P_F1_VEL, 50, PENV(D_O2_POS, 40, 20), P_DL_MIX, 25, P_DL_TIME, 4, P_DL_FB, 40, P_RV_MIX, 40, END}},
    /* (0.12) DRUM KIT presets 65-72, odd noises and foley 73-80 */
#define KIT(dec, snap, hum, tune) P_O1_TABLE, ENG_KIT, P_O1_E1, dec, P_O1_E2, snap, P_O1_E3, hum, P_O1_POS, tune, \
    P_MX_O2, 0, P_MX_DRIVE, 0, P_V_DRIFT, 0, P_F1_CUT, 127, P_F1_RES, 0, P_F1_ENV, 0, P_F1_KEY, 0, \
    P_E1 + E_ATK, 0, P_E1 + E_DEC, 127, P_E1 + E_SUS, 127, P_E1 + E_REL, 90
#define LFO(n, sh, rate, dst, dep) P_L1 + 8 * (n) + L_SHAPE, sh, P_L1 + 8 * (n) + L_RATE, rate, \
    P_L1 + 8 * (n) + L_DEST, dst, P_L1 + 8 * (n) + L_DEPTH, dep
#define ARP(mode, div, oct, chance) P_A_ON, 1, P_A_MODE, mode, P_A_DIV, div, P_A_OCT, oct, P_A_CHANCE, chance
    {"SCAN TIDES", {W1(3, 0), P_O1_SCAN, 40, W2(11, 50, 60), P_O2_SCAN, 25, PAD(70, 100), P_F1_CUT, 70, P_CH_MIX, 50, P_RV_MIX, 90, P_RV_SIZE, 115, END}},
    {"GROWL SWEEP", {W1(4, 30), W2(12, 40, 50), P_O2_SEMI, -12, PAD(20, 60), P_F1_TYPE, F1_LADDER, P_F1_CUT, 45, P_F1_RES, 50, WL(0, LS_TRI, 20, D_O1_POS, 60), P_F1_LFO, 30, P_RV_MIX, 50, END}},
    {"SYNC GLASS", {W1(5, 60), P_M1_MODE, MUT_SYNC, P_M1_AMT, 40, W2(11, 40, 60), PAD(40, 90), WL(0, LS_SINE, 15, D_MUT1, 45), P_F1_CUT, 80, P_DL_MIX, 30, P_RV_MIX, 80, END}},
    {"BENT CHOIR", {W1(6, 50), P_M1_MODE, MUT_BEND, P_M1_AMT, 30, W2(2, 40, 70), P_O2_FINE, -9, PAD(80, 105), WL(0, LS_DRIFT, 10, D_MUT1, 40), P_CH_MIX, 60, P_RV_MIX, 95, P_RV_SIZE, 120, P_M1_AMT, 50, P_L1 + L_RATE, 20, P_L1 + L_DEPTH, 60, P_TP_WOW, 30, P_RV_TYPE, RVT_BLOOM, END}},
    {"MIRROR ORGAN", {W1(7, 40), P_M1_MODE, MUT_MIRROR, P_M1_AMT, 50, W2(7, 70, 50), P_O2_SEMI, 12, PAD(10, 40), WL(1, LS_SINE, 50, D_O2_POS, 30), P_CH_MIX, 80, P_CH_RATE, 60, P_RV_MIX, 40, END}},
    {"FOLDED BRASS", {W1(12, 50), P_M1_MODE, MUT_FOLD, P_M1_AMT, 20, W2(13, 40, 60), PAD(30, 60), P_E3 + E_ATK, 40, P_E3 + E_DEC, 80, P_E3 + E_SUS, 20, P_E3 + E_DEST, D_MUT1, P_E3 + E_AMT, 40, P_F1_CUT, 65, P_RV_MIX, 50, END}},
    {"PWM DUSK", {W1(1, 30), P_M1_MODE, MUT_PWM, P_M1_AMT, 40, W2(1, 70, 80), P_O2_FINE, 12, PAD(60, 90), WL(0, LS_TRI, 18, D_MUT1, 40), P_F1_CUT, 60, P_CH_MIX, 60, P_RV_MIX, 80, P_PH_MIX, 50, P_PH_RATE, 8, P_F1_CUT, 56, P_AMP_LVL, 127, P_RV_TYPE, RVT_DARK, END}},
    {"CRUSHED HALO", {W1(11, 70), P_M1_MODE, MUT_CRUSH, P_M1_AMT, 35, W2(10, 40, 70), PAD(70, 100), WL(0, LS_DRIFT, 12, D_O1_POS, 40), P_F1_CUT, 70, P_RV_MIX, 95, P_RV_SIZE, 120, END}},
    {"RAIN ON GLASS", {W1(5, 90), W2(15, 70, 50), P_O2_SEMI, 24, P_A_ON, 1, P_A_MODE, AM_RANDOM, P_A_OCT, 2, P_A_DIV, 5, PLK(60, 50), P_F1_CUT, 90, P_DL_MIX, 40, P_DL_MODE, DLM_PING, P_RV_MIX, 80, END}},
    {"RADIO STATIC", {ENG1(ENG_CHIP, 40, 0, 90, 20), P_MX_O2, 0, P_MX_NOISE, 60, P_F1_TYPE, F1_BP, P_F1_CUT, 75,
                      P_F1_RES, 70, LFO(0, LS_SH, 95, D_CUT1, 90), LFO(1, LS_DRIFT, 30, D_PITCH, 50), P_LO_BITS, 60,
                      P_LO_RATE, 50, SLOW(5, 30), P_RV_MIX, 25, END}},
    {"ALIEN CHATTER", {ENG1(ENG_VOX, 40, 90, 20, 50), P_MX_O2, 0, LFO(0, LS_SH, 90, D_O1_POS, 127),
                       LFO(1, LS_SH, 80, D_PITCH, 40), MT(0, MS_RAND, D_PITCH, 30), KEYS(80, 90, 40), P_DL_MIX, 40,
                       P_DL_MODE, DLM_PING, P_DL_TIME, 1, P_DL_FB, 50, P_RV_MIX, 50, END}},
    {"CREAKING HULL", {ENG1(ENG_PD, 90, 30, 0, 40), P_MX_O2, 0, P_O1_SEMI, -24, P_F1_TYPE, F1_BP, P_F1_CUT, 60,
                       P_F1_RES, 90, LFO(0, LS_DRIFT, 20, D_O1_POS, 100), LFO(1, LS_DRIFT, 15, D_PITCH, 30),
                       LFO(2, LS_DRIFT, 25, D_CUT1, 60), SLOW(60, 80), P_RV_MIX, 60, P_RV_SIZE, 90, END}},
    {"BOWED SCRAP", {W1(4, 80), P_M1_MODE, MUT_FOLD, P_M1_AMT, 50, W2(8, 60, 60), P_O2_FINE, -20, PAD(50, 80), P_F1_TYPE, F1_BP, P_F1_CUT, 60, P_F1_RES, 60, WL(0, LS_SH, 30, D_O1_POS, 50), P_RV_MIX, 70, END}},
    {"HOLLOW WIND", {P_MX_O1, 0, P_MX_O2, 0, P_MX_NOISE, 110, P_NOISE_COL, 50, P_F1_TYPE, F1_BP, P_F1_CUT, 60,
                     P_F1_RES, 95, P_F1_KEY, 127, LFO(0, LS_DRIFT, 25, D_CUT1, 90), LFO(1, LS_DRIFT, 15, D_LEVEL, 60),
                     SLOW(100, 110), P_RV_MIX, 80, P_RV_SIZE, 120, END}},
    {"BROKEN MACHINE", {W1(3, 100), P_M1_MODE, MUT_CRUSH, P_M1_AMT, 70, W2(4, 50, 60), P_O2_SEMI, -7, PLK(60, 40), WL(0, LS_SH, 70, D_O1_PITCH, 20), P_DL_MIX, 40, P_DL_FB, 65, P_RV_MIX, 40, END}},
    {"BUBBLE STREAM", {P_O1_TABLE, 0, P_O1_POS, 0, P_MX_O2, 0, P_E3 + E_ATK, 0, P_E3 + E_DEC, 30, P_E3 + E_SUS, 0,
                       P_E3 + E_DEST, D_PITCH, P_E3 + E_AMT, -40, KEYS(50, 0, 40), ARP(AM_RANDOM, 4, 2, 65),
                       P_A_LATCH, 1, P_V_VOICES, NVOICE, P_DL_MIX, 30, P_DL_TIME, 1, P_RV_MIX, 60, END}},
#undef KIT
#undef LFO
#undef ARP
#undef ENG1
    /* (0.13) WIND, and long slow pads on the newer engines: 81-96 */
#define ENG1(t, a, b, c, pos) P_O1_TABLE, t, P_O1_E1, a, P_O1_E2, b, P_O1_E3, c, P_O1_POS, pos
#define ENG2(t, a, b, c, pos) P_O2_TABLE, t, P_O2_E1, a, P_O2_E2, b, P_O2_E3, c, P_O2_POS, pos
#define SLOW(a, r) P_E1 + E_ATK, a, P_E1 + E_SUS, 120, P_E1 + E_REL, r
#define LFO(n, sh, rate, dst, dep) P_L1 + 8 * (n) + L_SHAPE, sh, P_L1 + 8 * (n) + L_RATE, rate, \
    P_L1 + 8 * (n) + L_DEST, dst, P_L1 + 8 * (n) + L_DEPTH, dep
#define HALL(mix, size) P_RV_MIX, mix, P_RV_SIZE, size
    /* (0.13.1) one engine at most (the processor), the other oscillator a wavetable; slow, but heard within a second */
    {"LID DRONE", {ENG1(ENG_SAW, 80, 60, 70, 25), P_O2_TABLE, 14, P_O2_POS, 30, P_O2_SEMI, 12, P_MX_O2, 45,
                   P_F1_TYPE, F1_LADDER, P_F1_CUT, 50, P_F1_RES, 15, P_F1_ENV, 0, LFO(0, LS_DRIFT, 8, D_CUT1, 40),
                   SLOW(98, 115), P_TP_WOW, 25, P_TP_SAT, 30, HALL(110, 127), P_RV_PRE, 25, END}},
    {"BREATHING ORGAN", {W1(7, 35), W2(11, 40, 50), P_O2_SEMI, 12, PAD(40, 80), P_MX_NOISE, 20, P_NOISE_COL, 50, WL(0, LS_SINE, 8, D_LEVEL, 20), P_CH_MIX, 50, P_RV_MIX, 70, END}},
    {"AIR PIPES", {P_AMP_LVL, 80, W1(13, 20), W2(11, 20, 50), P_O2_SEMI, 12, PAD(60, 90), P_MX_NOISE, 40, P_NOISE_COL, 70, P_F1_CUT, 60, WL(0, LS_DRIFT, 15, D_O1_PITCH, 4), P_CH_MIX, 40, P_DL_MIX, 30, P_RV_MIX, 80, END}},
    {"FOGHORN CHOIR", {P_AMP_LVL, 70, ENG1(ENG_VOX, 30, 20, 70, 85), P_O2_TABLE, 6, P_O2_POS, 60, P_O2_SEMI, -12,
                       P_MX_O2, 60, LFO(0, LS_DRIFT, 6, D_O1_POS, 30), SLOW(98, 112), P_F1_CUT, 70, HALL(105, 125), END}},
    {"TIDAL CHORDS", {ENG1(ENG_CHORD, 30, 100, 40, 82), P_MX_O2, 0, P_F1_TYPE, F1_LADDER, P_F1_CUT, 55, P_F1_RES, 30,
                      P_F1_ENV, 0, LFO(0, LS_SINE, 5, D_CUT1, 55), SLOW(98, 112), P_CH_MIX, 60, HALL(100, 122),
                      P_DL_MIX, 25, P_DL_TIME, 7, P_DL_FB, 60, P_V_VOICES, 4, END}},
    {"GLASS CATHEDRAL", {ENG1(ENG_ADD, 20, 40, 100, 70), P_O2_TABLE, 5, P_O2_POS, 40, P_O2_SEMI, 7, P_MX_O2, 50,
                         SLOW(98, 115), HALL(118, 127), P_RV_SHIM, 70, P_RV_PRE, 40, P_RV_LOCUT, 30, END}},
    {"SLOW BRASS SWELL", {ENG1(ENG_PD, 90, 10, 40, 25), P_O2_TABLE, 12, P_O2_POS, 30, P_MX_O2, 40,
                          P_E3 + E_ATK, 100, P_E3 + E_DEC, 120, P_E3 + E_SUS, 80, P_E3 + E_DEST, D_O1_POS,
                          P_E3 + E_AMT, 30, P_F1_CUT, 60, P_F1_ENV, 20, P_E2 + E_ATK, 100, SLOW(98, 112),
                          P_TP_SAT, 40, HALL(100, 120), END}},
    {"DISTANT STRINGS", {ENG1(ENG_SAW, 75, 0, 80, 35), P_MX_O2, 0, P_F1_TYPE, F1_LP24, P_F1_CUT, 58, P_F1_ENV, 0,
                         P_F2_TYPE, F2_HP, P_F2_CUT, 30, SLOW(95, 112), P_CH_MIX, 70, P_CH_MODE, CHM_ENSEMBLE,
                         HALL(110, 125), P_RV_PRE, 30, P_RV_PRE, 80, P_EQ_HIGH, -20, P_RV_LOCUT, 40, END}},
    {"MEMORY TAPE", {W1(9, 40), W2(14, 30, 60), P_O2_FINE, -6, P_E1 + E_ATK, 0, P_E1 + E_DEC, 95, P_E1 + E_SUS, 30, P_E1 + E_REL, 70, P_F1_CUT, 60, FENV(20, 60), P_TP_WOW, 60, P_TP_FLUT, 30, P_TP_SAT, 30, P_LO_BITS, 20, P_CH_MIX, 40, P_RV_MIX, 70, END}},
    {"UNDERWATER HYMN", {P_AMP_LVL, 75, ENG1(ENG_ADD, 64, 0, 60, 55), P_O2_TABLE, 10, P_O2_POS, 20, P_MX_O2, 45,
                         P_F1_TYPE, F1_LADDER, P_F1_CUT, 42, P_F1_RES, 50, P_F1_ENV, 0, LFO(0, LS_TRI, 4, D_CUT1, 45),
                         LFO(1, LS_SINE, 20, D_PITCH, 4), SLOW(98, 115), HALL(115, 126), END}},
    {"WINTER LIGHT", {W1(5, 60), W2(15, 50, 60), P_O2_SEMI, 12, PAD(70, 110), WL(0, LS_TRI, 10, D_O2_POS, 40), P_F1_CUT, 85, P_RV_MIX, 100, P_RV_SIZE, 125, P_RV_SHIM, 40, END}},
    {"HALO PARTIALS", {ENG1(ENG_ADD, 10, 0, 90, 30), P_O2_TABLE, 11, P_O2_POS, 50, P_MX_O2, 40,
                    LFO(0, LS_DRIFT, 7, D_O2_POS, 50), LFO(1, LS_DRIFT, 5, D_PAN, 40), SLOW(98, 115), P_CH_MIX, 50,
                    HALL(112, 126), P_DL_MIX, 20, P_DL_TIME, 7, P_RV_TYPE, RVT_CLOUD, END}},
    {"SUNKEN BELLS", {W1(15, 70), W2(11, 30, 70), P_O2_SEMI, -12, PLK(120, 110), P_F1_CUT, 50, PENV(D_O1_POS, -40, 90), P_CH_MIX, 50, P_RV_MIX, 100, P_RV_SIZE, 125, P_RV_TONE, 30, END}},
    {"WIND OVER WATER", {P_AMP_LVL, 70, W1(11, 20), W2(10, 10, 60), P_O2_SEMI, 12, PAD(100, 120), P_MX_NOISE, 50, P_NOISE_COL, 80, P_F1_CUT, 50, WL(0, LS_DRIFT, 8, D_CUT1, 30), WL(1, LS_SINE, 6, D_O1_POS, 40), P_CH_MIX, 60, P_RV_MIX, 100, P_RV_SIZE, 120, END}},
    {"ETERNAL CHORD", {ENG1(ENG_CHORD, 50, 70, 20, 55), P_O2_TABLE, 14, P_O2_POS, 40, P_O2_SEMI, 12, P_O2_FINE, 6,
                       P_MX_O2, 35, P_F1_CUT, 62, P_F1_ENV, 0, LFO(0, LS_DRIFT, 5, D_CUT1, 30), SLOW(100, 115),
                       P_TP_WOW, 20, HALL(120, 127), P_RV_SHIM, 30, P_V_VOICES, 4, P_RV_TYPE, RVT_CATHEDRAL, END}},
    {"NIGHT BLOOM", {ENG1(ENG_VOX, 40, 70, 60, 20), P_O2_TABLE, 6, P_O2_POS, 25, P_MX_O2, 50, P_F1_CUT, 60, P_F1_ENV, 0,
                     MT(0, MS_WHEEL, D_O1_POS, 60), MT(1, MS_WHEEL, D_CUT1, 30), LFO(0, LS_DRIFT, 6, D_O1_POS, 25),
                     SLOW(98, 112), HALL(108, 125), P_RV_TYPE, RVT_BLOOM, END}},
#undef ENG2
#undef SLOW
#undef LFO
#undef HALL
#undef ENG1
#undef ENG2
#undef KEYS
#undef SLOW
#undef MT
#define MORE_ROWS
#include "more_presets.h"
#undef MORE_ROWS
};

/* The player's 64: 14 to a store object (5 objects, OBJ_USER_A..E), each slot 256 values (room for new ones),
 * one object read at a time. np: the values the object's slots were saved with (newer ones load as defaults).
 * 0.9 and before kept 16 in OBJ_USER_A alone ("WFU1", each slot NPARAM of its day): moved once, at start */
#define USER_MAGIC_OLD 0x57465531u       /* "WFU1" */
#define USER_MAGIC2 0x57465532u          /* "WFU2" */
#define USER_MAGIC 0x57465533u           /* "WFU3" (0.19.9): as WFU2, its slots' insert FX values meant as such (in
                                          * WFU2 the drum kit's: reset as they load) */
#define UPO 14                           /* slots an object */
#define USER_PSIZE 256
#define NUOBJ ((NUSER + UPO - 1) / UPO)
typedef struct {
    uint32_t magic;
    uint16_t np;
    uint8_t used[UPO];
    int8_t p[UPO][USER_PSIZE];
} uobj_t;
_Static_assert(sizeof(uobj_t) <= PLAT_STORE_MAX, "14 presets fit an object");
_Static_assert(NPARAM <= USER_PSIZE, "a slot holds every value");
_Static_assert(OBJ_USER_A + NUOBJ <= OBJ_PANEL, "an object for every 14");
static uobj_t usr_obj;                        /* the object being read or written */
static void fxs_reset(int8_t *p)          /* (0.19.9) the insert slots and the spare values to their defaults: a save
                                           * from before 0.19.9 held the drum kit's values there */
{
    int k;
    for (k = P_FXS; k < P_SPARE_END; k++)
        p[k] = PI[k].def;
}
static uint8_t user_used[NUSER];
static int usr_load(int k)                /* object k into usr_obj; 0: there, its np values; else an empty one */
{
    int len = plat_store_load(OBJ_USER_A + (uint32_t)k, &usr_obj, sizeof usr_obj);
    if (len == (int)sizeof usr_obj && (usr_obj.magic == USER_MAGIC || usr_obj.magic == USER_MAGIC2) && usr_obj.np > 0
        && usr_obj.np <= USER_PSIZE) {
        if (usr_obj.magic == USER_MAGIC2) {   /* (brought up to WFU3 here; saved so when next written) */
            int s;
            for (s = 0; s < UPO; s++)
                fxs_reset(usr_obj.p[s]);
            usr_obj.magic = USER_MAGIC;
        }
        return 0;
    }
    {
        uint32_t i;
        for (i = 0; i < sizeof usr_obj; i++)
            ((uint8_t *)&usr_obj)[i] = 0;
    }
    usr_obj.magic = USER_MAGIC;
    usr_obj.np = NPARAM;
    return -1;
}
static void usr_slot_get(int s, int8_t *dst)   /* slot s of usr_obj: its values, newer ones the defaults */
{
    int k;
    for (k = 0; k < NPARAM; k++)
        dst[k] = k < usr_obj.np ? (int8_t)clamp(usr_obj.p[s][k], PI[k].lo, PI[k].hi) : PI[k].def;
}
static int usr_save(int k)
{
    int s, j;
    if (usr_obj.np < NPARAM) {                /* the object's older slots brought up to now before it is saved */
        for (s = 0; s < UPO; s++)
            for (j = usr_obj.np; j < NPARAM; j++)
                usr_obj.p[s][j] = PI[j].def;
        usr_obj.np = NPARAM;
    }
    return plat_store_save(OBJ_USER_A + (uint32_t)k, &usr_obj, sizeof usr_obj);
}
static void user_migrate(void)           /* 0.9's 16 (OBJ_USER_A, "WFU1") into slots 1-16 */
{
    int8_t keep[2][USER_PSIZE];
    uint8_t kept[2];
    int len = plat_store_load(OBJ_USER_A, &usr_obj, sizeof usr_obj), nold, s, j;
    uint8_t *raw = (uint8_t *)&usr_obj;
    if (len < 20 || *(uint32_t *)raw != USER_MAGIC_OLD)
        return;
    nold = (len - 20) / 16;              /* (magic 4, used 16, then 16 slots of nold) */
    if (nold <= 0 || nold > USER_PSIZE || len != 20 + 16 * nold)
        return;
    for (s = 0; s < 2; s++) {            /* slots 15 and 16 go to the next object */
        kept[s] = raw[4 + 14 + s];
        for (j = 0; j < USER_PSIZE; j++)
            keep[s][j] = j < nold ? (int8_t)raw[20 + (14 + s) * nold + j] : 0;
    }
    for (s = UPO - 1; s >= 0; s--)       /* 1-14: spread from nold to USER_PSIZE apart, last first (in place) */
        for (j = USER_PSIZE - 1; j >= 0; j--)
            usr_obj.p[s][j] = j < nold ? (int8_t)raw[20 + s * nold + j] : 0;
    {
        uint8_t used[UPO];
        for (s = 0; s < UPO; s++)
            used[s] = raw[4 + s];
        usr_obj.magic = USER_MAGIC;
        usr_obj.np = (uint16_t)nold;
        for (s = 0; s < UPO; s++)
            usr_obj.used[s] = used[s];
    }
    usr_save(0);
    usr_load(1);
    for (s = 0; s < 2; s++) {
        usr_obj.used[s] = kept[s];
        for (j = 0; j < USER_PSIZE; j++)
            usr_obj.p[s][j] = keep[s][j];
    }
    usr_obj.np = (uint16_t)nold;
    usr_save(1);
}

/* ------------------------------------------------------------ state --- */
#define SOUND_MAGIC 0x57465331u          /* "WFS1": the values' count only from the record's length */
#define SOUND_MAGIC2 0x57465332u         /* "WFS2" (0.15.1): the count kept (np) */
#define WFS1_MAX 245                     /* (0.15.1) a WFS1 record's length was padded to 4 bytes, so 0.14 and 0.15 read
                                          * leftover bytes as KEYS CH, CTRL CH and the scale: from a WFS1 save, only the
                                          * values 0.13 had (245) are taken */
typedef struct {
    uint32_t magic;
    uint8_t preset, edited, rsv[2];
    uint16_t np, rsv2;                   /* (rsv2 0.19.9: 1 = the insert slots' values are such; 0 = older) */
    int8_t p[NPARAM];
} sound_rec_t;
typedef struct {                         /* (the WFS1 layout) */
    uint32_t magic;
    uint8_t preset, edited, rsv[2];
    int8_t p[NPARAM];
} sound_rec1_t;

static struct {
    int page, row, octave;               /* row: K1..K4 turn the top (0) or the bottom (1) row */
    int pad_page[NPAD];                  /* the page each pad went to last */
    int preset;
    uint8_t edited, dirty, save_used;
    int touched;                         /* the grid cell turned last (0..7), lit a moment */
    uint32_t touched_at;
    int pop_p;                           /* the parameter turned last, for the pop-up (-1 none) */
    uint32_t pop_at;
    char msg[2][24];
    uint32_t msg_until;
    uint32_t keys, btn;
    int8_t key_note[NKEYS];
    uint8_t redraw;                      /* bits: 1 header, 2 picture, 4 grid */
    uint32_t pic_at;
    int lights_page;                     /* the page the pads were last lit for (-1: send again) */
    uint32_t lights_link;
} ui;

static void sound_defaults(void)
{
    int i;
    for (i = 0; i < NPARAM; i++)
        weft_p[i] = PI[i].def;
}

static void tables_fix(void)             /* (0.17) a removed engine's TABLE to the table that stands in */
{
    weft_p[P_O1_TABLE] = (int8_t)eng_sub(weft_p[P_O1_TABLE]);
    weft_p[P_O2_TABLE] = (int8_t)eng_sub(weft_p[P_O2_TABLE]);
}

static void load_all(void)
{
    sound_rec_t r;
    int i, len, nold = 0, old_fx = 1;
    /* a save from an older Weft is shorter (new parameters go at the end): what it lacks takes the default */
    len = plat_store_load(OBJ_SOUND, &r, sizeof r);
    if (len > 0 && r.magic == SOUND_MAGIC2) {
        nold = len - (int)__builtin_offsetof(sound_rec_t, p);
        nold = nold < r.np ? nold : r.np;
        old_fx = r.rsv2 != 1;
    } else if (len > 0 && r.magic == SOUND_MAGIC) {   /* (WFS1: the values sit 4 bytes earlier) */
        static sound_rec1_t r1;
        len = plat_store_load(OBJ_SOUND, &r1, sizeof r1);
        nold = len - (int)__builtin_offsetof(sound_rec1_t, p);
        nold = nold < WFS1_MAX ? nold : WFS1_MAX;
        for (i = 0; i < nold && i < NPARAM; i++)
            r.p[i] = r1.p[i];
    }
    if (nold > 0) {
        for (i = 0; i < NPARAM; i++)
            weft_p[i] = i < nold ? (int8_t)clamp(r.p[i], PI[i].lo, PI[i].hi) : PI[i].def;
        if (old_fx)
            fxs_reset(weft_p);
        if (r.rsv[1] == 1)               /* a user slot, kept by its number (the factory's count may grow) */
            ui.preset = USER_BASE + (r.preset | r.rsv[0] << 8) % NUSER;
        else if (r.rsv[1] == 0 && (r.preset | r.rsv[0] << 8) >= 160)   /* (0.9's: its user slots began at 160) */
            ui.preset = USER_BASE + ((r.preset | r.rsv[0] << 8) - 160) % NUSER;
        else
            ui.preset = (r.preset | r.rsv[0] << 8) % NPRESET;   /* (rsv[0]: the high byte, past 255) */
        ui.edited = r.edited & 1u;
    } else {
        sound_defaults();
        ui.preset = WEFT_BASE;           /* (nothing saved: the defaults, Chapmania's INIT) */
    }
    tables_fix();
    user_migrate();
    {
        int k, s;
        for (k = 0; k < NUOBJ; k++) {
            int there = usr_load(k) == 0;
            for (s = 0; s < UPO && k * UPO + s < NUSER; s++)
                user_used[k * UPO + s] = there && usr_obj.used[s];
        }
    }
}

static int save_sound(void)
{
    sound_rec_t r;
    int i;
    __builtin_memset(&r, 0, sizeof r);
    r.magic = SOUND_MAGIC2;
    r.np = NPARAM;
    r.rsv2 = 1;
    {
        int pr = ui.preset >= USER_BASE ? ui.preset - USER_BASE : ui.preset;
        r.preset = (uint8_t)pr;
        r.rsv[0] = (uint8_t)(pr >> 8);
        r.rsv[1] = ui.preset >= USER_BASE ? 1 : 2;   /* 1: a user slot's number, 2: any other preset's (0: 0.9's) */
    }
    r.edited = ui.edited;
    for (i = 0; i < NPARAM; i++)
        r.p[i] = weft_p[i];
    return plat_store_save(OBJ_SOUND, &r, sizeof r);
}

static void preset_name(int i, char *t)
{
    t[0] = 0;
    if (i < WEFT_BASE) {
        text_cat(t, LOOM[i].name);
    } else if (i < USER_BASE) {
        text_cat(t, FACTORY[i - WEFT_BASE].name);
    } else {
        text_cat(t, user_used[i - USER_BASE] ? "USER " : "EMPTY ");
        int_text(i - USER_BASE + 1, t + text_len(t));
    }
}

static void preset_bank(int i, char *t)  /* the preset's bank and its number there, e.g. "PADS 2  5" */
{
    t[0] = 0;
    if (i < WEFT_BASE) {
        text_cat(t, LOOM_BANK[i / 16]);
        text_cat(t, "  ");
        int_text(i % 16 + 1, t + text_len(t));
    } else if (i < WEFT_BASE + 96) {
        text_cat(t, "CHAPMANIA  ");
        int_text(i - WEFT_BASE + 1, t + text_len(t));
    } else if (i < USER_BASE) {          /* (0.19.7) the second 128's banks */
        text_cat(t, MORE_BANK[(i - WEFT_BASE - 96) / 16]);
        text_cat(t, "  ");
        int_text((i - WEFT_BASE - 96) % 16 + 1, t + text_len(t));
    } else {
        text_cat(t, "USER");
    }
}

static void preset_recall(int i)
{
    int k;
    char t[20], b[20];
    int8_t vis[P_KEEP_END - P_VIS_MODE], mch[P_KEEP2_END - P_MIDI_KEYS], lights;
    for (k = 0; k < P_KEEP_END - P_VIS_MODE; k++)   /* (the visuals, the MPE set-up, MIDI channels and scale stay) */
        vis[k] = weft_p[P_VIS_MODE + k];
    for (k = 0; k < P_KEEP2_END - P_MIDI_KEYS; k++)
        mch[k] = weft_p[P_MIDI_KEYS + k];
    lights = weft_p[P_LIGHTS];
    ui.preset = (i % NPRESET + NPRESET) % NPRESET;
    if (ui.preset < WEFT_BASE) {         /* Loom's: INIT with the values it names */
        const loom_preset_t *lp = &LOOM[ui.preset];
        sound_defaults();
        for (k = 0; k < lp->n && k < NLOOM_PAIRS; k++)
            /* (pv[k].p is a byte: under NPARAM, 256, always) */
            weft_p[lp->pv[k].p] = (int8_t)clamp(lp->pv[k].v, PI[lp->pv[k].p].lo, PI[lp->pv[k].p].hi);
    } else if (ui.preset < USER_BASE) {
        const int16_t *s = FACTORY[ui.preset - WEFT_BASE].set;
        sound_defaults();
        for (k = 0; k + 1 < 64 && s[k] != END; k += 2)
            if (s[k] >= 0 && s[k] < NPARAM)
                weft_p[s[k]] = (int8_t)clamp(s[k + 1], PI[s[k]].lo, PI[s[k]].hi);
    } else if (user_used[ui.preset - USER_BASE]) {
        int u = ui.preset - USER_BASE;
        if (usr_load(u / UPO) == 0)
            usr_slot_get(u % UPO, weft_p);
    }
    for (k = 0; k < P_KEEP_END - P_VIS_MODE; k++)
        weft_p[P_VIS_MODE + k] = vis[k];
    for (k = 0; k < P_KEEP2_END - P_MIDI_KEYS; k++)
        weft_p[P_MIDI_KEYS + k] = mch[k];
    weft_p[P_LIGHTS] = lights;
    tables_fix();
    ui.edited = 0;
    ui.dirty = 1;
    preset_name(ui.preset, t);
    preset_bank(ui.preset, b);
    app_say(b, t);
    ui.redraw |= 7;
}

/* (0.13) a bank at a time: Loom's eight, Chapmania's, the player's, 16 each. Each starts at a multiple of 16 */
static void preset_jump(int dir)
{
    int p = ui.preset;
    if (dir > 0)
        p = (p / 16 + 1) * 16;
    else
        p = p % 16 ? p / 16 * 16 : p - 16;
    preset_recall((p % NPRESET + NPRESET) % NPRESET);
}
static void preset_step(int e, int fast)  /* a turn: one at a time, or a bank at a time (fast, or SAVE held) */
{
    if (fast || (ui.btn >> B_SAVE & 1u)) {
        ui.save_used = 1;                /* (SAVE let go after: nothing saved) */
        preset_jump(e > 0 ? 1 : -1);
    } else {
        preset_recall(ui.preset + e);
    }
}

static void preset_store(int w)          /* SAVE + white key w: the sound into USER w+1 of the bank of 16 it is in */
{
    int k, ok;
    char t[12] = "USER ";
    if (ui.preset >= USER_BASE)          /* (on USER 17-32 etc: that bank's 16) */
        w += (ui.preset - USER_BASE) / 16 * 16;
    usr_load(w / UPO);
    for (k = 0; k < USER_PSIZE; k++)
        usr_obj.p[w % UPO][k] = k < NPARAM ? weft_p[k] : 0;
    usr_obj.used[w % UPO] = 1;
    ok = usr_save(w / UPO) == 0;
    if (ok)
        user_used[w] = 1;
    ui.preset = USER_BASE + w;
    ui.edited = 0;
    int_text(w + 1, t + 5);
    app_say(ok ? "STORED" : "STORE FAILED", t);
    ui.redraw |= 7;
}

/* ------------------------------------------------------------ MIDI --- */
#define MIDI_CTL_CH ((uint32_t)weft_p[P_MIDI_CTL] - 1u)   /* the controller's pads and encoders (CONTROL CH, 15) */
#define MIDI_KEYS_CH ((uint32_t)weft_p[P_MIDI_KEYS])         /* the keys' channel, 1-16; 0 OMNI */
static volatile uint32_t mi_ctl_at;      /* (0.14) when this unit's controller last spoke: after a pause, redraw its pads and screen */
static volatile uint8_t mi_ctl_fresh;
static volatile uint8_t mi_away;          /* (0.19.3) the controller's encoders or pads heard on another unit's channel:
                                           * the Launchkey is in the other FM-1's mode, so this one stops drawing on it */
#define MI_PAD_NOTE 36u
#define MI_ENC_CC 21u
#define MI_ENC2_CC 52u                   /* encoder bank 2: the FM-1's own knobs and a few more */
static volatile uint32_t mi_pad_held;                  /* pads held now (bit per pad) */
static volatile uint8_t mi_pad_n[NPAD];                /* presses counted */
static uint8_t mi_pad_seen[NPAD];
static volatile int32_t mi_enc[16];                    /* turns counted: bank 1 (the page), bank 2 (the panel) */
static int32_t mi_enc_seen[16];
static uint8_t mi_enc_abs[16];                         /* 1: this encoder sends absolute values */
static uint8_t mi_enc_last[16] = {255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255};
static volatile uint32_t mi_last;                      /* the last channel message in (VOICE shows it) */
static volatile int32_t mi_arp_n, mi_arp_on;           /* MIDI start / stop: the arpeggiator on / off */
static int32_t mi_arp_seen;
static volatile int32_t mi_pc_n, mi_pc;
static int32_t mi_pc_seen;

static uint8_t pad_sent[16];             /* (0.19.5) the colour last sent to each pad */
static void midi_ctl(uint32_t st, uint32_t d1, uint32_t d2)
{
    uint32_t ty = st & 0xF0u;
    /* the pads: notes 36..51, or CCs 36..51 (a custom mode's pads set to CC: 127 pressed, 0 let go) */
    if ((ty == 0x90u || ty == 0x80u || ty == 0xB0u) && d1 >= MI_PAD_NOTE && d1 < MI_PAD_NOTE + NPAD) {
        uint32_t k = d1 - MI_PAD_NOTE;
        /* (0.19.5) our own colour for this pad coming back through a MIDI box's routing is not a press (0.19.1 took
         * every value under 100 for one, but the Launchkey's pads send their velocity: only the exact echo is dropped) */
        if (d2 && d2 == pad_sent[k])
            return;
        if ((ty == 0x90u || ty == 0xB0u) && d2) {
            mi_pad_held |= 1u << k;
            mi_pad_n[k]++;
        } else {
            mi_pad_held &= ~(1u << k);
        }
    } else if (ty == 0xB0u && ((d1 >= MI_ENC_CC && d1 < MI_ENC_CC + 8u) || (d1 >= MI_ENC2_CC && d1 < MI_ENC2_CC + 8u))) {
        uint32_t e = d1 < MI_ENC2_CC ? d1 - MI_ENC_CC : d1 - MI_ENC2_CC + 8u;
        /* relative (64 = none, the Launchkey's: 65.. up, ..63 down, further from 64 when turned faster) until a
         * value far from 64 shows the encoder is absolute. The message that shows it moves nothing */
        if (!mi_enc_abs[e] && (d2 < 40u || d2 > 88u)) {
            mi_enc_abs[e] = 1;
            mi_enc_last[e] = (uint8_t)d2;
            return;
        }
        if (mi_enc_abs[e]) {
            if (mi_enc_last[e] != 255u)
                mi_enc[e] += (int32_t)d2 - (int32_t)mi_enc_last[e];
        } else {
            mi_enc[e] += (int32_t)d2 - 64;
        }
        mi_enc_last[e] = (uint8_t)d2;
    }
}

/* (0.15) a key's note through the scale: the note to play, or -1 for none (FILTER's wrong notes, EASY's black keys) */
static const int8_t WHITE_OF[12] = {0, -1, 1, -1, 2, 3, -1, 4, -1, 5, -1, 6};
static int scale_map(int note)
{
    int mode = weft_p[P_SC_MODE], root = weft_p[P_SC_ROOT], d, n = 0, k, out;
    uint32_t m = SCALES[(uint32_t)weft_p[P_SC_SCALE] % NSCALE].mask;
    int8_t deg[12];
    int pc = ((note - root) % 12 + 12) % 12;
    if (mode == SCM_OFF)
        return note;
    for (d = 0; d < 12; d++)
        if (m >> d & 1u)
            deg[n++] = (int8_t)d;
    switch (mode) {
    case SCM_SNAP:                       /* the nearest note of the scale (the lower of two as near) */
        for (d = 0; d < 7; d++) {
            if (m >> ((pc - d + 12) % 12) & 1u)
                return note - d >= 0 ? note - d : note - d + 12;
            if (m >> ((pc + d) % 12) & 1u)
                return note + d <= 127 ? note + d : note + d - 12;
        }
        return note;
    case SCM_UP:
        for (d = 0; d < 12 && !(m >> ((pc + d) % 12) & 1u); d++)
            ;
        return note + d <= 127 ? note + d : note + d - 12;
    case SCM_DOWN:
        for (d = 0; d < 12 && !(m >> ((pc - d + 12) % 12) & 1u); d++)
            ;
        return note - d >= 0 ? note - d : note - d + 12;
    case SCM_FILTER:
        return m >> pc & 1u ? note : -1;
    case SCM_EASY:                       /* the white keys: the scale's notes in turn, from the root at middle C */
        if (WHITE_OF[note % 12] < 0)
            return -1;
        k = (note / 12) * 7 + WHITE_OF[note % 12] - 35;
        break;
    default:                             /* ALL KEYS: every key the next note of the scale */
        k = note - 60;
        break;
    }
    out = 60 + root + 12 * (k >= 0 ? k / n : -((-k + n - 1) / n)) + deg[((k % n) + n) % n];
    return out >= 0 && out <= 127 ? out : -1;
}
/* what each key held plays (per channel; -1 none) and how many keys hold each note (two keys may snap to one) */
static int8_t sc_out[16][128];
static uint8_t sc_cnt[16][128];
static int sc_on(uint32_t ch, int note)
{
    int o = scale_map(note);
    if (sc_out[ch][note] >= 0 && sc_cnt[ch][sc_out[ch][note]])   /* (the same key again before its release) */
        sc_cnt[ch][sc_out[ch][note]]--;
    sc_out[ch][note] = (int8_t)o;
    if (o >= 0 && sc_cnt[ch][o] < 255u)
        sc_cnt[ch][o]++;
    return o;
}
static int sc_off(uint32_t ch, int note)  /* the note to let go, or -1 (none, or another key still holds it) */
{
    int o = sc_out[ch][note];
    sc_out[ch][note] = -1;
    if (o < 0)
        return -1;
    if (sc_cnt[ch][o] && --sc_cnt[ch][o])
        return -1;
    return o;
}
static void sc_reset(void)
{
    int c, k;
    for (c = 0; c < 16; c++)
        for (k = 0; k < 128; k++) {
            sc_out[c][k] = -1;
            sc_cnt[c][k] = 0;
        }
}

/* MIDI clock in (24 a beat): the last 25 ticks' times, on plat_ticks24's clock (24 a microsecond; the host's script
 * runs on simulated time, so plat_ms there). Their span is one beat. The arp and the delay follow it while it comes;
 * 500 ms without a tick and the TEMPO setting is back */
#ifdef PLAT_HOST
#define MCK_NOW() (plat_ms() * 24000u)
#define MCK_AT() MCK_NOW()
#else
#define MCK_NOW() plat_ticks24()
#define MCK_AT() plat_midi_in_t24()      /* when the tick landed */
#endif
#define MCK_MS 24000u
#define MCK_N 25u
static uint32_t mck_t[MCK_N], mck_n, mck_last;
static void midi_clock_tick(uint32_t now)
{
    uint32_t span;
    if (mck_n && now - mck_last > 500u * MCK_MS)
        mck_n = 0;                       /* (a new run of clock: start counting again) */
    mck_t[mck_n % MCK_N] = now;
    mck_last = now;
    mck_n++;
    if (mck_n < MCK_N)
        return;                          /* (a beat's worth first) */
    span = now - mck_t[mck_n % MCK_N];
    if (span >= 200u * MCK_MS && span <= 2000u * MCK_MS) {   /* 30..300 BPM */
        float bpm = 60000.0f * (float)MCK_MS / (float)span, d = bpm - eng_ext_bpm;
        if (d > 0.3f || d < -0.3f)       /* (the ticks' small jitter left alone: the delay's time would wobble) */
            eng_ext_bpm = bpm;
    }
}
static void midi_in(void)                /* the audio interrupt, before the engine */
{
    uint32_t pkt;
    int port;
    if (eng_ext_bpm > 0.0f && MCK_NOW() - mck_last > 500u * MCK_MS) {
        eng_ext_bpm = 0.0f;              /* the clock stopped: the TEMPO setting's again */
        mck_n = 0;
    }
    while (plat_midi_in(&pkt, &port)) {
        uint32_t st = (pkt >> 8) & 0xFFu, d1 = (pkt >> 16) & 0x7Fu, d2 = (pkt >> 24) & 0x7Fu, ty = st & 0xF0u;
        if (st == 0xF8u) {               /* clock: the arp's and the delay's tempo (any port, any unit) */
            midi_clock_tick(MCK_AT());
            continue;
        }
        if (st == 0xFAu || st == 0xFBu || st == 0xFCu) {   /* start / continue / stop: the arpeggiator */
            mi_arp_on = st != 0xFCu;
            mi_arp_n++;
            continue;
        }
        if (st >= 0xF0u || !(st & 0x80u))
            continue;
        if (ty == 0xB0u && (st & 0x0Fu) != MIDI_CTL_CH && (!MIDI_KEYS_CH || (st & 0x0Fu) != MIDI_KEYS_CH - 1u)
            && ((d1 >= MI_ENC_CC && d1 < MI_ENC_CC + 8u) || (d1 >= MI_ENC2_CC && d1 < MI_ENC2_CC + 8u)
                || (d1 >= MI_PAD_NOTE && d1 < MI_PAD_NOTE + NPAD && d2 >= 100u)))
            mi_away = 1;                 /* (0.19.3) another unit's controls */
        if ((st & 0x0Fu) != MIDI_CTL_CH && MIDI_KEYS_CH && (st & 0x0Fu) != MIDI_KEYS_CH - 1u
            && !(weft_p[P_MPE_ON] && (st & 0x0Fu) <= (uint32_t)weft_p[P_MPE_CHANS]))
            continue;                    /* (0.14) another channel's: for the other FM-1 */
        mi_last = 1u << 24 | st << 16 | d1 << 8 | d2;
        if ((st & 0x0Fu) == MIDI_CTL_CH) {
            uint32_t now = plat_ms();
            if (now - mi_ctl_at > 1500u || mi_away)
                mi_ctl_fresh = 1;
            mi_away = 0;
            mi_ctl_at = now;
        }
        if (ty == 0xC0u) {
            mi_pc = (int32_t)d1;
            mi_pc_n++;
            continue;
        }
        if (ty == 0xB0u && (d1 == 120u || d1 == 123u)) {
            eng_isr_all_off();
            sc_reset();
            continue;
        }
        if ((st & 0x0Fu) == MIDI_CTL_CH && (ty == 0xA0u || ty == 0xD0u)) {   /* the pads' pressure: the whole sound's */
            eng_isr_pressure((int)(ty == 0xA0u ? d2 : d1));
            continue;
        }
        if ((st & 0x0Fu) == MIDI_CTL_CH) {
            midi_ctl(st, d1, d2);
            continue;
        }
        if (ty == 0xB0u && MIDI_KEYS_CH && (st & 0x0Fu) == MIDI_KEYS_CH - 1u
            && ((d1 >= MI_PAD_NOTE && d1 < MI_PAD_NOTE + NPAD) || (d1 >= MI_ENC_CC && d1 < MI_ENC_CC + 8u)
                || (d1 >= MI_ENC2_CC && d1 < MI_ENC2_CC + 8u))) {
            uint32_t now = plat_ms();    /* (and, like CTRL CH, they bring this unit back to the Launchkey's screen) */
            if (now - mi_ctl_at > 1500u || mi_away)
                mi_ctl_fresh = 1;
            mi_ctl_at = now;
            mi_away = 0;
            midi_ctl(st, d1, d2);        /* (0.19.5) the Launchkey's custom-mode pads (and encoders) can follow its keys'
                                          * channel instead of their own: their CCs on KEYS CH are the controller's too */
            continue;
        }
        if (weft_p[P_MPE_ON] && (st & 0x0Fu) >= 1u && (st & 0x0Fu) <= (uint32_t)weft_p[P_MPE_CHANS]) {
            uint32_t ch = st & 0x0Fu;    /* an MPE member channel: one note, its own bend, pressure and slide */
            int o;
            if (ty == 0x90u && d2) {
                if ((o = sc_on(ch, (int)d1)) >= 0)
                    eng_isr_note_on_ch(o, (int)d2, (int)ch);
            } else if (ty == 0x80u || ty == 0x90u) {
                if ((o = sc_off(ch, (int)d1)) >= 0)
                    eng_isr_note_off_ch(o, (int)ch);
            }
            else if (ty == 0xE0u)
                eng_isr_mpe_bend((int)ch, (int)(d1 | d2 << 7));
            else if (ty == 0xD0u)
                eng_isr_mpe_press((int)ch, (int)d1);
            else if (ty == 0xA0u)
                eng_isr_mpe_press((int)ch, (int)d2);
            else if (ty == 0xB0u && d1 == 74u)
                eng_isr_mpe_slide((int)ch, (int)d2);
            else if (ty == 0xB0u && d1 == 64u)
                eng_isr_sustain(d2 >= 64u);
            continue;
        }
        if (ty == 0x90u && d2) {         /* (0.15) through the scale */
            int o = sc_on(0, (int)d1);
            if (o >= 0)
                eng_isr_note_on(o, (int)d2);
        } else if (ty == 0x80u || ty == 0x90u) {
            int o = sc_off(0, (int)d1);
            if (o >= 0)
                eng_isr_note_off(o);
        } else if (ty == 0xE0u)
            eng_isr_bend((int)(d1 | d2 << 7));
        else if (ty == 0xB0u && d1 == 64u)
            eng_isr_sustain(d2 >= 64u);
        else if (ty == 0xB0u && d1 == 1u)
            eng_isr_wheel((int)d2);
        else if (ty == 0xB0u && d1 == 74u)
            eng_isr_slide((int)d2);
        else if (ty == 0xD0u)
            eng_isr_pressure((int)d1);
        else if (ty == 0xA0u && sc_out[0][d1] >= 0)
            eng_isr_poly_pressure(sc_out[0][d1], (int)d2);
    }
}

void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
#ifndef PLAT_HOST
    eng_t0 = plat_ticks24();
#endif
    midi_in();
    eng_render(lr, n, (float)master_q12 / 4096.0f * 8300000.0f);
}

void app_panic(void) { eng_panic(); }
void app_overload(void) { eng_overload(); }

static void uw_load(void);
void app_init(void)
{
    int k;
    load_all();
    eng_init();
    uw_load();                           /* (0.16) the user waves */
    eng_two_cores = plat_cpu2_set(1) == 0;   /* (0.15.6) the second core takes half the voices (one core if it can't) */
    sc_reset();
    ui.touched = -1;
    ui.pop_p = -1;
    ui.lights_page = -1;
    for (k = 0; k < NPAD; k++)
        ui.pad_page[k] = -1;
}

void app_say(const char *a, const char *b)
{
    uint32_t i;
    char t[48];
    for (i = 0; i < 23u && a && a[i]; i++)
        ui.msg[0][i] = a[i];
    ui.msg[0][i] = 0;
    for (i = 0; i < 23u && b && b[i]; i++)
        ui.msg[1][i] = b[i];
    ui.msg[1][i] = 0;
    ui.msg_until = plat_ms() + 1300u;
    ui.redraw |= 1;
    if (ann_on()) {
        t[0] = 0;
        text_cat(t, ui.msg[0]);
        text_cat(t, " ");
        text_cat(t, ui.msg[1]);
        ann_say(t, 0, ANN_NOW);
    }
}

/* ------------------------------------------------------------ editing --- */
static void set_page(int pg)
{
    char t[24];
    ui.page = (pg % NPAGE + NPAGE) % NPAGE;
    ui.pad_page[PAGES[ui.page].pad] = ui.page;
    ui.touched = -1;
    ui.pop_p = -1;
    t[0] = 0;
    text_cat(t, SUB_TITLE[ui.page]);
    if (ann_on())
        ann_say(t, 0, ANN_NOW);
    ui.redraw |= 7;
}

static void pad_press(int pad)           /* a module's pad (or button): its page, or its next page if already there */
{
    int first = -1, count = 0, i;
    if (pad == PAD_PREV || pad == PAD_NEXT) {
        set_page(ui.page + (pad == PAD_NEXT ? 1 : -1));
        return;
    }
    for (i = 0; i < NPAGE; i++)
        if (PAGES[i].pad == pad) {
            if (first < 0)
                first = i;
            count++;
        }
    if (first < 0)
        return;
    if (PAGES[ui.page].pad == pad) {     /* the module's next page (its pages need not be side by side: 0.15) */
        for (i = 1; i <= NPAGE; i++)
            if (PAGES[(ui.page + i) % NPAGE].pad == pad) {
                set_page((ui.page + i) % NPAGE);
                break;
            }
    } else {
        set_page(ui.pad_page[pad] >= 0 ? ui.pad_page[pad] : first);
    }
    (void)count;
}

/* ------------------------------------------------- (0.16) the wave editor --- */
static void plot(float *y, int n, int32_t x0, int32_t y0, int32_t w, int32_t h, uint16_t c);
/* Four user waves (USER 1-4 on an oscillator's TABLE), each four frames of sixteen harmonics (0.16-0.17: two): A at
 * POSITION 0, B at 42, C at 85, D at 127, the sound moving between them. The same four for every sound; kept in
 * OBJ_WAVES, saved a moment after an edit */
#define UW_MAGIC1 0x31574657u             /* "WFW1": two frames (0.16-0.17) */
#define UW_MAGIC 0x32574657u              /* "WFW2": UW_F frames */
typedef struct { uint32_t magic; uint8_t w[NUSERW][UW_F][UW_H]; } uw_rec_t;
typedef struct { uint32_t magic; uint8_t w[NUSERW][2][UW_H]; } uw_rec1_t;
static struct { uint8_t sel, frame, from, fpos, shape; uint32_t dirty_at; } uwe = {0, 0, 9, 64, 0, 0};
#define NUW_SHAPE 9
static const char *const UW_SHAPE_NAME[NUW_SHAPE] = {"SAW", "SQUARE", "TRIANGLE", "SINE", "ORGAN", "HOLLOW", "BELL",
                                                     "BRIGHT", "OCTAVES"};
static void uw_load(void)
{
    union { uw_rec_t r; uw_rec1_t o; } b;
    int n = plat_store_load(OBJ_WAVES, &b, sizeof b), u, h, ok = 0;
    if (n == (int)sizeof b.r && b.r.magic == UW_MAGIC) {
        memcpy(eng_uw, b.r.w, sizeof b.r.w);
        ok = 1;
    } else if (n == (int)sizeof b.o && b.o.magic == UW_MAGIC1) {   /* (0.18) a 0.16 set: A, D its B, B and C between */
        uw_rec1_t o = b.o;
        for (u = 0; u < NUSERW; u++)
            for (h = 0; h < UW_H; h++) {
                eng_uw[u][0][h] = o.w[u][0][h];
                eng_uw[u][3][h] = o.w[u][1][h];
                eng_uw[u][1][h] = (uint8_t)((2 * o.w[u][0][h] + o.w[u][1][h]) / 3);
                eng_uw[u][2][h] = (uint8_t)((o.w[u][0][h] + 2 * o.w[u][1][h]) / 3);
            }
        ok = 1;
    }
    if (ok)
        for (u = 0; u < NUSERW; u++)
            eng_uw_build(u);
}
static void uw_save(void)
{
    uw_rec_t r;
    r.magic = UW_MAGIC;
    memcpy(r.w, eng_uw, sizeof r.w);
    plat_store_save(OBJ_WAVES, &r, sizeof r);
}
static void uw_changed(void)
{
    eng_uw_build(uwe.sel);
    uwe.dirty_at = plat_ms() | 1u;
    ui.redraw |= 6;
}
static void uw_shape(int sh)             /* a starting shape into the frame being edited */
{
    uint8_t *a = eng_uw[uwe.sel][uwe.frame];
    int h;
    for (h = 1; h <= UW_H; h++) {
        int v = 0, odd = h & 1;
        switch (sh) {
        case 0: v = 127 / h; break;                          /* SAW */
        case 1: v = odd ? 127 / h : 0; break;                /* SQUARE */
        case 2: v = odd ? 127 / (h * h) : 0; break;          /* TRIANGLE */
        case 3: v = h == 1 ? 127 : 0; break;                 /* SINE */
        case 4: v = h == 1 || h == 2 || h == 3 || h == 4 || h == 6 || h == 8 ? 127 - 12 * (h > 2) : 0; break;   /* ORGAN */
        case 5: v = odd ? 127 - 6 * h : 0; break;            /* HOLLOW */
        case 6: v = h == 1 ? 127 : h == 4 ? 90 : h == 7 ? 70 : h == 11 ? 50 : h == 15 ? 35 : 0; break;   /* BELL */
        case 7: v = 127; break;                              /* BRIGHT */
        default: v = h == 1 || h == 2 || h == 4 || h == 8 || h == 16 ? 127 - 8 * (h > 1) * (h / 2) : 0; break;   /* OCTAVES */
        }
        a[h - 1] = (uint8_t)(v < 0 ? 0 : v > 127 ? 127 : v);
    }
}
static int uw_cell(int p) { return p == PX_UW_SEL || p == PX_UW_FRAME || p == PX_UW_FROM || p == PX_UW_FPOS
                                   || p == PX_UW_GRAB || p == PX_UW_SHAPE || p == PX_UW_ATOB || p == PX_UW_USE
                                   || (p <= PX_UH(0) && p > PX_UH(UW_H)); }
static const char *uw_name(int p)
{
    static char h[4];
    if (p <= PX_UH(0) && p > PX_UH(UW_H)) {
        h[0] = 0;
        text_cat(h, "H");
        int_text(PX_UH(0) - p + 1, h + 1);
        return h;
    }
    switch (p) {
    case PX_UW_SEL: return "WAVE";
    case PX_UW_FRAME: return "FRAME";
    case PX_UW_FROM: return "FROM";
    case PX_UW_FPOS: return "FROM POS";
    case PX_UW_GRAB: return "COPY IN";
    case PX_UW_SHAPE: return "SHAPE";
    case PX_UW_ATOB: return "COPY TO";
    default: return "PLAY ON";
    }
}
static int uw_value(int p, char *t)      /* its value as text; the bar's share 0..127 (-1: none) */
{
    t[0] = 0;
    if (p <= PX_UH(0) && p > PX_UH(UW_H)) {
        int v = eng_uw[uwe.sel][uwe.frame][PX_UH(0) - p];
        int_text(v, t);
        return v;
    }
    switch (p) {
    case PX_UW_SEL: text_cat(t, eng_table_name(ENG_U1 + uwe.sel)); return -1;
    case PX_UW_FRAME: { char f[2] = {(char)('A' + uwe.frame), 0}; text_cat(t, f); return -1; }
    case PX_UW_FROM: text_cat(t, eng_table_name(eng_tab_id(uwe.from))); return -1;
    case PX_UW_FPOS: int_text(uwe.fpos, t); return uwe.fpos;
    case PX_UW_GRAB: text_cat(t, "TURN >"); return -1;
    case PX_UW_SHAPE: text_cat(t, UW_SHAPE_NAME[uwe.shape]); return -1;
    case PX_UW_ATOB: {
        char c[7] = {'<', (char)('A' + uwe.frame - 1), ' ', ' ', (char)('A' + uwe.frame + 1), '>', 0};
        if (!uwe.frame)
            c[0] = c[1] = ' ';
        if (uwe.frame == UW_F - 1)
            c[4] = c[5] = ' ';
        text_cat(t, c);
        return -1;
    }
    default: text_cat(t, "1>  <2"); return -1;
    }
}
static void uw_turn(int p, int e)
{
    int u = uwe.sel;
    if (!e)
        return;
    if (p <= PX_UH(0) && p > PX_UH(UW_H)) {
        uint8_t *a = &eng_uw[u][uwe.frame][PX_UH(0) - p];
        int v = (int)*a + (e > 1 || e < -1 ? e * 2 : e);
        *a = (uint8_t)(v < 0 ? 0 : v > 127 ? 127 : v);
        uw_changed();
        return;
    }
    switch (p) {
    case PX_UW_SEL: uwe.sel = (uint8_t)((uwe.sel + (e > 0 ? 1 : NUSERW - 1)) % NUSERW); break;
    case PX_UW_FRAME: uwe.frame = (uint8_t)clamp(uwe.frame + (e > 0 ? 1 : -1), 0, UW_F - 1); break;
    case PX_UW_FROM: uwe.from = (uint8_t)((uwe.from + (e > 0 ? 1 : NTABLES - 1)) % NTABLES); break;
    case PX_UW_FPOS: {
        int v = uwe.fpos + e * (e > 1 || e < -1 ? 2 : 1);
        uwe.fpos = (uint8_t)(v < 0 ? 0 : v > 127 ? 127 : v);
        break;
    }
    case PX_UW_GRAB:
        if (e > 0) {
            eng_uw_grab(u, uwe.frame, uwe.from, (float)uwe.fpos / 127.0f);
            uw_changed();
            app_say("WAVE", "COPIED IN");
        }
        break;
    case PX_UW_SHAPE:
        uwe.shape = (uint8_t)((uwe.shape + (e > 0 ? 1 : NUW_SHAPE - 1)) % NUW_SHAPE);
        uw_shape(uwe.shape);
        uw_changed();
        break;
    case PX_UW_ATOB: {                   /* (0.18) this frame copied to the next (right) or the one before (left) */
        int to = uwe.frame + (e > 0 ? 1 : -1);
        static char msg[16];
        if (to < 0 || to >= UW_F)
            break;
        memcpy(eng_uw[u][to], eng_uw[u][uwe.frame], UW_H);
        uw_changed();
        msg[0] = (char)('A' + uwe.frame);
        msg[1] = 0;
        text_cat(msg, " COPIED TO ");
        msg[12] = (char)('A' + to);
        msg[13] = 0;
        app_say("WAVE", msg);
        break;
    }
    default:                             /* PLAY ON: the oscillator's TABLE to this wave (the sound is edited) */
        weft_p[e > 0 ? P_O1_TABLE : P_O2_TABLE] = (int8_t)(ENG_U1 + u);
        if (e < 0 && !weft_p[P_MX_O2])
            weft_p[P_MX_O2] = 100;
        ui.edited = ui.dirty = 1;
        app_say(e > 0 ? "OSC 1" : "OSC 2", eng_table_name(ENG_U1 + u));
        break;
    }
    ui.redraw |= 6;
}
static void uw_tick(uint32_t now)        /* saved two seconds after the last edit */
{
    if (uwe.dirty_at && now - uwe.dirty_at >= 2000u) {
        uwe.dirty_at = 0;
        uw_save();
    }
}
static void pic_wave(int inst, uint16_t c)   /* the frame's harmonics as bars, its wave, and all four frames small */
{
    float y[64];
    int h, k, u = uwe.sel;
    char t[24];
    for (h = 0; h < UW_H; h++) {
        int v = eng_uw[u][uwe.frame][h], ed = inst == 2 || (h >> 3) == inst;
        int32_t bh = v * 56 / 127;
        cv_rect(8 + h * 7, 74 - bh, 5, bh ? bh : 1, ed ? c : C_LINE);
    }
    eng_frame(ENG_U1 + u, (float)uwe.frame / (float)(UW_F - 1), MUT_OFF, 0.0f, y, 64, 0);
    plot(y, 64, 128, 14, 104, 28, c);
    for (k = 0; k < UW_F; k++) {
        char f[2] = {(char)('A' + k), 0};
        eng_frame(ENG_U1 + u, (float)k / (float)(UW_F - 1), MUT_OFF, 0.0f, y, 32, 0);
        plot(y, 32, 128 + k * 27, 56, 22, 20, k == uwe.frame ? c : C_LINE);
        cv_text(128 + k * 27, 45, &FONT_XS, f, k == uwe.frame ? c : C_DIM);
    }
    t[0] = 0;
    text_cat(t, eng_table_name(ENG_U1 + u));
    text_cat(t, "  FRAME ");
    {
        char f[2] = {(char)('A' + uwe.frame), 0};
        text_cat(t, f);
    }
    cv_text(8, 4, &FONT_XS, t, C_WHITE);
}

/* a value turned by e steps; frac[] keeps the rest so a fine controller turns a short list slowly */
static int32_t turn_rest[8];
static void cpu_reset(void);
static void cell_turn(int k, int e, int from_midi)
{
    int p = page_param(ui.page, k), v, range, step = e;
    char t[16];
    if (p == PX_CODE) {                  /* (0.13.3) RAM or flash: the load meter starts over */
        ui.touched = k;
        ui.touched_at = plat_ms();
        ui.redraw |= 5;
        if (e && (e > 0) != (eng_code_ram != 0)) {
            eng_code_ram = e > 0;
            cpu_reset();
        }
        return;
    }
    if (uw_cell(p)) {                    /* (0.16) the wave editor */
        ui.touched = k;
        ui.touched_at = plat_ms();
        uw_turn(p, e);
        return;
    }
    if (p < 0)
        return;
    range = PI[p].hi - PI[p].lo;
    if (from_midi && range < 24) {       /* a list: two of the controller's steps for one */
        turn_rest[k] += e;
        step = turn_rest[k] / 2;
        turn_rest[k] -= step * 2;
    } else if (range > 40 && (e > 1 || e < -1)) {
        step = e * 2;                    /* (the panel's knobs turned fast) */
    }
    ui.touched = k;
    ui.touched_at = plat_ms();
    ui.redraw |= 4;
    if (!step)
        return;
    v = clamp(weft_p[p] + step, PI[p].lo, PI[p].hi);
    if (p == P_O1_TABLE || p == P_O2_TABLE) {   /* (0.18) in TAB_ORDER: all the tables, then the engines, the user waves */
        int i, n = (int)(sizeof TAB_ORDER / sizeof TAB_ORDER[0]), at = 0;
        for (i = 0; i < n; i++)
            if (TAB_ORDER[i] == weft_p[p])
                at = i;
        v = TAB_ORDER[clamp(at + step, 0, n - 1)];
    }
    if (v == weft_p[p])
        return;
    weft_p[p] = (int8_t)v;
    eng_defaults(p);
    if (!IS_KEPT(p))   /* (not the sound: no star) */
        ui.edited = 1;
    ui.dirty = 1;
    ui.pop_p = p;
    ui.pop_at = plat_ms();
    if (ann_on()) {
        param_text(p, v, t, 0);
        ann_say(t, 0, ANN_NOW);
    }
    ui.redraw |= 7;
}

static const uint8_t WK[16] = PLAT_WHITE_KEYS;
static int white_index(uint32_t k)
{
    int i;
    for (i = 0; i < 16; i++)
        if (WK[i] == k)
            return i;
    return -1;
}

static void key_down(uint32_t k, int vel)
{
    int note;
    if (ui.btn >> B_SAVE & 1u) {         /* SAVE held: a white key stores the sound */
        int w = white_index(k);
        if (w >= 0)
            preset_store(w);
        ui.save_used = 1;
        return;
    }
    note = scale_map(clamp(53 + (int)k + 12 * ui.octave, 0, 127));   /* (0.15) through the scale */
    ui.key_note[k] = (int8_t)note;
    if (note >= 0)
        eng_note_on(note, vel);
}

static void key_up(uint32_t k)
{
    if (ui.key_note[k] >= 0) {
        eng_note_off(ui.key_note[k]);
        ui.key_note[k] = -1;
    }
}

/* the FM-1's buttons: each the pad of a module (HOME the oscillators, and so on) */
static const int8_t BTN_PAD[NB] = {
    [B_FX] = 12, [B_SEL] = 5, [B_ENV] = 8, [B_LFO] = 9, [B_EDIT] = 3, [B_GLO] = 4, [B_HOME] = -2, [B_SAVE] = -1,
    [B_ARP] = 7, [B_SEQ] = -1, [B_PLAY] = -1, [B_REC] = 6, [B_OCTDN] = -1, [B_OCTUP] = -1,
};

static void button(int b)
{
    char t[16];
    if (b < NB && BTN_PAD[b] >= 0) {
        pad_press(BTN_PAD[b]);
        return;
    }
    switch (b) {
    case B_HOME:                         /* OSC 1 > 2 > 3: the three oscillator pads in turn */
        pad_press(PAGES[ui.page].pad < 2 ? PAGES[ui.page].pad + 1 : 0);
        break;
    case B_SEQ:
        ui.row ^= 1;
        app_say("K1-K4", ui.row ? "BOTTOM ROW" : "TOP ROW");
        ui.redraw |= 4;
        break;
    case B_PLAY:
        weft_p[P_A_ON] = (int8_t)!weft_p[P_A_ON];
        ui.edited = ui.dirty = 1;
        app_say("ARP", weft_p[P_A_ON] ? "ON" : "OFF");
        ui.redraw |= 7;
        break;
    case B_SAVE + 100:                   /* (SAVE let go without a key: the sound kept) */
        if (save_sound() == 0) {
            ui.dirty = 0;
            app_say("SAVED", "");
        } else {
            app_say("SAVE", "FAILED");
        }
        break;
    case B_OCTDN:
    case B_OCTUP:
        ui.octave = clamp(ui.octave + (b == B_OCTUP ? 1 : -1), -3, 3);
        t[0] = ui.octave < 0 ? '-' : '+';
        t[1] = (char)('0' + (ui.octave < 0 ? -ui.octave : ui.octave));
        t[2] = 0;
        app_say("OCTAVE", t);
        break;
    default: break;
    }
}

static void pad_lights(void)             /* the controller's pads: the module shown bright, the rest dim, by family */
{
    uint32_t link = plat_midi_out_link();
    int k;
    if ((ui.lights_page == ui.page && ui.lights_link == link) || mi_away)
        return;
    if (plat_midi_out_room(TO_USB) < 2 * NPAD)
        return;                          /* (nobody listening, or the queue busy: next frame) */
    for (k = 0; k < NPAD; k++) {
        int lit = k == PAGES[ui.page].pad;
        uint32_t c = FAM_PAD[PAD_FAM[k]][lit ? 0 : 1];
        pad_sent[k] = (uint8_t)c;
        /* as a note and as a CC (the custom mode's pads are CCs; which one lights them is untested) */
        plat_midi_out(0x09u | (0x90u | MIDI_CTL_CH) << 8 | (MI_PAD_NOTE + (uint32_t)k) << 16 | c << 24);
        plat_midi_out(0x0Bu | (0xB0u | MIDI_CTL_CH) << 8 | (MI_PAD_NOTE + (uint32_t)k) << 16 | c << 24);
    }
    ui.lights_page = ui.page;
    ui.lights_link = link;
}

/* The Launchkey's screen: each encoder's name and value on this page, and the page and preset as the stationary
 * display, by Novation's display SysEx (Launchkey MK4 programmer's reference: F0 00 20 29 02 13, 04 = configure a
 * display, 06 = its text; targets 15h..1Ch are the displays of the encoders that send CC 21..28, 20h the stationary
 * one). Sent only when a text changes, a few messages a frame, while someone listens on USB. */
#define LK_TEXT 17
#define LKX_Q 1024u
static uint8_t lkx_q[LKX_Q];
static uint32_t lkx_head, lkx_tail;
static char lk_sent[10][2][LK_TEXT];     /* what each display shows: encoders 0..7, 8 the stationary */
static uint16_t lk_conf;                 /* displays configured since this link came up (bit per display) */
static uint32_t lk_link = 0xFFFFFFFFu;
static int lk_page = -1;                 /* the page the encoders' texts were last sent for */

static int lkx_room(void) { return (int)(LKX_Q - (lkx_head - lkx_tail)); }
static void lkx_put(const uint8_t *b, uint32_t n)
{
    uint32_t i;
    for (i = 0; i < n; i++)
        lkx_q[(lkx_head + i) & (LKX_Q - 1u)] = b[i];
    lkx_head += n;
}
static void lk_send(uint32_t cmd, uint32_t target, int field, const char *text)
{
    uint8_t b[32] = {0xF0, 0x00, 0x20, 0x29, 0x02, 0x13};
    uint32_t n = 6;
    b[n++] = (uint8_t)cmd;
    b[n++] = (uint8_t)target;
    if (field >= 0)
        b[n++] = (uint8_t)field;
    while (text && *text && n < 30u) {
        char c = *text++;
        b[n++] = (uint8_t)(c >= 0x20 && c <= 0x7E ? c : ' ');
    }
    b[n++] = 0xF7;
    if (lkx_room() >= (int)n)
        lkx_put(b, n);
}
static void lkx_drain(void)               /* whole SysEx messages out as USB-MIDI packets (CIN 4 go on, 5..7 the end) */
{
    uint32_t room = plat_midi_out_room(TO_USB);
    while (lkx_tail != lkx_head && room > 4u) {
        uint32_t left = lkx_head - lkx_tail, k, end = 0, pkt = 0;
        for (k = 0; k < 3u && k < left; k++) {
            uint8_t c = lkx_q[(lkx_tail + k) & (LKX_Q - 1u)];
            pkt |= (uint32_t)c << (8u * (k + 1u));
            if (c == 0xF7) {
                end = k + 1u;
                break;
            }
        }
        if (!end && k < 3u)
            break;                       /* (a message not all queued yet: cannot happen, lkx_put puts it whole) */
        lkx_tail += end ? end : 3u;
        plat_midi_out(pkt | (end ? 4u + end : 4u));
        room--;
    }
}
static void lk_text(int d, int field, const char *s)   /* the text of display d's field, if it changed */
{
    char t[LK_TEXT];
    int i;
    for (i = 0; i < LK_TEXT - 1 && s[i]; i++)
        t[i] = s[i];
    t[i] = 0;
    for (i = 0; i < LK_TEXT && lk_sent[d][field][i] == t[i]; i++)
        if (!t[i])
            return;                      /* (the same text) */
    if (lkx_room() < 48)
        return;                          /* (the queue full: next frame) */
    for (i = 0; i < LK_TEXT; i++)
        lk_sent[d][field][i] = t[i];
    lk_send(0x06, d < 8 ? 0x15u + (uint32_t)d : 0x20u, field, t);
    if (field == 1 && (d == 8 || lk_page == ui.page))   /* a value turned (or a new page): shown now */
        lk_send(0x04, d < 8 ? 0x15u + (uint32_t)d : 0x20u, 0x7F, 0);
}
static void lk_screen(void)
{
    const page_t *pg = &PAGES[ui.page];
    uint32_t link = plat_midi_out_link();
    char t[24];
    int k;
    static uint8_t blanked;
    if (!plat_midi_out_room(TO_USB))
        return;
    if (mi_away) {                       /* (0.19.3) the other unit's turn: our encoder texts cleared once, then quiet */
        if (!blanked && lkx_room() >= 8 * 2 * 12) {
            for (k = 0; k < 8; k++) {
                lk_send(0x06, 0x15u + (uint32_t)k, 0, " ");
                lk_send(0x06, 0x15u + (uint32_t)k, 1, " ");
            }
            blanked = 1;
        }
        lkx_drain();
        return;
    }
    blanked = 0;
    if (link != lk_link || mi_ctl_fresh) {   /* a new connection, or (0.14) this unit's controller back after a pause
                                              * (the other FM-1 may have drawn on it): everything again */
        lk_link = link;
        mi_ctl_fresh = 0;
        ui.lights_page = -1;
        lk_conf = 0;
        for (k = 0; k < 10; k++)
            lk_sent[k][0][0] = lk_sent[k][1][0] = (char)0xFF;
    }
    for (k = 0; k < 9; k++)              /* each display: two lines, name and value (the encoders' shown as they turn) */
        if (!(lk_conf >> k & 1u) && lkx_room() >= 12) {
            uint8_t b[10] = {0xF0, 0x00, 0x20, 0x29, 0x02, 0x13, 0x04, 0, 0, 0xF7};
            b[7] = (uint8_t)(k < 8 ? 0x15 + k : 0x20);
            b[8] = k < 8 ? 0x61 : 0x01;
            lkx_put(b, sizeof b);
            lk_conf |= 1u << k;
        }
    for (k = 0; k < 8; k++) {
        int p = page_param((int)(pg - PAGES), k);
        if (p == PX_CODE) {
            lk_text(k, 0, "CODE");
            lk_text(k, 1, eng_code_ram ? "RAM" : "FLASH");
        } else if (p == PX_CPU) {
            lk_text(k, 0, "LOAD");
            int_text((int32_t)plat_cpu_pct(), t);
            text_cat(t, "%");
            lk_text(k, 1, t);
        } else if (uw_cell(p)) {
            lk_text(k, 0, uw_name(p));
            uw_value(p, t);
            lk_text(k, 1, t);
        } else if (p < 0) {
            lk_text(k, 0, pg->title);
            lk_text(k, 1, "-");
        } else {
            lk_text(k, 0, pname(p));
            param_text(p, weft_p[p], t, 0);
            lk_text(k, 1, t);
        }
    }
    lk_text(8, 0, pg->title);
    preset_name(ui.preset, t);
    if (lk_page != ui.page)              /* (a new page: its name on the stationary display, value field forced) */
        lk_sent[8][1][0] = (char)0xFF;
    lk_text(8, 1, t);
    lk_page = ui.page;
    lkx_drain();
}

/* encoder bank 2: 1 PRESET, 2 ALGO (filter 1's cutoff), 3 SELECT (the pages), 4 filter 1's resonance, 5 the tempo,
 * 6 the arp's mode, 7 the reverb's mix, 8 the delay's mix. Lists take two of the controller's steps for one */
static const int16_t BANK2_P[8] = {-1, P_F1_CUT, -1, P_F1_RES, P_A_TEMPO, P_A_MODE, P_RV_MIX, P_DL_MIX};
static int32_t bank2_rest[8];
static void bank2_turn(int k, int e)
{
    int p = BANK2_P[k], v, step;
    if (p < 0 || PI[p].hi - PI[p].lo < 24) {
        bank2_rest[k] += e;
        step = bank2_rest[k] / 2;
        bank2_rest[k] -= step * 2;
        if (!step)
            return;
        if (k == 0) {
            preset_step(step, step >= 3 || step <= -3);
            return;
        }
        if (k == 2) {
            set_page(ui.page + step);
            return;
        }
        e = step;
    } else if (e > 1 || e < -1) {
        e *= 2;
    }
    v = clamp(weft_p[p] + e, PI[p].lo, PI[p].hi);
    if (v == weft_p[p])
        return;
    weft_p[p] = (int8_t)v;
    ui.edited = ui.dirty = 1;
    ui.pop_p = p;
    ui.pop_at = plat_ms();
    ui.redraw |= 7;
}

/* (0.19) the keys' lights: the notes sounding, from the keys, the arpeggiator or any MIDI (folded by octaves onto the
 * 27 keys from the keyboard's own octave; held bright, fading ones at the middle level), over a moving pattern on the
 * dim layer (KEY LIGHTS on the VISUALS page). PLAYED: as before, the keys pressed */
static void key_lights(uint32_t lit, uint32_t keys, uint32_t dim)
{
    static uint32_t sparkle, sp_tick, rng = 0x2545F491u, last_arp;
    static uint8_t flash;
    uint32_t now = plat_ms(), g = 0, fade = 0, pat = 0, all = (1u << NKEYS) - 1u;
    int mode = (int)((uint32_t)weft_p[P_LIGHTS] % NLT), k;
    if (mode != LT_PLAYED)
        fade = eng_note_keys(53 + 12 * ui.octave, &g);
    switch (mode) {
    case LT_MARQUEE:                     /* a casino marquee: every third key, stepping along */
        for (k = 0; k < NKEYS; k++)
            if ((k + (int)(now / 110u)) % 3 == 0)
                pat |= 1u << k;
        break;
    case LT_SPARKLE:                     /* keys twinkling at random */
        if (now / 60u != sp_tick) {      /* every 60 ms one key on, one or two off */
            sp_tick = now / 60u;
            rng ^= rng << 13, rng ^= rng >> 17, rng ^= rng << 5;
            sparkle |= 1u << ((rng >> 8) % NKEYS);
            sparkle &= ~(1u << ((rng >> 16) % NKEYS));
            if (rng & 1u)
                sparkle &= ~(1u << ((rng >> 24) % NKEYS));
        }
        pat = sparkle & all;
        break;
    case LT_BOUNCE: {                    /* a light running up and down, a short trail behind it */
        int t = (int)(now / 45u) % (2 * NKEYS - 2), x = t < NKEYS ? t : 2 * NKEYS - 2 - t;
        pat = 1u << x;
        if (x > 0)
            pat |= 1u << (x - 1);
        if (x < NKEYS - 1)
            pat |= 1u << (x + 1);
        break;
    }
    case LT_JACKPOT:                     /* the marquee, and the whole row flashing at each arpeggiated note */
        if (weft_view.arp_step != last_arp) {
            last_arp = weft_view.arp_step;
            flash = 3;
        }
        for (k = 0; k < NKEYS; k++)
            if ((k + (int)(now / 80u)) % 4 < 2)
                pat |= 1u << k;
        if (flash) {
            flash--;
            pat = all;
        }
        break;
    default: break;
    }
    if (mode == LT_PLAYED) {
        plat_lights(lit, keys, dim, 0, 1);
        return;
    }
    plat_lights(lit, keys | g, dim, pat & ~(keys | g | fade), 1);
    plat_lights_mid(0, fade & ~(keys | g));
}

static void input(void)
{
    uint32_t keys, btn = plat_buttons(), k;
    int32_t e;
    touch_poll();
    keys = touch_keys();
    for (k = 0; k < NPAD; k++)           /* the controller's pads */
        if (mi_pad_n[k] != mi_pad_seen[k]) {
            mi_pad_seen[k] = mi_pad_n[k];
            pad_press((int)k);
        }
    if (mi_pc_n != mi_pc_seen) {
        mi_pc_seen = mi_pc_n;
        preset_recall(mi_pc);
    }
    for (k = 0; k < 8u; k++) {           /* the controller's encoders: the page's eight values */
        int32_t m = mi_enc[k];
        e = m - mi_enc_seen[k];
        mi_enc_seen[k] = m;
        if (e)
            cell_turn((int)k, (int)e, 1);
    }
    for (k = 8; k < 16u; k++) {          /* encoder bank 2: the panel's knobs and a few more */
        int32_t m = mi_enc[k];
        e = m - mi_enc_seen[k];
        mi_enc_seen[k] = m;
        if (e)
            bank2_turn((int)k - 8, (int)e);
    }
    if (mi_arp_n != mi_arp_seen) {
        mi_arp_seen = mi_arp_n;
        if (weft_p[P_A_ON] != (mi_arp_on != 0)) {
            weft_p[P_A_ON] = (int8_t)(mi_arp_on != 0);
            ui.edited = ui.dirty = 1;
            app_say("ARP", weft_p[P_A_ON] ? "ON" : "OFF");
            ui.redraw |= 7;
        }
    }
    for (k = 0; k < NB; k++) {
        uint32_t bit = 1u << k;
        if ((btn & bit) && !(ui.btn & bit)) {
            ui.btn |= bit;
            if (k == B_SAVE) {
                ui.save_used = 0;
                app_say("SAVE", "OR KEY TO STORE");
            } else {
                button((int)k);
            }
        } else if (!(btn & bit) && (ui.btn & bit)) {
            ui.btn &= ~bit;
            if (k == B_SAVE && !ui.save_used)
                button(B_SAVE + 100);
        }
    }
    for (k = 0; k < NKEYS; k++) {
        uint32_t bit = 1u << k;
        if ((keys & bit) && !(ui.keys & bit))
            key_down(k, touch_vel(k));
        else if (!(keys & bit) && (ui.keys & bit))
            key_up(k);
    }
    ui.keys = keys;
    for (k = 0; k < NE; k++) {
        e = plat_enc((int)k);
        if (e == 0)
            continue;
        if (k == EN_SELECT) {
            set_page(ui.page + (e > 0 ? 1 : -1));
        } else if (k == EN_PRESET) {
            preset_step(e > 0 ? 1 : -1, e >= 3 || e <= -3);
        } else if (k == EN_ALGO) {       /* filter 1's cutoff, always */
            int v = clamp(weft_p[P_F1_CUT] + (e > 1 || e < -1 ? e * 2 : e), 0, 127);
            if (v != weft_p[P_F1_CUT]) {
                weft_p[P_F1_CUT] = (int8_t)v;
                ui.edited = ui.dirty = 1;
                ui.pop_p = P_F1_CUT;
                ui.pop_at = plat_ms();
                ui.redraw |= 7;
            }
        } else {
            cell_turn((int)(k - EN_K1) + 4 * ui.row, (int)e, 0);
        }
    }
    {                                    /* the lights */
        uint32_t lit = ui.btn, dim = 0;
        int pad = PAGES[ui.page].pad, b;
        for (b = 0; b < NB; b++)
            if (BTN_PAD[b] >= 0 && BTN_PAD[b] == pad)
                lit |= 1u << b;
        if (PAGES[ui.page].pad <= 2)
            lit |= 1u << B_HOME;
        if (weft_p[P_A_ON])
            lit |= LED_PLAY_GREEN | 1u << B_PLAY;
        if (ui.row)
            lit |= 1u << B_SEQ;
        if (ui.dirty)
            dim |= 1u << B_SAVE;
        key_lights(lit, keys, dim);
    }
    pad_lights();
    lk_screen();
}

void app_input_only(void) { input(); }

/* ------------------------------------------------------------ drawing --- */
#define HEAD_H 30
#define PIC_Y HEAD_H
#define PIC_H 84
#define GRID_Y (PIC_Y + PIC_H)
#define GRID_H (240 - GRID_Y)
#define CELL_H (GRID_H / 2)

static uint16_t fam_col(void) { return FAM_COL[PAGES[ui.page].fam]; }

/* the battery, top right: four bars' worth (plat_battery 0..3), red when low, a plug's colour on USB power */
static int batt_shown = -2;
static void draw_battery(int32_t x, int32_t y)
{
    int b = plat_battery(), i;
    uint16_t c = b == 4 ? RGB(90, 200, 255) : b == 0 ? RGB(255, 70, 60) : b < 0 ? C_DIM : C_GRAY;
    batt_shown = b;
    cv_rect(x, y, 16, 10, c);            /* the case, hollowed, and its nub */
    cv_rect(x + 1, y + 1, 14, 8, C_BLACK);
    cv_rect(x + 16, y + 3, 2, 4, c);
    if (b == 4) {                        /* USB: full, in the plug's colour */
        cv_rect(x + 2, y + 2, 12, 6, c);
    } else {
        for (i = 0; i < 3 && i < b; i++)
            cv_rect(x + 2 + i * 4, y + 2, 3, 6, b == 1 ? RGB(255, 170, 60) : RGB(110, 220, 120));
        if (b == 0)
            cv_rect(x + 2, y + 2, 2, 6, c);
    }
}

static void draw_header(void)
{
    char t[24];
    const page_t *pg = &PAGES[ui.page];
    int first = -1, count = 0, i;
    uint16_t c = fam_col();
    cv_begin(240, HEAD_H, C_BLACK);
    if (plat_ms() < ui.msg_until) {
        int32_t x = cv_text(8, 6, &FONT_B, ui.msg[0], C_WHITE);
        cv_text(x + 8, 6, &FONT_B, ui.msg[1], c);
    } else {
        int32_t w = text_w(&FONT_B, pg->title) + 16;
        cv_rect(0, 0, w, HEAD_H - 2, c);
        cv_text(8, 6, &FONT_B, pg->title, C_BLACK);
        for (i = 0; i < NPAGE; i++)
            if (PAGES[i].pad == pg->pad) {
                if (first < 0)
                    first = i;
                count++;
            }
        if (count > 1) {                 /* "2/4": which of the module's pages */
            int pos = 0;
            for (i = 0; i <= ui.page; i++)
                pos += PAGES[i].pad == pg->pad;
            t[0] = 0;
            int_text(pos, t);
            text_cat(t, "/");
            int_text(count, t + text_len(t));
            cv_text(w + 6, 10, &FONT_XS, t, c);
            w += 6 + text_w(&FONT_XS, t);
        }
        preset_name(ui.preset, t);
        if (ui.edited)
            text_cat(t, "*");
        cv_text(210 - text_w(&FONT_XS, t), 10, &FONT_XS, t, C_GRAY);
    }
    draw_battery(217, 10);
    cv_rect(0, HEAD_H - 1, 240, 1, C_LINE);
    cv_blit(0, 0);
}

static void plot(float *y, int n, int32_t x0, int32_t y0, int32_t w, int32_t h, uint16_t c)
{
    int i;
    int32_t px = x0, py = y0 + h / 2 - (int32_t)(y[0] * (float)(h / 2));
    for (i = 1; i < n; i++) {
        int32_t qx = x0 + i * w / (n - 1), qy = y0 + h / 2 - (int32_t)(y[i] * (float)(h / 2));
        cv_line(px, py, qx, qy, c);
        px = qx;
        py = qy;
    }
}

static int sounding(void) { return eng_voices() > 0; }

/* (0.12) each engine's own moving picture, 20 times a second on its OSC pages: what it is, played (the newest
 * note's amp envelope and the time since it began), drifting slowly when nothing sounds */
static void circ(int32_t cx, int32_t cy, int32_t rx, int32_t ry, uint16_t c)
{
    int i;
    int32_t px = cx + rx, py = cy;
    for (i = 1; i <= 24; i++) {
        float a = 6.2831853f * (float)i / 24.0f;
        int32_t qx = cx + (int32_t)(fm_cosf(a) * (float)rx), qy = cy + (int32_t)(fm_sinf(a) * (float)ry);
        cv_line(px, py, qx, qy, c);
        px = qx;
        py = qy;
    }
}
static float wrapf(float x) { return x - fm_floorf(x); }
static void pic_engine(int o, int t, float pos, uint16_t c)
{
    float y[64], T = (float)(plat_ms() % 600000u) * 0.001f;
    float env = sounding() ? weft_view.env[0] : 0.0f, a = 0.2f + 0.8f * env;
    float e1 = (float)weft_p[o ? P_O2_E1 : P_O1_E1] / 127.0f, e2 = (float)weft_p[o ? P_O2_E2 : P_O1_E2] / 127.0f;
    float e3 = (float)weft_p[o ? P_O2_E3 : P_O1_E3] / 127.0f;
    int i, k;
    switch (t) {
    case ENG_FM: {                       /* the modulator circling the carrier; the wave it makes */
        float ratio = ENG_RATIO[(uint32_t)weft_p[o ? P_O2_RATIO : P_O1_RATIO] % NRATIO];
        float an = 6.2831853f * wrapf(T * 0.25f * ratio), d = 20.0f + pos * 10.0f * a;
        int32_t mx = 52 + (int32_t)(fm_cosf(an) * d), my = 46 + (int32_t)(fm_sinf(an) * d * 0.7f);
        circ(52, 46, 12, 12, c);
        cv_line(52, 46, mx, my, C_DIM);
        circ(mx, my, 6, 6, C_HI);
        if (weft_p[o ? P_O2_FB : P_O1_FB])
            circ(mx, my - 9, 4, 3, C_GRAY);
        for (i = 0; i < 64; i++) {
            float ph = (float)i / 63.0f * 2.0f;
            y[i] = fm_sinf(6.2831853f * ph + pos * pos * 6.0f * a * fm_sinf(6.2831853f * (ph * ratio + T * 0.2f))) * 0.9f;
        }
        plot(y, 64, 100, 16, 130, 60, c);
        break;
    }
    case ENG_SAW:                        /* seven saws, drifting apart as far as POSITION spreads them */
        for (k = 6; k >= 0; k--) {
            static const float OFF[7] = {0.0f, -0.11f, -0.063f, -0.02f, 0.02f, 0.062f, 0.107f};
            float sh = wrapf(T * OFF[k] * (0.3f + pos * 6.0f));
            for (i = 0; i < 64; i++)
                y[i] = (1.0f - 2.0f * wrapf((float)i / 63.0f * 2.0f + sh)) * (0.3f + 0.6f * a) * (k ? 0.8f : 1.0f);
            plot(y, 64, 16, 14, 208, 64, k ? C_DIM : c);
        }
        break;
    case ENG_PD: {                       /* a point round a circle, rushing and lingering as the phase is bent */
        float ph = wrapf(T * 0.4f), kk = 0.5f - 0.49f * pos, p = ph < kk ? 0.5f * ph / kk : 0.5f + 0.5f * (ph - kk) / (1.0f - kk);
        circ(46, 46, 26, 26, C_DIM);
        cv_line(46, 46, 46 + (int32_t)(fm_cosf(6.2831853f * p) * 26.0f), 46 - (int32_t)(fm_sinf(6.2831853f * p) * 26.0f), c);
        circ(46 + (int32_t)(fm_cosf(6.2831853f * p) * 26.0f), 46 - (int32_t)(fm_sinf(6.2831853f * p) * 26.0f), 3, 3, C_HI);
        eng_frame(t, pos, MUT_OFF, 0.0f, y, 64, o);
        for (i = 0; i < 64; i++)
            y[i] *= 0.4f + 0.5f * a;
        plot(y, 64, 96, 16, 132, 60, c);
        cv_rect(96 + (int32_t)(ph * 132.0f), 16, 1, 60, C_GRAY);
        break;
    }
    case ENG_CHIP: {                     /* a square on a coarse grid, scrolling; the arpeggio's four steps */
        float duty = pos < 0.25f ? 0.125f : pos < 0.5f ? 0.25f : pos < 0.75f ? 0.5f : 0.75f, sc = T * 0.5f;
        int32_t h = (int32_t)(10.0f + 16.0f * a), step = (int32_t)(T * 18.0f) & 3;
        for (i = 0; i < 52; i++) {
            float ph = wrapf((float)i / 13.0f + sc);
            cv_rect(16 + i * 4, ph < duty ? 42 - h : 42, 4, h, (i & 1) ? c : C_GRAY);
        }
        for (k = 0; k < 4; k++)
            cv_rect(16 + k * 14, 70, 10, 6, weft_p[o ? P_O2_E2 : P_O1_E2] >= 32 && k == step ? C_HI : C_DIM);
        break;
    }
    case ENG_CHORD:                      /* its four voices, each a line at its own pitch */
        for (k = 0; k < 4; k++) {
            float m = eng_chord_ratio(pos, k);
            for (i = 0; i < 64; i++)
                y[i] = fm_sinf(6.2831853f * ((float)i / 63.0f * m * 1.5f + T * 0.15f * m)) * (0.3f + 0.6f * a);
            plot(y, 64, 16, 14 + k * 14, 150, 18, k ? C_GRAY : c);
        }
        cv_text(176, 40, &FONT_XS, eng_chord_name(pos), c);
        break;
    case ENG_ADD:                        /* eight harmonics, each a bar, shimmering */
        for (k = 0; k < 8; k++) {
            float h = (float)(k + 1), br = pos * pos * 3.0f + 0.05f, am = fm_exp2f(-(h - 1.0f) / br * 1.5f), odd = (k & 1) ? 0.0f : 1.0f;
            int32_t hh;
            am *= e1 < 0.5f ? (odd + (1.0f - odd) * e1 * 2.0f) : ((1.0f - odd) + odd * (2.0f - e1 * 2.0f));
            am *= k ? 1.0f - e3 * 0.5f * (1.0f + fm_sinf(6.2831853f * wrapf(T * 0.21f * (1.0f + 0.37f * h) + 0.13f * h))) : 1.0f;
            hh = (int32_t)(am * (0.4f + 0.6f * a) * 56.0f);
            cv_rect(28 + k * 24 + (int32_t)(e2 * (float)k * 3.0f), 74 - hh, 14, hh + 1, k ? C_GRAY : c);
        }
        break;
    case ENG_VOX: {                      /* the vowel's three formants as a spectrum, breathing; A E I O U */
        static const float F[5][3] = {{800, 1150, 2900}, {350, 2000, 2800}, {270, 2140, 2950}, {450, 800, 2830}, {325, 700, 2700}};
        static const float G[5][3] = {{1, 0.5f, 0.15f}, {1, 0.3f, 0.35f}, {1, 0.45f, 0.2f}, {1, 0.5f, 0.25f}, {1, 0.4f, 0.12f}};
        static const char *const V[5] = {"A", "E", "I", "O", "U"};
        float fp = pos * 3.999f, u, size = 0.75f + e2 * 0.6f;
        int v0 = (int)fp, n = (int)(pos * 4.0f + 0.5f);
        u = fp - (float)v0;
        for (i = 0; i < 64; i++) {
            float fr = 100.0f * fm_exp2f((float)i / 63.0f * 5.3f), m = 0.0f;
            for (k = 0; k < 3; k++) {
                float fk = (F[v0][k] + (F[v0 + 1][k] - F[v0][k]) * u) * size, gk = G[v0][k] + (G[v0 + 1][k] - G[v0][k]) * u;
                float d = fm_log2f(fr / fk) * 5.0f;
                m += gk / (1.0f + d * d);
            }
            y[i] = 2.0f * fm_clampf(m * (0.5f + 0.4f * a + 0.05f * fm_sinf(6.2831853f * wrapf(T * 0.7f + (float)i * 0.03f))), 0.0f, 1.0f) - 1.0f;
        }
        plot(y, 64, 16, 14, 160, 62, c);
        for (k = 0; k < 5; k++)
            cv_text(190 + (k % 3) * 14, 20 + (k / 3) * 20, &FONT_XS, V[k], k == n ? c : C_DIM);
        break;
    }
    default: break;
    }
}

static void pic_osc(int o, uint16_t c)   /* the table's frames in a stack, the one sounding lit */
{
    float y[64];
    int f, base = o ? P_O2_TABLE : P_O1_TABLE, t = weft_p[base];
    int mode = weft_p[o ? P_M2_MODE : P_M1_MODE];
    float amt = (float)weft_p[o ? P_M2_AMT : P_M1_AMT] / 127.0f;
    float pos = sounding() ? weft_view.pos[o] : (float)weft_p[base + 1] / 127.0f;
    if (t >= ENG_FM && t < ENG_U1) {     /* (0.12) an engine: its own picture */
        pic_engine(o, t, pos, c);
        cv_text(8, 4, &FONT_XS, eng_table_name(t), C_WHITE);
        if (mode)
            cv_text(232 - text_w(&FONT_XS, MUT_NAME[mode]), 4, &FONT_XS, MUT_NAME[mode], c);
        cv_rect(8, PIC_H - 8, 224, 2, C_LINE);
        cv_rect(8 + (int32_t)(pos * 220.0f), PIC_H - 10, 4, 6, c);
        return;
    }
    for (f = 7; f >= 0; f--) {
        eng_frame(t, (float)f / 7.0f, MUT_OFF, 0.0f, y, 40, o);
        plot(y, 40, 30 + f * 7, 10 + (7 - f) * 5, 130, 30, C_LINE);
    }
    eng_frame(t, pos, mode, amt, y, 64, o);
    plot(y, 64, 30 + (int32_t)(pos * 49.0f), 10 + (int32_t)((1.0f - pos) * 35.0f), 130, 30, c);
    cv_text(8, 4, &FONT_XS, eng_table_name(t), C_WHITE);
    if (mode)
        cv_text(232 - text_w(&FONT_XS, MUT_NAME[mode]), 4, &FONT_XS, MUT_NAME[mode], c);
    cv_rect(8, PIC_H - 8, 224, 2, C_LINE);
    cv_rect(8 + (int32_t)(pos * 220.0f), PIC_H - 10, 4, 6, c);
}

static void pic_osc3(uint16_t c)
{
    float y[64];
    int i, w = weft_p[P_O3_WAVE];
    for (i = 0; i < 64; i++) {
        float ph = (float)i / 63.0f;
        y[i] = w == O3_TRI ? 1.0f - 4.0f * fm_fabsf(ph - 0.5f) : w == O3_SAW ? 1.0f - 2.0f * ph
               : w == O3_SQUARE ? (ph < 0.5f ? 1.0f : -1.0f) : fm_sinf(6.2831853f * ph);
    }
    plot(y, 64, 16, 12, 140, 56, c);
    for (i = 0; i < 40; i++) {           /* the noise beside it, its height the level */
        int32_t h = (int32_t)((float)weft_p[P_MX_NOISE] / 127.0f * 28.0f * (0.3f + 0.7f * (float)((i * 37) % 11) / 10.0f));
        cv_rect(172 + i, 40 - h, 1, h * 2 + 1, i & 1 ? C_DIM : C_GRAY);
    }
    cv_text(172, 4, &FONT_XS, "NOISE", C_GRAY);
}

static void pic_mut(int o, uint16_t c)   /* the cycle plain, and mutated */
{
    float y[64];
    int base = o ? P_O2_TABLE : P_O1_TABLE, t = weft_p[base];
    int mode = weft_p[o ? P_M2_MODE : P_M1_MODE];
    float amt = (float)weft_p[o ? P_M2_AMT : P_M1_AMT] / 127.0f, pos = (float)weft_p[base + 1] / 127.0f;
    eng_frame(t, pos, MUT_OFF, 0.0f, y, 64, o);
    plot(y, 64, 10, 18, 100, 52, C_DIM);
    eng_frame(t, pos, mode, amt, y, 64, o);
    plot(y, 64, 128, 18, 104, 52, c);
    cv_text(10, 4, &FONT_XS, "PLAIN", C_GRAY);
    cv_text(128, 4, &FONT_XS, MUT_NAME[mode], c);
}

static void bars(const int16_t *p, int n, uint16_t c)
{
    int k;
    for (k = 0; k < n; k++) {
        int32_t h, x = 12 + k * (216 / n), w = 216 / n - 10;
        if (p[k] < 0)
            continue;
        h = (weft_p[p[k]] - PI[p[k]].lo) * (PIC_H - 20) / (PI[p[k]].hi - PI[p[k]].lo ? PI[p[k]].hi - PI[p[k]].lo : 1);
        cv_rect(x, 8, w, PIC_H - 20, C_LINE);
        cv_rect(x, 8 + PIC_H - 20 - h, w, h, c);
    }
}

static void pic_filter(uint16_t c)
{
    int i, f;
    for (f = 0; f < 2; f++) {            /* filter 1 bright, filter 2 dim behind it */
        int ty = weft_p[f ? P_F2_TYPE : P_F1_TYPE];
        float fc = (float)weft_p[f ? P_F2_CUT : P_F1_CUT] / 127.0f * 10.0f;
        float k = 2.0f - 1.96f * (float)weft_p[f ? P_F2_RES : P_F1_RES] / 127.0f;
        int32_t px = 0, py = 0;
        if (f && ty == F2_OFF)
            continue;
        for (i = 0; i <= 112; i++) {
            float wo = (float)i / 112.0f * 10.0f - fc, w = fm_exp2f(wo), w2 = w * w;
            float den = fm_sqrtf((1.0f - w2) * (1.0f - w2) + k * k * w2), m, lp = 1.0f / den, hp = w2 / den,
                  bp = k * w / den;
            int32_t x = 8 + i * 2, y;
            if (!f)
                m = ty == F1_LP24 || ty == F1_LADDER ? lp * lp : ty == F1_BP ? bp : ty == F1_HP ? hp : ty == F1_NOTCH ? fm_fabsf(1.0f - w2) / den : lp;
            else
                m = ty == F2_HP ? hp : ty == F2_BP ? bp : lp;
            m = fm_log2f(fm_maxf(m, 1e-4f)) * 6.02f;
            y = clamp(40 - (int32_t)(m * 1.3f), 4, PIC_H - 4);
            if (i)
                cv_line(px, py, x, y, f == (PAGES[ui.page].pic == PIC_FILT && PAGES[ui.page].inst == 1) ? c : C_DIM);
            px = x;
            py = y;
        }
    }
    cv_rect(8, 40, 224, 1, C_LINE);
}

static void pic_env(int e, uint16_t c)   /* delay, attack, hold, decay, sustain, release; the level now as a dot */
{
    const int8_t *p = &weft_p[P_E1 + 8 * e];
    float d = (float)p[E_DLY] / 127.0f, a = (float)p[E_ATK] / 127.0f, h = (float)p[E_HOLD] / 127.0f,
          dc = (float)p[E_DEC] / 127.0f, s = (float)p[E_SUS] / 127.0f, r = (float)p[E_REL] / 127.0f;
    int32_t yb = PIC_H - 10, top = 10, xd = 10 + (int32_t)(d * 30.0f), xa = xd + 2 + (int32_t)(a * 44.0f),
            xh = xa + (int32_t)(h * 30.0f), xdc = xh + 2 + (int32_t)(dc * 44.0f), xs = xdc + 30,
            xr = xs + 2 + (int32_t)(r * 50.0f), ys = yb - (int32_t)(s * (float)(yb - top));
    cv_line(10, yb, xd, yb, c);
    cv_line(xd, yb, xa, top, c);
    cv_line(xa, top, xh, top, c);
    cv_line(xh, top, xdc, ys, c);
    cv_line(xdc, ys, xs, ys, c);
    cv_line(xs, ys, xr, yb, c);
    cv_rect(8, yb, 224, 1, C_LINE);
    if (sounding()) {
        int32_t lv = yb - (int32_t)(weft_view.env[e] * (float)(yb - top));
        cv_rect(234 - 8, lv - 3, 6, 6, C_WHITE);
    }
    if (e > 0 && p[E_DEST]) {
        char t[24];
        t[0] = 0;
        text_cat(t, "> ");
        text_cat(t, D_NAME[(uint32_t)p[E_DEST] % ND]);
        cv_text(232 - text_w(&FONT_XS, t), 4, &FONT_XS, t, c);
    }
}

static void pic_lfo(int l, uint16_t c)
{
    float y[64];
    const int8_t *p = &weft_p[P_L1 + 8 * l];
    int i, sh = p[L_SHAPE];
    for (i = 0; i < 64; i++) {
        float ph = (float)i / 63.0f;
        y[i] = sh == LS_TRI ? 1.0f - 4.0f * fm_fabsf(ph - 0.5f) : sh == LS_SAWUP ? 2.0f * ph - 1.0f
               : sh == LS_SAWDN ? 1.0f - 2.0f * ph : sh == LS_SQUARE ? (ph < 0.5f ? 1.0f : -1.0f)
               : sh == LS_SH ? (float)((i / 8 * 37) % 17) / 8.5f - 1.0f
               : sh == LS_DRIFT ? 0.8f * fm_sinf(6.2831853f * ph * 1.3f + 0.4f) * fm_cosf(ph * 4.1f)
               : fm_sinf(6.2831853f * ph);
    }
    plot(y, 64, 12, 14, 180, 56, c);
    cv_rect(212, 14, 12, 56, C_LINE);    /* the LFO now, a bar */
    {
        int32_t v = (int32_t)(weft_view.lfo[l] * 26.0f);
        if (v >= 0)
            cv_rect(212, 42 - v, 12, v + 1, c);
        else
            cv_rect(212, 42, 12, -v + 1, c);
    }
    if (p[L_DEST] || l == 0) {
        char t[24];
        t[0] = 0;
        text_cat(t, "> ");
        text_cat(t, p[L_DEST] ? D_NAME[(uint32_t)p[L_DEST] % ND] : "FILTER 1 LFO AMT");
        cv_text(12, 4, &FONT_XS, t, c);
    }
}

static void pic_arp(uint16_t c)
{
    char t[24];
    int i, n = eng_held(), st = weft_view.arp_step;
    cv_text(8, 6, &FONT_M, weft_p[P_A_ON] ? "ON" : "OFF", weft_p[P_A_ON] ? c : C_DIM);
    cv_text(70, 10, &FONT_XS, AM_NAME[(uint32_t)weft_p[P_A_MODE] % NAM], C_WHITE);
    int_text(eng_ext_bpm > 0.0f ? (int32_t)(eng_ext_bpm + 0.5f) : 60 + weft_p[P_A_TEMPO], t);
    text_cat(t, " BPM");
    cv_text(232 - text_w(&FONT_XS, t), 10, &FONT_XS, t, C_GRAY);
    for (i = 0; i < 16; i++)             /* the steps going by */
        cv_rect(8 + i * 14, 46, 12, 16, weft_p[P_A_ON] && n && (st & 15) == i ? c : C_LINE);
    t[0] = 0;
    int_text(n, t);
    text_cat(t, n == 1 ? " NOTE HELD" : " NOTES HELD");
    cv_text(8, 66, &FONT_XS, t, C_GRAY);
}

/* (0.15) the scale: an octave of keys from C, the scale's lit, its root brighter; the mode and the scale's name */
static void pic_scale(uint16_t c)
{
    static const int8_t BK[5] = {1, 3, 6, 8, 10}, BX[5] = {1, 2, 4, 5, 6};
    uint32_t m = SCALES[(uint32_t)weft_p[P_SC_SCALE] % NSCALE].mask;
    int root = weft_p[P_SC_ROOT], i, on = weft_p[P_SC_MODE] != SCM_OFF;
    char t[32];
    t[0] = 0;
    text_cat(t, ROOT_NAME[(uint32_t)root % 12u]);
    text_cat(t, " ");
    text_cat(t, SCALES[(uint32_t)weft_p[P_SC_SCALE] % NSCALE].name);
    cv_text(8, 4, &FONT_S, t, on ? C_WHITE : C_GRAY);
    cv_text(232 - text_w(&FONT_XS, SCM_NAME[(uint32_t)weft_p[P_SC_MODE] % NSCM]), 6, &FONT_XS,
            SCM_NAME[(uint32_t)weft_p[P_SC_MODE] % NSCM], on ? c : C_DIM);
    for (i = 0; i < 7; i++) {            /* the white keys */
        static const int8_t WN[7] = {0, 2, 4, 5, 7, 9, 11};
        int pc = (WN[i] - root + 12) % 12, in = m >> pc & 1u;
        cv_rect(8 + i * 32, 26, 30, 50, !in ? C_LINE : pc == 0 ? C_WHITE : c);
    }
    for (i = 0; i < 5; i++) {            /* the black keys */
        int pc = (BK[i] - root + 12) % 12, in = m >> pc & 1u;
        cv_rect(8 + BX[i] * 32 - 10, 26, 18, 30, C_BLACK);
        cv_rect(8 + BX[i] * 32 - 8, 26, 14, 28, !in ? RGB(40, 40, 40) : pc == 0 ? C_WHITE : c);
    }
}

/* the matrix: all eight slots, the page's two lit (source > destination, amount; "x VIA" when scaled) */
static void pic_matrix(int inst, uint16_t c)
{
    int k;
    for (k = 0; k < NMT; k++) {
        const int8_t *p = &weft_p[P_MT + 4 * k];
        int32_t x = 8 + (k / 4) * 116, y = 4 + (k % 4) * 19;
        int on = k / 2 == inst, used = p[MT_SRC] > MS_NONE && p[MT_DST] > D_NONE && p[MT_AMT];
        char t[32];
        t[0] = 0;
        int_text(k + 1, t);
        cv_text(x, y, &FONT_XS, t, on ? c : C_DIM);
        t[0] = 0;
        if (p[MT_SRC] > MS_NONE || p[MT_DST] > D_NONE) {
            text_cat(t, MS_SHORT[(uint32_t)p[MT_SRC] % NMS]);
            text_cat(t, ">");
            text_cat(t, D_SHORT[(uint32_t)p[MT_DST] % ND]);
        } else {
            text_cat(t, "-");
        }
        cv_text(x + 12, y, &FONT_XS, t, on ? C_WHITE : used ? C_GRAY : C_DIM);
        if (p[MT_AMT]) {
            t[0] = 0;
            signed_text(p[MT_AMT], t);
            cv_text(x + 110 - text_w(&FONT_XS, t), y, &FONT_XS, t, on ? c : C_DIM);
        }
    }
    cv_rect(120, 4, 1, 74, C_LINE);
}

/* (0.13.3) the audio load, sampled each frame: an average (about a second) and the peak of the last 3-4 seconds */
static float cpu_avg;
static uint8_t cpu_pk[4];
static uint32_t cpu_sec;
static void cpu_reset(void)
{
    cpu_avg = (float)plat_cpu_pct();
    cpu_pk[0] = cpu_pk[1] = cpu_pk[2] = cpu_pk[3] = 0;
}
static uint32_t cpu_peak(void)
{
    uint32_t m = cpu_pk[0];
    int k;
    for (k = 1; k < 4; k++)
        m = cpu_pk[k] > m ? cpu_pk[k] : m;
    return m;
}
static void cpu_tick(uint32_t now)
{
    uint32_t c = plat_cpu_pct(), sec = now / 1000u;
    if (c > 255u)
        c = 255u;
    if (sec != cpu_sec) {
        cpu_sec = sec;
        cpu_pk[sec & 3u] = 0;
    }
    if (c > cpu_pk[sec & 3u])
        cpu_pk[sec & 3u] = (uint8_t)c;
    cpu_avg += ((float)c - cpu_avg) * 0.04f;
}

static void pic_voice(uint16_t c)
{
    char t[16];
    int v, nv = eng_voices(), lim = weft_p[P_V_VOICES];
    uint32_t cpu = plat_cpu_pct();
    for (v = 0; v < NVOICE; v++)
        cv_rect(8 + v * 18, 10, 14, 14, v < nv ? c : v < lim ? C_LINE : C_BLACK);
    if (weft_view.cap < lim || plat_xruns()) {   /* (0.13.4) the notes this sound can hold on this processor;
                                                  * (0.15.4) and blocks that came too late (crackles) since start */
        char lt[32] = "LIMIT ";
        int_text(weft_view.cap, lt + text_len(lt));
        if (plat_xruns()) {
            text_cat(lt, "  LATE ");
            int_text((int32_t)plat_xruns(), lt + text_len(lt));
        }
        cv_text(232 - text_w(&FONT_XS, lt), 10, &FONT_XS, lt, C_GRAY);
    }
    {                                    /* (0.13.3) steady figures: the average and the peak of the last few seconds */
        uint32_t pk = cpu_peak(), avg = (uint32_t)(cpu_avg + 0.5f);
        char a[40] = "LOAD AVG ";
        int_text((int32_t)avg, a + text_len(a));
        text_cat(a, "%  PEAK ");
        int_text((int32_t)pk, a + text_len(a));
        text_cat(a, "%");
        cv_text(8, 30, &FONT_XS, a, C_GRAY);
        cv_rect(8, 46, 224, 12, C_LINE);
        cv_rect(8, 46, (int32_t)(cpu > 100u ? 100u : cpu) * 224 / 100, 12, cpu > 85u ? RGB(255, 80, 60) : c);
        cv_rect(8 + (int32_t)(pk > 99u ? 99u : pk) * 224 / 100, 44, 2, 16, pk > 85u ? RGB(255, 80, 60) : C_WHITE);
    }
    t[0] = 0;
    if (weft_view.shed) {
        int_text(weft_view.shed, t);
        text_cat(t, " SHED");
        cv_text(232 - text_w(&FONT_XS, t), 30, &FONT_XS, t, RGB(255, 120, 90));
    }
    {                                    /* the last MIDI message in, and the version: for checking a controller */
        char m[40];
        uint32_t x = mi_last, st = x >> 16 & 0xFFu, ty = st & 0xF0u;
        m[0] = 0;
        if (x) {
            text_cat(m, "MIDI CH ");
            int_text((int32_t)(st & 15u) + 1, m + text_len(m));
            text_cat(m, ty == 0xB0u ? " CC " : ty == 0x90u ? " NOTE " : ty == 0x80u ? " OFF " : " ");
            int_text((int32_t)(x >> 8 & 0x7Fu), m + text_len(m));
            text_cat(m, " = ");
            int_text((int32_t)(x & 0x7Fu), m + text_len(m));
        } else {
            text_cat(m, "NO MIDI YET");
        }
        cv_text(8, 64, &FONT_XS, m, C_GRAY);
        {                                /* (0.15.6) the version, and how many cores render */
            char vt[24];
            vt[0] = 0;
            text_cat(vt, eng_two_cores ? "2 CORES  " : "1 CORE  ");
            text_cat(vt, WEFT_VERSION);
            cv_text(232 - text_w(&FONT_XS, vt), 64, &FONT_XS, vt, C_DIM);
        }
    }
}

static int pop_on(void) { return ui.pop_p >= 0 && plat_ms() - ui.pop_at < 900u; }

static void draw_popup(uint16_t c)       /* the value being turned, big */
{
    char t[16];
    int32_t w, x;
    param_text(ui.pop_p, weft_p[ui.pop_p], t, 0);
    w = text_w(&FONT_L, t);
    if (text_w(&FONT_S, pname(ui.pop_p)) > w)
        w = text_w(&FONT_S, pname(ui.pop_p));
    w += 24;
    if (w > 236)
        w = 236;
    x = (240 - w) / 2;
    cv_rect(x - 2, 8, w + 4, 66, c);
    cv_rect(x, 10, w, 62, C_BLACK);
    cv_text(x + 12, 14, &FONT_S, pname(ui.pop_p), C_GRAY);
    cv_text(x + 12, 32, &FONT_L, t, C_WHITE);
}

/* ------------------------------------------------------------ the visuals --- */
/* The VISUALS page: the whole screen under the header, 30 frames a second, from the output (weft_scope), the
 * envelopes, the LFOs and the arpeggiator's steps. COLOUR 0 = the modules' colours; 1..127 a hue. GAIN: how far the
 * sound moves them; SPEED: how fast they go. */
#define VIS_Y HEAD_H
#define VIS_H (240 - HEAD_H)
#define VIS_BAND 105
static inline float u7(int v) { return (float)v * (1.0f / 127.0f); }
static float vis_t, vis_level, vis_peak[48], vis_hold[48];
static int16_t vis_ghost[3][120];        /* SCOPE's last three traces, fading */
static uint8_t vis_ghost_n;
static uint32_t vis_trig;                /* SCOPE: where this frame's trace starts (samples back) */
typedef struct { float x, y, vx, vy; uint8_t c; } star_t;
static star_t vis_star[64];
static float vis_ring[8];                /* RINGS: each ring's radius (0: none) */
static uint8_t vis_ring_c[8], vis_step_seen;

static uint16_t hue_rgb(float h, float v)   /* h 0..1 around the wheel, v 0..1 */
{
    float r, g, b, f, q, t;
    int i;
    h -= fm_floorf(h);
    i = (int)(h * 6.0f);
    f = h * 6.0f - (float)i;
    q = 1.0f - f;
    t = f;
    switch (i % 6) {
    case 0: r = 1; g = t; b = 0; break;
    case 1: r = q; g = 1; b = 0; break;
    case 2: r = 0; g = 1; b = t; break;
    case 3: r = 0; g = q; b = 1; break;
    case 4: r = t; g = 0; b = 1; break;
    default: r = 1; g = 0; b = q; break;
    }
    v = fm_clampf(v, 0.0f, 1.0f);
    return RGB((int)(r * v * 255.0f), (int)(g * v * 255.0f), (int)(b * v * 255.0f));
}
static uint16_t vis_col(int k, float v)  /* the k-th colour of the set, at brightness v */
{
    int hue = weft_p[P_VIS_HUE];
    if (!hue) {                          /* the modules' colours, dimmed toward their dim shade */
        int f = k % (NFAM - 1);
        return v > 0.55f ? FAM_COL[f] : v > 0.2f ? FAM_DIM[f] : RGB(16, 16, 20);
    }
    return hue_rgb((float)hue / 128.0f + (float)k * 0.07f, 0.25f + 0.75f * v);
}
static float vis_s(uint32_t back)        /* the output, back samples ago, -1..1 */
{
    return (float)weft_scope[(weft_scope_w - 1u - back) & (SCOPE_N - 1u)] * (1.0f / 32768.0f);   /* (l + r) / 2 */
}

/* a 512-point FFT of the output, for SPECTRUM (radix 2, in place) */
#define VFFT 512
static float vf_re[VFFT], vf_im[VFFT];
static void vis_fft(void)
{
    uint32_t i, j = 0, len, k;
    for (i = 0; i < VFFT; i++) {         /* a Hann window over the latest samples */
        float w = 0.5f - 0.5f * fm_cosf(6.2831853f * (float)i / (float)VFFT);
        vf_re[i] = vis_s(VFFT - 1u - i) * w;
        vf_im[i] = 0.0f;
    }
    for (i = 1; i < VFFT; i++) {         /* bit reversal */
        uint32_t bit = VFFT >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j) {
            float t = vf_re[i];
            vf_re[i] = vf_re[j];
            vf_re[j] = t;
        }
    }
    for (len = 2; len <= VFFT; len <<= 1) {
        float a = -6.2831853f / (float)len, wr = fm_cosf(a), wi = fm_sinf(a);
        for (i = 0; i < VFFT; i += len) {
            float cr = 1.0f, ci = 0.0f;
            for (k = 0; k < len / 2; k++) {
                uint32_t p = i + k, q = p + len / 2;
                float tr = vf_re[q] * cr - vf_im[q] * ci, ti = vf_re[q] * ci + vf_im[q] * cr, nr;
                vf_re[q] = vf_re[p] - tr;
                vf_im[q] = vf_im[p] - ti;
                vf_re[p] += tr;
                vf_im[p] += ti;
                nr = cr * wr - ci * wi;
                ci = cr * wi + ci * wr;
                cr = nr;
            }
        }
    }
}

static void vis_circle(int32_t cx, int32_t cy, float r, uint16_t c, int y0)
{
    int i, n = r < 20.0f ? 16 : r < 60.0f ? 32 : 48;
    int32_t px = 0, py = 0;
    for (i = 0; i <= n; i++) {
        float a = 6.2831853f * (float)i / (float)n;
        int32_t x = cx + (int32_t)(r * fm_cosf(a)), y = cy + (int32_t)(r * fm_sinf(a)) - y0;
        if (i)
            cv_line(px, py, x, y, c);
        px = x;
        py = y;
    }
}

/* a frame's state, once before the bands are drawn */
static void vis_step(float dt)
{
    float g = 0.3f + 3.0f * u7(weft_p[P_VIS_GAIN]), sp = 0.2f + 2.0f * u7(weft_p[P_VIS_SPEED]), sum = 0.0f;
    int i;
    for (i = 0; i < 256; i++) {
        float x = vis_s((uint32_t)i);
        sum += x * x;
    }
    vis_level += (fm_minf(1.0f, fm_sqrtf(sum / 256.0f) * g * 3.0f) - vis_level) * 0.35f;
    vis_t += dt * sp;
    switch (weft_p[P_VIS_MODE]) {
    case VIS_SCOPE: {
        uint32_t k;
        vis_trig = 0;
        for (k = 240; k < 900; k++)
            if (vis_s(k) <= 0.0f && vis_s(k - 1) > 0.0f) {
                vis_trig = k;
                break;
            }
        break;
    }
    case VIS_SPECTRUM:
        vis_fft();
        for (i = 0; i < 48; i++) {       /* 48 bands, log-spaced from bin 1 to 200 (~86 Hz .. 17 kHz) */
            uint32_t b0 = (uint32_t)(1.0f * fm_exp2f((float)i * 7.64f / 48.0f)), b1 = (uint32_t)(1.0f * fm_exp2f((float)(i + 1) * 7.64f / 48.0f)), b;
            float m = 0.0f, v;
            if (b1 <= b0)
                b1 = b0 + 1u;
            for (b = b0; b < b1 && b < VFFT / 2; b++)
                m = fm_maxf(m, vf_re[b] * vf_re[b] + vf_im[b] * vf_im[b]);
            v = fm_clampf((10.0f * fm_log2f(m + 1e-9f) * 0.30103f - 10.0f) / 50.0f * g * 0.8f, 0.0f, 1.0f);
            vis_peak[i] = v > vis_peak[i] ? v : vis_peak[i] - dt * 1.5f * sp;
            if (vis_peak[i] < 0.0f)
                vis_peak[i] = 0.0f;
            vis_hold[i] = v > vis_hold[i] ? v : vis_hold[i] - dt * 0.35f;
        }
        break;
    case VIS_RINGS:
        if ((uint8_t)weft_view.arp_step != vis_step_seen || (vis_level > 0.25f && vis_ring[0] > 30.0f) || !vis_ring[0]) {
            vis_step_seen = (uint8_t)weft_view.arp_step;
            if (vis_level > 0.02f) {
                for (i = 7; i > 0; i--) {
                    vis_ring[i] = vis_ring[i - 1];
                    vis_ring_c[i] = vis_ring_c[i - 1];
                }
                vis_ring[0] = 2.0f;
                vis_ring_c[0] = (uint8_t)(vis_ring_c[1] + 1u);
            }
        }
        for (i = 0; i < 8; i++)
            if (vis_ring[i] > 0.0f) {
                vis_ring[i] += dt * sp * (40.0f + 120.0f * vis_level);
                if (vis_ring[i] > 170.0f)
                    vis_ring[i] = 0.0f;
            }
        break;
    case VIS_STARS:
        for (i = 0; i < 64; i++) {
            star_t *s = &vis_star[i];
            float k = 1.0f + dt * sp * (1.5f + 6.0f * vis_level);
            if (s->vx == 0.0f && s->vy == 0.0f) {
                float a = 6.2831853f * (float)((i * 37 + (int)(vis_t * 50.0f)) % 64) / 64.0f;
                float d0 = (float)((i * 53 + (int)(vis_t * 17.0f)) % 90);   /* (spread out: not all from the middle at once) */
                s->x = fm_cosf(a) * d0 * 0.3f;
                s->y = fm_sinf(a) * d0 * 0.3f;
                s->vx = fm_cosf(a) * (0.5f + 0.02f * (float)(i % 13));
                s->vy = fm_sinf(a) * (0.5f + 0.02f * (float)(i % 11));
                s->c = (uint8_t)(i % 7);
            }
            s->x = s->x * k + s->vx * dt * 60.0f * sp;
            s->y = s->y * k + s->vy * dt * 60.0f * sp;
            if (s->x < -125.0f || s->x > 125.0f || s->y < -110.0f || s->y > 110.0f)
                s->vx = s->vy = 0.0f;
        }
        break;
    default: break;
    }
}

static void vis_band(int32_t y0)         /* rows y0 .. y0+VIS_BAND-1 of the visual area */
{
    float g = 0.3f + 3.0f * u7(weft_p[P_VIS_GAIN]);
    int32_t cy = VIS_H / 2, i;
    cv_begin(240, VIS_BAND, C_BLACK);
    switch (weft_p[P_VIS_MODE]) {
    case VIS_SCOPE: {                    /* the wave, steadied on a rising zero, and its last three traces fading */
        uint32_t trig = vis_trig, k;
        int32_t px = 0, py = 0;
        for (k = 0; k < 3; k++) {
            int32_t gx, gpx = 0, gpy = 0;
            if (k >= vis_ghost_n)
                break;
            for (gx = 0; gx < 120; gx++) {
                int32_t y = cy + vis_ghost[k][gx] - y0;
                if (gx)
                    cv_line(gpx, gpy, gx * 2, y, vis_col(1 + (int)k, 0.45f - 0.12f * (float)k));
                gpx = gx * 2;
                gpy = y;
            }
        }
        for (i = 0; i < 240; i++) {
            int32_t y = cy - (int32_t)(fm_clampf(vis_s(trig - (uint32_t)i) * g, -1.0f, 1.0f) * 95.0f) - y0;
            if (i)
                cv_line(px, py, i, y, vis_col(0, 1.0f));
            px = i;
            py = y;
        }
        break;
    }
    case VIS_ORBIT: {                    /* the output against itself a little later: loops, knots and blooms */
        uint32_t d = 12u + (uint32_t)(u7(weft_p[P_VIS_SPEED]) * 40.0f), k;
        float ca = fm_cosf(vis_t * 0.4f), sa = fm_sinf(vis_t * 0.4f);
        int32_t px = 0, py = 0;
        for (k = 0; k < 600; k++) {
            float a = vis_s(k) * g, b = vis_s(k + d) * g;
            float x = (a * ca - b * sa) * 100.0f, y = (a * sa + b * ca) * 100.0f;
            int32_t X = 120 + (int32_t)fm_clampf(x, -118.0f, 118.0f), Y = cy + (int32_t)fm_clampf(y, -104.0f, 104.0f) - y0;
            if (k)
                cv_line(px, py, X, Y, vis_col((int)(k / 100u), 1.0f - (float)k / 700.0f));
            px = X;
            py = Y;
        }
        break;
    }
    case VIS_SPECTRUM:                   /* bars from the middle out, mirrored, with falling peaks */
        for (i = 0; i < 48; i++) {
            int32_t h = (int32_t)(vis_peak[i] * 100.0f), x = 1 + i * 5, hy = (int32_t)(vis_hold[i] * 100.0f);
            cv_rect(x, cy - h - y0, 4, 2 * h, vis_col(i / 7, 0.4f + 0.6f * vis_peak[i]));
            if (hy > 1) {
                cv_rect(x, cy - hy - 2 - y0, 4, 2, C_WHITE);
                cv_rect(x, cy + hy - y0, 4, 2, C_WHITE);
            }
        }
        break;
    case VIS_RINGS:
        for (i = 7; i >= 0; i--)
            if (vis_ring[i] > 0.0f)
                vis_circle(120, cy, vis_ring[i], vis_col(vis_ring_c[i], 1.0f - vis_ring[i] / 180.0f), y0);
        vis_circle(120, cy, 6.0f + 30.0f * vis_level, vis_col(0, 1.0f), y0);
        break;
    case VIS_WEAVE: {                    /* eight threads: the LFOs and the envelopes swing them, the sound thickens them */
        int th;
        for (th = 0; th < 8; th++) {
            float m = th < 4 ? weft_view.lfo[th] : weft_view.env[th - 4];
            float amp = 12.0f + 70.0f * vis_level + 30.0f * m, yc = (float)cy + ((float)th - 3.5f) * (10.0f - 8.0f * vis_level);
            int32_t x, px = 0, py = 0;
            for (x = 0; x <= 240; x += 4) {
                int32_t y = (int32_t)(yc + amp * fm_sinf((float)x * 0.026f * (1.0f + 0.12f * (float)th) + vis_t * (1.0f + 0.2f * (float)th)))
                            - y0;
                if (x)
                    cv_line(px, py, x, y, vis_col(th, 0.6f + 0.4f * fm_fabsf(m)));
                px = x;
                py = y;
            }
        }
        break;
    }
    case VIS_STARS:
        for (i = 0; i < 64; i++) {
            const star_t *s = &vis_star[i];
            float r = fm_sqrtf(s->x * s->x + s->y * s->y);
            int32_t x = 120 + (int32_t)s->x, y = cy + (int32_t)s->y - y0, z = r > 70.0f ? 3 : r > 30.0f ? 2 : 1;
            cv_rect(x, y, z, z, vis_col(s->c, 0.3f + r / 120.0f));
        }
        break;
    default: break;
    }
    if (pop_on() && y0 == 0) {           /* the value being turned, small, top left */
        char t[24];
        int32_t x;
        param_text(ui.pop_p, weft_p[ui.pop_p], t, 0);
        x = cv_text(6, 4, &FONT_XS, pname(ui.pop_p), C_GRAY);
        cv_text(x + 6, 4, &FONT_XS, t, C_WHITE);
    }
}

static void draw_visual(float dt)
{
    vis_step(dt);
    vis_band(0);
    cv_blit(0, VIS_Y);
    vis_band(VIS_BAND);
    cv_blit(0, VIS_Y + VIS_BAND);
    if (weft_p[P_VIS_MODE] == VIS_SCOPE) {   /* this frame's trace becomes the newest ghost */
        float g = 0.3f + 3.0f * u7(weft_p[P_VIS_GAIN]);
        int k;
        for (k = 2; k > 0; k--)
            for (int x = 0; x < 120; x++)
                vis_ghost[k][x] = vis_ghost[k - 1][x];
        for (int x = 0; x < 120; x++)
            vis_ghost[0][x] = (int16_t)(-fm_clampf(vis_s(vis_trig - (uint32_t)(x * 2)) * g, -1.0f, 1.0f) * 95.0f);
        if (vis_ghost_n < 3)
            vis_ghost_n++;
    }
}

static void draw_picture(void)
{
    const page_t *pg = &PAGES[ui.page];
    uint16_t c = fam_col();
    cv_begin(240, PIC_H, C_BLACK);
    switch (pg->pic) {
    case PIC_OSC: pic_osc(pg->inst, c); break;
    case PIC_OSC3: pic_osc3(c); break;
    case PIC_MUT: pic_mut(pg->inst, c); break;
    case PIC_MIX: {
        static const int16_t P[5] = {P_MX_O1, P_MX_O2, P_MX_O3, P_MX_NOISE, P_MX_RING};
        bars(P, 5, c);
        break;
    }
    case PIC_FILT: pic_filter(c); break;
    case PIC_ENV: pic_env(pg->inst, c); break;
    case PIC_LFO: pic_lfo(pg->inst, c); break;
    case PIC_ARP: pic_arp(c); break;
    case PIC_SCALE: pic_scale(c); break;
    case PIC_WAVE: pic_wave(pg->inst, c); break;
    case PIC_FX: bars(pg->p, 4, c); break;
    case PIC_VOICE: pic_voice(c); break;
    case PIC_MTX: pic_matrix(pg->inst, c); break;
    case PIC_MAC: bars(pg->p, 8, c); break;
    default: break;
    }
    if (pop_on())
        draw_popup(c);
    cv_blit(0, PIC_Y);
}

static void draw_grid(void)              /* the page's eight values, as the encoders sit: 1-4 above, 5-8 below */
{
    const page_t *pg = &PAGES[ui.page];
    uint16_t c = fam_col(), dim = FAM_DIM[pg->fam];
    int k, lit_ok = ui.touched >= 0 && plat_ms() - ui.touched_at < 600u;
    char t[16], n[4];
    cv_begin(240, GRID_H, C_BLACK);
    for (k = 0; k < 8; k++) {
        int p = page_param((int)(pg - PAGES), k), lit = lit_ok && ui.touched == k;
        int32_t x = (k & 3) * 60, y = (k >> 2) * CELL_H, w = 58, h = CELL_H - 4;
        uint16_t bg = (k >> 2) == ui.row ? dim : C_BLACK;
        cv_rect(x + 1, y + 2, w, h, lit ? c : bg);
        int_text(k + 1, n);
        cv_text(x + w - 8, y + h - 14, &FONT_XS, n, lit ? C_BLACK : C_DIM);
        if (p == PX_CODE) {
            cv_text(x + 5, y + 6, &FONT_XS, "CODE", lit ? C_BLACK : C_GRAY);
            cv_text(x + 5, y + 24, &FONT_S, eng_code_ram ? "RAM" : "FLASH", lit ? C_BLACK : C_WHITE);
            continue;
        }
        if (p == PX_CPU) {
            int_text((int32_t)plat_cpu_pct(), t);
            text_cat(t, "%");
            cv_text(x + 5, y + 6, &FONT_XS, "LOAD", lit ? C_BLACK : C_GRAY);
            cv_text(x + 5, y + 24, &FONT_S, t, C_WHITE);
            continue;
        }
        if (uw_cell(p)) {                /* (0.16) the wave editor's */
            int bar = uw_value(p, t);
            cv_text(x + 5, y + 6, &FONT_XS, uw_name(p), lit ? C_BLACK : C_GRAY);
            cv_text(x + 5, y + 24, text_w(&FONT_S, t) > w - 8 ? &FONT_XS : &FONT_S, t, lit ? C_BLACK : C_WHITE);
            if (bar >= 0) {
                cv_rect(x + 5, y + h - 8, w - 22, 3, lit ? C_BLACK : C_LINE);
                cv_rect(x + 5, y + h - 8, bar * (w - 22) / 127, 3, lit ? C_BLACK : c);
            }
            continue;
        }
        if (p < 0) {
            cv_text(x + 5, y + 6, &FONT_XS, "-", C_DIM);
            continue;
        }
        param_text(p, weft_p[p], t, 1);
        cv_text(x + 5, y + 6, &FONT_XS, pname(p), lit ? C_BLACK : C_GRAY);
        cv_text(x + 5, y + 24, text_w(&FONT_S, t) > w - 8 ? &FONT_XS : &FONT_S, t, lit ? C_BLACK : C_WHITE);
        {                                /* the value as a bar along the foot */
            int32_t bw = (weft_p[p] - PI[p].lo) * (w - 22) / (PI[p].hi - PI[p].lo ? PI[p].hi - PI[p].lo : 1);
            cv_rect(x + 5, y + h - 8, w - 22, 3, lit ? C_BLACK : C_LINE);
            cv_rect(x + 5, y + h - 8, bw, 3, lit ? C_BLACK : c);
        }
    }
    cv_blit(0, GRID_Y);
}

void app_ui_init(void)
{
    int k;
    touch_on(1);
    for (k = 0; k < NKEYS; k++)
        ui.key_note[k] = -1;
    lcd_fill(0, 0, 240, 240, C_BLACK);
    ui.redraw = 7;
}

/* the start, about seven seconds (a key, button or pad skips it):
 *   0.0  eight threads in the modules' colours weave in from the left and draw together
 *   1.6  the sixteen module pads light up, two rows of eight, as on the controller
 *   3.0  the name comes up a letter at a time, each in its module's colour, then white
 *   4.6  what it is and its version; the pads chase, the threads pulse
 *   6.2  everything fades to black */
#define INTRO_MS 7000u
static uint32_t intro_at;
static uint8_t intro_done;
static uint16_t intro_fade(uint16_t c, float f)   /* c toward black by f (1: as it is) */
{
    int r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
    f = fm_clampf(f, 0.0f, 1.0f);
    return (uint16_t)(((int)((float)r * f) << 11) | ((int)((float)g * f) << 5) | (int)((float)b * f));
}
static void intro_band(int32_t y0, uint32_t ms)
{
    float t = (float)ms * 0.001f, fade = t > 6.2f ? 1.0f - (t - 6.2f) / 0.8f : 1.0f;
    float gather = fm_clampf((t - 0.5f) / 1.4f, 0.0f, 1.0f), pulse = t > 4.6f ? 0.5f + 0.5f * fm_sinf(t * 7.0f) : 0.0f;
    int k, th;
    cv_begin(240, 120, C_BLACK);
    for (th = 0; th < 8; th++) {         /* the threads: wide and apart, then together into one braid under the pads */
        float amp = 60.0f * (1.0f - gather) + 7.0f + 5.0f * pulse, ph = t * (1.4f + 0.19f * (float)th) + (float)th * 0.8f;
        float yc = 150.0f + ((float)th - 3.5f) * 22.0f * (1.0f - gather);
        int32_t x, px = 0, py = 0, reach = (int32_t)(fm_clampf(t / 0.8f, 0.0f, 1.0f) * 240.0f);
        for (x = 0; x <= reach; x += 4) {
            int32_t y = (int32_t)(yc + amp * fm_sinf((float)x * 0.026f * (1.0f + 0.1f * (float)th) + ph)) - y0;
            if (x)
                cv_line(px, py, x, y, intro_fade(FAM_COL[th % (NFAM - 1)], fade));
            px = x;
            py = y;
        }
    }
    for (k = 0; k < NPAD; k++) {         /* the pads: in, left to right; later a light runs round them */
        int col = k % 8, row = k / 8, f = PAD_FAM[k];
        float on = t - 1.6f - 0.07f * (float)(col + row * 8);
        int32_t x = 17 + col * 26, y = 26 + row * 28 - y0;
        int lit = t > 4.6f && (int)((t - 4.6f) * 14.0f) % NPAD == (row ? 15 - col : col);
        if (on <= 0.0f)
            continue;
        cv_rect(x, y, 24, 24, intro_fade(lit ? C_WHITE : on < 0.15f ? FAM_DIM[f] : FAM_COL[f], fade));
    }
    if (t > 3.0f && y0 == 120) {         /* the name, a letter at a time */
        static const char NAME[] = APP_NAME;
        char pre[16];
        int n = (int)((t - 3.0f) / 0.14f) + 1, i;
        int32_t w = text_w(&FONT_L, NAME), x0 = 120 - w / 2;
        if (n > (int)sizeof NAME - 1)
            n = (int)sizeof NAME - 1;
        for (i = 0; i < n; i++) {
            char ch[2] = {NAME[i], 0};
            int32_t xi;
            int j;
            for (j = 0; j < i && j < 15; j++)
                pre[j] = NAME[j];
            pre[j] = 0;
            xi = x0 + text_w(&FONT_L, pre);
            cv_text(xi, 196 - y0, &FONT_L, ch,
                    intro_fade(t - 3.0f - 0.14f * (float)i > 0.5f + 0.06f * (float)i ? C_WHITE : FAM_COL[i % (NFAM - 1)], fade));
        }
        if (t > 4.6f)
            cv_text(120 - text_w(&FONT_XS, APP_TAGLINE) / 2, 228 - y0, &FONT_XS, APP_TAGLINE, intro_fade(C_GRAY, fade));
    }
    if (t > 5.0f && y0 == 0)             /* the version, top right */
        cv_text(232 - text_w(&FONT_XS, WEFT_VERSION), 6, &FONT_XS, WEFT_VERSION, intro_fade(C_DIM, fade));
}
static int intro_frame(uint32_t now)     /* 1 while the intro has the screen */
{
    uint32_t ms;
    int k;
    if (intro_done)
        return 0;
    if (!intro_at)
        intro_at = now ? now : 1u;
    ms = now - intro_at;
    for (k = 0; k < NPAD; k++)
        if (mi_pad_held >> k & 1u)
            ms = INTRO_MS;
    if (ms >= INTRO_MS || ui.keys || ui.btn) {
        intro_done = 1;
        ui.redraw = 7;
        return 0;
    }
    intro_band(0, ms);
    cv_blit(0, 0);
    intro_band(120, ms);
    cv_blit(0, 120);
    return 1;
}

void app_frame(void)
{
    uint32_t now = plat_ms();
    static uint32_t lit_until;
    static uint8_t was_pop;
    input();
    ann_tick(now);
    cpu_tick(now);
    uw_tick(now);
    if (intro_frame(now))
        return;
    if (plat_battery() != batt_shown)
        ui.redraw |= 1;
    if (ui.msg_until && now >= ui.msg_until) {
        ui.msg_until = 0;
        ui.redraw |= 1;
    }
    if (ui.touched >= 0 && now - ui.touched_at >= 600u && lit_until != ui.touched_at) {
        lit_until = ui.touched_at;
        ui.redraw |= 4;
    }
    if (pop_on() != was_pop) {
        was_pop = (uint8_t)pop_on();
        ui.redraw |= 2;
    }
    if (PAGES[ui.page].pic == PIC_VIS) { /* the visuals: the whole screen under the header, 30 times a second */
        static uint32_t vis_at;
        if (ui.redraw & 1)
            draw_header();
        if (now - vis_at >= 33u) {
            draw_visual(vis_at ? (float)(now - vis_at) * 0.001f : 0.033f);
            vis_at = now;
        }
        ui.redraw = 0;
        return;
    }
    {                                    /* the moving pictures: 20 times a second while something sounds */
        uint8_t pic = PAGES[ui.page].pic;
        int live = pic == PIC_LFO || pic == PIC_VOICE || pic == PIC_ARP
                   || ((pic == PIC_OSC || pic == PIC_ENV) && sounding())
                   || (pic == PIC_OSC && weft_p[PAGES[ui.page].inst ? P_O2_TABLE : P_O1_TABLE] >= ENG_FM
                       && weft_p[PAGES[ui.page].inst ? P_O2_TABLE : P_O1_TABLE] < ENG_U1
                       && now - ui.pic_at >= 200u);   /* (an engine's picture, quiet: slower) */
        if (live && now - ui.pic_at >= 50u)
            ui.redraw |= 2 | (pic == PIC_VOICE ? 4 : 0);
    }
    if (ui.redraw & 1)
        draw_header();
    if (ui.redraw & 2) {
        ui.pic_at = now;
        draw_picture();
    }
    if (ui.redraw & 4)
        draw_grid();
    ui.redraw = 0;
}

/* ------------------------------------------------------------ the host's checks --- */
#ifdef PLAT_HOST
static int param_named(const char *w)    /* "p12": parameter 12 */
{
    return w[0] == 'p' && w[1] >= '0' && w[1] <= '9' ? atoi(w + 1) : -1;
}
int app_expect(const char *what, int *got)
{
    int p;
    if (!strcmp(what, "page"))
        *got = ui.page;
    else if (!strcmp(what, "bpm"))       /* the tempo the arp and delay run at, rounded */
        *got = (int)(eng_ext_bpm > 0.0f ? eng_ext_bpm + 0.5f : 60.0f + (float)weft_p[P_A_TEMPO]);
    else if (!strcmp(what, "row"))
        *got = ui.row;
    else if (!strcmp(what, "voices"))
        *got = eng_voices();
    else if (!strcmp(what, "lastnote"))  /* (0.15) the note the newest voice plays */
        *got = weft_view.note;
    else if (!strcmp(what, "held"))
        *got = eng_held();
    else if (!strcmp(what, "preset"))
        *got = ui.preset;
    else if (!strcmp(what, "dirty"))
        *got = ui.dirty;
    else if (!strcmp(what, "cutoff"))
        *got = weft_p[P_F1_CUT];
    else if (!strcmp(what, "f1type"))
        *got = weft_p[P_F1_TYPE];
    else if (!strcmp(what, "arp"))
        *got = weft_p[P_A_ON];
    else if (!strcmp(what, "arpstep"))
        *got = weft_view.arp_step;
    else if (!strcmp(what, "lights"))
        *got = ui.lights_page;
    else if (what[0] == 'u' && what[1] == 'w' && what[2] >= '1' && what[2] <= '4' && what[3] >= 'a' && what[3] < 'a' + UW_F)
        *got = eng_uw[what[2] - '1'][what[3] - 'a'][((what[4] - '0') * 10 + (what[5] - '0') - 1) & (UW_H - 1)];   /* (0.16) uw1a01 */
    else if ((p = param_named(what)) >= 0 && p < NPARAM)
        *got = weft_p[p];
    else
        return 0;
    return 1;
}
#endif
