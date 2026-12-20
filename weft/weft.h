/* SPDX-License-Identifier: MPL-2.0 */
/* Weft: what the UI (app.c) and the engine (engine.c) share. The UI writes the sound's parameters; the engine (the audio
 * interrupt) reads them once a block. */
#pragma once
#include <stdint.h>

#define WEFT_SR 44100.0f
#define WEFT_TABLES 16           /* Loom's wavetables (../wavetables.h, tools/gen_tables.py) */
/* (0.9) engines: the oscillators' TABLE goes on past the wavetables */
enum { ENG_FM = WEFT_TABLES, ENG_PLUCK, ENG_RESO, ENG_SAW, ENG_PD, ENG_CHIP, ENG_CHORD, ENG_EP, ENG_ADD, ENG_VOX, ENG_KIT, ENG_WIND,
       ENG_U1, ENG_U2, ENG_U3, ENG_U4, ENG_X1, NOSCT = ENG_X1 + 8 };   /* (0.18) ENG_X1..: Chapmania's own tables (wt_extra.h) */
#define IS_USERW(t) ((t) >= ENG_U1 && (t) <= ENG_U4)
#define IS_MISC(t) ((t) >= ENG_SAW && (t) < ENG_U1)
#define NTABLES (WEFT_TABLES + 8)       /* (0.18) all the wavetables: Loom's 16, then ENG_X1.. */
int eng_tab_id(int i);                    /* (0.18) the i-th wavetable's TABLE value */   /* (0.16) USER 1-4: the player's own wavetables (eng_uw) */
#define NUSERW 4                         /* (0.16) user waves */
#define UW_H 16                          /* their harmonics */
/* each user wave: two frames (A at POSITION 0, B at 127), each harmonic's level 0..127; the UI edits, then calls
 * eng_uw_build(u) to draw the wave's table (in the pool, read like a wavetable) */
#define UW_F 4                          /* (0.18) frames a user wave (A-D; 0.16-0.17: 2) */
extern uint8_t eng_uw[NUSERW][UW_F][UW_H];
void eng_uw_build(int u);
void eng_uw_grab(int u, int f, int table, float pos);   /* a factory table's frame at pos, into user wave u frame f */
enum { NDRUM = 24 };
const char *eng_drum_name(int d);
float eng_res_ratio(float pos, int k);
float eng_chord_ratio(float pos, int k);
#define NCHORD 10                        /* CHORD's chords */
#define NPD 5                            /* PHASE's shapes */
#define NRATIO 18
#define NVOICE 8                 /* voices kept; VOICES (the VOICE page) sets how many play, 6 at the start */
#define NENV 4
#define NLFO 4

/* the sound's parameters, each an int8 in its own range (PI in app.c). The order is the store's: add at the end */
enum {
    /* the oscillators: 1 and 2 wavetables, 3 a simple shape */
    P_O1_TABLE, P_O1_POS, P_O1_SCAN, P_O1_SEMI, P_O1_FINE,
    P_O2_TABLE, P_O2_POS, P_O2_SCAN, P_O2_SEMI, P_O2_FINE,
    P_O3_WAVE, P_O3_SEMI, P_O3_FINE, P_NOISE_COL,
    /* the mutators: the phase of oscillator 1 and 2 bent before the table is read */
    P_M1_MODE, P_M1_AMT, P_M1_SRC,
    P_M2_MODE, P_M2_AMT, P_M2_SRC,
    /* the mixer */
    P_MX_O1, P_MX_O2, P_MX_O3, P_MX_NOISE, P_MX_RING, P_MX_DRIVE, P_MX_SPREAD, P_MX_ROUTE,
    /* the filters: 1 multimode, 2 after it (or beside it) */
    P_F1_TYPE, P_F1_CUT, P_F1_RES, P_F1_ENV, P_F1_KEY, P_F1_LFO, P_F1_VEL,
    P_F2_TYPE, P_F2_CUT, P_F2_RES, P_F2_ENV, P_F2_KEY,
    /* the amp (its envelope is ENV 1) */
    P_AMP_LVL, P_AMP_VEL, P_AMP_PAN,
    /* four envelopes, 8 each: delay attack hold decay sustain release, and where the envelope goes, how far */
    P_E1, P_E2 = P_E1 + 8, P_E3 = P_E2 + 8, P_E4 = P_E3 + 8,
    /* four LFOs, 8 each: shape rate delay fade key-sync phase dest depth */
    P_L1 = P_E4 + 8, P_L2 = P_L1 + 8, P_L3 = P_L2 + 8, P_L4 = P_L3 + 8,
    /* the voice */
    P_V_MODE = P_L4 + 8, P_V_GLIDE, P_V_BEND, P_V_DRIFT, P_V_VOICES, P_V_TRANS, P_V_TUNE,
    /* the arpeggiator */
    P_A_ON, P_A_MODE, P_A_DIV, P_A_OCT, P_A_GATE, P_A_TEMPO, P_A_LATCH, P_A_SWING,
    /* the effects: chorus, the tempo-synced delay, the reverb */
    P_CH_MIX, P_CH_RATE, P_CH_DEPTH,
    P_DL_MIX, P_DL_TIME, P_DL_FB, P_DL_TONE,
    P_RV_MIX, P_RV_SIZE, P_RV_TONE, P_RV_MOD, P_RV_FREEZE,
    /* (0.2, added at the end so older saves still load) the arpeggiator's second page */
    P_A_RATCH, P_A_CHANCE, P_A_LEN, P_A_VEL,
    /* more effects: chorus mode, phaser, delay mode, tape, shimmer, pre-delay, the reverb's low cut, lo-fi, EQ, width */
    P_CH_MODE, P_PH_MIX, P_PH_RATE, P_PH_DEPTH, P_PH_FB,
    P_DL_MODE, P_TP_WOW, P_TP_FLUT, P_TP_SAT,
    P_RV_SHIM, P_RV_PRE, P_RV_LOCUT,
    P_LO_BITS, P_LO_RATE, P_EQ_LOW, P_EQ_MID, P_EQ_FREQ, P_EQ_HIGH, P_WIDTH,
    /* (0.5) the mod matrix: 8 slots of 4 (source, destination, amount, via: a second source that scales it) */
    P_MT, P_MT_END = P_MT + 4 * 8,
    /* (0.5) the 8 macros: sources for the matrix */
    P_MAC = P_MT_END, P_MAC_END = P_MAC + 8,
    /* (0.6) the VISUALS page: not the sound's (a preset leaves them as they are) */
    P_VIS_MODE = P_MAC_END, P_VIS_HUE, P_VIS_GAIN, P_VIS_SPEED,
    /* (0.7) MPE: the controller's setup, kept across presets like the visuals */
    P_MPE_ON, P_MPE_CHANS, P_MPE_RANGE,
    P_KEEP_END,                          /* (P_VIS_MODE .. here: not the sound's) */
    /* (0.7) the sound's own answer to pressure and slide (CC 74), per note with MPE */
    P_PRESS_DST = P_KEEP_END, P_PRESS_AMT, P_SLIDE_DST, P_SLIDE_AMT,
    /* (0.9) the FM engine, each oscillator's: the modulator's ratio and its feedback (POSITION is the index) */
    P_O1_RATIO, P_O1_FB, P_O2_RATIO, P_O2_FB,
    /* (0.10) the other engines' own three, each oscillator's (their names change with the engine) */
    P_O1_E1, P_O1_E2, P_O1_E3, P_O2_E1, P_O2_E2, P_O2_E3,
    /* (0.19.9) the three insert FX slots, each TYPE, three knobs (A, B, C: named by the type) and MIX, in the 27 values
     * 0.13-0.19.7 gave the drum kit (taken out in 0.17): older saves' values there are reset to the defaults (slots
     * off) as they load. The last 12 are spare */
    P_FXS, P_FXS_END = P_FXS + 15, P_SPARE = P_FXS_END, P_SPARE_END = P_FXS + 27,
    /* (0.14) MIDI channels, kept across presets like the visuals: the keys' (0 OMNI, 1-16) and the controller's */
    P_MIDI_KEYS = P_SPARE_END, P_MIDI_CTL,
    /* (0.15) the keys' scale, kept across presets too: what the keys do with it, its root and the scale */
    P_SC_MODE, P_SC_ROOT, P_SC_SCALE,
    P_KEEP2_END,                         /* (P_MIDI_KEYS .. here: not the sound's) */
    /* (0.18) the sound's again: the reverb's type, the delay and reverb ducked under the playing, motion (tremolo,
     * auto-pan) */
    P_RV_TYPE = P_KEEP2_END, P_DUCK, P_MO_MODE, P_MO_RATE, P_MO_DEPTH,
    /* (0.19) the key lights (VISUALS page): not the sound's, like the visuals (IS_KEPT) */
    P_LIGHTS,
    NPARAM
};
/* an envelope's and an LFO's own parameters, from its base */
enum { E_DLY, E_ATK, E_HOLD, E_DEC, E_SUS, E_REL, E_DEST, E_AMT };
enum { L_SHAPE, L_RATE, L_DLY, L_FADE, L_KEY, L_PHASE, L_DEST, L_DEPTH };
/* a matrix slot's own parameters, and the matrix's sources */
#define NMT 8
#define NMAC 8
enum { MT_SRC, MT_DST, MT_AMT, MT_VIA };
enum { VIS_SCOPE, VIS_ORBIT, VIS_SPECTRUM, VIS_RINGS, VIS_WEAVE, VIS_STARS, NVIS };
enum { MS_NONE, MS_LFO1, MS_LFO2, MS_LFO3, MS_LFO4, MS_ENV1, MS_ENV2, MS_ENV3, MS_ENV4, MS_VEL, MS_KEY, MS_WHEEL,
       MS_PRESS, MS_BEND, MS_RAND, MS_MAC1, MS_SLIDE = MS_MAC1 + NMAC, NMS };

enum { MUT_OFF, MUT_SYNC, MUT_BEND, MUT_PWM, MUT_MIRROR, MUT_FM, MUT_FOLD, MUT_CRUSH, NMUT };
enum { MSRC_OTHER, MSRC_OSC3, NMSRC };          /* the FM mutator's source: the other wavetable, or oscillator 3 */
enum { O3_SINE, O3_TRI, O3_SAW, O3_SQUARE, NO3 };
enum { F1_LP12, F1_LP24, F1_BP, F1_HP, F1_NOTCH, F1_LADDER, NF1 };
enum { F2_OFF, F2_LP, F2_BP, F2_HP, NF2 };
enum { ROUTE_SERIES, ROUTE_PARALLEL, NROUTE };
enum { LS_SINE, LS_TRI, LS_SAWUP, LS_SAWDN, LS_SQUARE, LS_SH, LS_DRIFT, NLS };
enum { VM_POLY, VM_MONO, VM_LEGATO, NVM };
enum { AM_UP, AM_DOWN, AM_UPDOWN, AM_ORDER, AM_RANDOM, AM_CHORD,      /* 0.1's six, then 0.2's */
       AM_DOWNUP, AM_UPDOWN2, AM_REVORDER, AM_WALK, AM_SHUFFLE, AM_CONVERGE, AM_DIVERGE, AM_PINKY, AM_THUMB,
       AM_SKIP, AM_CRAWL, AM_OCTECHO, AM_BASSCHORD, AM_RANDOCT, AM_STRUM, AM_SPIRAL, NAM };
enum { AV_KEY, AV_FIXED, AV_ACCENT, AV_RISE, AV_RANDOM, NAV };   /* the arp's velocities */
enum { CHM_CHORUS, CHM_ENSEMBLE, CHM_FLANGE, CHM_VIBRATO, NCHM };
enum { DLM_PING, DLM_STEREO, DLM_MONO, DLM_DIFFUSE, DLM_WIDE, DLM_REVERSE, DLM_TAPE, DLM_DUB, NDLM };   /* (0.18 DIFFUSE,
                                                                     * WIDE; 0.19.9 REVERSE, TAPE, DUB) */
enum { RVT_HALL, RVT_ROOM, RVT_CHAMBER, RVT_PLATE, RVT_CATHEDRAL, RVT_CLOUD, RVT_BLOOM, RVT_DARK, RVT_INFINITE,
       RVT_SPRING, RVT_GATED, NRVT };     /* (0.19.9 SPRING, GATED) */
/* (0.19.9) the insert slots: a slot's values from P_FXS + 5 * slot, and its types */
#define NSLOT 3
enum { SL_TYPE, SL_A, SL_B, SL_C, SL_MIX, SL_N };
enum { SLT_OFF, SLT_LP, SLT_HP, SLT_WAH, SLT_DRIVE, SLT_FOLD, SLT_RING, SLT_SHIFT, SLT_COMP, SLT_RESO, SLT_SLICER,
       SLT_DOUBLER, NSLT };
enum { LT_PLAYED, LT_NOTES, LT_MARQUEE, LT_SPARKLE, LT_BOUNCE, LT_JACKPOT, NLT };   /* (0.19) key lights */
#define IS_KEPT(p) (((p) >= P_VIS_MODE && (p) < P_KEEP_END) || ((p) >= P_MIDI_KEYS && (p) < P_KEEP2_END) || (p) == P_LIGHTS)
enum { MOM_OFF, MOM_TREMOLO, MOM_PAN, MOM_PULSE, NMOM };   /* (0.18) motion */
#define NARP_DIV 6                       /* 1/4 1/8 1/8T 1/16 1/16T 1/32 */
#define NDLY_DIV 8                       /* 1/16 1/8T 1/8 1/8D 1/4 1/4T 1/4D 1/2 */

/* where an envelope or an LFO goes (phase 1's routing: one place each; the matrix comes later) */
enum {
    D_NONE, D_PITCH, D_O1_PITCH, D_O2_PITCH, D_O1_POS, D_O2_POS, D_MUT1, D_MUT2,
    D_CUT1, D_CUT2, D_RES1, D_NOISE, D_LEVEL, D_PAN,
    D_MIX1, D_MIX2, D_MIX3,              /* (0.5) the oscillators' levels */
    D_RVMIX, D_DLMIX,                    /* (0.5) the reverb's and the delay's mix: the whole sound's, from the LFOs,
                                          * the wheel, pressure, bend and the macros (a voice's own sources count 0) */
    ND
};

extern int8_t weft_p[NPARAM];            /* the sound, as the UI sets it */
extern uint32_t eng_t0;                 /* (0.14) the audio interrupt's start, for the note limit's timing */
extern int eng_two_cores;              /* (0.15.6) 1: the second core renders half the voices */
extern int eng_code_ram;               /* (0.13.3) the per-sample loops from RAM (1) or the flash (0): VOICE CODE */

/* what the engine shows the screen */
typedef struct {
    volatile float lfo[NLFO];            /* -1..1 */
    volatile float env[NENV];            /* the newest voice's envelopes, 0..1 */
    volatile float pos[2];               /* oscillator 1 and 2's positions sounding, 0..1 (modulation included) */
    volatile uint8_t arp_step;           /* bumped at each arpeggiated note */
    volatile uint8_t cap;                /* (0.13.4) the note limit the processor allows now */
    volatile uint8_t shed;               /* voices let go by the overload guard, since the start */
    volatile float since;                /* (0.12) seconds since the newest note started (the engine pictures) */
    volatile float vel;                  /* its velocity, 0..1 */
    volatile uint8_t note;               /* its note */
} weft_view_t;
extern weft_view_t weft_view;

#define SCOPE_N 1024u
extern int16_t weft_scope[SCOPE_N];      /* the output, mono, before MASTER */
extern volatile uint32_t weft_scope_w;

void eng_init(void);
void eng_render(int32_t *lr, uint32_t n, float gain);
void eng_note_on(int note, int vel);     /* from the UI (queued to the audio interrupt) */
void eng_note_off(int note);
void eng_panic(void);
void eng_overload(void);                 /* the render near its limit: the oldest voice let go now */
/* MIDI, from the audio interrupt only (app_render, before eng_render) */
void eng_isr_note_on(int note, int vel);
void eng_isr_note_on_ch(int note, int vel, int ch);   /* MPE: a member channel's note (ch 1..15, 0-based) */
void eng_isr_note_off_ch(int note, int ch);
void eng_isr_mpe_bend(int ch, int v14);  /* a member channel's own bend, pressure and slide */
void eng_isr_mpe_press(int ch, int v);
void eng_isr_mpe_slide(int ch, int v);
void eng_isr_slide(int v);               /* CC 74 outside MPE: the whole sound's slide */
void eng_isr_note_off(int note);
void eng_isr_bend(int v14);              /* 0..16383, 8192 = none */
void eng_isr_pressure(int v);            /* channel pressure, 0..127: the matrix's PRESSURE */
void eng_isr_poly_pressure(int note, int v);   /* a key's own pressure (poly aftertouch): its voices' PRESSURE */
void eng_isr_wheel(int v);               /* CC 1, 0..127: deepens LFO 1 */
void eng_isr_sustain(int on);
void eng_isr_all_off(void);
/* (0.19.9) the insert slots' knobs as the screen shows them: RESONATOR's chord and note, SLICER's rate (0 1/4 .. 5
 * 1/32), FREQ SHIFT's hertz */
const char *eng_slot_chord_name(int v);
int eng_slot_note(int v);
int eng_slot_div(int v);
float eng_slot_shift_hz(int v);
extern volatile float eng_ext_bpm;   /* MIDI clock's tempo while it comes; 0 none (app.c midi_in sets it) */
int eng_voices(void);                    /* voices sounding */
int eng_held(void);
uint32_t eng_note_keys(int base, uint32_t *gated);   /* (0.19) sounding notes as the FM-1's keys' bits */                      /* notes held (or latched) for the arpeggiator */
/* a single-cycle frame as the screen draws it: table t, position 0..1, mutator mode and amount 0..1; out[n] in -1..1 */
void eng_frame(int t, float pos, int mode, float amt, float *out, int n, int o);   /* o: oscillator 1 or 2 (0, 1) */
extern const float ENG_RATIO[NRATIO];
const char *eng_table_name(int t);
/* (0.17) Chapmania on wavetables: the engines taken out (their TABLE values kept, so saved sounds still load):
 * eng_sub(t) is t, or the wavetable that stands in for a removed engine */
int eng_sub(int t);
const char *eng_pd_name(int v);         /* PHASE's SHAPE, 0..127 */
const char *eng_chip_arp_name(int v);   /* CHIP's ARP, 0..127 */
const char *eng_chord_name(float pos);  /* CHORD's chord at a POSITION 0..1 */
