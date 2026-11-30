/* SPDX-License-Identifier: MPL-2.0 */
/* Loom: what the UI (app.c) and the engine (dsp.c) share: the sound's parameters, the patterns, the song, and the
 * engine's calls. The UI writes parameters and patterns; the engine (the audio interrupt) reads them. */
#pragma once
#include <stdint.h>

#define LOOM_SR 44100.0f
#define NSTEPS 16
#define NPATS 8
#define NTRK 5                  /* 0 synth, 1 kick, 2 snare, 3 hat, 4 perc */
#define NDRUM 4
#define NSONG 16
#define LOOM_TABLES 16           /* wavetables (tools/gen_tables.py) */
#define NDLY_DIV 8              /* delay times: 1/16 1/8T 1/8 1/8D 1/4 1/4T 1/4D 1/2 */
#define NVOICE 6                /* synth polyphony [guess: to be profiled on the FM-1] */

/* the sound's parameters, each an int8 in its own range (PARAM_INFO in app.c) */
enum {
    P_A_WAVE, P_A_POS, P_A_WARP, P_A_AMT,
    P_B_WAVE, P_B_POS, P_B_WARP, P_B_AMT,
    P_A_LVL, P_B_LVL, P_B_SEMI, P_B_FINE,
    P_SUB, P_NOISE, P_DRIVE, P_GLIDE,
    P_F_TYPE, P_CUTOFF, P_RES, P_F_ENV,
    P_AA, P_AD, P_AS, P_AR,
    P_FA, P_FD, P_FS, P_FR,
    P_L_RATE, P_L_SHAPE, P_L_DEST, P_L_DEPTH,
    P_CHORUS, P_DLY_MIX, P_DLY_TIME, P_DLY_FB,       /* the effects: chorus, the tempo-synced delay */
    P_REV_MIX, P_REV_SIZE, P_REV_TONE, P_DRIFT,      /* the reverb, and each voice's slow pitch drift */
    P_D0_TUNE, P_D0_DECAY, P_D0_TONE, P_D0_LVL,      /* kick, then snare, hat, perc: 4 each */
    P_D1_TUNE, P_D1_DECAY, P_D1_TONE, P_D1_LVL,
    P_D2_TUNE, P_D2_DECAY, P_D2_TONE, P_D2_LVL,
    P_D3_TUNE, P_D3_DECAY, P_D3_TONE, P_D3_LVL,
    NPARAM
};
enum { WARP_OFF, WARP_SYNC, WARP_BEND, WARP_PWM, WARP_MIRROR, WARP_FM, NWARP };
enum { FT_LP, FT_BP, FT_HP, NFT };
enum { LS_SINE, LS_TRI, LS_SAW, LS_SQUARE, LS_SH, NLS };
enum { LD_POS_A, LD_POS_B, LD_POS_AB, LD_CUTOFF, LD_PITCH, NLD };

typedef struct {
    uint8_t note;               /* MIDI note; 0 = no step */
    uint8_t vel;
    uint8_t lid[2];             /* parameter locks: param + 1 (0 = none) */
    int8_t lval[2];
} step_t;

typedef struct {
    step_t s[NTRK][NSTEPS];
    uint8_t len;                /* 1 .. 16 */
    uint8_t rsv[3];
} pattern_t;

typedef struct {
    uint8_t pat;                /* 0 .. NPATS-1 */
    uint8_t rep;                /* 1 .. 8 */
} slot_t;

typedef struct {
    uint32_t magic;
    uint8_t tempo;              /* 60 .. 200 bpm */
    uint8_t swing;              /* 0 .. 60 % */
    uint8_t song_len;           /* 1 .. NSONG */
    uint8_t mute;               /* bit per track */
    slot_t slot[NSONG];
} song_t;

extern int8_t loom_p[NPARAM];          /* the sound, as the UI sets it */
extern pattern_t loom_pat[NPATS];
extern song_t loom_song;

/* the transport (written by the engine, read by the UI) */
typedef struct {
    volatile uint8_t playing, song_mode;
    volatile uint8_t pat, next_pat;     /* pattern playing, and the one queued for the next bar */
    volatile uint8_t step;              /* step playing */
    volatile uint8_t slot, rep;         /* song mode: slot and its repeat */
    volatile uint32_t step_pos, step_len;   /* samples into the step, and its length */
    volatile int8_t rec_skip[NTRK];     /* a step just recorded live: not retriggered this pass (-1 none) */
    volatile uint32_t trig_flash[NTRK]; /* bumped at each trigger (the UI flashes the track) */
    volatile float lfo_out;             /* -1..1, for the screen */
    volatile float pos_a, pos_b;        /* the wavetable positions sounding, 0..1 (LFO included) */
} transport_t;
extern transport_t loom_tr;

/* the output, for the screen: the last SCOPE_N samples of each channel (-32767..32767, before MASTER), and the
 * index the engine writes next */
#define SCOPE_N 1024u
extern int16_t loom_scope_l[SCOPE_N], loom_scope_r[SCOPE_N];
extern volatile uint32_t loom_scope_w;

void eng_init(void);
void eng_render(int32_t *lr, uint32_t n, float gain);
void eng_note_on(int note, int vel);    /* the synth track, from the UI (queued to the audio interrupt) */
void eng_note_off(int note);
void eng_drum(int d, int vel);          /* a drum, now */
void eng_play(int on);                  /* start from step 1 / stop */
void eng_panic(void);
/* MIDI, from the audio interrupt only (app_render, before eng_render) */
void eng_isr_note_on(int note, int vel);
void eng_isr_note_off(int note);
void eng_isr_bend(int v14);             /* 0..16383, 8192 = none */
void eng_isr_sustain(int on);
void eng_isr_all_off(void);
void eng_isr_drum(int d, int vel);
int eng_voices(void);                   /* voices sounding (for tests) */
/* a voice's single-cycle frame as the screen draws it: table t, position 0..1, warp, amount 0..1; out[n] in -1..1 */
void eng_frame(int t, float pos, int warp, float amt, float *out, int n);
const char *eng_table_name(int t);
int eng_tables(void);
