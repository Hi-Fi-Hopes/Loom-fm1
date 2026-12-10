/* SPDX-License-Identifier: MPL-2.0 */
/* Resona: what the UI (app.c) and the engine (engine.c) share. The UI writes the sound's parameters; the engine (the
 * audio interrupt) reads them once a block. (Names starting weft_ are kept from Chapmania, whose code this grew from.) */
#pragma once
#include <stdint.h>

#define WEFT_SR 44100.0f
/* object A's models (modal: tuned modes, each a two-pole resonator) */
enum { MD_BAR, MD_MARIMBA, MD_XYLO, MD_BELL, MD_BOWL, MD_GLASS, MD_PLATE, MD_DRUM, MD_TINE, MD_REED, MD_KALIMBA,
       MD_STRING, MD_TUBE, MD_GONG, MD_CHIME, MD_HARMONIC, NMODEL };
/* object B's kinds (a waveguide: a delay line closed on itself) */
enum { WG_STRING, WG_TUBE, WG_BUZZ, NWG };
enum { RT_PARALLEL, RT_A_INTO_B, RT_B_INTO_A, NRT };   /* how the objects are joined */
#define NSYCHORD 10                      /* the sympathetic strings' chords */
#define NMODE 24                         /* object A's modes, at most */
#define NVOICE 8                 /* voices kept; VOICES (the VOICE page) sets how many play, 6 at the start */
#define NENV 4
#define NLFO 4

/* the sound's parameters, each an int8 in its own range (PI in app.c). The order is the store's: add at the end */
enum {
    /* the exciter: the mallet's strike, its contact noise, a steady bow / breath (noise), dust (random small hits) */
    P_X_STRIKE, P_X_HARD, P_X_CONTACT, P_X_BOW, P_X_COLOUR, P_X_SWELL, P_X_DUST, P_X_VELHARD,
    /* object A (modal) */
    P_OA_MODEL, P_OA_SEMI, P_OA_DECAY, P_OA_MATERIAL, P_OA_INHARM, P_OA_POS, P_OA_BRIGHT, P_OA_LVL,
    P_OA_FINE, P_OA_MODES, P_OA_SPREAD, P_OA_BEAT, P_OA_PICKUP, P_OA_KEYDEC,
    /* object B (waveguide) */
    P_OB_TYPE, P_OB_SEMI, P_OB_FINE, P_OB_DECAY, P_OB_DAMP, P_OB_POS, P_OB_CHAR, P_OB_LVL,
    /* the coupling: route, how much of the first feeds the second, the damper at release, the strike heard direct */
    P_CP_ROUTE, P_CP_FEED, P_CP_MUTE, P_CP_DIRECT,
    /* the sympathetic strings: the whole sound rings a chord of strings */
    P_SY_AMT, P_SY_CHORD, P_SY_DECAY, P_SY_DAMP,
    /* the mixer's own */
    P_MX_DRIVE, P_MX_SPREAD,
    /* the filter */
    P_F1_TYPE, P_F1_CUT, P_F1_RES, P_F1_ENV, P_F1_KEY, P_F1_LFO, P_F1_VEL,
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
    P_A_RATCH, P_A_CHANCE, P_A_LEN, P_A_VEL,
    P_CH_MODE, P_PH_MIX, P_PH_RATE, P_PH_DEPTH, P_PH_FB,
    P_DL_MODE, P_TP_WOW, P_TP_FLUT, P_TP_SAT,
    P_RV_SHIM, P_RV_PRE, P_RV_LOCUT,
    P_LO_BITS, P_LO_RATE, P_EQ_LOW, P_EQ_MID, P_EQ_FREQ, P_EQ_HIGH, P_WIDTH,
    /* the mod matrix: 8 slots of 4 (source, destination, amount, via: a second source that scales it) */
    P_MT, P_MT_END = P_MT + 4 * 8,
    /* the 8 macros: sources for the matrix */
    P_MAC = P_MT_END, P_MAC_END = P_MAC + 8,
    /* the VISUALS page: not the sound's (a preset leaves them as they are) */
    P_VIS_MODE = P_MAC_END, P_VIS_HUE, P_VIS_GAIN, P_VIS_SPEED,
    /* the light show: on the Launchkey's pads and the FM-1's keys */
    P_LT_MODE, P_LT_SPEED, P_LT_KEYS,
    /* MPE: the controller's setup, kept across presets like the visuals */
    P_MPE_ON, P_MPE_CHANS, P_MPE_RANGE,
    /* MIDI channels: the keys' (0 OMNI, 1-16) and the controller's; the keys' scale */
    P_MIDI_KEYS, P_MIDI_CTL, P_SC_MODE, P_SC_ROOT, P_SC_SCALE,
    P_KEEP_END,                          /* (P_VIS_MODE .. here: not the sound's) */
    /* the sound's own answer to pressure and slide (CC 74), per note with MPE */
    P_PRESS_DST = P_KEEP_END, P_PRESS_AMT, P_SLIDE_DST, P_SLIDE_AMT,
    /* (0.3) drum kits: a drum a key (the note's place in its octave), each its own object and a layer of tone and
     * noise (kick, snare, hats); OFF plays the sound as usual */
    P_KIT, P_KIT_TUNE, P_KIT_DECAY, P_KIT_SNAP, P_KIT_TONE, P_KIT_CRUNCH,
    NPARAM
};
/* an envelope's and an LFO's own parameters, from its base */
enum { E_DLY, E_ATK, E_HOLD, E_DEC, E_SUS, E_REL, E_DEST, E_AMT };
enum { L_SHAPE, L_RATE, L_DLY, L_FADE, L_KEY, L_PHASE, L_DEST, L_DEPTH };
/* a matrix slot's own parameters, and the matrix's sources */
#define NMT 8
#define NMAC 8
enum { MT_SRC, MT_DST, MT_AMT, MT_VIA };
/* the drum kits (P_KIT) */
enum { KIT_OFF, KIT_STUDIO, KIT_LOFI, KIT_HAND, NKIT };
/* the light show's modes (P_LT_MODE) */
enum { LT_OFF, LT_CHASE, LT_MARQUEE, LT_SLOTS, LT_JACKPOT, LT_RAINBOW, LT_SPARKLE, LT_PULSE, NLT };
enum { VIS_SCOPE, VIS_ORBIT, VIS_SPECTRUM, VIS_RINGS, VIS_WEAVE, VIS_STARS, NVIS };
enum { MS_NONE, MS_LFO1, MS_LFO2, MS_LFO3, MS_LFO4, MS_ENV1, MS_ENV2, MS_ENV3, MS_ENV4, MS_VEL, MS_KEY, MS_WHEEL,
       MS_PRESS, MS_BEND, MS_RAND, MS_MAC1, MS_SLIDE = MS_MAC1 + NMAC, NMS };

enum { F1_LP12, F1_LP24, F1_BP, F1_HP, F1_NOTCH, F1_LADDER, NF1 };
enum { LS_SINE, LS_TRI, LS_SAWUP, LS_SAWDN, LS_SQUARE, LS_SH, LS_DRIFT, NLS };
enum { VM_POLY, VM_MONO, VM_LEGATO, NVM };
enum { AM_UP, AM_DOWN, AM_UPDOWN, AM_ORDER, AM_RANDOM, AM_CHORD,      /* 0.1's six, then 0.2's */
       AM_DOWNUP, AM_UPDOWN2, AM_REVORDER, AM_WALK, AM_SHUFFLE, AM_CONVERGE, AM_DIVERGE, AM_PINKY, AM_THUMB,
       AM_SKIP, AM_CRAWL, AM_OCTECHO, AM_BASSCHORD, AM_RANDOCT, AM_STRUM, AM_SPIRAL, NAM };
enum { AV_KEY, AV_FIXED, AV_ACCENT, AV_RISE, AV_RANDOM, NAV };   /* the arp's velocities */
enum { CHM_CHORUS, CHM_ENSEMBLE, CHM_FLANGE, CHM_VIBRATO, NCHM };
enum { DLM_PING, DLM_STEREO, DLM_MONO, NDLM };
#define NARP_DIV 6                       /* 1/4 1/8 1/8T 1/16 1/16T 1/32 */
#define NDLY_DIV 8                       /* 1/16 1/8T 1/8 1/8D 1/4 1/4T 1/4D 1/2 */

/* where an envelope, an LFO or a matrix slot goes */
enum {
    D_NONE, D_PITCH, D_A_PITCH, D_B_PITCH, D_A_DECAY, D_A_BRIGHT, D_A_POS, D_A_INHARM, D_B_DECAY, D_B_DAMP,
    D_BOW, D_DUST, D_CUT1, D_RES1, D_LEVEL, D_PAN, D_A_LVL, D_B_LVL,
    D_RVMIX, D_DLMIX,                    /* the whole sound's: the reverb's and the delay's mix */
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
    volatile float pos[2];               /* objects A's and B's strike / pickup positions, 0..1 (modulation included) */
    volatile uint8_t arp_step;           /* bumped at each arpeggiated note */
    volatile uint8_t cap;                /* (0.13.4) the note limit the processor allows now */
    volatile uint8_t shed;               /* voices let go by the overload guard, since the start */
    volatile float since;                /* (0.12) seconds since the newest note started (the engine pictures) */
    volatile float vel;                  /* its velocity, 0..1 */
    volatile uint8_t note;               /* its note */
    volatile uint8_t notes_n;            /* bumped at each note's start (the light show) */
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
extern volatile float eng_ext_bpm;   /* MIDI clock's tempo while it comes; 0 none (app.c midi_in sets it) */
int eng_voices(void);                    /* voices sounding */
int eng_held(void);                      /* notes held (or latched) for the arpeggiator */
uint32_t eng_note_keys(int base, uint32_t *gated);   /* the sounding notes as the FM-1's keys' bits */
const char *eng_kit_drum(int kit, int k);   /* (0.3) the name of kit's drum k (0..11: C..B) */
/* the pictures: object A's modes as the newest voice plays them (ratio to the note, level 0..1), and names */
int eng_modes_view(float *ratio, float *level, int n);
float eng_model_ratio(int model, int k);   /* a model's mode k (before INHARM), for the pictures */
const char *eng_model_name(int m);
const char *eng_wg_name(int t);
const char *eng_sy_chord_name(int c);
