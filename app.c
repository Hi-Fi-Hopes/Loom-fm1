/* SPDX-License-Identifier: MPL-2.0 */
/* Loom's UI: pages of four parameters on K1..K4, the step sequencer on the keys, patterns chained into a song.
 * Part of fm1-base's unity build, after the platform (gfx.c, announce.c, lib/touch.h in scope). The engine is dsp.c.
 *
 * Controls (v0.1):
 *   keys       play the synth, or the drums on the first four white keys (a drum track picked)
 *   SEQ        step mode: the 16 white keys are the steps of the track picked, the first five black keys pick the
 *              track. Hold a step and turn: SELECT its note, ALGO / K1..K4 lock that parameter on that step
 *   SEL        next track; held with black keys 1..5: that track; held with white keys 1..5: mute or unmute
 *   PLAY, REC  start / stop; record what is played into the pattern while playing
 *   SELECT     page; HOME the oscillators, FX the filter, delay, reverb in turn, ENV the envelopes, LFO
 *   EDIT       the visuals: ambient, scope, spectrum, then off again (a page button leaves them)
 *   ALGO       filter cutoff, always
 *   PRESET     the pattern (queued to the end of the bar while playing)
 *   GLO        song mode: the song's chain of patterns plays instead of one pattern
 *   ARP        copy the pattern to the next one and go there
 *   SAVE       keep everything
 *   OCT- OCT+  the octave */
#include "fastmath.h"
#include "loom.h"

/* ------------------------------------------------------------ the sound's parameters --- */
enum { K_NUM, K_SIGNED, K_WAVE, K_WARP, K_FTYPE, K_LSHAPE, K_LDEST, K_DTIME };
typedef struct {
    const char *name;
    int8_t lo, hi, def;
    uint8_t kind;
} pinfo_t;
static const pinfo_t PI[NPARAM] = {
    {"WAVE", 0, LOOM_TABLES - 1, 0, K_WAVE}, {"POS", 0, 127, 90, K_NUM}, {"WARP", 0, NWARP - 1, 0, K_WARP}, {"AMOUNT", 0, 127, 0, K_NUM},
    {"WAVE", 0, LOOM_TABLES - 1, 0, K_WAVE}, {"POS", 0, 127, 90, K_NUM}, {"WARP", 0, NWARP - 1, 0, K_WARP}, {"AMOUNT", 0, 127, 0, K_NUM},
    {"A LEVEL", 0, 127, 100, K_NUM}, {"B LEVEL", 0, 127, 70, K_NUM}, {"B SEMI", -24, 24, 0, K_SIGNED}, {"B FINE", -50, 50, 12, K_SIGNED},
    {"SUB", 0, 127, 30, K_NUM}, {"NOISE", 0, 127, 0, K_NUM}, {"DRIVE", 0, 127, 10, K_NUM}, {"GLIDE", 0, 127, 0, K_NUM},
    {"TYPE", 0, NFT - 1, FT_LP, K_FTYPE}, {"CUTOFF", 0, 127, 68, K_NUM}, {"RES", 0, 127, 40, K_NUM}, {"ENV AMT", -64, 63, 24, K_SIGNED},
    {"ATTACK", 0, 127, 2, K_NUM}, {"DECAY", 0, 127, 55, K_NUM}, {"SUSTAIN", 0, 127, 80, K_NUM}, {"RELEASE", 0, 127, 30, K_NUM},
    {"ATTACK", 0, 127, 0, K_NUM}, {"DECAY", 0, 127, 45, K_NUM}, {"SUSTAIN", 0, 127, 10, K_NUM}, {"RELEASE", 0, 127, 35, K_NUM},
    {"RATE", 0, 127, 40, K_NUM}, {"SHAPE", 0, NLS - 1, LS_TRI, K_LSHAPE}, {"DEST", 0, NLD - 1, LD_POS_A, K_LDEST}, {"DEPTH", 0, 127, 0, K_NUM},
    {"CHORUS", 0, 127, 0, K_NUM}, {"DELAY", 0, 127, 0, K_NUM}, {"TIME", 0, NDLY_DIV - 1, 4, K_DTIME}, {"FEEDBACK", 0, 127, 50, K_NUM},
    {"REVERB", 0, 127, 0, K_NUM}, {"SIZE", 0, 127, 70, K_NUM}, {"TONE", 0, 127, 70, K_NUM}, {"DRIFT", 0, 127, 0, K_NUM},
    {"TUNE", 0, 127, 40, K_NUM}, {"DECAY", 0, 127, 50, K_NUM}, {"TONE", 0, 127, 30, K_NUM}, {"LEVEL", 0, 127, 110, K_NUM},
    {"TUNE", 0, 127, 50, K_NUM}, {"DECAY", 0, 127, 40, K_NUM}, {"TONE", 0, 127, 60, K_NUM}, {"LEVEL", 0, 127, 90, K_NUM},
    {"TUNE", 0, 127, 60, K_NUM}, {"DECAY", 0, 127, 12, K_NUM}, {"TONE", 0, 127, 70, K_NUM}, {"LEVEL", 0, 127, 70, K_NUM},
    {"TUNE", 0, 127, 40, K_NUM}, {"DECAY", 0, 127, 30, K_NUM}, {"TONE", 0, 127, 50, K_NUM}, {"LEVEL", 0, 127, 60, K_NUM},
};
static const char *const WARP_NAME[NWARP] = {"OFF", "SYNC", "BEND", "PWM", "MIRROR", "FM"};
static const char *const FT_NAME[NFT] = {"LOW", "BAND", "HIGH"};
static const char *const LS_NAME[NLS] = {"SINE", "TRI", "SAW", "SQUARE", "S+H"};
static const char *const DT_NAME[NDLY_DIV] = {"1/16", "1/8T", "1/8", "1/8D", "1/4", "1/4T", "1/4D", "1/2"};
static const char *const LD_NAME[NLD] = {"POS A", "POS B", "POS A+B", "CUTOFF", "PITCH"};
static const char *const TRK_NAME[NTRK] = {"SYNTH", "KICK", "SNARE", "HAT", "PERC"};
static const char *const TRK_SHORT[NTRK] = {"SYN", "KIK", "SNR", "HAT", "PRC"};

/* the pages: four parameters each on K1..K4 (-1: a page of its own, below) */
enum { PG_OSC_A, PG_OSC_B, PG_MIX, PG_EXTRA, PG_FILTER, PG_AENV, PG_FENV, PG_LFO, PG_DELAY, PG_REVERB, PG_DRUM, PG_PATTERN, PG_SONG, NPAGE };
/* the visuals, over the pages (EDIT steps through them, and back to none) */
enum { VIS_OFF, VIS_AMBIENT, VIS_SCOPE, VIS_SPECTRUM, NVIS };
static const char *const VIS_NAME[NVIS] = {"OFF", "AMBIENT", "SCOPE", "SPECTRUM"};
static const char *const PG_NAME[NPAGE] = {"OSC A", "OSC B", "MIX", "SUB NOISE", "FILTER", "AMP ENV", "FILTER ENV",
                                           "LFO", "DELAY", "REVERB", "DRUM", "PATTERN", "SONG"};
static const int8_t PG_P[PG_DRUM][4] = {
    {P_A_WAVE, P_A_POS, P_A_WARP, P_A_AMT}, {P_B_WAVE, P_B_POS, P_B_WARP, P_B_AMT},
    {P_A_LVL, P_B_LVL, P_B_SEMI, P_B_FINE}, {P_SUB, P_NOISE, P_DRIVE, P_GLIDE},
    {P_F_TYPE, P_CUTOFF, P_RES, P_F_ENV}, {P_AA, P_AD, P_AS, P_AR}, {P_FA, P_FD, P_FS, P_FR},
    {P_L_RATE, P_L_SHAPE, P_L_DEST, P_L_DEPTH}, {P_CHORUS, P_DLY_MIX, P_DLY_TIME, P_DLY_FB},
    {P_REV_MIX, P_REV_SIZE, P_REV_TONE, P_DRIFT},
};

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
static void note_name(int note, char *b)
{
    static const char *const N[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    char o[12];
    b[0] = 0;
    text_cat(b, N[note % 12]);
    int_text(note / 12 - 1, o);
    text_cat(b, o);
}
static void param_text(int p, int v, char *b)
{
    b[0] = 0;
    switch (PI[p].kind) {
    case K_WAVE: text_cat(b, eng_table_name(v)); break;
    case K_WARP: text_cat(b, WARP_NAME[v % NWARP]); break;
    case K_FTYPE: text_cat(b, FT_NAME[v % NFT]); break;
    case K_LSHAPE: text_cat(b, LS_NAME[v % NLS]); break;
    case K_DTIME: text_cat(b, DT_NAME[v % NDLY_DIV]); break;
    case K_LDEST: text_cat(b, LD_NAME[v % NLD]); break;
    case K_SIGNED:
        if (v > 0)
            text_cat(b, "+");
        int_text(v, b + (v > 0));
        break;
    default: int_text(v, b); break;
    }
}


/* ------------------------------------------------------------ presets --- */
/* 128 slots of the synth's sound (the first NSYN parameters: the drums stay with the song), in 8 banks of 16. The
 * factory's sounds (presets.h, made by tools/presets.py) live in the firmware; a slot saved over is kept in one of two
 * store objects (64 slots each) and marked as the player's, so a later firmware's factory set still shows through the
 * slots never saved over */
#define NSYN P_D0_TUNE
#define NPRESET 128
#define NBANK 8
#define PRE_HALF 64
#define PRESET_MAGIC 0x4C4D5033u         /* "LMP3" */
#define PNAME 12                         /* a name: 11 characters at most */
typedef struct {
    char name[PNAME];
    int8_t p[NSYN];
} preset_t;
typedef struct {
    uint32_t magic;
    uint8_t mine[PRE_HALF / 8];          /* bit set: the slot holds the player's sound */
    preset_t slot[PRE_HALF];
} presets_t;
static presets_t presets[2];
_Static_assert(sizeof(presets_t) <= PLAT_STORE_MAX, "the presets fit an object");

#include "presets.h"                     /* FACTORY[NPRESET], BANK_NAME[NBANK] */

static const preset_t *preset_get(int i)
{
    const presets_t *h = &presets[i / PRE_HALF];
    int j = i % PRE_HALF;
    if (h->mine[j >> 3] >> (j & 7) & 1u)
        return &h->slot[j];
    return &FACTORY[i];
}

static void presets_load(void)
{
    int h;
    for (h = 0; h < 2; h++) {
        presets_t *x = &presets[h];
        if (plat_store_load(h ? OBJ_PRESETS_B : OBJ_PRESETS, x, sizeof *x) != (int)sizeof *x
            || x->magic != PRESET_MAGIC) {
            uint32_t k;
            for (k = 0; k < sizeof *x; k++)
                ((uint8_t *)x)[k] = 0;
            x->magic = PRESET_MAGIC;
        }
    }
}

/* ------------------------------------------------------------ state --- */
#define SOUND_MAGIC 0x4C4D5333u          /* "LMS3" */
#define SONG_MAGIC 0x4C4D4732u           /* "LMG2": the locks name parameters, renumbered in 0.4 */
typedef struct {
    uint32_t magic;
    int8_t p[NPARAM];
    uint8_t preset, preset_edited;
} sound_rec_t;

static struct {
    int page, track, octave;
    uint8_t step_mode, rec, dirty;
    int held_step;                       /* step mode: the step held (-1 none) */
    uint8_t held_turned, held_was_set;
    uint8_t sel_used;                    /* SEL held and used with a key (no next-track on release) */
    uint8_t save_used;                   /* SAVE held and used with a key (no save-all on release) */
    int preset;                          /* the preset loaded last */
    uint8_t preset_edited;               /* its sound changed since */
    int last_note;                       /* new steps take the last note played */
    int touched;                         /* the K cell turned last (0..3), lit a moment; 4 = ALGO */
    uint32_t touched_at;
    char msg[2][24];
    uint32_t msg_until;
    uint32_t keys, btn;
    int8_t key_note[NKEYS];              /* the note each held key started (an octave change between down and up) */
    uint8_t redraw;                      /* bits: 1 header, 2 view, 4 params, 8 steps */
    uint8_t last_step, last_pat, last_play;
    uint32_t view_at;
    uint8_t visual;                      /* VIS_*: shown instead of the page's picture */
    int pop_p;                           /* the parameter turned last, for the pop-up (-1 none) */
    uint32_t pop_at;
} ui;

static uint8_t amb_fresh = 1;            /* the ambient screen just switched on (its trails start clean) */

static void sound_defaults(void)
{
    int i;
    for (i = 0; i < NPARAM; i++)
        loom_p[i] = PI[i].def;
    for (i = 0; i < NSYN; i++)           /* the synth: the first factory preset */
        loom_p[i] = FACTORY[0].p[i];
}

static void put(int pat, int t, int s, int note, int vel)
{
    step_t *x = &loom_pat[pat].s[t][s];
    x->note = (uint8_t)note;
    x->vel = (uint8_t)vel;
}

static void song_defaults(void)          /* a demo: two patterns, chained A A B B */
{
    static const int8_t BASS1[16] = {36, 0, 36, 48, 0, 36, 0, 46, 36, 0, 36, 48, 0, 43, 0, 41};
    static const int8_t BASS2[16] = {41, 0, 41, 53, 0, 41, 0, 51, 39, 0, 39, 51, 0, 46, 0, 43};
    int p, s;
    for (p = 0; p < NPATS; p++) {
        for (s = 0; s < NTRK * NSTEPS; s++)
            loom_pat[p].s[s / NSTEPS][s % NSTEPS] = (step_t){0, 0, {0, 0}, {0, 0}};
        loom_pat[p].len = NSTEPS;
    }
    for (p = 0; p < 2; p++)
        for (s = 0; s < NSTEPS; s++) {
            int b = p ? BASS2[s] : BASS1[s];
            if (b)
                put(p, 0, s, b + 12, s % 4 == 0 ? 120 : 90);
            if (s % 4 == 0)
                put(p, 1, s, 60, 120);
            if (s == 4 || s == 12)
                put(p, 2, s, 60, 110);
            if (s % 2 == 0 && s % 4 != 0)
                put(p, 3, s, 60, 90);
            if (p == 1 && (s == 3 || s == 11 || s == 14))
                put(p, 4, s, 60, 80);
        }
    /* a lock or two to show them: the second pattern opens the filter on its last bass notes */
    loom_pat[1].s[0][13].lid[0] = P_CUTOFF + 1;
    loom_pat[1].s[0][13].lval[0] = 100;
    loom_pat[1].s[0][15].lid[0] = P_A_POS + 1;
    loom_pat[1].s[0][15].lval[0] = 20;
    loom_song.magic = SONG_MAGIC;
    loom_song.tempo = 120;
    loom_song.swing = 0;
    loom_song.song_len = 2;
    loom_song.mute = 0;
    for (s = 0; s < NSONG; s++)
        loom_song.slot[s] = (slot_t){(uint8_t)(s < 2 ? s : 0), 2};
}

static void load_all(void)
{
    sound_rec_t r;
    int i, ok;
    if (plat_store_load(OBJ_SOUND, &r, sizeof r) == (int)sizeof r && r.magic == SOUND_MAGIC) {
        for (i = 0; i < NPARAM; i++)
            loom_p[i] = (int8_t)clamp(r.p[i], PI[i].lo, PI[i].hi);
        ui.preset = r.preset % NPRESET;
        ui.preset_edited = r.preset_edited & 1u;
    } else {
        sound_defaults();
    }
    ok = plat_store_load(OBJ_SONG, &loom_song, sizeof loom_song) == (int)sizeof loom_song && loom_song.magic == SONG_MAGIC
         && plat_store_load(OBJ_PATS_A, &loom_pat[0], sizeof(pattern_t) * NPATS / 2) == (int)(sizeof(pattern_t) * NPATS / 2)
         && plat_store_load(OBJ_PATS_B, &loom_pat[NPATS / 2], sizeof(pattern_t) * NPATS / 2)
                == (int)(sizeof(pattern_t) * NPATS / 2);
    if (!ok)
        song_defaults();
    loom_song.tempo = (uint8_t)clamp(loom_song.tempo, 60, 200);
    loom_song.song_len = (uint8_t)clamp(loom_song.song_len, 1, NSONG);
}

static int save_all(void)
{
    sound_rec_t r;
    int i;
    r.magic = SOUND_MAGIC;
    for (i = 0; i < NPARAM; i++)
        r.p[i] = loom_p[i];
    r.preset = (uint8_t)ui.preset;
    r.preset_edited = ui.preset_edited;
    return plat_store_save(OBJ_SOUND, &r, sizeof r) | plat_store_save(OBJ_SONG, &loom_song, sizeof loom_song)
           | plat_store_save(OBJ_PATS_A, &loom_pat[0], sizeof(pattern_t) * NPATS / 2)
           | plat_store_save(OBJ_PATS_B, &loom_pat[NPATS / 2], sizeof(pattern_t) * NPATS / 2);
}

_Static_assert(sizeof(pattern_t) * NPATS / 2 <= PLAT_STORE_MAX, "four patterns fit an object");

/* ------------------------------------------------------------ the platform's calls --- */
/* MIDI. Two layers (docs: the Launchkey guide in README.md):
 *   the panel, on channel 16: every control of the FM-1 but MASTER, so a controller can drive the whole UI
 *     notes 0-13      the buttons FX SEL ENV LFO EDIT GLO HOME SAVE ARP SEQ PLAY REC OCT- OCT+ (held while held)
 *     notes 14, 15    the preset before / after
 *     notes 36-62     the FM-1's 27 keys, as pressed on the panel (steps, SEL and SAVE combinations)
 *     notes 70-73     kick, snare, hat, perc
 *     CC 20-26        SELECT, PRESETS, ALGORITHM, KNOB 1-4: absolute values, turned by how far each one moves
 *     CC 30-85        each sound parameter directly (loom.h order: P_A_WAVE = CC 30 .. P_D3_LVL = CC 85)
 *   the keyboard, any other channel: notes play the synth (recorded with REC), CC 1 the LFO depth, CC 64 sustain,
 *     pitch bend +-2 semitones
 *   any channel: program change = preset 1-128, CC 120 / 123 all notes off, Start / Continue / Stop the transport.
 * The audio interrupt reads MIDI (app_render); what the UI must do is handed to the main loop through these: */
#define MIDI_PANEL_CH 15u
#define MI_CC_ENC 20u
#define MI_CC_PARAM 30u
static volatile uint32_t mi_btn, mi_keys;               /* held now */
static volatile uint8_t mi_btn_n[NB], mi_key_n[NKEYS];  /* presses counted (a tap between two looks still counts) */
static uint8_t mi_btn_seen[NB], mi_key_seen[NKEYS];
static volatile uint8_t mi_vel[NKEYS];
static volatile int32_t mi_enc[NE];                    /* turns counted */
static int32_t mi_enc_seen[NE];
static uint8_t mi_abs[NE] = {255, 255, 255, 255, 255, 255, 255};   /* the last absolute value (255: none yet) */
static volatile int8_t mi_pval[NPARAM];
static volatile uint8_t mi_pnew[NPARAM];                 /* parameters set by CC, not yet applied */
static volatile int32_t mi_pc_n, mi_pc;                 /* program changes */
static int32_t mi_pc_seen;
static volatile int32_t mi_pstep;                       /* notes 14 / 15 */
static int32_t mi_pstep_seen;
static volatile uint32_t mi_tr_n, mi_tr_on;             /* Start / Stop */
static uint32_t mi_tr_seen;
static volatile uint32_t mi_rec_head;                   /* notes to record: track << 16 | note << 8 | vel */
static uint32_t mi_rec_tail, mi_rec_q[32];
static volatile uint8_t mi_lfo_depth = 255;             /* CC 1 (255: none waiting) */
static const uint8_t MI_ENC_OF_CC[7] = {EN_SELECT, EN_PRESET, EN_ALGO, EN_K1, EN_K2, EN_K3, EN_K4};

static void mi_record(uint32_t t, uint32_t note, uint32_t vel)
{
    uint32_t h = mi_rec_head;
    if (h - mi_rec_tail >= 32u)
        return;
    mi_rec_q[h & 31u] = t << 16 | (note & 127u) << 8 | (vel & 127u);
    mi_rec_head = h + 1u;
}

static void midi_panel(uint32_t st, uint32_t d1, uint32_t d2)
{
    uint32_t ty = st & 0xF0u;
    int on = ty == 0x90u && d2;
    if (ty == 0x90u || ty == 0x80u) {
        if (d1 < NB) {
            if (on) {
                mi_btn |= 1u << d1;
                mi_btn_n[d1]++;
            } else {
                mi_btn &= ~(1u << d1);
            }
        } else if (d1 == 14u || d1 == 15u) {
            if (on)
                mi_pstep += d1 == 15u ? 1 : -1;
        } else if (d1 >= 36u && d1 < 36u + NKEYS) {
            uint32_t k = d1 - 36u;
            if (on) {
                mi_vel[k] = (uint8_t)d2;
                mi_keys |= 1u << k;
                mi_key_n[k]++;
            } else {
                mi_keys &= ~(1u << k);
            }
        } else if (d1 >= 70u && d1 < 70u + NDRUM && on) {
            eng_isr_drum((int)(d1 - 70u), (int)d2);
            mi_record(1u + d1 - 70u, 60u, d2);
        }
    } else if (ty == 0xB0u) {
        if (d1 >= MI_CC_ENC && d1 < MI_CC_ENC + 7u) {
            uint32_t e = MI_ENC_OF_CC[d1 - MI_CC_ENC];
            if (mi_abs[e] != 255u)
                mi_enc[e] += (int32_t)d2 - (int32_t)mi_abs[e];
            mi_abs[e] = (uint8_t)d2;
        } else if (d1 >= MI_CC_PARAM && d1 < MI_CC_PARAM + NPARAM) {
            uint32_t p = d1 - MI_CC_PARAM;
            mi_pval[p] = (int8_t)(PI[p].lo + ((int32_t)d2 * (PI[p].hi - PI[p].lo) + 63) / 127);
            mi_pnew[p] = 1u;
        }
    }
}

static void midi_in(void)                /* the audio interrupt, before the engine */
{
    uint32_t pkt;
    int port;
    while (plat_midi_in(&pkt, &port)) {
        uint32_t st = (pkt >> 8) & 0xFFu, d1 = (pkt >> 16) & 0x7Fu, d2 = (pkt >> 24) & 0x7Fu, ty = st & 0xF0u;
        if (st == 0xFAu || st == 0xFBu || st == 0xFCu) {   /* Start, Continue, Stop */
            mi_tr_on = st != 0xFCu;
            mi_tr_n++;
            continue;
        }
        if (st >= 0xF0u || !(st & 0x80u))
            continue;
        if (ty == 0xC0u) {               /* program change: the preset, from any channel */
            mi_pc = (int32_t)d1;
            mi_pc_n++;
            continue;
        }
        if (ty == 0xB0u && (d1 == 120u || d1 == 123u)) {
            eng_isr_all_off();
            continue;
        }
        if ((st & 0x0Fu) == MIDI_PANEL_CH) {
            midi_panel(st, d1, d2);
            continue;
        }
        if (ty == 0x90u && d2) {         /* the keyboard */
            eng_isr_note_on((int)d1, (int)d2);
            mi_record(0u, d1, d2);
        } else if (ty == 0x80u || ty == 0x90u) {
            eng_isr_note_off((int)d1);
        } else if (ty == 0xE0u) {
            eng_isr_bend((int)(d1 | d2 << 7));
        } else if (ty == 0xB0u && d1 == 64u) {
            eng_isr_sustain(d2 >= 64u);
        } else if (ty == 0xB0u && d1 == 1u) {
            mi_lfo_depth = (uint8_t)d2;
        }
    }
}

void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    midi_in();
    eng_render(lr, n, (float)master_q12 / 4096.0f * 8300000.0f);
}

void app_panic(void) { eng_panic(); }

void app_init(void)
{
    load_all();
    presets_load();
    eng_init();
    ui.held_step = -1;
    ui.last_note = 60;
    ui.touched = -1;
    ui.pop_p = -1;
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
static pattern_t *cur_pat(void) { return &loom_pat[loom_tr.next_pat % NPATS]; }   /* the one being edited */

static int page_param(int k)             /* K1..K4 on this page: a parameter, or -1 */
{
    if (ui.page < PG_DRUM)
        return PG_P[ui.page][k];
    if (ui.page == PG_DRUM)
        return P_D0_TUNE + 4 * (ui.track > 0 ? ui.track - 1 : 0) + k;

    return -1;
}

static void lock_turn(int p, int e)      /* the held step: a lock on p, turned by e */
{
    step_t *s = &cur_pat()->s[ui.track][ui.held_step];
    int i, slot = -1, v;
    char t[16];
    for (i = 0; i < 2; i++)
        if (s->lid[i] == p + 1)
            slot = i;
    if (slot < 0)
        for (i = 0; i < 2 && slot < 0; i++)
            if (!s->lid[i])
                slot = i;
    if (slot < 0) {
        slot = 1;
        s->lid[1] = 0;
    }
    v = s->lid[slot] ? s->lval[slot] : loom_p[p];
    v = clamp(v + e, PI[p].lo, PI[p].hi);
    s->lid[slot] = (uint8_t)(p + 1);
    s->lval[slot] = (int8_t)v;
    ui.held_turned = 1;
    ui.dirty = 1;
    ui.pop_p = p;
    ui.pop_at = plat_ms();
    param_text(p, v, t);
    app_say("LOCK", t);
    ui.redraw |= 10;
}

static void param_turn(int p, int e)
{
    int v = clamp(loom_p[p] + e, PI[p].lo, PI[p].hi);
    if (v == loom_p[p])
        return;
    loom_p[p] = (int8_t)v;
    ui.dirty = 1;
    ui.pop_p = p;
    ui.pop_at = plat_ms();
    if (p < NSYN)
        ui.preset_edited = 1;
    ui.redraw |= 7;
}

static int song_sel;                     /* the song page's slot */

static int accel(int e, int range) { return range > 40 && (e > 1 || e < -1) ? e * 2 : e; }

static void page_turn(int k, int e)      /* K1..K4 */
{
    int p = page_param(k);
    ui.touched = k;
    ui.touched_at = plat_ms();
    ui.redraw |= 4;
    if (p >= 0) {
        e = accel(e, PI[p].hi - PI[p].lo);
        if (ui.held_step >= 0)
            lock_turn(p, e);
        else
            param_turn(p, e);
        return;
    }
    if (ui.page == PG_PATTERN) {
        pattern_t *pt = cur_pat();
        if (k == 0)
            loom_tr.next_pat = (uint8_t)clamp(loom_tr.next_pat + e, 0, NPATS - 1);
        else if (k == 1)
            pt->len = (uint8_t)clamp(pt->len + e, 1, NSTEPS);
        else if (k == 2)
            loom_song.tempo = (uint8_t)clamp(loom_song.tempo + e, 60, 200);
        else
            loom_song.swing = (uint8_t)clamp(loom_song.swing + e, 0, 60);
    } else if (ui.page == PG_SONG) {
        int slot = song_sel;
        if (k == 0)
            slot = clamp(slot + e, 0, loom_song.song_len - 1);
        else if (k == 1)
            loom_song.slot[slot].pat = (uint8_t)clamp(loom_song.slot[slot].pat + e, 0, NPATS - 1);
        else if (k == 2)
            loom_song.slot[slot].rep = (uint8_t)clamp(loom_song.slot[slot].rep + e, 1, 8);
        else
            loom_song.song_len = (uint8_t)clamp(loom_song.song_len + e, 1, NSONG);
        song_sel = slot;
    }
    ui.dirty = 1;
    ui.redraw |= 15;
}

static void preset_title(int i, char *t)  /* "PADS 1 3": the bank and the slot in it */
{
    t[0] = 0;
    text_cat(t, BANK_NAME[i / 16]);
    text_cat(t, " ");
    int_text(i % 16 + 1, t + text_len(t));
}

static void preset_recall(int i)
{
    int k;
    char t[20];
    const preset_t *x;
    ui.preset = clamp(i, 0, NPRESET - 1);
    x = preset_get(ui.preset);
    for (k = 0; k < NSYN; k++)
        loom_p[k] = (int8_t)clamp(x->p[k], PI[k].lo, PI[k].hi);
    ui.preset_edited = 0;
    ui.dirty = 1;
    preset_title(ui.preset, t);
    app_say(t, x->name);
    ui.redraw |= 15;
}

/* SAVE held, a white key: the sound into that slot of the bank shown, kept at once */
static void preset_store(int w)
{
    int k, i = ui.preset / 16 * 16 + w, j = i % PRE_HALF;
    presets_t *h = &presets[i / PRE_HALF];
    preset_t *x = &h->slot[j];
    char t[20];
    for (k = 0; k < NSYN; k++)
        x->p[k] = loom_p[k];
    if (i != ui.preset) {                /* a new slot takes the name of the sound it came from, numbered */
        const char *from = preset_get(ui.preset)->name;
        char n[PNAME];
        for (k = 0; k < 8 && from[k]; k++)
            n[k] = from[k];
        n[k++] = ' ';
        int_text(i % 16 + 1, n + k);
        for (k = 0; k < PNAME; k++)
            x->name[k] = n[k];
        x->name[PNAME - 1] = 0;
    } else if (!(h->mine[j >> 3] >> (j & 7) & 1u)) {
        for (k = 0; k < PNAME; k++)
            x->name[k] = FACTORY[i].name[k];
    }
    h->mine[j >> 3] |= (uint8_t)(1u << (j & 7));
    ui.preset = i;
    ui.preset_edited = 0;
    preset_title(i, t);
    app_say(plat_store_save(i / PRE_HALF ? OBJ_PRESETS_B : OBJ_PRESETS, h, sizeof *h) == 0 ? "STORED" : "STORE FAILED",
            t);
    ui.redraw |= 15;
}

static void set_page(int pg)
{
    ui.page = (pg % NPAGE + NPAGE) % NPAGE;
    ui.touched = -1;
    ui.visual = VIS_OFF;                 /* (going to a page: to edit it) */
    app_say("PAGE", PG_NAME[ui.page]);
    ui.redraw |= 15;
}

static void set_track(int t)
{
    ui.track = (t % NTRK + NTRK) % NTRK;
    if (ui.track > 0 && ui.page < PG_DRUM)
        ui.page = PG_DRUM;               /* a drum: its page */
    else if (ui.track == 0 && ui.page == PG_DRUM)
        ui.page = PG_OSC_A;
    app_say("TRACK", TRK_NAME[ui.track]);
    ui.redraw |= 15;
}

static void step_press(int s)            /* step mode: a white key down */
{
    step_t *x = &cur_pat()->s[ui.track][s];
    ui.held_step = s;
    ui.held_turned = 0;
    ui.held_was_set = x->note != 0;
    if (!x->note) {                      /* a new step: the last note played */
        x->note = (uint8_t)(ui.track == 0 ? ui.last_note : 60);
        x->vel = 100;
        x->lid[0] = x->lid[1] = 0;
        ui.dirty = 1;
    }
    if (ui.track == 0)
        eng_note_on(x->note, 100);
    else
        eng_drum(ui.track - 1, 100);
    ui.redraw |= 8;
}

static void step_release(int s)
{
    step_t *x = &cur_pat()->s[ui.track][s];
    if (ui.track == 0)
        eng_note_off(x->note);
    if (ui.held_was_set && !ui.held_turned) {   /* a set step tapped: cleared */
        x->note = 0;
        x->lid[0] = x->lid[1] = 0;
        ui.dirty = 1;
    }
    ui.held_step = -1;
    ui.redraw |= 8;
}

static void record(int t, int note, int vel)    /* REC while playing: onto the nearest step */
{
    int st = loom_tr.step, len = cur_pat()->len;
    step_t *x;
    if (loom_tr.step_pos > loom_tr.step_len / 2u)
        st = (st + 1) % (len ? len : NSTEPS);
    else
        loom_tr.rec_skip[t] = -1;        /* (already past its trigger: nothing to skip) */
    if (st != loom_tr.step)
        loom_tr.rec_skip[t] = (int8_t)st;
    x = &loom_pat[loom_tr.pat % NPATS].s[t][st];
    x->note = (uint8_t)note;
    x->vel = (uint8_t)vel;
    ui.dirty = 1;
    ui.redraw |= 8;
}

static const uint8_t WK[16] = PLAT_WHITE_KEYS, BK[11] = PLAT_BLACK_KEYS;
static int white_index(uint32_t k)
{
    int i;
    for (i = 0; i < 16; i++)
        if (WK[i] == k)
            return i;
    return -1;
}
static int black_index(uint32_t k)
{
    int i;
    for (i = 0; i < 11; i++)
        if (BK[i] == k)
            return i;
    return -1;
}

static void key_down(uint32_t k, int vel)
{
    int w = white_index(k), b = black_index(k), note;
    if (ui.btn >> B_SAVE & 1u) {         /* SAVE held: a white key stores the sound in that preset slot */
        if (w >= 0)
            preset_store(w);
        ui.save_used = 1;
        return;
    }
    if (ui.btn >> B_SEL & 1u) {          /* SEL held: white keys 1..5 mute */
        if (w >= 0 && w < NTRK) {
            loom_song.mute ^= (uint8_t)(1u << w);
            app_say(TRK_NAME[w], loom_song.mute >> w & 1u ? "MUTED" : "ON");
            ui.sel_used = 1;
            ui.dirty = 1;
        } else if (b >= 0 && b < NTRK) {   /* and black keys 1..5 pick the track */
            set_track(b);
            ui.sel_used = 1;
        }
        return;
    }
    if (ui.step_mode) {
        if (w >= 0 && ui.held_step < 0)
            step_press(w);
        else if (b >= 0 && b < NTRK)
            set_track(b);
        return;
    }
    if (ui.track == 0) {
        note = clamp(53 + (int)k + 12 * ui.octave, 0, 127);
        ui.key_note[k] = (int8_t)note;
        ui.last_note = note;
        eng_note_on(note, vel);
        if (ui.rec && loom_tr.playing)
            record(0, note, vel);
        ui.redraw |= 1;
    } else if (w >= 0 && w < NDRUM) {
        eng_drum(w, vel);
        if (ui.rec && loom_tr.playing)
            record(1 + w, 60, vel);
    }
}

static void key_up(uint32_t k)
{
    int w = white_index(k);
    if (ui.step_mode) {
        if (w >= 0 && w == ui.held_step)
            step_release(w);
        return;
    }
    if (ui.track == 0 && ui.key_note[k] >= 0) {
        eng_note_off(ui.key_note[k]);
        ui.key_note[k] = -1;
    }
}

static void button(int b)
{
    /* (B_SAVE + 100: SAVE let go without a key: everything saved) */
    char t[16];
    switch (b) {
    case B_PLAY:
        eng_play(!loom_tr.playing);
        break;
    case B_REC:
        ui.rec ^= 1u;
        app_say("RECORD", ui.rec ? "ON" : "OFF");
        break;
    case B_SEQ:
        ui.step_mode ^= 1u;
        if (ui.held_step >= 0)
            step_release(ui.held_step);
        app_say("STEP MODE", ui.step_mode ? "ON" : "OFF");
        break;
    case B_EDIT:                         /* the visuals: ambient, scope, spectrum, none */
        ui.visual = (uint8_t)((ui.visual + 1u) % NVIS);
        amb_fresh = 1;
        app_say("VISUAL", VIS_NAME[ui.visual]);
        lcd_fill(0, 0, 240, 240, C_BLACK);
        break;
    case B_HOME: set_page(ui.page == PG_OSC_A ? PG_OSC_B : PG_OSC_A); break;
    case B_FX: set_page(ui.page == PG_FILTER ? PG_DELAY : ui.page == PG_DELAY ? PG_REVERB : PG_FILTER); break;
    case B_ENV: set_page(ui.page == PG_AENV ? PG_FENV : PG_AENV); break;
    case B_LFO: set_page(PG_LFO); break;
    case B_GLO:
        loom_tr.song_mode ^= 1u;
        app_say("SONG MODE", loom_tr.song_mode ? "ON" : "OFF");
        if (loom_tr.song_mode && ui.page != PG_SONG)
            set_page(PG_SONG);
        break;
    case B_ARP: {                        /* copy the pattern to the next */
        int from = loom_tr.next_pat % NPATS, to = (from + 1) % NPATS;
        loom_pat[to] = loom_pat[from];
        loom_tr.next_pat = (uint8_t)to;
        if (!loom_tr.playing)
            loom_tr.pat = (uint8_t)to;
        t[0] = 0;
        text_cat(t, "TO P");
        int_text(to + 1, t + 4);
        app_say("COPIED", t);
        ui.dirty = 1;
        break;
    }
    case B_SAVE + 100:                   /* (SAVE acts on release: input) */
        if (save_all() == 0) {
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
    ui.redraw |= 15;
}

static void midi_apply(void)            /* what MIDI asked of the UI since the last look (midi_in) */
{
    uint32_t k;
    int32_t n;
    for (k = 0; k < NPARAM; k++)         /* sound parameters set by CC */
        if (mi_pnew[k]) {
            mi_pnew[k] = 0;
            if (ui.held_step >= 0) {     /* a step held: lock it there */
                step_t *x = &cur_pat()->s[ui.track][ui.held_step];
                int v = x->lid[0] == k + 1 ? x->lval[0] : x->lid[1] == k + 1 ? x->lval[1] : loom_p[k];
                lock_turn((int)k, mi_pval[k] - v);
            } else
                param_turn((int)k, mi_pval[k] - loom_p[k]);
        }
    if (mi_lfo_depth != 255u) {
        param_turn(P_L_DEPTH, mi_lfo_depth - loom_p[P_L_DEPTH]);
        mi_lfo_depth = 255u;
    }
    if ((n = mi_pc_n) != mi_pc_seen) {   /* program change */
        mi_pc_seen = n;
        preset_recall(mi_pc);
    }
    if ((n = mi_pstep) != mi_pstep_seen) {
        int d = n - mi_pstep_seen;
        mi_pstep_seen = n;
        preset_recall(((ui.preset + d) % NPRESET + NPRESET) % NPRESET);
    }
    if ((k = mi_tr_n) != mi_tr_seen) {   /* Start / Stop */
        mi_tr_seen = k;
        if ((int)mi_tr_on != (int)loom_tr.playing)
            eng_play((int)mi_tr_on);
        ui.redraw |= 15;
    }
    while (mi_rec_tail != mi_rec_head) { /* the keyboard's and the drum notes' takes, with REC on */
        uint32_t x = mi_rec_q[mi_rec_tail & 31u];
        mi_rec_tail++;
        if (ui.rec && loom_tr.playing && (x >> 16 != 0u || ui.track == 0))
            record((int)(x >> 16), (int)(x >> 8 & 127u), (int)(x & 127u));
    }
}

static void input(void)
{
    uint32_t keys, btn = plat_buttons() | mi_btn, k, from_midi;
    int32_t e;
    for (k = 0; k < NB; k++)             /* a MIDI press since the last look: down now, at least for this look */
        if (mi_btn_n[k] != mi_btn_seen[k]) {
            mi_btn_seen[k] = mi_btn_n[k];
            if (!(ui.btn >> k & 1u))
                btn |= 1u << k;
        }
    touch_poll();
    keys = touch_keys();
    from_midi = mi_keys & ~keys;
    for (k = 0; k < NKEYS; k++)
        if (mi_key_n[k] != mi_key_seen[k]) {
            mi_key_seen[k] = mi_key_n[k];
            if (!(ui.keys >> k & 1u) && !(keys >> k & 1u))
                from_midi |= 1u << k;
        }
    keys |= from_midi;
    midi_apply();
    for (k = 0; k < NB; k++) {           /* buttons first: SEL's state is the keys' */
        uint32_t bit = 1u << k;
        if ((btn & bit) && !(ui.btn & bit)) {
            ui.btn |= bit;
            if (k == B_SEL)
                ui.sel_used = 0;
            else if (k == B_SAVE) {
                ui.save_used = 0;
                app_say("SAVE", "OR KEY TO STORE");
            } else
                button((int)k);
        } else if (!(btn & bit) && (ui.btn & bit)) {
            ui.btn &= ~bit;
            if (k == B_SEL && !ui.sel_used)
                set_track(ui.track + 1);
            if (k == B_SAVE && !ui.save_used)
                button(B_SAVE + 100);
        }
    }
    for (k = 0; k < NKEYS; k++) {
        uint32_t bit = 1u << k;
        if ((keys & bit) && !(ui.keys & bit))
            key_down(k, from_midi >> k & 1u ? mi_vel[k] : touch_vel(k));
        else if (!(keys & bit) && (ui.keys & bit))
            key_up(k);
    }
    ui.keys = keys;
    for (k = 0; k < NE; k++) {
        int32_t m = mi_enc[k];
        e = plat_enc((int)k) + (m - mi_enc_seen[k]);
        mi_enc_seen[k] = m;
        if (e == 0)
            continue;
        if (k == EN_SELECT) {
            if (ui.held_step >= 0 && ui.track == 0) {   /* the held step's note */
                step_t *x = &cur_pat()->s[0][ui.held_step];
                char t[8];
                x->note = (uint8_t)clamp(x->note + e, 12, 120);
                ui.last_note = x->note;
                ui.held_turned = 1;
                ui.dirty = 1;
                note_name(x->note, t);
                app_say("NOTE", t);
                ui.redraw |= 8;
            } else {
                int i;
                for (i = 0; i < (e > 0 ? e : -e) && i < 16; i++)   /* (a MIDI knob moves several at once) */
                    set_page(ui.page + (e > 0 ? 1 : -1));
            }
        } else if (k == EN_ALGO && (ui.btn >> B_SEL & 1u)) {     /* SEL held: a bank at a time */
            ui.sel_used = 1;
            preset_recall(((ui.preset / 16 + (e > 0 ? 1 : -1) + NBANK) % NBANK) * 16);
        } else if (k == EN_ALGO) {       /* cutoff, always */
            ui.touched = 4;
            ui.touched_at = plat_ms();
            if (ui.held_step >= 0)
                lock_turn(P_CUTOFF, accel(e, 127));
            else
                param_turn(P_CUTOFF, accel(e, 127));
            ui.redraw |= 7;
        } else if (k == EN_PRESET && (ui.btn >> B_SEL & 1u)) {   /* SEL held: the presets */
            ui.sel_used = 1;
            preset_recall((ui.preset + (e > 0 ? 1 : -1) + NPRESET) % NPRESET);

        } else if (k == EN_PRESET) {     /* the pattern */
            int p = clamp(loom_tr.next_pat + (e > 0 ? 1 : -1), 0, NPATS - 1);
            char t[8] = "P";
            loom_tr.next_pat = (uint8_t)p;
            if (!loom_tr.playing)
                loom_tr.pat = (uint8_t)p;
            int_text(p + 1, t + 1);
            app_say(loom_tr.playing ? "NEXT" : "PATTERN", t);
            ui.redraw |= 15;
        } else {
            page_turn((int)k - EN_K1, e);
        }
    }
    {                                    /* the lights */
        uint32_t lit = 0, dim = 0, kl = 0, kd = 0, s;
        const pattern_t *pt = cur_pat();
        if (loom_tr.playing)
            lit |= LED_PLAY_GREEN | 1u << B_PLAY;
        if (ui.rec)
            lit |= 1u << B_REC;
        if (ui.step_mode)
            lit |= 1u << B_SEQ;
        if (loom_tr.song_mode)
            lit |= 1u << B_GLO;
        if (ui.dirty)
            lit |= 1u << B_SAVE;
        lit |= ui.btn;
        if (ui.step_mode) {
            for (s = 0; s < NSTEPS; s++)
                if (pt->s[ui.track][s].note)
                    kd |= 1u << WK[s];
            if (loom_tr.playing && loom_tr.pat == loom_tr.next_pat)
                kl |= 1u << WK[loom_tr.step % NSTEPS];
            kl |= 1u << BK[ui.track];
            for (s = 0; s < NTRK; s++)
                kd |= 1u << BK[s];
        }
        kl |= keys;
        plat_play_red(ui.rec);
        plat_lights(lit, kl, dim, kd, 1);
    }
}

void app_input_only(void) { input(); }

/* ------------------------------------------------------------ drawing --- */
/* Colour: each part of the sound has its own (the two brightest steps of the palette: values and curves), each
 * track and each preset bank too; greys stay for structure */
typedef struct { uint16_t amb, hi; } hue_t;
#define HUE(r, g, b) {RGB((r) * 3 / 4, (g) * 3 / 4, (b) * 3 / 4), RGB(r, g, b)}
static const hue_t PG_HUE[NPAGE] = {
    HUE(70, 235, 190), HUE(255, 120, 200), HUE(110, 200, 255), HUE(240, 240, 130),  /* OSC A, B, MIX, SUB NOISE */
    HUE(255, 160, 70),                                                               /* FILTER */
    HUE(130, 235, 120), HUE(190, 235, 90),                                           /* AMP ENV, FILTER ENV */
    HUE(200, 130, 255),                                                              /* LFO */
    HUE(120, 150, 255), HUE(170, 140, 255),                                          /* DELAY, REVERB */
    HUE(255, 110, 110),                                                              /* DRUM */
    HUE(255, 215, 90), HUE(255, 190, 120),                                           /* PATTERN, SONG */
};
static const uint16_t TRK_COL[NTRK] = {RGB(90, 210, 255), RGB(255, 100, 100), RGB(255, 165, 70), RGB(255, 225, 90),
                                       RGB(140, 235, 130)};
static const uint16_t BANK_COL[NBANK] = {RGB(120, 170, 255), RGB(150, 230, 255), RGB(160, 130, 255),
                                         RGB(220, 120, 255), RGB(255, 190, 100), RGB(255, 230, 120),
                                         RGB(255, 130, 170), RGB(150, 220, 160)};
/* each of KNOB 1-4 its own colour, on the page's cells and bars (and on the Launchkey guide's encoders 4-7) */
static const uint16_t KNOB_COL[4] = {RGB(90, 200, 255), RGB(255, 110, 200), RGB(255, 210, 80), RGB(120, 235, 140)};
static int32_t logo(int32_t x, int32_t y)    /* LOOM, a letter to a colour */
{
    static const char *const L[4] = {"L", "O", "O", "M"};
    int i;
    for (i = 0; i < 4; i++)
        x = cv_text(x, y, &FONT_B, L[i], KNOB_COL[i]);
    return x;
}
static void hue_page(int pg)
{
    C_AMB = PG_HUE[(uint32_t)pg % NPAGE].amb;
    C_HI = PG_HUE[(uint32_t)pg % NPAGE].hi;
}
static int strip_shown(void)             /* the tracks and steps: only while playing or sequencing */
{
    return loom_tr.playing || ui.step_mode || ui.held_step >= 0 || ui.page == PG_PATTERN || ui.page == PG_SONG;
}

static void draw_header(void)
{
    char t[24];
    int32_t x;
    hue_page(ui.page);
    cv_begin(240, 26, C_BLACK);
    if (plat_ms() < ui.msg_until) {
        x = cv_text(8, 4, &FONT_B, ui.msg[0], C_WHITE);
        cv_text(x + 8, 4, &FONT_B, ui.msg[1], C_HI);
    } else {
        x = logo(8, 4);
        t[0] = 0;
        if (loom_tr.song_mode) {
            text_cat(t, "SONG ");
            int_text(loom_tr.slot + 1, t + 5);
        } else {
            text_cat(t, "P");
            int_text(loom_tr.pat + 1, t + 1);
            if (loom_tr.next_pat != loom_tr.pat) {
                text_cat(t, ">");
                int_text(loom_tr.next_pat + 1, t + text_len(t));
            }
        }
        x = cv_text(x + 10, 8, &FONT_XS, t, C_WHITE);
        if (ui.track == 0) {
            char n[14];
            n[0] = 0;
            text_cat(n, preset_get(ui.preset)->name);
            if (ui.preset_edited)
                text_cat(n, "*");
            cv_text(x + 8, 8, &FONT_XS, n, BANK_COL[ui.preset / 16]);
        } else {
            cv_text(x + 8, 8, &FONT_XS, TRK_NAME[ui.track], TRK_COL[ui.track]);
        }
        int_text(loom_song.tempo, t);
        text_cat(t, " BPM");
        cv_text(232 - text_w(&FONT_XS, t) - 18, 8, &FONT_XS, t, C_GRAY);
        if (ui.rec)
            cv_rect(222, 8, 10, 10, RGB(232, 60, 50));
        else if (loom_tr.playing)
            for (x = 0; x < 10; x++)
                cv_rect(222 + x, 8 + x / 2, 1, 10 - x / 2 * 2, C_HI);
    }
    cv_rect(0, 25, 240, 1, C_LINE);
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

static void draw_wavetable(int osc)      /* Serum's oscillator view: the frames in a stack, the one playing lit */
{
    float y[64];
    int f, base = osc ? P_B_WAVE : P_A_WAVE;
    int t = loom_p[base], wm = loom_p[base + 2];
    float amt = (float)loom_p[base + 3] / 127.0f;
    float pos = osc ? loom_tr.pos_b : loom_tr.pos_a;
    if (!loom_tr.playing && !eng_voices())
        pos = (float)loom_p[base + 1] / 127.0f;
    for (f = 7; f >= 0; f--) {           /* the frames behind, back to front */
        eng_frame(t, (float)f / 7.0f, WARP_OFF, 0.0f, y, 48);
        plot(y, 48, 20 + f * 8, 26 + (7 - f) * 6, 140, 36, C_LINE);
    }
    {                                    /* where it was a moment ago: fading ghosts */
        static float hist[2][3];
        int g;
        for (g = 2; g >= 0; g--) {
            float hp = hist[osc][g];
            if (fm_fabsf(hp - pos) > 0.01f) {
                eng_frame(t, hp, wm, amt, y, 48);
                plot(y, 48, 20 + (int32_t)(hp * 56.0f), 26 + (int32_t)((1.0f - hp) * 42.0f), 140, 36,
                     g == 0 ? C_AMB : C_DIM);
            }
        }
        hist[osc][2] = hist[osc][1];
        hist[osc][1] = hist[osc][0];
        hist[osc][0] = pos;
    }
    eng_frame(t, pos, wm, amt, y, 64);
    {
        int32_t fx = 20 + (int32_t)(pos * 7.0f * 8.0f), fy = 26 + (int32_t)((1.0f - pos) * 7.0f * 6.0f);
        plot(y, 64, fx, fy, 140, 36, C_HI);
    }
    {
        int32_t x = cv_text(8, 4, &FONT_S, osc ? "OSC B" : "OSC A", C_GRAY);
        cv_text(x + 8, 4, &FONT_S, eng_table_name(t), C_WHITE);
    }
    if (wm)
        cv_text(232 - text_w(&FONT_XS, WARP_NAME[wm]), 6, &FONT_XS, WARP_NAME[wm], C_AMB);
    cv_rect(8, 98, 224, 2, C_LINE);
    cv_rect(8 + (int32_t)(pos * 220.0f), 96, 4, 6, C_HI);
}

static void draw_env(int base)
{
    float a = (float)loom_p[base] / 127.0f, d = (float)loom_p[base + 1] / 127.0f, s = (float)loom_p[base + 2] / 127.0f,
          r = (float)loom_p[base + 3] / 127.0f;
    int32_t x0 = 12, yb = 92, h = 70, xa = x0 + (int32_t)(a * 50.0f) + 2, xd = xa + (int32_t)(d * 50.0f) + 2,
            xs = xd + 50, xr = xs + (int32_t)(r * 60.0f) + 2, ys = yb - (int32_t)(s * (float)h);
    cv_line(x0, yb, xa, yb - h, C_HI);
    cv_line(xa, yb - h, xd, ys, C_HI);
    cv_line(xd, ys, xs, ys, C_HI);
    cv_line(xs, ys, xr, yb, C_HI);
    cv_rect(x0, yb, 216, 1, C_LINE);
    cv_text(8, 4, &FONT_S, base == P_AA ? "AMP" : "FILTER", C_WHITE);
}

static void draw_filter(void)
{
    int i, ty = loom_p[P_F_TYPE];
    float fc = (float)loom_p[P_CUTOFF] / 127.0f * 10.0f, k = 2.0f - 1.96f * (float)loom_p[P_RES] / 127.0f;
    int32_t px = 0, py = 0;
    for (i = 0; i <= 112; i++) {         /* the SVF's magnitude, 20 Hz .. 20 kHz across */
        float wo = (float)i / 112.0f * 10.0f - fc, w = fm_exp2f(wo), w2 = w * w;
        float den = fm_sqrtf((1.0f - w2) * (1.0f - w2) + k * k * w2), m;
        int32_t x = 8 + i * 2, y;
        m = ty == FT_LP ? 1.0f / den : ty == FT_HP ? w2 / den : k * w / den;
        m = fm_log2f(fm_maxf(m, 1e-4f)) * 6.02f;        /* dB */
        y = 60 - (int32_t)(m * 1.6f);
        y = clamp(y, 22, 100);
        if (i)
            cv_line(px, py, x, y, C_HI);
        px = x;
        py = y;
    }
    cv_rect(8, 60, 224, 1, C_LINE);
    cv_text(8, 4, &FONT_S, FT_NAME[ty], C_WHITE);
    cv_text(8 + text_w(&FONT_S, FT_NAME[ty]) + 6, 4, &FONT_S, "PASS", C_GRAY);
}

static void draw_lfo(void)
{
    float y[64];
    int i, sh = loom_p[P_L_SHAPE];
    for (i = 0; i < 64; i++) {
        float ph = (float)i / 63.0f;
        y[i] = sh == LS_TRI ? 1.0f - 4.0f * fm_fabsf(ph - 0.5f) : sh == LS_SAW ? 1.0f - 2.0f * ph
               : sh == LS_SQUARE ? (ph < 0.5f ? 1.0f : -1.0f) : sh == LS_SH ? (float)((i / 8 * 37) % 17) / 8.5f - 1.0f
               : fm_sinf(6.2831853f * ph);
    }
    plot(y, 64, 12, 30, 216, 56, C_HI);
    cv_text(8, 4, &FONT_S, "LFO", C_WHITE);
    cv_text(60, 6, &FONT_XS, LD_NAME[loom_p[P_L_DEST] % NLD], C_AMB);
    cv_rect(118 + (int32_t)(loom_tr.lfo_out * 100.0f), 96, 4, 6, C_HI);
    cv_rect(8, 98, 224, 2, C_LINE);
}

static void draw_bars(void)              /* any page of four numbers: four bars */
{
    int k;
    for (k = 0; k < 4; k++) {
        int p = page_param(k);
        int32_t h;
        if (p < 0)
            continue;
        h = (loom_p[p] - PI[p].lo) * 66 / (PI[p].hi - PI[p].lo ? PI[p].hi - PI[p].lo : 1);
        cv_rect(16 + k * 56, 30, 40, 66, C_LINE);
        cv_rect(16 + k * 56, 96 - h, 40, h, k == ui.touched ? C_WHITE : KNOB_COL[k]);
    }
    cv_text(8, 4, &FONT_S, ui.page == PG_DRUM ? TRK_NAME[ui.track ? ui.track : 1] : PG_NAME[ui.page], C_WHITE);
}

static void draw_patterns(void)
{
    int p;
    cv_text(8, 4, &FONT_S, "PATTERNS", C_WHITE);
    for (p = 0; p < NPATS; p++) {
        int32_t x = 8 + (p % 4) * 58, y = 30 + (p / 4) * 36;
        char t[4];
        uint16_t c = p == loom_tr.pat ? C_HI : p == loom_tr.next_pat ? C_AMB : C_LINE;
        cv_rect(x, y, 52, 30, c);
        int_text(p + 1, t);
        cv_text(x + 20, y + 8, &FONT_S, t, p == loom_tr.pat ? C_BLACK : C_WHITE);
    }
}

static void draw_song(void)
{
    int s;
    cv_text(8, 4, &FONT_S, "SONG", C_WHITE);
    cv_text(60, 6, &FONT_XS, loom_tr.song_mode ? "ON  GLO TO STOP" : "OFF  GLO TO PLAY", C_GRAY);
    for (s = 0; s < loom_song.song_len; s++) {
        int32_t x = 8 + (s % 8) * 28, y = 30 + (s / 8) * 36;
        char t[8] = "P";
        uint16_t c = loom_tr.song_mode && s == loom_tr.slot ? C_HI : s == song_sel ? C_AMB : C_LINE;
        cv_rect(x, y, 26, 30, c);
        int_text(loom_song.slot[s].pat + 1, t + 1);
        cv_text(x + 4, y + 3, &FONT_XS, t, c == C_LINE ? C_WHITE : C_BLACK);
        t[0] = 'X';
        int_text(loom_song.slot[s].rep, t + 1);
        cv_text(x + 4, y + 16, &FONT_XS, t, c == C_LINE ? C_GRAY : C_BLACK);
    }
}

/* ------------------------------------------------------------ live visuals --- */
static int page_of(int p)                /* the page a parameter lives on (its picture for the pop-up) */
{
    int pg, k;
    if (p >= P_D0_TUNE)
        return PG_DRUM;
    for (pg = 0; pg < PG_DRUM; pg++)
        for (k = 0; k < 4; k++)
            if (PG_P[pg][k] == p)
                return pg;
    return -1;
}

static int pop_on(void) { return ui.pop_p >= 0 && plat_ms() - ui.pop_at < 900u; }

static void draw_popup(int32_t y)        /* the value just turned, big, in a box */
{
    char t[16];
    int32_t w, x;
    param_text(ui.pop_p, loom_p[ui.pop_p], t);
    w = text_w(&FONT_L, t);
    if (text_w(&FONT_S, PI[ui.pop_p].name) > w)
        w = text_w(&FONT_S, PI[ui.pop_p].name);
    w += 24;
    x = (240 - w) / 2;
    cv_rect(x - 2, y - 2, w + 4, 62, C_HI);
    cv_rect(x, y, w, 58, C_BLACK);
    cv_text(x + 12, y + 4, &FONT_S, PI[ui.pop_p].name, C_GRAY);
    cv_text(x + 12, y + 20, &FONT_L, t, C_WHITE);
}

/* the output, mono, newest last: n samples ending d samples before the newest */
static float scope_at(uint32_t i) { return ((float)loom_scope_l[i & (SCOPE_N - 1u)] + (float)loom_scope_r[i & (SCOPE_N - 1u)]) * (0.5f / 32767.0f); }

static void draw_scope(void)             /* an oscilloscope, held still on a rising zero crossing */
{
    uint32_t w = loom_scope_w, start = w - 720u, i;
    int32_t px = 0, py = 0, x;
    float peak = 0.02f, g;
    for (i = w - 1000u; i != w - 720u; i++)           /* the trigger: the last upward crossing with 16 ms after it */
        if (scope_at(i - 1u) < 0.0f && scope_at(i) >= 0.0f)
            start = i;
    for (i = 0; i < 720u; i++)
        peak = fm_maxf(peak, fm_fabsf(scope_at(start + i)));
    g = 44.0f / fm_maxf(peak, 0.25f);                  /* (quiet sounds a little bigger, loud ones not clipped) */
    cv_rect(0, 53, 240, 1, C_LINE);
    for (x = 0; x < 240; x += 30)
        cv_rect(x, 8, 1, 90, C_LINE);
    for (x = 0; x < 240; x++) {
        int32_t y = 53 - (int32_t)(scope_at(start + 3u * (uint32_t)x) * g);
        if (x)
            cv_line(px, py, x, y, C_HI);
        px = x;
        py = y;
    }
    cv_text(6, 2, &FONT_XS, "SCOPE", C_GRAY);
}

/* the spectrum: a 512-point FFT of the output, in 20 bars from 60 Hz to 16 kHz */
#define FFT_N 512
static float fft_re[FFT_N], fft_im[FFT_N], fft_cos[FFT_N / 2], fft_sin[FFT_N / 2];
static float bar_h[20], bar_peak[20];
static void fft(void)
{
    uint32_t i, j, len, k;
    static int ready;
    if (!ready) {
        for (i = 0; i < FFT_N / 2; i++) {
            fft_cos[i] = fm_cosf(6.2831853f * (float)i / FFT_N);
            fft_sin[i] = -fm_sinf(6.2831853f * (float)i / FFT_N);
        }
        ready = 1;
    }
    for (i = 1, j = 0; i < FFT_N; i++) {               /* bit reversal */
        uint32_t bit = FFT_N >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j) {
            float t = fft_re[i];
            fft_re[i] = fft_re[j];
            fft_re[j] = t;
            t = fft_im[i];
            fft_im[i] = fft_im[j];
            fft_im[j] = t;
        }
    }
    for (len = 2; len <= FFT_N; len <<= 1)
        for (i = 0; i < FFT_N; i += len)
            for (k = 0; k < len / 2; k++) {
                uint32_t a = i + k, b = a + len / 2, t = k * (FFT_N / len);
                float wr = fft_cos[t], wi = fft_sin[t];
                float xr = fft_re[b] * wr - fft_im[b] * wi, xi = fft_re[b] * wi + fft_im[b] * wr;
                fft_re[b] = fft_re[a] - xr;
                fft_im[b] = fft_im[a] - xi;
                fft_re[a] += xr;
                fft_im[a] += xi;
            }
}

static void draw_spectrum(void)
{
    uint32_t w = loom_scope_w, i;
    int b;
    for (i = 0; i < FFT_N; i++) {                      /* the newest 512, through a Hann window */
        float hann = 0.5f - 0.5f * fm_cosf(6.2831853f * (float)i / (FFT_N - 1));
        fft_re[i] = scope_at(w - FFT_N + i) * hann;
        fft_im[i] = 0.0f;
    }
    fft();
    for (b = 0; b < 20; b++) {
        float f0 = 60.0f * fm_exp2f((float)b * 0.4f), f1 = f0 * 1.32f, m = 0.0f, db, h;
        uint32_t k0 = (uint32_t)(f0 * FFT_N / LOOM_SR), k1 = (uint32_t)(f1 * FFT_N / LOOM_SR), k;
        if (k1 <= k0)
            k1 = k0 + 1u;
        for (k = k0; k < k1 && k < FFT_N / 2; k++)
            m = fm_maxf(m, fft_re[k] * fft_re[k] + fft_im[k] * fft_im[k]);
        db = 10.0f * fm_log2f(m + 1e-12f) * 0.30103f - 42.0f;   /* (0 dB: a full-scale sine, through the window) */
        h = fm_clampf((db + 60.0f) * 1.5f, 0.0f, 90.0f);
        bar_h[b] = h > bar_h[b] ? h : fm_maxf(h, bar_h[b] - 6.0f);   /* up at once, down slowly */
        bar_peak[b] = bar_h[b] > bar_peak[b] ? bar_h[b] : bar_peak[b] - 1.0f;
    }
    for (b = 0; b < 20; b++) {
        int32_t x = 3 + b * 12, h = (int32_t)bar_h[b], pk = (int32_t)bar_peak[b];
        cv_rect(x, 100 - h, 10, h, b < 4 ? C_AMB : C_HI);
        if (pk > 1)
            cv_rect(x, 100 - pk - 2, 10, 2, C_WHITE);
    }
    cv_text(6, 2, &FONT_XS, "SPECTRUM", C_GRAY);
}

/* the ambient screen, the whole 240 x 240 in two bands of 120: the sound drawn against itself a moment earlier (a
 * phase portrait, with trails), rings on the kick and snare, flashes on the hats and perc, the song along the foot */
#define AMB_PTS 160
static int16_t amb_x[4][AMB_PTS], amb_y[4][AMB_PTS];   /* this frame and the three before */
static int32_t amb_ring[2];                              /* the kick's and the snare's rings (0: none) */
static uint8_t flash[2];                               /* the hat's and perc's flashes, frames left */
static float amb_gain = 300.0f;

static void amb_step(void)               /* once a frame: the new trace, the rings and flashes moved on */
{
    static uint32_t seen[NTRK];
    uint32_t w = loom_scope_w, i;
    int f, t;
    float peak = 0.01f;
    for (f = 3; f > 0; f--)
        for (i = 0; i < AMB_PTS; i++) {
            amb_x[f][i] = amb_x[f - 1][i];
            amb_y[f][i] = amb_y[f - 1][i];
        }
    for (i = 0; i < AMB_PTS * 2u + 88u; i++)
        peak = fm_maxf(peak, fm_fabsf(scope_at(w - i)));
    {                                    /* the size: down at once, up slowly */
        float want = 80.0f / fm_maxf(peak, 0.08f);
        amb_gain = want < amb_gain ? want : amb_gain + (want - amb_gain) * 0.1f;
    }
    for (i = 0; i < AMB_PTS; i++) {     /* x: the sound; y: 2 ms before; every second sample */
        uint32_t at = w - AMB_PTS * 2u + i * 2u;
        amb_x[0][i] = (int16_t)clamp((int32_t)(120.0f + scope_at(at) * amb_gain), 6, 234);
        amb_y[0][i] = (int16_t)clamp((int32_t)(116.0f - scope_at(at - 88u) * amb_gain), 20, 212);
    }
    if (amb_fresh) {                     /* just switched on: no trails from nothing */
        amb_fresh = 0;
        for (f = 1; f < 4; f++)
            for (i = 0; i < AMB_PTS; i++) {
                amb_x[f][i] = amb_x[0][i];
                amb_y[f][i] = amb_y[0][i];
            }
    }
    for (t = 1; t < NTRK; t++)
        if (loom_tr.trig_flash[t] != seen[t]) {
            seen[t] = loom_tr.trig_flash[t];
            if (t <= 2)
                amb_ring[t - 1] = 6;
            else
                flash[t - 3] = 4;
        }
    for (t = 0; t < 2; t++) {
        if (amb_ring[t])
            amb_ring[t] = amb_ring[t] > 180 ? 0 : amb_ring[t] + 9 + amb_ring[t] / 8;
        if (flash[t])
            flash[t]--;
    }
}

static void circle(int32_t cx, int32_t cy, int32_t r, uint16_t c)   /* (the midpoint way, two pixels thick) */
{
    int32_t x = r, y = 0, e = 1 - r;
    while (x >= y) {
        static const int8_t S[8][2] = {{1, 1}, {1, -1}, {-1, 1}, {-1, -1}, {1, 1}, {1, -1}, {-1, 1}, {-1, -1}};
        int q;
        for (q = 0; q < 4; q++) {
            cv_rect(cx + S[q][0] * x, cy + S[q][1] * y, 2, 2, c);
            cv_rect(cx + S[q][0] * y, cy + S[q][1] * x, 2, 2, c);
        }
        y++;
        if (e < 0)
            e += 2 * y + 1;
        else {
            x--;
            e += 2 * (y - x) + 1;
        }
    }
}

static void song_map(int32_t y, int32_t h)   /* the song's slots, the one playing lit, filled as far as it has got */
{
    int s, n = loom_song.song_len ? loom_song.song_len : 1;
    int32_t bw = 236 / n;
    for (s = 0; s < n; s++) {
        int32_t x = 2 + s * bw;
        const slot_t *sl = &loom_song.slot[s];
        int now = loom_tr.song_mode && loom_tr.playing && s == loom_tr.slot;
        cv_rect(x, y, bw - 2, h, now ? C_DIM : C_LINE);
        if (now) {                                     /* how far through its repeats */
            uint32_t len = loom_pat[sl->pat % NPATS].len ? loom_pat[sl->pat % NPATS].len : NSTEPS;
            uint32_t done = loom_tr.rep * len + loom_tr.step + 1u, all = (sl->rep ? sl->rep : 1u) * len;
            cv_rect(x, y, (bw - 2) * (int32_t)done / (int32_t)all, h, C_HI);
        }
        if (bw >= 22 && h >= 14) {
            char t[6] = "P";
            int_text(sl->pat + 1, t + 1);
            cv_text(x + 3, y + (h - 14) / 2, &FONT_XS, t, now ? C_BLACK : C_GRAY);
        }
    }
}

static void draw_ambient_band(int32_t y0)    /* rows y0 .. y0+119 of the ambient screen */
{
    uint16_t col[4];
    int f, t;
    uint32_t i;
    col[0] = C_WHITE;
    col[1] = BANK_COL[ui.preset / 16];
    col[2] = RGB(200, 110, 255);
    col[3] = RGB(60, 90, 160);
    hue_page(PG_OSC_A);
    cv_begin(240, 120, C_BLACK);
    if (flash[0]) {                                    /* the hat: the corners */
        cv_rect(0, 0 - y0, 18, 3, C_WHITE), cv_rect(222, 0 - y0, 18, 3, C_WHITE);
        cv_rect(0, 237 - y0, 18, 3, C_WHITE), cv_rect(222, 237 - y0, 18, 3, C_WHITE);
    }
    if (flash[1]) {                                    /* the perc: the sides */
        cv_rect(0, 60 - y0, 3, 120, C_AMB);
        cv_rect(237, 60 - y0, 3, 120, C_AMB);
    }
    for (t = 0; t < 2; t++)                            /* the kick's ring and the snare's */
        if (amb_ring[t])
            circle(120, 116 - y0, amb_ring[t], amb_ring[t] < 60 ? (t ? C_AMB : C_HI) : C_DIM);
    for (f = 3; f >= 0; f--)                           /* the trace, oldest first */
        for (i = 1; i < AMB_PTS; i++)
            cv_line(amb_x[f][i - 1], amb_y[f][i - 1] - y0, amb_x[f][i], amb_y[f][i] - y0, col[f]);
    if (y0 == 0) {                                     /* the top: where we are, and messages */
        char t2[24];
        t2[0] = 0;
        if (plat_ms() < ui.msg_until) {
            int32_t x = cv_text(8, 4, &FONT_B, ui.msg[0], C_WHITE);
            cv_text(x + 8, 4, &FONT_B, ui.msg[1], C_HI);
        } else {
            text_cat(t2, "P");
            int_text(loom_tr.pat + 1, t2 + 1);
            cv_text(8, 4, &FONT_XS, t2, C_DIM);
            cv_text(36, 4, &FONT_XS, preset_get(ui.preset)->name, C_DIM);
        }
        if (pop_on())
            draw_popup(30);
    } else {                                           /* the foot: the steps, and the song while it plays */
        int s;
        for (s = 0; s < NSTEPS; s++)
            cv_rect(8 + s * 14, 232 - y0, 10, 3, loom_tr.playing && s == loom_tr.step ? C_WHITE
                                                   : s < cur_pat()->len ? C_LINE : C_BLACK);
        if (loom_tr.song_mode)
            song_map(220 - y0, 8);
    }
}

static void draw_page_picture(int pg)
{
    int keep = ui.page;
    ui.page = pg;                        /* (the page's own drawing reads ui.page) */
    switch (pg) {
    case PG_OSC_A: draw_wavetable(0); break;
    case PG_OSC_B: draw_wavetable(1); break;
    case PG_FILTER: draw_filter(); break;
    case PG_AENV: draw_env(P_AA); break;
    case PG_FENV: draw_env(P_FA); break;
    case PG_LFO: draw_lfo(); break;
    case PG_PATTERN: draw_patterns(); break;
    case PG_SONG: draw_song(); break;
    default: draw_bars(); break;
    }
    ui.page = keep;
}

static void draw_view(void)
{
    if (ui.visual == VIS_AMBIENT) {
        amb_step();
        draw_ambient_band(0);
        cv_blit(0, 0);
        draw_ambient_band(120);
        cv_blit(0, 120);
        return;
    }
    hue_page(pop_on() && page_of(ui.pop_p) >= 0 ? page_of(ui.pop_p) : ui.page);
    cv_begin(240, 106, C_BLACK);
    if (ui.visual == VIS_SCOPE)
        draw_scope();
    else if (ui.visual == VIS_SPECTRUM)
        draw_spectrum();
    else if (pop_on() && page_of(ui.pop_p) >= 0 && page_of(ui.pop_p) != ui.page)
        draw_page_picture(page_of(ui.pop_p));   /* a value off this page (ALGO's cutoff): its picture a moment */
    else
        draw_page_picture(ui.page);
    if (ui.visual != VIS_OFF && pop_on())
        draw_popup(24);
    cv_blit(0, 26);
}

static void cell_kv(int32_t x, int32_t w, const char *k, const char *v, int lit, uint16_t c)
{
    cv_text(x + 4, 4, &FONT_XS, k, lit ? C_WHITE : C_GRAY);
    cv_text(x + 4, 18, &FONT_S, v, lit ? C_WHITE : c);
    cv_rect(x + 4, 40, w - 12, 2, c);
    cv_rect(x + w - 1, 4, 1, 34, C_LINE);
}

static void draw_params(void)
{
    char t[16];
    int k;
    int lit_ok = ui.touched >= 0 && plat_ms() - ui.touched_at < 600u;
    hue_page(ui.page);
    cv_begin(240, 46, C_BLACK);
    for (k = 0; k < 4; k++) {
        int p = page_param(k);
        const char *name = "";
        t[0] = 0;
        if (p >= 0) {
            name = PI[p].name;
            param_text(p, loom_p[p], t);
        } else if (ui.page == PG_PATTERN) {
            static const char *const N[4] = {"PATTERN", "LENGTH", "TEMPO", "SWING"};
            const pattern_t *pt = cur_pat();
            name = N[k];
            int_text(k == 0 ? loom_tr.next_pat + 1 : k == 1 ? pt->len : k == 2 ? loom_song.tempo : loom_song.swing, t);
        } else if (ui.page == PG_SONG) {
            static const char *const N[4] = {"SLOT", "PATTERN", "REPEAT", "LENGTH"};
            name = N[k];
            int_text(k == 0 ? song_sel + 1 : k == 1 ? loom_song.slot[song_sel].pat + 1 : k == 2 ? loom_song.slot[song_sel].rep
                                                                                                  : loom_song.song_len, t);
        }
        cell_kv(k * 60, 60, name, t, lit_ok && ui.touched == k, KNOB_COL[k]);
    }
    cv_rect(0, 45, 240, 1, C_LINE);
    cv_blit(0, 132);
}

static void draw_steps(void)
{
    const pattern_t *pt = cur_pat();
    int s, t;
    char n[8], n2[20];
    cv_begin(240, 62, C_BLACK);
    if (!strip_shown()) {                /* nothing sequenced now: the sound, large, in its bank's colour */
        const char *nm = ui.track ? TRK_NAME[ui.track] : preset_get(ui.preset)->name;
        uint16_t c = ui.track ? TRK_COL[ui.track] : BANK_COL[ui.preset / 16];
        int v, nv = eng_voices();
        cv_rect(0, 0, 240, 1, C_LINE);
        if (!ui.track) {
            preset_title(ui.preset, n2);
            cv_text(8, 8, &FONT_XS, n2, C_GRAY);
        }
        cv_text(8, 24, &FONT_M, nm, c);
        for (v = 0; v < NVOICE; v++)     /* the voices sounding */
            cv_rect(232 - (NVOICE - v) * 10, 12, 7, 7, v < nv ? c : C_LINE);
        cv_blit(0, 178);
        return;
    }
    if (loom_tr.song_mode && loom_tr.playing)   /* the song playing: its map over the track tabs */
        song_map(2, 16);
    else
    for (t = 0; t < NTRK; t++) {         /* the tracks: the one picked lit, the muted dark */
        int32_t x = 2 + t * 48;
        int muted = loom_song.mute >> t & 1u;
        uint16_t c = t == ui.track ? TRK_COL[t] : C_LINE;
        cv_rect(x, 2, 44, 16, c);
        cv_text(x + 10, 4, &FONT_XS, TRK_SHORT[t], t == ui.track ? C_BLACK : muted ? C_DIM : C_WHITE);
        if (muted)
            cv_rect(x + 6, 10, 32, 1, t == ui.track ? C_BLACK : C_GRAY);
    }
    for (s = 0; s < NSTEPS; s++) {       /* the steps of the track picked */
        const step_t *x = &pt->s[ui.track][s];
        int32_t cx = s * 15, cy = 24;
        int play = loom_tr.playing && loom_tr.step == s && loom_tr.pat == loom_tr.next_pat;
        uint16_t c = s >= pt->len ? C_BLACK : x->note ? TRK_COL[ui.track] : (s % 4 == 0 ? C_DIM : C_LINE);
        if (s == ui.held_step)
            c = C_WHITE;
        cv_rect(cx + 1, cy, 13, 22, c);
        if (play)
            cv_rect(cx + 1, cy + 24, 13, 3, C_WHITE);
        if (x->note && (x->lid[0] || x->lid[1]))
            cv_rect(cx + 5, cy + 2, 5, 3, C_BLACK);    /* a lock on it */
    }
    if (ui.held_step >= 0 && ui.track == 0 && pt->s[0][ui.held_step].note) {
        note_name(pt->s[0][ui.held_step].note, n);
        cv_text(4, 50, &FONT_XS, n, C_WHITE);
    } else if (ui.step_mode) {
        cv_text(4, 50, &FONT_XS, "STEP MODE", C_GRAY);
    }
    cv_blit(0, 178);
}

void app_ui_init(void)
{
    int k;
    touch_on(1);
    for (k = 0; k < NKEYS; k++)
        ui.key_note[k] = -1;
    lcd_fill(0, 0, 240, 240, C_BLACK);
    ui.redraw = 15;
}

/* the start: threads weave in from the edges and the name comes up through them (about two seconds; a key or button
 * skips it) */
#define INTRO_MS 2400u
static uint32_t intro_at;
static uint8_t intro_done;
static void draw_intro_band(int32_t y0, uint32_t ms)
{
    static const uint16_t TC[8] = {RGB(90, 210, 255), RGB(160, 130, 255), RGB(255, 130, 170), RGB(255, 190, 100),
                                   RGB(130, 235, 120), RGB(120, 170, 255), RGB(220, 120, 255), RGB(255, 230, 120)};
    float t = (float)ms * 0.001f, gather = fm_clampf((t - 0.3f) / 1.3f, 0.0f, 1.0f);
    int th;
    cv_begin(240, 120, C_BLACK);
    for (th = 0; th < 8; th++) {         /* eight threads, each a moving sine that draws in to the middle */
        float amp = 70.0f * (1.0f - gather) + 6.0f, ph = t * (1.3f + 0.17f * (float)th) + (float)th * 0.8f;
        float yc = 120.0f + ((float)th - 3.5f) * 26.0f * (1.0f - gather);
        int32_t x, px = 0, py = 0, reach = (int32_t)(fm_clampf(t / 0.5f, 0.0f, 1.0f) * 240.0f);
        for (x = 0; x <= reach; x += 4) {
            int32_t y = (int32_t)(yc + amp * fm_sinf((float)x * 0.026f * (1.0f + 0.1f * (float)th) + ph)) - y0;
            if (x)
                cv_line(px, py, x, y, TC[th]);
            px = x;
            py = y;
        }
    }
    if (t > 1.2f && y0 == 120) {         /* the name, under the knot */
        uint16_t c = t > 1.6f ? C_WHITE : C_GRAY;
        int32_t w = text_w(&FONT_L, "LOOM");
        cv_text(120 - w / 2, 150 - y0, &FONT_L, "LOOM", c);
        if (t > 1.7f)
            cv_text(120 - text_w(&FONT_XS, "WAVETABLE GROOVEBOX") / 2, 190 - y0, &FONT_XS, "WAVETABLE GROOVEBOX", C_GRAY);
    }
}
static int intro_frame(uint32_t now)     /* 1 while the intro has the screen */
{
    uint32_t ms;
    if (intro_done)
        return 0;
    if (!intro_at)
        intro_at = now ? now : 1u;
    ms = now - intro_at;
    if (ms >= INTRO_MS || ui.keys || ui.btn) {
        intro_done = 1;
        lcd_fill(0, 0, 240, 240, C_BLACK);
        ui.redraw = 15;
        return 0;
    }
    draw_intro_band(0, ms);
    cv_blit(0, 0);
    draw_intro_band(120, ms);
    cv_blit(0, 120);
    return 1;
}

void app_frame(void)
{
    uint32_t now = plat_ms();
    static uint32_t flash_seen, lit_until;
    input();
    ann_tick(now);
    if (intro_frame(now))
        return;
    {                                    /* the strip comes and goes; while hidden, it shows the voices */
        static int was_shown = -1, was_voices = -1;
        int sh = strip_shown(), nv = eng_voices();
        if (sh != was_shown || (!sh && nv != was_voices))
            ui.redraw |= 8;
        was_shown = sh;
        was_voices = nv;
    }
    if (ui.msg_until && now >= ui.msg_until) {
        ui.msg_until = 0;
        ui.redraw |= 1;
    }
    if (ui.touched >= 0 && now - ui.touched_at >= 600u && lit_until != ui.touched_at) {
        lit_until = ui.touched_at;
        ui.redraw |= 6;
    }
    if (loom_tr.step != ui.last_step || loom_tr.pat != ui.last_pat || loom_tr.playing != ui.last_play) {
        ui.last_step = loom_tr.step;
        ui.last_pat = loom_tr.pat;
        ui.last_play = loom_tr.playing;
        ui.redraw |= 8 | (loom_tr.pat != ui.last_pat ? 1 : 0);
        ui.redraw |= 1;
    }
    {                                    /* the moving parts: the visuals 30 times a second, the pages' pictures 20 */
        static uint8_t was_pop;
        int busy = loom_tr.playing || eng_voices();
        uint32_t every = ui.visual ? (busy || ui.visual == VIS_AMBIENT ? 33u : 200u) : 50u;
        if ((ui.visual || ((ui.page <= PG_OSC_B || ui.page == PG_LFO) && busy)) && now - ui.view_at >= every)
            ui.redraw |= 2;
        if (pop_on() != was_pop) {       /* the pop-up comes and goes */
            was_pop = (uint8_t)pop_on();
            ui.redraw |= 2;
        }
    }
    (void)flash_seen;
    if (ui.visual == VIS_AMBIENT)        /* the whole screen is the ambient's */
        ui.redraw &= 2;
    if (ui.redraw & 1)
        draw_header();
    if (ui.redraw & 2) {
        ui.view_at = now;
        draw_view();
    }
    if (ui.redraw & 4)
        draw_params();
    if (ui.redraw & 8)
        draw_steps();
    ui.redraw = 0;
}

/* ------------------------------------------------------------ the host's checks --- */
#ifdef PLAT_HOST
int app_expect(const char *what, int *got)
{
    if (!strcmp(what, "page"))
        *got = ui.page;
    else if (!strcmp(what, "track"))
        *got = ui.track;
    else if (!strcmp(what, "playing"))
        *got = loom_tr.playing;
    else if (!strcmp(what, "step"))
        *got = loom_tr.step;
    else if (!strcmp(what, "pat"))
        *got = loom_tr.pat;
    else if (!strcmp(what, "next_pat"))
        *got = loom_tr.next_pat;
    else if (!strcmp(what, "slot"))
        *got = loom_tr.slot;
    else if (!strcmp(what, "voices"))
        *got = eng_voices();
    else if (!strcmp(what, "mute"))
        *got = loom_song.mute;
    else if (!strcmp(what, "dirty"))
        *got = ui.dirty;
    else if (!strcmp(what, "visual"))
        *got = ui.visual;
    else if (!strcmp(what, "preset"))
        *got = ui.preset;
    else if (!strcmp(what, "a_wave"))
        *got = loom_p[P_A_WAVE];
    else if (!strcmp(what, "cutoff"))
        *got = loom_p[P_CUTOFF];
    else if (what[0] == 's' && what[1] >= '0' && what[1] <= '4' && what[2] == '_')   /* sT_N: track T's step N note */
        *got = cur_pat()->s[what[1] - '0'][atoi(what + 3) % NSTEPS].note;
    else if (what[0] == 'l' && what[1] >= '0' && what[1] <= '4' && what[2] == '_')   /* lT_N: its first lock's param + 1 */
        *got = cur_pat()->s[what[1] - '0'][atoi(what + 3) % NSTEPS].lid[0];
    else
        return 0;
    return 1;
}
#endif
