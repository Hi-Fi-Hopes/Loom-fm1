/* SPDX-License-Identifier: MPL-2.0 */
/* Resona's UI: a physical-modelling synth laid out as modules (exciter, object A, object B, coupling, mixer, filter,
 * amp, arpeggiator, envelopes, LFOs, matrix, macros, effects, voice), each a page of eight values in a 2 x 4 grid. A
 * controller's 16 pads pick the module and its 8 encoders turn the 8 values; on the FM-1 alone, the buttons pick the
 * module and K1..K4 turn one row of the grid. The layout, the Launchkey map and most of this file are Chapmania's
 * (weft/app.c), so the same custom modes drive both. Part of fm1-base's unity build, after the platform (gfx.c,
 * announce.c, lib/touch.h in scope). The engine is engine.c.
 *
 * The FM-1's panel:
 *   keys          play
 *   HOME          EXCITER > OBJECT A > OBJECT B    EDIT   COUPLE > SYMPATHY    GLO   MIXER
 *   SEL           FILTER                           REC    AMP                  ARP   ARP
 *   ENV           ENV 1 > 2 > 3 > 4                LFO    LFO 1 > 2 > 3 > 4    FX    FX 1 > 2 > 3 > 4
 *   SELECT        every page in turn (MATRIX, MACROS and VOICE among them)
 *   SEQ           K1..K4 turn the top row or the bottom row of the grid
 *   K1..K4        that row's four values
 *   ALGO          the filter's cutoff, always
 *   PRESET        the presets (64 factory, 64 the player's)
 *   PLAY          the arpeggiator on / off
 *   SAVE          tap: keep the sound; hold SAVE + white key 1..16: store it in USER 1..16 (or 17..32 etc. when a
 *                 preset of that bank is on)
 *   OCT- OCT+     the octave
 *
 * MIDI: as Chapmania's (resona/README.md): channel 15 the controller (pads 36..51, encoders CC 21..28, bank 2 CC
 * 52..59), the other channels the keys, program change 0..63 the factory presets. */
#include "fastmath.h"
#include "resona.h"
#define WEFT_VERSION "0.4"

/* ------------------------------------------------------------ the sound's parameters --- */
enum { K_NUM, K_SIGNED, K_TABLE, K_MUT, K_MSRC, K_O3, K_F1, K_F2, K_ROUTE, K_DEST, K_LSHAPE, K_ONOFF, K_KEY, K_VMODE,
       K_AMODE, K_ADIV, K_DTIME, K_TEMPO, K_OCT, K_SEMI, K_CENT, K_PCT, K_PHASE, K_VOICES,
       K_RATCH, K_CHANCE, K_STEPS, K_AVEL, K_CHMODE, K_DLMODE, K_WIDTH, K_EQF, K_BITS, K_MTSRC, K_VIS, K_HUE, K_MODEL, K_WG, K_RT, K_SYCH, K_INH, K_BEAT, K_MIDICH, K_SCMODE, K_ROOT, K_SCALE, K_LT, K_KLT, K_KIT };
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
    {"STRIKE", 0, 127, 100, K_NUM}, {"HARDNESS", 0, 127, 70, K_NUM}, {"CONTACT", 0, 127, 10, K_NUM},
    {"BOW", 0, 127, 0, K_NUM}, {"COLOUR", 0, 127, 70, K_NUM}, {"SWELL", 0, 127, 60, K_NUM}, {"DUST", 0, 127, 0, K_NUM},
    {"VEL HARD", 0, 127, 64, K_PCT},
    {"MODEL", 0, NMODEL - 1, MD_BAR, K_MODEL}, {"SEMI", -24, 24, 0, K_SEMI}, {"DECAY", 0, 127, 80, K_NUM},
    {"MATERIAL", 0, 127, 40, K_NUM}, {"INHARM", 0, 127, 64, K_INH}, {"POSITION", 0, 127, 40, K_NUM},
    {"BRIGHT", 0, 127, 70, K_NUM}, {"LEVEL", 0, 127, 100, K_NUM},
    {"FINE", -50, 50, 0, K_CENT}, {"MODES", 2, NMODE, 16, K_NUM}, {"SPREAD", 0, 127, 50, K_NUM},
    {"BEAT", 0, 127, 0, K_BEAT}, {"PICKUP", 0, 127, 0, K_NUM}, {"KEY DECAY", 0, 127, 40, K_PCT},
    {"TYPE", 0, NWG - 1, WG_STRING, K_WG}, {"SEMI", -24, 24, 0, K_SEMI}, {"FINE", -50, 50, 0, K_CENT},
    {"DECAY", 0, 127, 70, K_NUM}, {"DAMP", 0, 127, 50, K_NUM}, {"POSITION", 0, 127, 25, K_NUM},
    {"CHARACTER", 0, 127, 0, K_NUM}, {"LEVEL", 0, 127, 0, K_NUM},
    {"ROUTE", 0, NRT - 1, RT_PARALLEL, K_RT}, {"FEED", 0, 127, 64, K_NUM}, {"MUTE", 0, 127, 50, K_NUM},
    {"DIRECT", 0, 127, 0, K_NUM},
    {"SYMPATHY", 0, 127, 0, K_NUM}, {"CHORD", 0, NSYCHORD - 1, 1, K_SYCH}, {"DECAY", 0, 127, 70, K_NUM},
    {"DAMP", 0, 127, 40, K_NUM},
    {"DRIVE", 0, 127, 0, K_NUM}, {"SPREAD", 0, 127, 60, K_NUM},
    {"TYPE", 0, NF1 - 1, F1_LP12, K_F1}, {"CUTOFF", 0, 127, 127, K_NUM}, {"RES", 0, 127, 10, K_NUM},
    {"ENV AMT", -64, 63, 0, K_SIGNED}, {"KEY TRACK", 0, 127, 64, K_PCT}, {"LFO AMT", 0, 127, 0, K_NUM},
    {"VEL AMT", 0, 127, 0, K_NUM},
    {"LEVEL", 0, 127, 100, K_NUM}, {"VEL SENS", 0, 127, 80, K_PCT}, {"PAN", -64, 63, 0, K_SIGNED},
    ENV_PI(0, 127, 127, 70), ENV_PI(0, 70, 0, 60), ENV_PI(60, 80, 0, 60), ENV_PI(60, 80, 0, 60),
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
    {"LIGHTS", 0, NLT - 1, LT_OFF, K_LT}, {"LT SPEED", 0, 127, 64, K_NUM}, {"KEY LIGHTS", 0, 2, 1, K_KLT},
    {"MPE", 0, 1, 0, K_ONOFF}, {"MEMBERS", 1, 13, 13, K_NUM}, {"NOTE BEND", 0, 96, 48, K_NUM},
    {"KEYS CH", 0, 16, 2, K_MIDICH}, {"CTRL CH", 1, 16, 16, K_NUM},
    {"KEY MODE", 0, NSCM - 1, 0, K_SCMODE}, {"ROOT", 0, 11, 0, K_ROOT}, {"SCALE", 0, NSCALE - 1, 0, K_SCALE},
    {"PRESS TO", 0, ND - 1, D_BOW, K_DEST}, {"PRESS AMT", -64, 63, 30, K_SIGNED},
    {"SLIDE TO", 0, ND - 1, D_A_BRIGHT, K_DEST}, {"SLIDE AMT", -64, 63, 40, K_SIGNED},
    {"KIT", 0, NKIT - 1, KIT_OFF, K_KIT}, {"TUNE", -24, 24, 0, K_SEMI}, {"DECAY", 0, 127, 64, K_NUM},
    {"SNAP", 0, 127, 64, K_NUM}, {"TONE", 0, 127, 64, K_NUM}, {"CRUNCH", 0, 127, 0, K_NUM},
};
_Static_assert(sizeof PI / sizeof PI[0] == NPARAM, "a PI entry for every parameter");

static const char *const F1_NAME[NF1] = {"LP12", "LP24", "BP", "HP", "NOTCH", "LADDER"};
static const char *const RT_NAME[NRT] = {"PARALLEL", "A INTO B", "B INTO A"};
static const char *const D_NAME[ND] = {"NONE", "PITCH", "A PITCH", "B PITCH", "A DECAY", "A BRIGHT", "A POSITION",
                                       "A INHARM", "B DECAY", "B DAMP", "BOW", "DUST", "CUTOFF", "RES", "LEVEL", "PAN",
                                       "A LEVEL", "B LEVEL", "REVERB MIX", "DELAY MIX"};
static const char *const D_SHORT[ND] = {"NONE", "PITCH", "A PIT", "B PIT", "A DEC", "A BRT", "A POS", "A INH",
                                        "B DEC", "B DMP", "BOW", "DUST", "CUT", "RES", "LEVEL", "PAN", "A LVL",
                                        "B LVL", "REVERB", "DELAY"};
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
static const char *const DLM_NAME[NDLM] = {"PING", "STEREO", "MONO"};
static const char *const ADIV_NAME[NARP_DIV] = {"1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32"};
static const char *const DT_NAME[NDLY_DIV] = {"1/16", "1/8T", "1/8", "1/8D", "1/4", "1/4T", "1/4D", "1/2"};

/* ------------------------------------------------------------ the pages --- */
/* the families' colours (the pads' too): oscillators, shaping and voice, filter and amp, modulators, matrix and
 * macros, effects and arp */
enum { FAM_OSC, FAM_SHAPE, FAM_FILT, FAM_MOD, FAM_MTX, FAM_FX, FAM_PAGE, NFAM };
static const uint16_t FAM_COL[NFAM] = {RGB(255, 95, 160), RGB(190, 130, 255), RGB(255, 170, 40), RGB(120, 220, 90),
                                       RGB(255, 225, 70), RGB(110, 200, 255), RGB(255, 225, 240)};   /* rose, lilac,
                                        * marigold, leaf, buttercup, forget-me-not, petal white */
static const uint16_t FAM_DIM[NFAM] = {RGB(96, 36, 74), RGB(78, 50, 104), RGB(96, 60, 36), RGB(54, 84, 50),
                                       RGB(96, 84, 44), RGB(48, 76, 102), RGB(92, 80, 94)};
/* the Launchkey's palette, bright / dim (the custom mode's file: docs/launchkey/module-map.json) */
static const uint8_t FAM_PAD[NFAM][2] = {{57, 59}, {53, 55}, {9, 11}, {17, 19}, {13, 15}, {37, 39}, {3, 1}};
static const char *const LT_NAME[NLT] = {"OFF", "CHASE", "MARQUEE", "SLOTS", "JACKPOT", "RAINBOW", "SPARKLE", "PULSE"};
/* ------------------------------------------------------------ the garden --- */
/* kristaemileelizabeth's look: a garden at dusk. A plum ground, flower colours for the modules, rounded petals for
 * the boxes, a vine under the header, a bud at the tip of each value, and every word on the screen in lower case
 * (the faces that have it: fm1.toml font_full gives M and L theirs). */
#define C_BG RGB(34, 16, 38)              /* the ground: plum at dusk */
#define C_LEAF RGB(110, 200, 90)
#define C_LEAF_DIM RGB(50, 96, 48)
#define C_SUN RGB(255, 214, 60)            /* flower hearts */
static const uint16_t BLOOM[6] = {RGB(255, 95, 160), RGB(190, 130, 255), RGB(255, 170, 40), RGB(110, 200, 255),
                                  RGB(255, 225, 70), RGB(255, 150, 200)};

static const char *lc_s(const felucca_font_t *f, const char *s, char *b)   /* s in lower case, if f has it */
{
    int i;
    if (f->last < 'z')
        return s;
    for (i = 0; s[i] && i < 47; i++)
        b[i] = s[i] >= 'A' && s[i] <= 'Z' ? (char)(s[i] + 32) : s[i];
    b[i] = 0;
    return b;
}
static int32_t lc_text(int32_t x, int32_t y, const felucca_font_t *f, const char *s, uint16_t c)
{
    char b[48];
    return cv_text(x, y, f, lc_s(f, s, b), c);
}
static int32_t lc_w(const felucca_font_t *f, const char *s)
{
    char b[48];
    return text_w(f, lc_s(f, s, b));
}
#define cv_text lc_text                  /* (every word this file draws) */
#define text_w lc_w

static void cv_oval(int32_t x, int32_t y, int32_t rx, int32_t ry, uint16_t c)   /* a filled ellipse */
{
    int32_t dy;
    if (rx < 1 || ry < 1) {
        if (rx >= 0 && ry >= 0)
            cv_rect(x, y, 1, 1, c);
        return;
    }
    for (dy = -ry; dy <= ry; dy++) {
        float q = (float)dy / (float)ry;
        int32_t h = (int32_t)((float)rx * fm_sqrtf(fm_maxf(0.0f, 1.0f - q * q)) + 0.5f);
        cv_rect(x - h, y + dy, 2 * h + 1, 1, c);
    }
}
static void cv_disc(int32_t x, int32_t y, int32_t r, uint16_t c) { cv_oval(x, y, r, r, c); }
static void cv_rrect(int32_t x, int32_t y, int32_t w, int32_t h, int32_t r, uint16_t c)   /* rounded corners */
{
    int32_t i;
    if (r * 2 > h)
        r = h / 2;
    if (r * 2 > w)
        r = w / 2;
    cv_rect(x, y + r, w, h - 2 * r, c);
    for (i = 0; i < r; i++) {
        float d = (float)(r - i) - 0.5f;
        int32_t in = r - (int32_t)(fm_sqrtf(fm_maxf(0.0f, (float)(r * r) - d * d)) + 0.5f);
        cv_rect(x + in, y + i, w - 2 * in, 1, c);
        cv_rect(x + in, y + h - 1 - i, w - 2 * in, 1, c);
    }
}
/* a flower: n petals round a heart, turned by rot (radians), r its radius */
static void flower(int32_t x, int32_t y, float r, int n, float rot, uint16_t petal, uint16_t heart)
{
    int i;
    if (r < 1.0f)
        return;
    for (i = 0; i < n; i++) {
        float a = rot + (float)i * 6.2831853f / (float)n;
        cv_disc(x + (int32_t)(fm_cosf(a) * r * 0.58f), y + (int32_t)(fm_sinf(a) * r * 0.58f), (int32_t)(r * 0.46f + 0.5f),
                petal);
    }
    cv_disc(x, y, (int32_t)(r * 0.32f + 0.5f), heart);
}
static void vine(int32_t x0, int32_t x1, int32_t y, float ph, uint16_t c)   /* a wavy stem with leaves along it */
{
    int32_t x, py = y;
    for (x = x0; x <= x1; x += 2) {
        int32_t yy = y + (int32_t)(1.6f * fm_sinf((float)x * 0.09f + ph));
        if (x > x0)
            cv_line(x - 2, py, x, yy, c);
        py = yy;
        if ((x - x0) % 34 == 16)
            cv_oval(x + 3, yy + ((x / 34) & 1 ? -3 : 3), 3, 1, c);
    }
}

#define PX_NONE (-1)
#define PX_CPU (-2)                      /* VOICE: the audio's load, shown, not set */
#define PX_SOUNDING (-3)                 /* VOICE: the voices sounding */
#define PX_CODE (-4)                     /* MPE: (0.13.3) the sound's per-sample code from RAM or the flash (eng_code_ram) */
enum { PIC_EXC, PIC_OBJA, PIC_OBJB, PIC_COUPLE, PIC_SYM, PIC_MIX, PIC_FILT, PIC_ENV, PIC_LFO, PIC_ARP, PIC_FX,
       PIC_VOICE, PIC_MTX, PIC_MAC, PIC_VIS, PIC_SCALE, PIC_LIGHTS, PIC_KIT };
typedef struct {
    const char *title;
    uint8_t pad, fam, pic, inst;
    int16_t p[8];
} page_t;
#define EP(n) P_E##n + E_DLY, P_E##n + E_ATK, P_E##n + E_HOLD, P_E##n + E_DEC, P_E##n + E_SUS, P_E##n + E_REL, \
              P_E##n + E_DEST, P_E##n + E_AMT
#define LP(n) P_L##n + L_SHAPE, P_L##n + L_RATE, P_L##n + L_DLY, P_L##n + L_FADE, P_L##n + L_KEY, P_L##n + L_PHASE, \
              P_L##n + L_DEST, P_L##n + L_DEPTH
#define MTP(k) P_MT + 4 * (k) + MT_SRC, P_MT + 4 * (k) + MT_DST, P_MT + 4 * (k) + MT_AMT, P_MT + 4 * (k) + MT_VIA
static const page_t PAGES[] = {
    {"EXCITER", 0, FAM_OSC, PIC_EXC, 0, {P_X_STRIKE, P_X_HARD, P_X_CONTACT, P_X_VELHARD, P_X_BOW, P_X_COLOUR, P_X_SWELL,
                                         P_X_DUST}},
    {"DRUMS", 0, FAM_OSC, PIC_KIT, 1, {P_KIT, P_KIT_TUNE, P_KIT_DECAY, P_KIT_SNAP, P_KIT_TONE, P_KIT_CRUNCH, PX_NONE,
                                       PX_NONE}},
    {"OBJECT A", 1, FAM_OSC, PIC_OBJA, 0, {P_OA_MODEL, P_OA_SEMI, P_OA_DECAY, P_OA_MATERIAL, P_OA_INHARM, P_OA_POS,
                                           P_OA_BRIGHT, P_OA_LVL}},
    {"OBJECT A 2", 1, FAM_OSC, PIC_OBJA, 1, {P_OA_FINE, P_OA_MODES, P_OA_SPREAD, P_OA_BEAT, P_OA_PICKUP, P_OA_KEYDEC,
                                             P_OA_MODEL, P_OA_LVL}},
    {"OBJECT B", 2, FAM_OSC, PIC_OBJB, 0, {P_OB_TYPE, P_OB_SEMI, P_OB_FINE, P_OB_DECAY, P_OB_DAMP, P_OB_POS, P_OB_CHAR,
                                           P_OB_LVL}},
    {"COUPLE", 3, FAM_SHAPE, PIC_COUPLE, 0, {P_CP_ROUTE, P_CP_FEED, P_CP_MUTE, P_CP_DIRECT, P_OA_LVL, P_OB_LVL,
                                             P_OA_KEYDEC, P_MX_DRIVE}},
    {"SYMPATHY", 3, FAM_SHAPE, PIC_SYM, 0, {P_SY_AMT, P_SY_CHORD, P_SY_DECAY, P_SY_DAMP, PX_NONE, PX_NONE, PX_NONE,
                                            PX_NONE}},
    {"MIXER", 4, FAM_SHAPE, PIC_MIX, 0, {P_OA_LVL, P_OB_LVL, P_CP_DIRECT, P_SY_AMT, P_X_BOW, P_MX_DRIVE, P_MX_SPREAD,
                                         P_OA_SPREAD}},
    {"FILTER", 5, FAM_FILT, PIC_FILT, 0, {P_F1_TYPE, P_F1_CUT, P_F1_RES, P_MX_DRIVE, P_F1_ENV, P_F1_KEY, P_F1_LFO,
                                          P_F1_VEL}},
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
    {"FX 3", 12, FAM_FX, PIC_FX, 2, {P_RV_MIX, P_RV_SIZE, P_RV_TONE, P_RV_MOD, P_RV_FREEZE, P_RV_SHIM, P_RV_PRE,
                                     P_RV_LOCUT}},
    {"FX 4", 12, FAM_FX, PIC_FX, 3, {P_LO_BITS, P_LO_RATE, P_WIDTH, PX_NONE, P_EQ_LOW, P_EQ_MID, P_EQ_FREQ, P_EQ_HIGH}},
    {"VOICE", 13, FAM_SHAPE, PIC_VOICE, 0, {P_V_MODE, P_V_GLIDE, P_V_BEND, P_V_DRIFT, P_V_VOICES, P_V_TRANS, P_V_TUNE, PX_CPU}},
    {"VISUALS", 13, FAM_SHAPE, PIC_VIS, 1, {P_VIS_MODE, P_VIS_HUE, P_VIS_GAIN, P_VIS_SPEED, PX_NONE, PX_NONE,
                                            PX_NONE, PX_NONE}},
    {"LIGHTS", 13, FAM_SHAPE, PIC_LIGHTS, 2, {P_LT_MODE, P_LT_SPEED, P_LT_KEYS, PX_NONE, PX_NONE, PX_NONE, PX_NONE,
                                              PX_NONE}},
    {"MPE", 13, FAM_SHAPE, PIC_VOICE, 2, {P_MPE_ON, P_MPE_CHANS, P_MPE_RANGE, PX_CODE, P_PRESS_DST, P_PRESS_AMT,
                                          P_SLIDE_DST, P_SLIDE_AMT}},
    {"MIDI", 13, FAM_SHAPE, PIC_VOICE, 3, {P_MIDI_KEYS, P_MIDI_CTL, P_MPE_ON, P_MPE_CHANS, PX_NONE, PX_NONE, PX_NONE, PX_NONE}},
    {"SCALE", 7, FAM_FX, PIC_SCALE, 2, {P_SC_MODE, P_SC_ROOT, P_SC_SCALE, PX_NONE, PX_NONE, PX_NONE, PX_NONE, PX_NONE}},
};
#define NPAGE ((int)(sizeof PAGES / sizeof PAGES[0]))
#define NPAD 16
#define PAD_PREV 14
#define PAD_NEXT 15
static const uint8_t PAD_FAM[NPAD] = {FAM_OSC, FAM_OSC, FAM_OSC, FAM_SHAPE, FAM_SHAPE, FAM_FILT, FAM_FILT, FAM_FX,
                                      FAM_MOD, FAM_MOD, FAM_MTX, FAM_MTX, FAM_FX, FAM_SHAPE, FAM_PAGE, FAM_PAGE};
static const char *const SUB_TITLE[] = {"EXCITER: STRIKE, BOW, DUST", "DRUM KITS: A DRUM A KEY", "OBJECT A: MODAL", "OBJECT A: MORE",
                                        "OBJECT B: STRING OR TUBE", "COUPLING", "SYMPATHETIC STRINGS",
                                        "MIXER", "FILTER", "AMP", "ARPEGGIATOR", "ARP RHYTHM", "ENVELOPE 1 / AMP",
                                        "ENVELOPE 2 / FILTERS", "ENVELOPE 3", "ENVELOPE 4", "LFO 1 / FILTER 1",
                                        "LFO 2", "LFO 3", "LFO 4", "MATRIX SLOTS 1 AND 2",
                                        "MATRIX SLOTS 3 AND 4", "MATRIX SLOTS 5 AND 6", "MATRIX SLOTS 7 AND 8",
                                        "MACROS: MATRIX SOURCES", "CHORUS / PHASER",
                                        "DELAY / TAPE", "REVERB / SHIMMER", "LO-FI / EQ / WIDTH",
                                        "VOICE", "VISUALS", "LIGHTS: PADS AND KEYS", "MPE: PER-NOTE CONTROL", "MIDI CHANNELS", "SCALE: THE KEYS"};
_Static_assert(sizeof SUB_TITLE / sizeof SUB_TITLE[0] == sizeof PAGES / sizeof PAGES[0], "a subtitle a page");

static int page_param(int pg, int k) { return PAGES[pg].p[k]; }
static const char *pname(int p) { return PI[p].name; }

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
    switch (PI[p].kind) {
    case K_MODEL: text_cat(b, eng_model_name(v)); break;
    case K_WG: text_cat(b, eng_wg_name(v)); break;
    case K_RT: text_cat(b, RT_NAME[(uint32_t)v % NRT]); break;
    case K_SYCH: text_cat(b, eng_sy_chord_name(v)); break;
    case K_INH:                          /* 64: the model as made; under it toward harmonic, over it stretched */
        if (v == 64)
            text_cat(b, "NATURAL");
        else
            signed_text(v - 64, b);
        break;
    case K_BEAT:
        if (!v) {
            text_cat(b, "OFF");
        } else {                         /* 0.1 .. 8 Hz, as engine.c */
            int32_t t = (int32_t)(fm_exp2f((float)v / 127.0f * 6.3f) + 0.5f);
            int_text(t / 10, b);
            text_cat(b, ".");
            int_text(t % 10, b + text_len(b));
            text_cat(b, " HZ");
        }
        break;
    case K_F1: text_cat(b, F1_NAME[(uint32_t)v % NF1]); break;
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
    case K_LT: text_cat(b, LT_NAME[(uint32_t)v % NLT]); break;
    case K_KIT: text_cat(b, v == KIT_STUDIO ? "STUDIO" : v == KIT_LOFI ? "LOFI" : v == KIT_HAND ? "HAND" : "OFF"); break;
    case K_KLT: text_cat(b, v == 0 ? "NOTES ONLY" : v == 1 ? "ALWAYS LIT" : "LIT + SHOW"); break;
    case K_HUE:
        if (v)
            int_text(v, b);
        else
            text_cat(b, "MODULES");
        break;
    case K_CHMODE: text_cat(b, CHM_NAME[(uint32_t)v % NCHM]); break;
    case K_DLMODE: text_cat(b, DLM_NAME[(uint32_t)v % NDLM]); break;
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
/* 64 factory sounds (each the defaults with a few values changed) and 64 of the player's (SAVE + white key) */
#define NFACTORY 72                      /* (0.3: the DRUMS bank has 8) */
#define NUSER 64
/* the presets in turn: the factory's 64 (four banks of 16: MALLETS, BELLS, KEYS, PADS; program change 0..63 picks
 * them), then the player's 64 */
#define WEFT_BASE 0
#define USER_BASE NFACTORY
#define NPRESET (USER_BASE + NUSER)
static const char *const BANK_NAME[(NFACTORY + 15) / 16] = {"MALLETS", "BELLS", "KEYS", "PADS", "DRUMS"};
typedef struct {
    const char *name;
    int16_t set[64];                     /* param, value, ... , -1 */
} factory_t;
#define END -1
/* each a list of values that differ from the defaults (PI's) */
#define OA(model, dec, mat, pos, bri) P_OA_MODEL, model, P_OA_DECAY, dec, P_OA_MATERIAL, mat, P_OA_POS, pos, P_OA_BRIGHT, bri
#define OB(type, dec, damp, pos, lvl) P_OB_TYPE, type, P_OB_DECAY, dec, P_OB_DAMP, damp, P_OB_POS, pos, P_OB_LVL, lvl
#define HIT(level, hard, contact) P_X_STRIKE, level, P_X_HARD, hard, P_X_CONTACT, contact
#define BOW(level, colour, swell) P_X_BOW, level, P_X_COLOUR, colour, P_X_SWELL, swell
#define AMP(a, d, s, r) P_E1 + E_ATK, a, P_E1 + E_DEC, d, P_E1 + E_SUS, s, P_E1 + E_REL, r
#define HALL(mix, size) P_RV_MIX, mix, P_RV_SIZE, size
#define ECHO(mix, time, fb) P_DL_MIX, mix, P_DL_TIME, time, P_DL_FB, fb
#define LFO(n, sh, rate, dst, dep) P_L1 + 8 * (n) + L_SHAPE, sh, P_L1 + 8 * (n) + L_RATE, rate, \
                                   P_L1 + 8 * (n) + L_DEST, dst, P_L1 + 8 * (n) + L_DEPTH, dep
#define MT(k, s, d, amt) P_MT + 4 * (k) + MT_SRC, s, P_MT + 4 * (k) + MT_DST, d, P_MT + 4 * (k) + MT_AMT, amt
#define NOSTRIKE P_X_STRIKE, 0
/* (0.3) a drum kit: struck hard, eight voices, the amp held open, the filter open, nothing else sounding */
#define KITP(k) P_KIT, k, HIT(110, 20, 0), P_X_VELHARD, 70, P_AMP_VEL, 90, P_V_VOICES, NVOICE, AMP(0, 127, 127, 127), \
                P_OB_LVL, 0, P_CP_DIRECT, 0, P_SY_AMT, 0, P_V_DRIFT, 0
static const factory_t FACTORY[] = {
    /* MALLETS */
    {"WOOD BAR", {END}},
    {"MARIMBA", {OA(MD_MARIMBA, 74, 70, 28, 60), HIT(110, 62, 8), P_OA_KEYDEC, 60, HALL(28, 60), END}},
    {"SOFT MARIMBA", {OA(MD_MARIMBA, 80, 64, 30, 42), HIT(110, 30, 0), P_OA_KEYDEC, 55, HALL(45, 85), P_CH_MIX, 30, END}},
    {"VIBES", {OA(MD_MARIMBA, 104, 12, 24, 62), HIT(100, 58, 4), P_CP_MUTE, 85, LFO(0, LS_SINE, 42, D_LEVEL, 30),
               HALL(40, 80), END}},
    {"XYLOPHONE", {OA(MD_XYLO, 58, 60, 22, 85), HIT(105, 98, 12), P_OA_KEYDEC, 70, HALL(25, 50), END}},
    {"GLOCKENSPIEL", {OA(MD_BAR, 96, 14, 20, 88), HIT(100, 108, 6), P_OA_SEMI, 12, P_OA_KEYDEC, 50, HALL(40, 80), END}},
    {"CELESTA", {OA(MD_BAR, 82, 26, 18, 66), HIT(100, 72, 2), P_OA_SEMI, 12, P_CP_MUTE, 90, HALL(35, 70), P_CH_MIX, 25,
                 END}},
    {"KALIMBA", {OA(MD_KALIMBA, 74, 48, 18, 72), HIT(105, 84, 18), P_OA_KEYDEC, 50, P_CP_DIRECT, 12, HALL(30, 60), END}},
    {"STEEL TONGUE", {OA(MD_HARMONIC, 98, 20, 22, 55), P_OA_INHARM, 56, P_OA_BEAT, 18, P_OA_MODES, 12, HIT(100, 40, 0),
                      HALL(50, 95), END}},
    {"WOOD BLOCK", {OA(MD_BAR, 40, 112, 20, 78), HIT(115, 122, 30), P_OA_SEMI, 12, HALL(20, 40), END}},
    {"TONGUE DRUM", {OA(MD_DRUM, 82, 40, 26, 46), P_OA_INHARM, 50, HIT(110, 50, 4), P_OA_SEMI, -12, HALL(40, 80), END}},
    {"GAMELAN", {OA(MD_GONG, 96, 18, 34, 64), P_OA_BEAT, 26, HIT(100, 70, 6), HALL(45, 90), ECHO(18, 4, 40), END}},
    {"MUSIC BOX", {OA(MD_TINE, 78, 20, 16, 90), HIT(100, 120, 2), P_OA_SEMI, 24, P_OA_KEYDEC, 40, P_OA_MODES, 10,
                   HALL(45, 75), END}},
    {"STEEL PAN", {OA(MD_HARMONIC, 72, 34, 14, 70), P_OA_INHARM, 72, HIT(105, 80, 4), P_OA_KEYDEC, 40, HALL(30, 60),
                   P_CH_MIX, 20, END}},
    {"BALAFON", {OA(MD_MARIMBA, 66, 74, 28, 66), HIT(110, 70, 10), OB(WG_BUZZ, 40, 40, 0, 36), P_OB_CHAR, 70,
                 P_CP_ROUTE, RT_A_INTO_B, P_CP_FEED, 80, HALL(25, 50), END}},
    {"MALLET DREAM", {OA(MD_MARIMBA, 92, 40, 30, 48), HIT(100, 36, 0), P_X_DUST, 20, P_OA_SPREAD, 100, HALL(70, 115),
                      ECHO(30, 4, 55), P_CH_MIX, 40, P_RV_SHIM, 30, END}},
    /* BELLS */
    {"CHURCH BELL", {OA(MD_BELL, 116, 14, 20, 74), HIT(110, 92, 6), P_OA_MODES, 18, P_CP_MUTE, 10, HALL(60, 110),
                     END}},
    {"HANDBELL", {OA(MD_BELL, 96, 10, 24, 60), P_OA_INHARM, 44, HIT(100, 76, 2), P_CP_MUTE, 40, HALL(45, 85), END}},
    {"TUBULAR BELLS", {OA(MD_CHIME, 110, 18, 8, 80), HIT(110, 100, 6), P_OA_MODES, 18, P_CP_MUTE, 20, HALL(50, 100),
                       END}},
    {"SINGING BOWL", {OA(MD_BOWL, 122, 8, 30, 52), P_OA_BEAT, 22, P_OA_SPREAD, 110, HIT(100, 38, 0), P_CP_MUTE, 0,
                      HALL(50, 100), END}},
    {"RUBBED BOWL", {OA(MD_BOWL, 120, 8, 30, 48), P_OA_BEAT, 16, P_OA_SPREAD, 110, HIT(30, 30, 0), BOW(72, 34, 92),
                     P_CP_MUTE, 0, HALL(55, 105), P_PRESS_DST, D_BOW, END}},
    {"WINE GLASS", {OA(MD_GLASS, 116, 4, 26, 56), P_OA_BEAT, 8, NOSTRIKE, BOW(64, 22, 96), P_OA_MODES, 10,
                    HALL(50, 100), END}},
    {"GLASS HARMONICA", {OA(MD_GLASS, 110, 6, 22, 64), NOSTRIKE, BOW(84, 42, 74), P_OA_MODES, 8, P_OA_SPREAD, 90,
                         HALL(45, 95), P_CH_MIX, 30, END}},
    {"CRYSTAL", {OA(MD_GLASS, 100, 8, 18, 84), HIT(100, 112, 0), P_OA_SEMI, 12, P_OA_SPREAD, 100, HALL(55, 100),
                 ECHO(22, 4, 45), END}},
    {"WIND CHIMES", {OA(MD_CHIME, 108, 16, 10, 86), HIT(50, 104, 0), P_X_DUST, 74, P_OA_SPREAD, 120, P_OA_SEMI, 12,
                     AMP(0, 127, 127, 110), HALL(55, 110), END}},
    {"TEMPLE BELL", {OA(MD_BELL, 127, 8, 26, 44), P_OA_SEMI, -12, P_OA_BEAT, 6, HIT(110, 30, 0), P_CP_MUTE, 0,
                     HALL(65, 120), P_OA_MODES, 18, END}},
    {"GONG", {OA(MD_GONG, 120, 24, 36, 50), P_OA_SEMI, -12, P_OA_BEAT, 12, HIT(110, 42, 10), P_OA_MODES, 18, P_CP_MUTE, 0,
              HALL(55, 115), END}},
    {"PLATE BELL", {OA(MD_PLATE, 104, 12, 22, 70), HIT(105, 84, 4), P_OA_MODES, 20, HALL(45, 90), END}},
    {"CARILLON", {OA(MD_BELL, 104, 14, 16, 86), HIT(110, 112, 4), P_OA_MODES, 20, HALL(40, 85), ECHO(25, 4, 45), END}},
    {"FROZEN BELL", {OA(MD_BELL, 112, 12, 20, 62), HIT(100, 70, 0), HALL(80, 124), P_RV_SHIM, 60, P_RV_MOD, 70,
                     P_OA_SPREAD, 100, END}},
    {"BELL SWELL", {OA(MD_BELL, 118, 12, 24, 54), HIT(70, 60, 0), BOW(46, 40, 104), P_OA_BEAT, 10, HALL(65, 115),
                    P_CH_MIX, 35, END}},
    {"DREAM CHIME", {OA(MD_CHIME, 112, 14, 12, 72), HIT(90, 80, 0), P_X_DUST, 30, P_OA_SPREAD, 110, HALL(70, 120),
                     ECHO(35, 6, 60), P_CH_MIX, 45, P_RV_SHIM, 25, END}},
    /* KEYS */
    {"TINE PIANO", {OA(MD_TINE, 96, 30, 30, 44), P_OA_MODES, 8, P_OA_PICKUP, 62, HIT(110, 56, 4), P_X_VELHARD, 100,
                    P_OA_KEYDEC, 64, P_CP_MUTE, 72, AMP(0, 127, 127, 50), HALL(22, 50), END}},
    {"SUITCASE TINE", {OA(MD_TINE, 96, 30, 30, 46), P_OA_MODES, 8, P_OA_PICKUP, 70, HIT(110, 58, 4), P_X_VELHARD, 100,
                       P_OA_KEYDEC, 64, P_CP_MUTE, 72, LFO(0, LS_SINE, 48, D_PAN, 70), HALL(25, 55), END}},
    {"BELL TINE", {OA(MD_TINE, 100, 22, 22, 80), P_OA_MODES, 10, P_OA_PICKUP, 32, HIT(105, 100, 2), P_X_VELHARD, 90,
                   P_OA_KEYDEC, 60, P_CP_MUTE, 70, HALL(35, 75), P_CH_MIX, 30, END}},
    {"DARK TINE", {OA(MD_TINE, 92, 40, 34, 26), P_OA_MODES, 6, P_OA_PICKUP, 46, HIT(110, 30, 0), P_X_VELHARD, 110,
                   P_OA_KEYDEC, 64, P_CP_MUTE, 72, P_PH_MIX, 50, P_PH_RATE, 15, HALL(35, 80), END}},
    {"REED PIANO", {OA(MD_REED, 86, 40, 28, 54), P_OA_MODES, 8, P_OA_PICKUP, 84, HIT(110, 62, 6), P_X_VELHARD, 100,
                    P_OA_KEYDEC, 70, P_CP_MUTE, 84, AMP(0, 127, 127, 40), HALL(20, 45), END}},
    {"REED TREMOLO", {OA(MD_REED, 86, 40, 28, 50), P_OA_MODES, 8, P_OA_PICKUP, 80, HIT(110, 60, 6), P_X_VELHARD, 100,
                      P_OA_KEYDEC, 70, P_CP_MUTE, 84, LFO(0, LS_SINE, 52, D_LEVEL, 40), HALL(28, 60), END}},
    {"FELT PIANO", {OA(MD_STRING, 100, 36, 12, 40), P_OA_INHARM, 68, P_OA_MODES, 20, HIT(105, 18, 0), P_X_VELHARD, 80,
                    P_OA_KEYDEC, 70, P_CP_MUTE, 92, HALL(45, 85), P_EQ_HIGH, -10, END}},
    {"UPRIGHT", {OA(MD_STRING, 102, 30, 12, 58), P_OA_INHARM, 68, P_OA_MODES, 20, HIT(110, 64, 4), P_X_VELHARD, 90,
                 OB(WG_STRING, 102, 30, 12, 40), P_OB_FINE, 4, P_OA_KEYDEC, 70, P_CP_MUTE, 94, HALL(25, 60), END}},
    {"TOY PIANO", {OA(MD_TINE, 76, 24, 20, 82), P_OA_SEMI, 12, P_OA_MODES, 12, HIT(110, 104, 10), P_OA_KEYDEC, 50,
                   P_CP_MUTE, 60, HALL(30, 60), END}},
    {"PLUCK CLAV", {P_OA_LVL, 0, OB(WG_BUZZ, 60, 28, 18, 100), P_OB_CHAR, 40, HIT(110, 110, 10), P_CP_MUTE, 110,
                    AMP(0, 127, 127, 20), P_F1_TYPE, F1_LP12, P_F1_CUT, 96, P_F1_ENV, 20, P_F1_VEL, 60, END}},
    {"HAMMER DULCIMER", {OA(MD_STRING, 96, 30, 16, 70), P_OA_MODES, 16, OB(WG_STRING, 96, 24, 16, 60), P_OB_FINE, -5,
                         HIT(105, 96, 6), P_CP_MUTE, 20, HALL(40, 80), END}},
    {"KOTO", {P_OA_LVL, 0, OB(WG_STRING, 78, 36, 12, 110), P_OB_CHAR, 20, HIT(110, 104, 14), P_CP_MUTE, 60,
              HALL(30, 70), ECHO(15, 4, 30), END}},
    {"HARP", {OA(MD_STRING, 92, 50, 30, 30), P_OA_LVL, 30, OB(WG_STRING, 92, 50, 30, 100), HIT(105, 44, 0), P_CP_MUTE, 10,
              HALL(50, 95), END}},
    {"SITAR", {P_OA_LVL, 0, OB(WG_BUZZ, 104, 30, 10, 100), P_OB_CHAR, 84, HIT(110, 100, 8), P_SY_AMT, 70,
               P_SY_CHORD, 1, P_SY_DECAY, 90, HALL(35, 75), END}},
    {"NYLON", {OA(MD_PLATE, 30, 64, 30, 40), P_OA_LVL, 50, OB(WG_STRING, 88, 58, 20, 100), P_CP_ROUTE, RT_B_INTO_A,
               P_CP_FEED, 50, HIT(105, 70, 4), P_CP_MUTE, 70, HALL(25, 55), END}},
    {"TINE SWELL", {OA(MD_TINE, 104, 28, 30, 40), P_OA_MODES, 8, P_OA_PICKUP, 50, HIT(70, 40, 0), BOW(40, 30, 100),
                    P_OA_KEYDEC, 50, P_CP_MUTE, 40, AMP(0, 127, 127, 90), HALL(55, 105), P_CH_MIX, 40, END}},
    /* PADS */
    {"BOWED BAR", {OA(MD_BAR, 104, 22, 24, 54), NOSTRIKE, BOW(90, 50, 90), P_OA_SPREAD, 90, AMP(0, 127, 127, 80),
                   HALL(55, 105), P_PRESS_DST, D_BOW, END}},
    {"BOWED STRINGS", {OA(MD_STRING, 110, 40, 16, 40), P_OA_LVL, 50, OB(WG_STRING, 112, 42, 14, 90), NOSTRIKE,
                       BOW(84, 54, 100), P_OB_FINE, 6, AMP(0, 127, 127, 90), HALL(60, 110), P_CH_MIX, 45, END}},
    {"BREATH FLUTE", {P_OA_LVL, 0, OB(WG_TUBE, 92, 46, 0, 110), NOSTRIKE, BOW(76, 44, 80), P_CP_DIRECT, 14,
                      LFO(0, LS_SINE, 40, D_B_PITCH, 3), HALL(50, 100), END}},
    {"GLASS CLOUD", {OA(MD_GLASS, 118, 6, 24, 60), NOSTRIKE, BOW(56, 30, 112), P_X_DUST, 28, P_OA_BEAT, 10,
                     P_OA_SPREAD, 120, AMP(0, 127, 127, 100), HALL(85, 122), P_CH_MIX, 40, END}},
    {"RAIN ON WOOD", {OA(MD_MARIMBA, 76, 60, 30, 50), NOSTRIKE, P_X_DUST, 84, P_X_HARD, 50, P_OA_SPREAD, 120,
                      AMP(0, 127, 127, 100), HALL(60, 110), END}},
    {"STARDUST", {OA(MD_CHIME, 108, 14, 12, 90), NOSTRIKE, P_X_DUST, 64, P_X_HARD, 100, P_OA_SEMI, 12, P_OA_SPREAD, 127,
                  AMP(30, 127, 127, 110), HALL(80, 122), ECHO(40, 6, 65), P_RV_SHIM, 50, END}},
    {"DRONE BOWL", {OA(MD_BOWL, 127, 6, 30, 40), P_OA_SEMI, -12, P_OA_BEAT, 30, NOSTRIKE, BOW(60, 28, 112),
                    P_SY_AMT, 60, P_SY_CHORD, 1, AMP(0, 127, 127, 110), HALL(70, 120), END}},
    {"SYMPATHETIC HALO", {OA(MD_TINE, 100, 30, 30, 36), P_OA_MODES, 8, P_OA_PICKUP, 30, HIT(105, 36, 0),
                          P_SY_AMT, 96, P_SY_CHORD, 6, P_SY_DECAY, 100, P_SY_DAMP, 30, HALL(60, 110), END}},
    {"ICE PLATE", {OA(MD_PLATE, 120, 10, 20, 60), HIT(40, 60, 0), BOW(44, 16, 104), P_OA_MODES, 20, P_OA_SPREAD, 110,
                   AMP(0, 127, 127, 100), HALL(70, 120), P_RV_SHIM, 40, END}},
    {"CELLO BODY", {OA(MD_PLATE, 40, 60, 30, 40), P_OA_LVL, 60, OB(WG_STRING, 110, 56, 14, 100), P_OB_SEMI, -12, P_OB_LVL, 30,
                    P_CP_ROUTE, RT_B_INTO_A, P_CP_FEED, 16, NOSTRIKE, BOW(70, 56, 96), AMP(0, 127, 127, 80),
                    HALL(50, 100), END}},
    {"PIPE", {P_OA_LVL, 0, OB(WG_TUBE, 127, 30, 0, 100), NOSTRIKE, BOW(90, 80, 40), P_CP_DIRECT, 6,
              AMP(0, 127, 127, 70), HALL(55, 115), P_CH_MIX, 30, END}},
    {"DEEP GONG DRONE", {OA(MD_GONG, 127, 16, 36, 40), P_OA_SEMI, -24, P_OA_MODES, 18, P_OA_BEAT, 14, NOSTRIKE,
                         BOW(70, 20, 116), AMP(0, 127, 127, 110), HALL(70, 124), END}},
    {"AIR MEMBRANE", {OA(MD_DRUM, 112, 20, 30, 40), P_OA_SEMI, -12, NOSTRIKE, BOW(66, 12, 108), P_OA_SPREAD, 110,
                      AMP(0, 127, 127, 100), HALL(60, 115), P_CH_MIX, 30, END}},
    {"HARMONIC SWELL", {OA(MD_HARMONIC, 118, 10, 30, 64), P_OA_INHARM, 40, P_OA_MODES, 16, NOSTRIKE, BOW(76, 50, 100),
                        LFO(0, LS_TRI, 12, D_A_POS, 60), AMP(0, 127, 127, 100), HALL(65, 115), P_CH_MIX, 40, END}},
    {"SLOW LIGHT", {OA(MD_BELL, 120, 12, 22, 50), HIT(60, 40, 0), BOW(50, 36, 110), P_OA_BEAT, 12, P_OA_SPREAD, 120,
                    AMP(0, 127, 127, 110), HALL(80, 124), ECHO(30, 6, 60), P_CH_MIX, 40, P_RV_SHIM, 35, END}},
    {"DUST DRONE", {OA(MD_BOWL, 124, 10, 28, 54), P_OA_SEMI, -12, NOSTRIKE, BOW(40, 30, 110), P_X_DUST, 40,
                    P_OA_BEAT, 20, P_OA_SPREAD, 120, P_SY_AMT, 50, P_SY_CHORD, 4, AMP(0, 127, 127, 110), HALL(75, 122),
                    END}},
    /* DRUMS (0.3): a drum a key, C kick to B (DRUMS page: EXCITER twice) */
    {"STUDIO KIT", {KITP(KIT_STUDIO), HALL(12, 50), END}},
    {"ROOM KIT", {KITP(KIT_STUDIO), P_KIT_DECAY, 74, HALL(34, 80), P_RV_PRE, 20, END}},
    {"LOFI KIT", {KITP(KIT_LOFI), P_KIT_CRUNCH, 50, P_LO_BITS, 60, P_LO_RATE, 40, P_F1_CUT, 104, HALL(14, 40), END}},
    {"TAPE KIT", {KITP(KIT_LOFI), P_KIT_CRUNCH, 80, P_KIT_TONE, 40, P_LO_BITS, 80, P_LO_RATE, 60, P_F1_CUT, 96,
                  P_TP_WOW, 40, END}},
    {"HAND DRUMS", {KITP(KIT_HAND), HALL(20, 64), END}},
    {"TABLA AND FRAME", {KITP(KIT_HAND), P_KIT_TUNE, -2, P_KIT_DECAY, 70, HALL(10, 40), END}},
    {"CONGA ROOM", {KITP(KIT_HAND), P_KIT_TONE, 74, HALL(40, 96), P_RV_PRE, 16, END}},
    {"DUSTY HANDS", {KITP(KIT_HAND), P_KIT_CRUNCH, 60, P_KIT_TONE, 44, P_LO_BITS, 60, P_LO_RATE, 30, HALL(18, 50), END}},
};
_Static_assert(sizeof FACTORY / sizeof FACTORY[0] == NFACTORY, "every factory preset there");

/* The player's 64: 14 to a store object (5 objects, OBJ_USER_A..E), each slot 256 values (room for new ones),
 * one object read at a time. np: the values the object's slots were saved with (newer ones load as defaults) */
#define USER_MAGIC 0x52535531u           /* "RSU1" */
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
static uint8_t user_used[NUSER];
static int usr_load(int k)                /* object k into usr_obj; 0: there, its np values; else an empty one */
{
    int len = plat_store_load(OBJ_USER_A + (uint32_t)k, &usr_obj, sizeof usr_obj);
    if (len == (int)sizeof usr_obj && usr_obj.magic == USER_MAGIC && usr_obj.np > 0 && usr_obj.np <= USER_PSIZE)
        return 0;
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
/* ------------------------------------------------------------ state --- */
#define SOUND_MAGIC2 0x52535331u         /* "RSS1": the values' count kept (np); newer values load as defaults */
typedef struct {
    uint32_t magic;
    uint8_t preset, edited, rsv[2];
    uint16_t np, rsv2;
    int8_t p[NPARAM];
} sound_rec_t;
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

static void load_all(void)
{
    sound_rec_t r;
    int i, len, nold = 0;
    /* a save from an older Weft is shorter (new parameters go at the end): what it lacks takes the default */
    len = plat_store_load(OBJ_SOUND, &r, sizeof r);
    if (len > 0 && r.magic == SOUND_MAGIC2) {
        nold = len - (int)__builtin_offsetof(sound_rec_t, p);
        nold = nold < r.np ? nold : r.np;
    }
    if (nold > 0) {
        for (i = 0; i < NPARAM; i++)
            weft_p[i] = i < nold ? (int8_t)clamp(r.p[i], PI[i].lo, PI[i].hi) : PI[i].def;
        if (r.rsv[1] == 1)               /* a user slot, kept by its number (the factory's count may grow) */
            ui.preset = USER_BASE + (r.preset | r.rsv[0] << 8) % NUSER;
        else
            ui.preset = (r.preset | r.rsv[0] << 8) % NPRESET;   /* (rsv[0]: the high byte, past 255) */
        ui.edited = r.edited & 1u;
    } else {
        sound_defaults();
        ui.preset = WEFT_BASE;           /* (nothing saved: the defaults, the first preset's) */
    }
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
    if (i < USER_BASE) {
        text_cat(t, FACTORY[i - WEFT_BASE].name);
    } else {
        text_cat(t, user_used[i - USER_BASE] ? "USER " : "EMPTY ");
        int_text(i - USER_BASE + 1, t + text_len(t));
    }
}

static void preset_bank(int i, char *t)  /* the preset's bank and its number there, e.g. "PADS 2  5" */
{
    t[0] = 0;
    if (i < USER_BASE) {
        text_cat(t, BANK_NAME[(i - WEFT_BASE) / 16]);
        text_cat(t, "  ");
        int_text((i - WEFT_BASE) % 16 + 1, t + text_len(t));
    } else {
        text_cat(t, "USER");
    }
}

static void preset_recall(int i)
{
    int k;
    char t[20], b[20];
    int8_t vis[P_KEEP_END - P_VIS_MODE];
    for (k = 0; k < P_KEEP_END - P_VIS_MODE; k++)   /* (the visuals, the MPE set-up, MIDI channels and scale stay) */
        vis[k] = weft_p[P_VIS_MODE + k];
    ui.preset = (i % NPRESET + NPRESET) % NPRESET;
    if (ui.preset < USER_BASE) {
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
    ui.edited = 0;
    ui.dirty = 1;
    preset_name(ui.preset, t);
    preset_bank(ui.preset, b);
    app_say(b, t);
    ui.redraw |= 7;
}

/* (0.13) a bank at a time: the factory's four, the player's four, 16 each. Each starts at a multiple of 16 */
static void preset_jump(int dir)
{
    int p = ui.preset, base = p >= USER_BASE ? USER_BASE : 0, start = base + (p - base) / 16 * 16;   /* (0.3: the
                                          * factory's last bank is short, so the player's start at USER_BASE) */
    if (dir > 0)
        p = start + 16 < (base ? NPRESET : USER_BASE) ? start + 16 : (base ? 0 : USER_BASE);
    else if (p != start)
        p = start;
    else if (start > base)
        p = start - 16;
    else
        p = base ? (USER_BASE - 1) / 16 * 16 : USER_BASE + (NUSER - 1) / 16 * 16;
    preset_recall(p);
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
static volatile uint8_t mi_away;         /* the controller's encoders or pads heard on another unit's channel: the
                                          * Launchkey is in the other FM-1's mode, so this one stops drawing on it */
#define MI_PAD_NOTE 102u                /* (0.4) our pads: CC 102..117, so they differ from FM1-A's (Chapmania's) on the
                                          * one channel the Launchkey's pads can share. Colours go back on the same numbers */
#define MI_OLD_PAD 36u                   /* the pads before 0.4: CC or notes 36..51, still ours on CONTROL CH; on any
                                          * other channel they are FM1-A's */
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
static volatile int32_t mi_take_n;       /* (0.4) this unit took the Launchkey back (one of its pads) */
static int32_t mi_take_seen;
static volatile uint32_t mi_pad_swallow; /* (0.4) pads whose press only took the Launchkey back: their release too */

static uint8_t lt_sent[NPAD];           /* (the light show's: the colour last sent to each pad) */
static void midi_ctl(uint32_t st, uint32_t d1, uint32_t d2)
{
    uint32_t ty = st & 0xF0u;
    /* the pads: CCs 102..117 (0.4; before, notes or CCs 36..51 on CONTROL CH, moved up to these by midi_in) */
    if ((ty == 0x90u || ty == 0x80u || ty == 0xB0u) && d1 >= MI_PAD_NOTE && d1 < MI_PAD_NOTE + NPAD) {
        uint32_t k = d1 - MI_PAD_NOTE;
        if (d2 && d2 == lt_sent[k])      /* our own colour for this pad coming back through a MIDI box's routing is
                                          * not a press (a press can be any velocity: only the exact echo is dropped) */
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
        uint32_t st = (pkt >> 8) & 0xFFu, d1 = (pkt >> 16) & 0x7Fu, d2 = (pkt >> 24) & 0x7Fu, ty = st & 0xF0u, ch;
        int mine;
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
        /* (0.4) the Launchkey shared by two FM-1s, with its keys on one channel for both: whichever unit's pads were
         * pressed last has the keys, the encoders and the Launchkey's screen and pad lights. FM1-A's pads are CCs
         * 36..51 on any channel but our CONTROL CH (the Launchkey's pads can follow its keys' channel) */
        ch = st & 0x0Fu;
        mine = ch == MIDI_CTL_CH || (MIDI_KEYS_CH && ch == MIDI_KEYS_CH - 1u);
        if (ty == 0xB0u && ch != MIDI_CTL_CH && d1 >= MI_OLD_PAD && d1 < MI_OLD_PAD + NPAD) {
            if (d2)
                mi_away = 1;             /* the other unit's: it has the keys now */
            continue;
        }
        if ((ty == 0xB0u || ty == 0x90u || ty == 0x80u) && ch == MIDI_CTL_CH && d1 >= MI_OLD_PAD
            && d1 < MI_OLD_PAD + NPAD)
            d1 += MI_PAD_NOTE - MI_OLD_PAD;   /* (our pad mode from before 0.4) */
        if (((ty == 0xB0u && (mine || !MIDI_KEYS_CH)) || ((ty == 0x90u || ty == 0x80u) && ch == MIDI_CTL_CH))
            && d1 >= MI_PAD_NOTE && d1 < MI_PAD_NOTE + NPAD) {
            uint32_t k = d1 - MI_PAD_NOTE, bit = 1u << k, now = plat_ms();
            int press = ty != 0x80u && d2 && d2 != lt_sent[k];
            if (press && mi_away) {      /* one of our pads while the other unit had the Launchkey: this press only
                                          * takes it back (the keys, the encoders, the screen), the page stays */
                mi_away = 0;
                mi_ctl_fresh = 1;
                mi_ctl_at = now;
                mi_pad_swallow |= bit;
                mi_take_n++;
                continue;
            }
            if (!press && (mi_pad_swallow & bit) && !(d2 && d2 == lt_sent[k])) {
                mi_pad_swallow &= ~bit;  /* (its release) */
                continue;
            }
            if (now - mi_ctl_at > 1500u)
                mi_ctl_fresh = 1;
            mi_ctl_at = now;
            mi_last = 1u << 24 | st << 16 | d1 << 8 | d2;
            midi_ctl(st, d1, d2);
            continue;
        }
        if (ty == 0xB0u && ((d1 >= MI_ENC_CC && d1 < MI_ENC_CC + 8u) || (d1 >= MI_ENC2_CC && d1 < MI_ENC2_CC + 8u))
            && (mine || ch == 14u || ch == 15u)) {
            /* the encoders: whichever unit has the Launchkey takes them, from its own encoder mode (channel 16 or 15)
             * or the other's, so one encoder mode serves both units */
            uint32_t now = plat_ms();
            if (mi_away)
                continue;
            if (now - mi_ctl_at > 1500u)
                mi_ctl_fresh = 1;
            mi_ctl_at = now;
            mi_last = 1u << 24 | st << 16 | d1 << 8 | d2;
            midi_ctl(st, d1, d2);
            continue;
        }
        if ((st & 0x0Fu) != MIDI_CTL_CH && MIDI_KEYS_CH && (st & 0x0Fu) != MIDI_KEYS_CH - 1u
            && !(weft_p[P_MPE_ON] && (st & 0x0Fu) >= 1u && (st & 0x0Fu) <= (uint32_t)weft_p[P_MPE_CHANS]))
            continue;                    /* another channel's: for the other FM-1 (MPE members are channels 2..14,
                                          * never channel 1, which the other unit's keys may use) */
        if (mi_away && !(weft_p[P_MPE_ON] && ch >= 1u && ch <= (uint32_t)weft_p[P_MPE_CHANS])
            && !(ty == 0x80u || (ty == 0x90u && !d2) || (ty == 0xB0u && (d1 == 120u || d1 == 123u
                                                                         || (d1 == 64u && d2 < 64u)))))
            continue;                    /* (0.4) the other unit has the keys: only let go of what still sounds here
                                          * (MPE member channels are another keyboard's and still play) */
        mi_last = 1u << 24 | st << 16 | d1 << 8 | d2;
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

void app_init(void)
{
    int k;
    load_all();
    eng_init();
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
    char t[48];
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
    if (v == weft_p[p])
        return;
    weft_p[p] = (int8_t)v;
    if (p < P_VIS_MODE || p >= P_KEEP_END)   /* (not the sound: no star) */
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

/* The light show (VISUALS page, LIGHTS): the Launchkey's pads and the FM-1's keys. The module shown stays white
 * and steady on its pad, so the pads still say where you are; the rest run the show. Pads are sent as the
 * Launchkey's palette (bright n, dim n + 2), only the ones that changed, about 25 times a second. */
static const uint8_t LT_RB[12] = {5, 9, 13, 17, 21, 33, 37, 41, 45, 49, 53, 57};   /* the palette round the wheel */
static uint8_t lt_sent[NPAD], lt_want[NPAD], lt_spark[NPAD], lt_reel[NPAD], lt_seen_n;
static uint32_t lt_link = 0xFFFFFFFFu, lt_at, lt_hit_at, lt_rng = 0x9E3779B9u;
static int lt_force = 1;
static uint32_t lt_rand(void)
{
    lt_rng ^= lt_rng << 13;
    lt_rng ^= lt_rng >> 17;
    lt_rng ^= lt_rng << 5;
    return lt_rng;
}
static int lt_ring(int k) { return k < 8 ? k : 15 - (k - 8); }   /* round the 2 x 8 grid, clockwise */
static float lt_time(uint32_t now) { return (float)now * 0.001f * (0.25f + 3.0f * (float)weft_p[P_LT_SPEED] * (1.0f / 127.0f)); }
static uint8_t lt_dim(uint8_t c) { return c == 3 ? 1 : (uint8_t)(c + 2); }
static uint8_t intro_done;               /* (the start: its own light show, then the setting's) */
static int lt_mode(void) { return intro_done ? weft_p[P_LT_MODE] : LT_MARQUEE; }
static int lt_keys_mode(void) { return intro_done ? weft_p[P_LT_KEYS] : 2; }
static uint8_t lt_pad(int k, uint32_t now)   /* pad k's colour now */
{
    int f = PAD_FAM[k], ring = lt_ring(k), col = k % 8, step;
    float t = lt_time(now), hit = (float)(now - lt_hit_at) * 0.001f;
    uint8_t fam = FAM_PAD[f][0];
    switch (lt_mode()) {
    case LT_CHASE: {                     /* a comet round the pads, its head changing colour each lap */
        int h = (int)(t * 8.0f), d = ((h - ring) % NPAD + NPAD) % NPAD;
        uint8_t head = LT_RB[(h / NPAD) % 12];
        return d == 0 ? 3 : d == 1 ? head : d == 2 ? lt_dim(head) : lt_dim(fam);
    }
    case LT_MARQUEE:                     /* theatre bulbs: every third lit, marching; gold and white */
        step = (int)(t * 6.0f);
        return (ring + step) % 3 == 0 ? ((step / 3) & 1 ? 3 : 13) : (ring + step) % 3 == 1 ? 9 : 11;
    case LT_SLOTS: {                     /* the reels spin, stop a column at a time, and sometimes it pays out */
        float c = t * 0.5f, ph = (c - fm_floorf(c)) * 4.0f;   /* 4 units a pull */
        uint32_t pull = (uint32_t)c;
        int win = pull % 3 == 2;
        if (ph < 1.6f + 0.18f * (float)col)   /* still spinning */
            return LT_RB[(lt_rand() >> 8) % 12];
        if (win) {                       /* three of a kind: the whole board flashes */
            int all = ph > 1.6f + 0.18f * 8.0f;
            uint8_t c0 = LT_RB[(pull * 5u) % 12];
            return all && (int)(ph * 8.0f) & 1 ? 3 : c0;
        }
        return LT_RB[(pull * 7u + (uint32_t)col * 5u + (uint32_t)(k / 8) * 3u) % 12];
    }
    case LT_JACKPOT: {                   /* each note bursts from its column across the board */
        int nc = weft_view.note % 8;
        float wave = hit * 12.0f - (float)(col > nc ? col - nc : nc - col);
        if (hit < 1.2f && wave >= 0.0f && wave < 1.0f)
            return 3;
        if (hit < 1.2f && wave >= 1.0f && wave < 3.0f)
            return LT_RB[(weft_view.note * 5u + (uint32_t)col) % 12];
        return lt_dim(LT_RB[((uint32_t)(t * 2.0f) + (uint32_t)ring) % 12]);
    }
    case LT_RAINBOW:                     /* a wheel of colour scrolling across */
        return LT_RB[((uint32_t)(t * 4.0f) + (uint32_t)col + (uint32_t)(k / 8) * 2u) % 12];
    case LT_SPARKLE:                     /* twinkles over the modules' colours; more of them as notes play */
        if (lt_spark[k])
            return lt_spark[k] > 2 ? 3 : LT_RB[(lt_reel[k]) % 12];
        return lt_dim(fam);
    case LT_PULSE: {                     /* a heartbeat; a note makes it jump */
        float b = t - fm_floorf(t);
        int on = b < 0.1f || (b > 0.22f && b < 0.32f) || hit < 0.15f;
        return on ? fam : lt_dim(fam);
    }
    default:                             /* OFF: the modules' colours, as before */
        return lt_dim(fam);
    }
}
static void pad_lights(void)             /* the controller's pads */
{
    uint32_t link = plat_midi_out_link(), now = plat_ms();
    int k, sent = 0;
    if (weft_view.notes_n != lt_seen_n) {
        lt_seen_n = weft_view.notes_n;
        lt_hit_at = now;
        if (lt_mode() == LT_SPARKLE)
            for (k = 0; k < 3; k++) {
                int j = (int)(lt_rand() % NPAD);
                lt_spark[j] = 4;
                lt_reel[j] = (uint8_t)lt_rand();
            }
    }
    if (mi_away)                         /* the other unit's turn on the Launchkey: leave its pads alone */
        return;
    if (link != lt_link || ui.lights_page != ui.page) {
        lt_link = link;
        lt_force = 1;                    /* (a new listener, or a new page: all of them now) */
    }
    if (lt_force || now - lt_at >= 40u) {   /* what each pad should show, about 25 times a second */
        lt_at = now;
        for (k = 0; k < NPAD; k++) {
            if (lt_spark[k])
                lt_spark[k]--;
            else if (lt_mode() == LT_SPARKLE && lt_rand() % 40u == 0u) {
                lt_spark[k] = 4;
                lt_reel[k] = (uint8_t)lt_rand();
            }
            lt_want[k] = k == PAGES[ui.page].pad ? 3 : lt_pad(k, now);
            if (lt_force)
                lt_sent[k] = 0xFF;
        }
        lt_force = 0;
    }
    for (k = 0; k < NPAD && sent < 8; k++) {   /* the ones that changed, a few a frame while the queue has room */
        uint32_t c = lt_want[k];
        if (c == lt_sent[k])
            continue;
        if (plat_midi_out_room(TO_USB) < 4)
            break;                       /* (nobody listening, or the queue busy: next frame) */
        sent++;
        lt_sent[k] = (uint8_t)c;
        /* as a note and as a CC (the custom mode's pads are CCs; which one lights them is untested) */
        plat_midi_out(0x09u | (0x90u | MIDI_CTL_CH) << 8 | (MI_PAD_NOTE + (uint32_t)k) << 16 | c << 24);
        plat_midi_out(0x0Bu | (0xB0u | MIDI_CTL_CH) << 8 | (MI_PAD_NOTE + (uint32_t)k) << 16 | c << 24);
    }
    ui.lights_page = ui.page;
    ui.lights_link = link;
}

/* the FM-1's keys: KEY LIGHTS OFF only the held keys; ALWAYS LIT every key glows, the held ones bright; LIT + SHOW
 * the show runs along the keys a level above the glow */
static uint32_t lt_keys_show(uint32_t now)
{
    float t = lt_time(now), hit = (float)(now - lt_hit_at) * 0.001f;
    uint32_t m = 0;
    int k, step;
    switch (lt_mode()) {
    case LT_CHASE:
        k = (int)(t * 8.0f) % (2 * NKEYS - 2);
        k = k < NKEYS ? k : 2 * NKEYS - 2 - k;   /* back and forth */
        m = 1u << k | (k ? 1u << (k - 1) : 0u);
        break;
    case LT_MARQUEE:
        step = (int)(t * 6.0f);
        for (k = 0; k < NKEYS; k++)
            if ((k + step) % 3 == 0)
                m |= 1u << k;
        break;
    case LT_SLOTS:
    case LT_SPARKLE:
        for (k = 0; k < NKEYS; k++)
            if (lt_rand() % 6u == 0u)
                m |= 1u << k;
        break;
    case LT_JACKPOT: {
        int c = (int)weft_view.note % NKEYS, r = (int)(hit * 30.0f);
        if (hit < 1.0f)
            for (k = 0; k < NKEYS; k++)
                if (k - c == r || c - k == r || k - c == r - 1 || c - k == r - 1)
                    m |= 1u << k;
        break;
    }
    case LT_RAINBOW:
        step = (int)(t * 4.0f);
        for (k = 0; k < NKEYS; k++)
            if ((k + step) % 8 < 3)
                m |= 1u << k;
        break;
    case LT_PULSE: {
        float b = t - fm_floorf(t);
        if (b < 0.1f || (b > 0.22f && b < 0.32f) || hit < 0.15f)
            m = (1u << NKEYS) - 1u;
        break;
    }
    default: break;
    }
    return m & ((1u << NKEYS) - 1u);
}
static void key_lights(uint32_t lit, uint32_t keys, uint32_t dim)
{
    uint32_t all = (1u << NKEYS) - 1u, now = plat_ms(), show, gated, ringing;
    static uint32_t last_show, last_at;
    ringing = eng_note_keys(53 + 12 * ui.octave, &gated);   /* every sounding note: keys, arpeggiator, MIDI */
    keys |= gated;
    if (lt_keys_mode() == 0) {
        plat_lights(lit, keys, dim, 0, 1);
        plat_lights_mid(0, ringing & ~keys);
        return;
    }
    plat_lights(lit, keys, dim, all & ~keys, 1);
    if (lt_keys_mode() < 2)
        show = 0;
    else if (now - last_at >= 40u) {
        last_at = now;
        show = lt_keys_show(now);
    } else
        show = last_show;
    plat_lights_mid(0, (show | ringing) & ~keys);   /* (after each plat_lights) */
    last_show = show;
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
    if (!plat_midi_out_room(TO_USB))
        return;
    if (mi_away) {                       /* the other unit's turn: quiet. (0.4: no longer blanked here: the unit taking
                                          * the Launchkey redraws every display, and a late blank from this one could
                                          * land on top of it) */
        lkx_drain();
        return;
    }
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
    if (mi_take_n != mi_take_seen) {    /* (0.4) */
        mi_take_seen = mi_take_n;
        app_say("launchkey", "keys here");
        ui.redraw |= 7;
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
    cv_rect(x + 1, y + 1, 14, 8, C_BG);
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
    cv_begin(240, HEAD_H, C_BG);
    if (plat_ms() < ui.msg_until) {
        int32_t x = cv_text(8, 6, &FONT_B, ui.msg[0], C_WHITE);
        cv_text(x + 8, 6, &FONT_B, ui.msg[1], c);
    } else {
        int32_t w = text_w(&FONT_B, pg->title) + 32;   /* a petal-round tag, a little flower on it */
        cv_rrect(0, 0, w, HEAD_H - 4, 9, c);
        flower(12, 13, 9.0f, 5, (float)(ui.page) * 0.7f, RGB(255, 244, 250), C_SUN);
        cv_text(24, 5, &FONT_B, pg->title, C_BG);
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
    vine(0, 239, HEAD_H - 2, (float)ui.page, C_LEAF_DIM);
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

/* the objects' pictures, 20 times a second while something sounds */
static float wrapf(float x) { return x - fm_floorf(x); }
static void pic_exciter(uint16_t c)      /* the strike's shape (its width the hardness), the bow's noise, the dust */
{
    int i;
    float hard = (float)weft_p[P_X_HARD] / 127.0f, w = 4.0f + (1.0f - hard) * 70.0f;
    float lvl = (float)weft_p[P_X_STRIKE] / 127.0f, T = (float)(plat_ms() % 600000u) * 0.001f;
    int32_t px = 10, py = 60;
    for (i = 0; i <= 90; i++) {          /* the strike: a half sine, taller as it narrows (its area kept) */
        float x = (float)i, y = x < w ? fm_sinf(3.14159265f * x / w) * lvl * (0.35f + 0.65f * (1.0f - w / 74.0f)) : 0.0f;
        int32_t qx = 10 + i, qy = 60 - (int32_t)(y * 48.0f);
        cv_line(px, py, qx, qy, c);
        px = qx;
        py = qy;
    }
    cv_text(10, 4, &FONT_XS, "STRIKE", C_GRAY);
    {                                    /* the bow: noise, its height the level, its grain the colour */
        float bow = (float)weft_p[P_X_BOW] / 127.0f, col = (float)weft_p[P_X_COLOUR] / 127.0f;
        float a = sounding() ? weft_view.env[0] : 0.6f;
        for (i = 0; i < 60; i++) {
            float n = fm_sinf((float)i * (1.3f + col * 2.9f) + T * 7.0f) * fm_sinf((float)i * 0.37f + T * 3.0f);
            int32_t h = (int32_t)(fm_fabsf(n) * bow * a * 26.0f);
            cv_rect(118 + i, 40 - h, 1, 2 * h + 1, i & 1 ? C_DIM : c);
        }
        cv_text(118, 4, &FONT_XS, "BOW", C_GRAY);
    }
    if (weft_p[P_X_DUST]) {              /* dust: specks */
        int n = 2 + weft_p[P_X_DUST] / 12;
        for (i = 0; i < n; i++) {
            float r = wrapf((float)i * 0.618f + T * 0.11f * (float)(1 + i % 3));
            cv_rect(190 + (int32_t)(r * 40.0f), 12 + (int32_t)(wrapf((float)i * 0.371f + T * 0.05f) * 56.0f), 2, 2,
                    C_WHITE);
        }
        cv_text(190, 4, &FONT_XS, "DUST", C_GRAY);
    }
}

static void pic_obja(uint16_t c)         /* the modes: where each sits (log of its ratio), how loud it rings now */
{
    float ratio[NMODE], level[NMODE], mx = 1e-9f;
    int k, n = eng_modes_view(ratio, level, NMODE), model = weft_p[P_OA_MODEL];
    cv_rect(8, PIC_H - 12, 224, 1, C_LINE);
    for (k = 0; k < weft_p[P_OA_MODES] && k < NMODE; k++) {   /* the model's modes, dim (before INHARM) */
        float r = eng_model_ratio(model, k);
        int32_t x = 8 + (int32_t)(fm_log2f(fm_maxf(r, 0.25f)) * 34.0f + 68.0f);
        if (x < 232)
            cv_rect(x, PIC_H - 20, 1, 8, C_DIM);
    }
    for (k = 0; k < n; k++)
        mx = level[k] > mx ? level[k] : mx;
    for (k = 0; k < n; k++) {            /* sounding: a bar each, as loud as it rings */
        int32_t x = 8 + (int32_t)(fm_log2f(fm_maxf(ratio[k], 0.25f)) * 34.0f + 68.0f), h;
        if (x >= 232 || ratio[k] <= 0.0f)
            continue;
        h = (int32_t)(fm_sqrtf(level[k] / mx) * (float)(PIC_H - 34));
        cv_rect(x - 1, PIC_H - 12 - h, 3, h, k & 1 ? C_HI : c);
    }
    cv_text(8, 4, &FONT_XS, eng_model_name(model), C_WHITE);
    {
        char t[24] = "";
        if (weft_p[P_OA_PICKUP])
            text_cat(t, "PICKUP  ");
        if (weft_p[P_OA_BEAT])
            text_cat(t, "BEAT");
        cv_text(232 - text_w(&FONT_XS, t), 4, &FONT_XS, t, c);
    }
}

static void pic_objb(uint16_t c)         /* a string (or a tube) vibrating, where it is struck and heard */
{
    int i, t = weft_p[P_OB_TYPE];
    float T = (float)(plat_ms() % 600000u) * 0.001f, a = sounding() ? weft_view.env[0] : 0.0f;
    float pos = (float)weft_p[P_OB_POS] / 127.0f * 0.5f, damp = (float)weft_p[P_OB_DAMP] / 127.0f;
    int32_t px = 12, py = 40;
    if (t == WG_TUBE) {
        cv_rect(12, 20, 216, 1, C_LINE);
        cv_rect(12, 60, 216, 1, C_LINE);
        cv_rect(12, 20, 1, 41, C_LINE);
    }
    for (i = 0; i <= 108; i++) {
        float x = (float)i / 108.0f, y;
        y = fm_sinf(3.14159265f * x * (t == WG_TUBE ? 0.5f : 1.0f)) * fm_sinf(T * 9.0f)
            + (1.0f - damp) * 0.4f * fm_sinf(3.14159265f * x * 3.0f) * fm_sinf(T * 23.0f);
        if (t == WG_BUZZ && y > 0.5f)
            y = 0.5f + (y - 0.5f) * 0.2f;
        {
            int32_t qx = 12 + i * 2, qy = 40 - (int32_t)(y * a * 22.0f);
            cv_line(px, py, qx, qy, c);
            px = qx;
            py = qy;
        }
    }
    if (pos > 0.005f)
        cv_rect(12 + (int32_t)(pos * 216.0f), 64, 3, 6, C_WHITE);
    cv_text(8, 4, &FONT_XS, eng_wg_name(t), C_WHITE);
    if (!weft_p[P_OB_LVL] && weft_p[P_CP_ROUTE] == RT_PARALLEL)
        cv_text(232 - text_w(&FONT_XS, "LEVEL 0: OFF"), 4, &FONT_XS, "LEVEL 0: OFF", C_GRAY);
}

static void pic_box(int32_t x, int32_t y, const char *t, uint16_t c)
{
    int32_t w = text_w(&FONT_XS, t) + 12;
    cv_rect(x, y, w, 1, c);
    cv_rect(x, y + 18, w, 1, c);
    cv_rect(x, y, 1, 19, c);
    cv_rect(x + w - 1, y, 1, 19, c);
    cv_text(x + 6, y + 3, &FONT_XS, t, C_WHITE);
}
static void pic_couple(uint16_t c)       /* the objects' joining, drawn */
{
    int r = weft_p[P_CP_ROUTE];
    pic_box(8, 30, "EXCITE", C_GRAY);
    if (r == RT_PARALLEL) {
        pic_box(100, 8, "A", c);
        pic_box(100, 52, "B", c);
        cv_line(64, 39, 100, 17, C_LINE);
        cv_line(64, 39, 100, 61, C_LINE);
        cv_line(118, 17, 180, 39, C_LINE);
        cv_line(118, 61, 180, 39, C_LINE);
    } else {
        const char *f = r == RT_A_INTO_B ? "A" : "B", *s2 = r == RT_A_INTO_B ? "B" : "A";
        pic_box(90, 30, f, c);
        pic_box(140, 30, s2, c);
        cv_line(64, 39, 90, 39, C_LINE);
        cv_line(108, 39, 140, 39, C_LINE);
        cv_line(158, 39, 180, 39, C_LINE);
    }
    pic_box(180, 30, "OUT", C_GRAY);
    cv_text(8, 4, &FONT_XS, RT_NAME[(uint32_t)r % NRT], C_WHITE);
}

static void pic_sym(uint16_t c)          /* four strings, each its interval, trembling with the sound */
{
    int s;
    float T = (float)(plat_ms() % 600000u) * 0.001f, a = sounding() ? 0.3f + 0.7f * weft_view.env[0] : 0.1f;
    float amt = (float)weft_p[P_SY_AMT] / 127.0f;
    for (s = 0; s < 4; s++) {
        int i;
        int32_t y0 = 14 + s * 16, px = 40, py = y0;
        for (i = 0; i <= 48; i++) {
            float x = (float)i / 48.0f, y = fm_sinf(3.14159265f * x) * fm_sinf(T * (7.0f + (float)s * 2.3f)) * a * amt;
            int32_t qx = 40 + i * 4, qy = y0 - (int32_t)(y * 6.0f);
            cv_line(px, py, qx, qy, c);
            px = qx;
            py = qy;
        }
    }
    cv_text(8, 4, &FONT_XS, eng_sy_chord_name(weft_p[P_SY_CHORD]), C_WHITE);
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
    for (f = 0; f < 1; f++) {
        int ty = weft_p[P_F1_TYPE];
        float fc = (float)weft_p[P_F1_CUT] / 127.0f * 10.0f;
        float k = 2.0f - 1.96f * (float)weft_p[P_F1_RES] / 127.0f;
        int32_t px = 0, py = 0;
        for (i = 0; i <= 112; i++) {
            float wo = (float)i / 112.0f * 10.0f - fc, w = fm_exp2f(wo), w2 = w * w;
            float den = fm_sqrtf((1.0f - w2) * (1.0f - w2) + k * k * w2), m, lp = 1.0f / den, hp = w2 / den,
                  bp = k * w / den;
            int32_t x = 8 + i * 2, y;
            m = ty == F1_LP24 || ty == F1_LADDER ? lp * lp : ty == F1_BP ? bp : ty == F1_HP ? hp : ty == F1_NOTCH ? fm_fabsf(1.0f - w2) / den : lp;
            m = fm_log2f(fm_maxf(m, 1e-4f)) * 6.02f;
            y = clamp(40 - (int32_t)(m * 1.3f), 4, PIC_H - 4);
            if (i)
                cv_line(px, py, x, y, c);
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
        cv_rect(8 + BX[i] * 32 - 10, 26, 18, 30, C_BG);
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
        cv_rect(8 + v * 18, 10, 14, 14, v < nv ? c : v < lim ? C_LINE : C_BG);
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
    cv_rrect(x - 2, 8, w + 4, 66, 12, c);
    cv_rrect(x, 10, w, 62, 10, C_BG);
    flower(x + w - 6, 14, 12.0f, 5, 0.4f, c, C_SUN);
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
    cv_begin(240, VIS_BAND, C_BG);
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

static void pic_kit(uint16_t c)          /* which key plays which drum: an octave, C to B, the newest lit */
{
    static const char *const KN[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    int k, kit = weft_p[P_KIT], hit = eng_voices() > 0 && weft_view.since < 0.4f ? weft_view.note % 12 : -1;
    if (kit <= KIT_OFF || kit >= NKIT) {
        cv_text(10, 8, &FONT_S, "KIT OFF: THE KEYS PLAY NOTES", C_GRAY);
        cv_text(10, 30, &FONT_XS, "TURN KIT FOR STUDIO, LOFI OR HAND", C_DIM);
        flower(206, 50, 16.0f, 6, 0.3f, c, C_SUN);
        return;
    }
    for (k = 0; k < 12; k++) {
        int32_t x = 4 + (k / 6) * 118, y = 2 + (k % 6) * 13;
        uint16_t t = k == hit ? c : C_GRAY;
        if (k == hit)
            flower(x + 5, y + 6, 8.0f, 5, weft_view.since * 6.0f, c, C_SUN);
        cv_text(x + 14, y, &FONT_XS, KN[k], k == hit ? c : C_DIM);
        cv_text(x + 36, y, &FONT_XS, eng_kit_drum(kit, k), t);
    }
}
static uint16_t intro_mix(uint16_t c, uint16_t to, float f);
static uint16_t lk_rgb(uint8_t c)       /* a Launchkey palette colour, as the screen shows it */
{
    static const uint8_t I[13] = {5, 9, 13, 17, 21, 33, 37, 41, 45, 49, 53, 57, 3};
    static const uint16_t R[13] = {RGB(255, 42, 42), RGB(255, 138, 30), RGB(255, 225, 30), RGB(157, 255, 42),
                                   RGB(46, 227, 90), RGB(30, 224, 200), RGB(30, 200, 255), RGB(42, 140, 255),
                                   RGB(61, 91, 255), RGB(154, 77, 255), RGB(255, 61, 240), RGB(255, 42, 154),
                                   RGB(246, 246, 246)};
    int i;
    for (i = 0; i < 13; i++) {
        if (c == I[i])
            return R[i];
        if (c == (I[i] == 3 ? 1 : I[i] + 2))
            return intro_mix(R[i], C_BG, 0.35f);
    }
    return C_LINE;
}
static void pic_lights(uint16_t c)       /* the controller's pads as they are lit now, and the keys */
{
    int k;
    uint32_t show = weft_p[P_LT_KEYS] >= 2 ? lt_keys_show(plat_ms()) : 0u;
    (void)c;
    for (k = 0; k < NPAD; k++)
        cv_rrect(20 + (k % 8) * 26, 6 + (k / 8) * 24, 22, 20, 5, lk_rgb(lt_sent[k] == 0xFF ? lt_want[k] : lt_sent[k]));
    for (k = 0; k < NKEYS; k++) {        /* the keys: a dot each, bright where the show is */
        int lit = weft_p[P_LT_KEYS] > 0;
        cv_disc(16 + k * 8, 66, 2, show >> k & 1u ? C_SUN : lit ? C_DIM : C_LINE);
    }
}

static void draw_picture(void)
{
    const page_t *pg = &PAGES[ui.page];
    uint16_t c = fam_col();
    cv_begin(240, PIC_H, C_BG);
    switch (pg->pic) {
    case PIC_EXC: pic_exciter(c); break;
    case PIC_OBJA: pic_obja(c); break;
    case PIC_OBJB: pic_objb(c); break;
    case PIC_COUPLE: pic_couple(c); break;
    case PIC_SYM: pic_sym(c); break;
    case PIC_MIX: {
        static const int16_t P[5] = {P_OA_LVL, P_OB_LVL, P_CP_DIRECT, P_SY_AMT, P_X_BOW};
        bars(P, 5, c);
        break;
    }
    case PIC_FILT: pic_filter(c); break;
    case PIC_ENV: pic_env(pg->inst, c); break;
    case PIC_LFO: pic_lfo(pg->inst, c); break;
    case PIC_ARP: pic_arp(c); break;
    case PIC_SCALE: pic_scale(c); break;
    case PIC_FX: bars(pg->p, 4, c); break;
    case PIC_VOICE: pic_voice(c); break;
    case PIC_LIGHTS: pic_lights(c); break;
    case PIC_KIT: pic_kit(c); break;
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
    cv_begin(240, GRID_H, C_BG);
    for (k = 0; k < 8; k++) {
        int p = page_param((int)(pg - PAGES), k), lit = lit_ok && ui.touched == k;
        int32_t x = (k & 3) * 60, y = (k >> 2) * CELL_H, w = 58, h = CELL_H - 4;
        uint16_t bg = (k >> 2) == ui.row ? dim : C_BG;
        cv_rrect(x + 1, y + 2, w, h, 8, lit ? c : bg);
        int_text(k + 1, n);
        cv_text(x + w - 8, y + h - 14, &FONT_XS, n, lit ? C_BG : C_DIM);
        if (p == PX_CODE) {
            cv_text(x + 5, y + 6, &FONT_XS, "CODE", lit ? C_BG : C_GRAY);
            cv_text(x + 5, y + 24, &FONT_S, eng_code_ram ? "RAM" : "FLASH", lit ? C_BG : C_WHITE);
            continue;
        }
        if (p == PX_CPU) {
            int_text((int32_t)plat_cpu_pct(), t);
            text_cat(t, "%");
            cv_text(x + 5, y + 6, &FONT_XS, "LOAD", lit ? C_BG : C_GRAY);
            cv_text(x + 5, y + 24, &FONT_S, t, C_WHITE);
            continue;
        }
        if (p < 0) {
            cv_text(x + 5, y + 6, &FONT_XS, "-", C_DIM);
            continue;
        }
        param_text(p, weft_p[p], t, 1);
        cv_text(x + 5, y + 6, &FONT_XS, pname(p), lit ? C_BG : C_GRAY);
        cv_text(x + 5, y + 24, text_w(&FONT_S, t) > w - 8 ? &FONT_XS : &FONT_S, t, lit ? C_BG : C_WHITE);
        {                                /* the value as a bar along the foot */
            int32_t bw = (weft_p[p] - PI[p].lo) * (w - 22) / (PI[p].hi - PI[p].lo ? PI[p].hi - PI[p].lo : 1);
            cv_rect(x + 5, y + h - 7, w - 22, 1, lit ? C_BG : C_LINE);   /* a stem, its bud where the value is */
            cv_rect(x + 5, y + h - 8, bw, 2, lit ? C_BG : C_LEAF);
            flower(x + 5 + bw, y + h - 7, 7.0f, 5, (float)weft_p[p] * 0.05f, lit ? C_BG : c, lit ? c : C_SUN);
        }
    }
    cv_blit(0, GRID_Y);
}

void app_ui_init(void)
{
    int k;
    touch_on(1);
    pal[0] = RGB(84, 48, 86);            /* the garden's rules, empty things, labels, then the bright two */
    pal[1] = RGB(140, 100, 146);
    pal[2] = RGB(236, 196, 228);
    pal[3] = RGB(255, 170, 205);
    pal[4] = RGB(255, 226, 242);
    for (k = 0; k < NKEYS; k++)
        ui.key_note[k] = -1;
    lcd_fill(0, 0, 240, 240, C_BG);
    ui.redraw = 7;
}

/* the start, about seven seconds (a key, button or pad skips it): the garden wakes
 *   0.0  dusk: a hill rises, fireflies drift
 *   0.4  seven stems grow and sway, two leaves each
 *   1.5  the flowers open on them, one after another, with a little bounce, and keep turning
 *   2.4  a butterfly comes in and flutters about
 *   3.0  the name drops in a letter at a time, each letter a flower's colour, bouncing as it lands
 *   4.6  what it is and its version; petals start to fall
 *   6.2  the garden fades into the ground */
#define INTRO_MS 7000u
#define C_HILL RGB(40, 92, 52)
static uint32_t intro_at;
static uint16_t intro_mix(uint16_t c, uint16_t to, float f)   /* c toward `to` by 1 - f (f 1: c as it is) */
{
    int r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31, r2 = (to >> 11) & 31, g2 = (to >> 5) & 63, b2 = to & 31;
    f = fm_clampf(f, 0.0f, 1.0f);
    r = r2 + (int)((float)(r - r2) * f);
    g = g2 + (int)((float)(g - g2) * f);
    b = b2 + (int)((float)(b - b2) * f);
    return (uint16_t)(r << 11 | g << 5 | b);
}
static float ease_pop(float u)           /* 0 .. 1 with a springy overshoot */
{
    if (u <= 0.0f)
        return 0.0f;
    if (u >= 1.0f)
        return 1.0f;
    return 1.0f - fm_expf(-6.0f * u) * fm_cosf(9.0f * u);
}
static float hash1(uint32_t i)           /* 0..1, the same each time for i */
{
    i ^= i >> 15;
    i *= 0x2C1B3C6Du;
    i ^= i >> 12;
    i *= 0x297A2D39u;
    i ^= i >> 15;
    return (float)(i & 0xFFFFu) * (1.0f / 65535.0f);
}
static const char NAME_LC[] = "kristaemileelizabeth";
static void intro_band(int32_t y0, uint32_t ms)
{
    float t = (float)ms * 0.001f, fade = t > 6.2f ? 1.0f - (t - 6.2f) / 0.8f : 1.0f;
    float hill = ease_pop((t - 0.0f) / 1.0f);
    int k;
#define F(c) intro_mix((c), C_BG, fade)
    cv_begin(240, 120, C_BG);
    for (k = 0; k < 14; k++) {           /* fireflies */
        float fx = 240.0f * hash1(k * 3u + 1u) + 14.0f * fm_sinf(t * (0.7f + hash1(k)) + (float)k);
        float fy = 30.0f + 170.0f * hash1(k * 3u + 2u) + 10.0f * fm_sinf(t * 1.1f + (float)k * 2.0f);
        float glow = 0.5f + 0.5f * fm_sinf(t * 3.0f + (float)k * 1.7f);
        if (t * 3.0f > (float)k * 0.2f)
            cv_disc((int32_t)fx, (int32_t)fy - y0, glow > 0.6f ? 1 : 0, F(intro_mix(C_SUN, C_BG, glow)));
    }
    {                                    /* the hill, a soft curve along the foot */
        int32_t x;
        for (x = 0; x < 240; x += 2) {
            float top = 226.0f - 16.0f * hill * (0.6f + 0.4f * fm_sinf((float)x * 0.018f + 0.6f)) + (1.0f - hill) * 20.0f;
            cv_rect(x, (int32_t)top - y0, 2, 240, F(C_HILL));
        }
    }
    for (k = 0; k < 7; k++) {            /* stems, leaves, then the flowers on them */
        float grow = fm_clampf((t - 0.4f - 0.12f * (float)k) / 1.1f, 0.0f, 1.0f);
        float bx = 22.0f + (float)k * 32.7f, base = 222.0f, top = 128.0f + 26.0f * hash1(k + 40u);
        float sway = 5.0f * fm_sinf(t * 1.3f + (float)k), len = (base - top) * grow;
        float hx = bx + sway * grow, hy = base - len;
        int s;
        uint16_t bloom = BLOOM[k % 6];
        if (grow <= 0.0f)
            continue;
        for (s = 0; s < 10; s++) {       /* the stem, bending with the sway */
            float u0 = (float)s / 10.0f, u1 = (float)(s + 1) / 10.0f;
            cv_line((int32_t)(bx + sway * grow * u0 * u0), (int32_t)(base - len * u0) - y0,
                    (int32_t)(bx + sway * grow * u1 * u1), (int32_t)(base - len * u1) - y0, F(C_LEAF));
        }
        if (grow > 0.5f) {               /* two leaves */
            float lg = fm_clampf((grow - 0.5f) * 3.0f, 0.0f, 1.0f);
            int32_t ly = (int32_t)(base - len * 0.35f) - y0, ly2 = (int32_t)(base - len * 0.55f) - y0;
            int32_t lx = (int32_t)(bx + sway * grow * 0.12f), lx2 = (int32_t)(bx + sway * grow * 0.3f);
            cv_oval(lx + (int32_t)(5.0f * lg), ly - 1, (int32_t)(5.0f * lg), (int32_t)(2.0f * lg + 0.5f), F(C_LEAF));
            cv_oval(lx + (int32_t)(8.0f * lg), ly - 2, (int32_t)(2.0f * lg), (int32_t)(1.0f * lg + 0.5f), F(C_LEAF));
            cv_oval(lx2 - (int32_t)(5.0f * lg), ly2 - 1, (int32_t)(5.0f * lg), (int32_t)(2.0f * lg + 0.5f), F(C_LEAF));
            cv_oval(lx2 - (int32_t)(8.0f * lg), ly2 - 2, (int32_t)(2.0f * lg), (int32_t)(1.0f * lg + 0.5f), F(C_LEAF));
        }
        {                                /* the bloom */
            float open = ease_pop((t - 1.5f - 0.16f * (float)k) / 0.7f);
            float r = (11.0f + 4.0f * hash1(k + 9u)) * open;
            if (open > 0.0f)
                flower((int32_t)hx, (int32_t)hy - y0, r, 5 + (int)(k % 3), t * (k & 1 ? 0.6f : -0.5f) + (float)k,
                       F(bloom), F(k % 2 ? C_SUN : RGB(255, 240, 250)));
        }
    }
    if (t > 2.4f) {                      /* the butterfly: a loop round the garden, wings beating */
        float u = t - 2.4f, bx = 120.0f + 80.0f * fm_sinf(u * 0.9f), by = 92.0f + 26.0f * fm_sinf(u * 1.8f);
        float flap = fm_fabsf(fm_sinf(u * 16.0f));
        int32_t wx = (int32_t)(3.0f + 7.0f * flap), x = (int32_t)bx, y = (int32_t)by - y0;
        cv_oval(x - wx, y - 3, wx, 6, F(RGB(190, 130, 255)));
        cv_oval(x + wx, y - 3, wx, 6, F(RGB(190, 130, 255)));
        cv_oval(x - wx / 2 - 1, y + 4, wx / 2 + 1, 4, F(RGB(255, 150, 200)));
        cv_oval(x + wx / 2 + 1, y + 4, wx / 2 + 1, 4, F(RGB(255, 150, 200)));
        cv_rect(x, y - 6, 1, 13, F(RGB(70, 30, 60)));
    }
    if (t > 3.0f) {                      /* the name: each letter falls in and bounces */
        int32_t w = text_w(&FONT_M, NAME_LC), x = 120 - w / 2;
        int i;
        for (i = 0; NAME_LC[i]; i++) {
            char ch[2] = {NAME_LC[i], 0};
            float u = (t - 3.0f - 0.06f * (float)i) / 0.5f;
            if (u > 0.0f) {
                int32_t dy = (int32_t)((1.0f - ease_pop(u)) * -26.0f);
                cv_text(x, 26 + dy - y0, &FONT_M, ch, F(BLOOM[i % 6]));
            }
            x += text_w(&FONT_M, ch);
        }
    }
    if (t > 4.6f) {
        float a = fm_clampf((t - 4.6f) / 0.5f, 0.0f, 1.0f);
        cv_text(120 - text_w(&FONT_XS, APP_TAGLINE) / 2, 54 - y0, &FONT_XS, APP_TAGLINE,
                F(intro_mix(RGB(255, 220, 240), C_BG, a)));
        cv_text(232 - text_w(&FONT_XS, WEFT_VERSION), 6 - y0, &FONT_XS, WEFT_VERSION, F(intro_mix(C_DIM, C_BG, a)));
        for (k = 0; k < 18; k++) {       /* petals falling, rocking as they go */
            float st = 4.6f + 0.08f * (float)k, u = t - st;
            float px = 240.0f * hash1(k + 90u) + 10.0f * fm_sinf(u * 2.5f + (float)k), py = -6.0f + u * (40.0f + 30.0f * hash1(k + 7u));
            if (u > 0.0f)
                cv_oval((int32_t)px, (int32_t)py - y0, 2 + (int32_t)(1.5f * fm_fabsf(fm_sinf(u * 3.0f + (float)k))), 2,
                        F(BLOOM[k % 6]));
        }
    }
#undef F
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
        lt_force = 1;                    /* (the pads back from the start's show) */
        ui.redraw = 7;
        return 0;
    }
    intro_band(0, ms);
    cv_blit(0, 0);
    intro_band(120, ms);
    cv_blit(0, 120);
    return 1;
}
void app_splash(void)                    /* the boot screen: the name in a row of flower colours, two blooms */
{
    int i;
    int32_t x;
    cv_begin(240, 120, C_BG);
    cv_blit(0, 0);
    cv_blit(0, 120);
    cv_begin(240, 80, C_BG);
    x = 120 - text_w(&FONT_M, NAME_LC) / 2;
    for (i = 0; NAME_LC[i]; i++) {
        char ch[2] = {NAME_LC[i], 0};
        x = cv_text(x, 26, &FONT_M, ch, BLOOM[i % 6]);
    }
    flower(120, 10, 9.0f, 5, 0.3f, RGB(255, 95, 160), C_SUN);
    flower(96, 12, 5.0f, 5, 0.0f, RGB(190, 130, 255), C_SUN);
    flower(144, 12, 5.0f, 6, 0.5f, RGB(110, 200, 255), C_SUN);
    cv_text(120 - text_w(&FONT_XS, APP_TAGLINE) / 2, 58, &FONT_XS, APP_TAGLINE, RGB(255, 220, 240));
    cv_blit(0, 80);
}

void app_frame(void)
{
    uint32_t now = plat_ms();
    static uint32_t lit_until;
    static uint8_t was_pop;
    input();
    ann_tick(now);
    cpu_tick(now);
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
                   || ((pic == PIC_OBJA || pic == PIC_OBJB || pic == PIC_EXC || pic == PIC_ENV || pic == PIC_SYM)
                       && sounding());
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
    else if (!strcmp(what, "pk")) {      /* the loudest before the limiter (x1000), then afresh */
        extern float eng_pk;
        *got = (int)(eng_pk * 1000.0f);
        eng_pk = 0.0f;
    } else if (!strcmp(what, "voices"))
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
    else if (!strcmp(what, "sounding")) {   /* 1: the loudest since the last look is a healthy level (0.05 .. 1.5) */
        extern float eng_pk;
        *got = eng_pk > 0.05f && eng_pk < 1.5f;
        eng_pk = 0.0f;
    } else if (!strcmp(what, "pkreset")) {   /* 0, and the loudest forgotten */
        extern float eng_pk;
        *got = 0;
        eng_pk = 0.0f;
    } else if (!strcmp(what, "padcol")) /* the colour last sent to the shown module's pad (3: white) */
        *got = lt_sent[PAGES[ui.page].pad];
    else if (!strcmp(what, "kit"))       /* (0.3) the drum kit (0 off) */
        *got = weft_p[P_KIT];
    else if (!strcmp(what, "away"))      /* 1: the Launchkey is in the other unit's mode (this one quiet on it) */
        *got = mi_away;
    else if (!strcmp(what, "lights"))
        *got = ui.lights_page;
    else if ((p = param_named(what)) >= 0 && p < NPARAM)
        *got = weft_p[p];
    else
        return 0;
    return 1;
}
#endif
