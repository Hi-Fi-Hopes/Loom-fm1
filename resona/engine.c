/* SPDX-License-Identifier: MPL-2.0 */
/* Resona's engine: a physical-modelling voice. An exciter (a mallet's strike, its contact noise, a steady bow or
 * breath, dust: small random hits) sets two objects ringing: A, modal (up to 24 tuned modes, each a two-pole
 * resonator, laid out by a model: bars, bells, bowls, plates, drums, tines, reeds, strings, tubes), and B, a waveguide
 * (a string or a tube: a delay line closed on itself through a damping filter). They are joined side by side or one
 * into the other. Then a filter, four envelopes a voice, four LFOs, the mod matrix, the arpeggiator, sympathetic
 * strings and Chapmania's effects. Runs in the audio interrupt (app_render); compiled apart at -O2 (fm1.toml o2).
 * Float only, no double (the FM-1's FPU is single precision). Grew from Chapmania's engine (weft/engine.c): the
 * voices' handling, envelopes, LFOs, matrix, arpeggiator, effects, the note limit and the second core are its. */
/* The per-sample loops (engine_hot.inc: voice_block, sym_block, fx_block) run from RAM (PLAT_RAM_CODE: no flash
 * cache misses), with a second copy in the flash (eng_code_ram, the MPE page's CODE). Every helper they use is
 * inlined (the always_inline below); eng_render's once-a-block work stays in the flash and calls them through
 * PLAT_FAR. */
#define inline inline __attribute__((always_inline))
#include "resona.h"
#include "fastmath.h"
#include "plat.h"                        /* PLAT_POOL */

int8_t weft_p[NPARAM];
weft_view_t weft_view;
int16_t weft_scope[SCOPE_N];
volatile uint32_t weft_scope_w;

#define INV_SR (1.0f / WEFT_SR)
#define SUB 16u                          /* samples per control sub-block: envelopes, LFOs, filters' tuning */
#define SUB_DT ((float)SUB * INV_SR)

/* ------------------------------------------------------------ helpers --- */
static uint32_t rng = 0x2545F491u;
static inline float noise(void)          /* white, -1..1 */
{
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return (float)(int32_t)rng * (1.0f / 2147483648.0f);
}
static inline float wrap1(float x) { return x - fm_floorf(x); }
static inline float u7(int v) { return (float)v * (1.0f / 127.0f); }   /* 0..127 -> 0..1 */
static inline float s64(int v) { return (float)v * (1.0f / 64.0f); }   /* -64..63 -> -1..1 */
static inline float env_time(int v)      /* 0..127 -> 1 ms .. ~8 s */
{
    return 0.001f * fm_exp2f(u7(v) * 13.0f);
}
static inline float midi_hz(float note) { return 440.0f * fm_exp2f((note - 69.0f) * (1.0f / 12.0f)); }

/* (0.15.5) a sine by table: 2048 points a turn, read between two (error under 1.2e-6, as small as fm_sinf's own).
 * On the FM-1 a sine worked out sample by sample (a range reduction and a 13th-degree polynomial, each step waiting
 * on the last) cost the newer engines most of their time; a table read is a few steps. The argument is in turns. */
#define TS_N 1024
static float ts_tab[TS_N + 1] PLAT_POOL;   /* (0.15.6: in the pool, the RAM's .bss is nearly full) */
static inline float tsin(float t)        /* any t (negative too) */
{
    float x = t * (float)TS_N, f;
    int32_t i = (int32_t)x;
    if ((float)i > x)
        i--;
    f = x - (float)i;
    i &= TS_N - 1;
    return ts_tab[i] + (ts_tab[i + 1] - ts_tab[i]) * f;
}
static inline float tsin_p(float t)      /* t >= 0 */
{
    float x = t * (float)TS_N, f;
    int32_t i = (int32_t)x;
    f = x - (float)i;
    i &= TS_N - 1;
    return ts_tab[i] + (ts_tab[i + 1] - ts_tab[i]) * f;
}
static void ts_init(void)
{
    int i;
    for (i = 0; i < TS_N; i++)
        ts_tab[i] = fm_sinf(6.28318530717959f * (float)i / (float)TS_N);
    ts_tab[TS_N] = ts_tab[0];
}
/* one SVF step (the TPT form): g = tan(pi fc / sr), k = 2 - 2 res */
typedef struct { float ic1, ic2; } svf_t;
static inline void svf(svf_t *f, float g, float k, float x, float *lp, float *bp, float *hp)
{
    float a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;
    float v3 = x - f->ic2, v1 = a1 * f->ic1 + a2 * v3, v2 = f->ic2 + a2 * f->ic1 + a3 * v3;
    f->ic1 = 2.0f * v1 - f->ic1;
    f->ic2 = 2.0f * v2 - f->ic2;
    *lp = v2;
    *bp = v1;
    *hp = x - k * v1 - v2;
}
typedef struct { float a1, a2, a3, k; } svf_c;   /* (0.15.5) svf's coefficients, once a block: the divide in it was
                                                * done every sample */
static inline void svf_coefs(svf_c *c, float g, float k)
{
    c->a1 = 1.0f / (1.0f + g * (g + k));
    c->a2 = g * c->a1;
    c->a3 = g * c->a2;
    c->k = k;
}
static inline void svf_run(svf_t *f, const svf_c *c, float x, float *lp, float *bp, float *hp)
{
    float v3 = x - f->ic2, v1 = c->a1 * f->ic1 + c->a2 * v3, v2 = f->ic2 + c->a2 * f->ic1 + c->a3 * v3;
    f->ic1 = 2.0f * v1 - f->ic1;
    f->ic2 = 2.0f * v2 - f->ic2;
    *lp = v2;
    *bp = v1;
    *hp = x - c->k * v1 - v2;
}
/* a four-pole transistor-style ladder (zero-delay feedback, solved each sample; the drive before it
 * rounds it off): states in the voice's two SVFs, which LADDER leaves free. k 0..~4: 4 sings */
typedef struct { float G, k, c1, c2, c3, r, g4, inv, out; } ladder_c;   /* (0.13.4) a block's ladder coefficients */
static inline void ladder_coefs(ladder_c *c, float g, float k)
{
    float G = g / (1.0f + g), r = 1.0f / (1.0f + g), G2 = G * G;
    c->G = G;
    c->k = k;
    c->c1 = G2 * G * r;
    c->c2 = G2 * r;
    c->c3 = G * r;
    c->r = r;
    c->g4 = G2 * G2;
    c->inv = 1.0f / (1.0f + k * G2 * G2);
    c->out = 1.25f + 0.5f * k;
}
static inline float ladder(svf_t *a, svf_t *b, const ladder_c *c, float x)
{
    float G = c->G, k = c->k;
    float S = c->c1 * a->ic1 + c->c2 * a->ic2 + c->c3 * b->ic1 + c->r * b->ic2;
    float y4 = (c->g4 * x + S) * c->inv, u, v, y;
    u = fm_tanhf(x - k * y4);           /* the feedback's own saturation */
    v = (u - a->ic1) * G; y = v + a->ic1; a->ic1 = y + v; u = y;
    v = (u - a->ic2) * G; y = v + a->ic2; a->ic2 = y + v; u = y;
    v = (u - b->ic1) * G; y = v + b->ic1; b->ic1 = y + v; u = y;
    v = (u - b->ic2) * G; y = v + b->ic2; b->ic2 = y + v;
    return y * c->out;                      /* (the bass a high resonance takes, given back) */
}
static inline float g_of(float hz) { return fm_tanf(3.14159265f * fm_clampf(hz, 10.0f, 19000.0f) * INV_SR); }

/* ------------------------------------------------------------- models --- */
/* each model's modes as ratios to the note played (the 1.0 mode sounds the note), worked out at the start from the
 * physics of the shape: a free bar's modes go as the squares of its beam roots, a clamped tine's as a cantilever's, a
 * ring's (a bowl, a glass) as j (j^2 - 1) / sqrt(j^2 + 1), a drum's as Bessel zeros, a plate's as (m/a)^2 + n^2 */
static float md_ratio[NMODEL][NMODE] PLAT_POOL;
static float md_l2[NMODEL][NMODE] PLAT_POOL;     /* their log2 (INHARM's stretch) */
static const char *const MD_NAME[NMODEL] = {"BAR", "MARIMBA", "XYLO", "BELL", "BOWL", "GLASS", "PLATE", "DRUM", "TINE",
                                            "REED", "KALIMBA", "STRING", "TUBE", "GONG", "CHIME", "HARMONIC"};
const char *eng_model_name(int m) { return MD_NAME[(uint32_t)m % NMODEL]; }
float eng_model_ratio(int model, int k) { return md_ratio[(uint32_t)model % NMODEL][(uint32_t)k % NMODE]; }
static const char *const WG_NAME[NWG] = {"STRING", "TUBE", "BUZZ"};
const char *eng_wg_name(int t) { return WG_NAME[(uint32_t)t % NWG]; }

static void models_init(void)
{
    /* a church bell's partials from the prime: hum, prime, tierce (a minor third), quint, nominal, and on */
    static const float BELL[NMODE] = {0.5f, 1.0f, 1.19f, 1.5f, 2.0f, 2.51f, 2.66f, 3.01f, 3.36f, 4.0f, 4.17f, 4.53f,
                                      5.0f, 5.43f, 6.0f, 6.62f, 7.1f, 7.6f, 8.2f, 8.9f, 9.6f, 10.4f, 11.2f, 12.1f};
    /* a membrane's: zeros of the Bessel functions over the first */
    static const float DRUM[NMODE] = {1.0f, 1.593f, 2.136f, 2.295f, 2.653f, 2.917f, 3.155f, 3.5f, 3.598f, 3.647f,
                                      4.059f, 4.154f, 4.23f, 4.601f, 4.832f, 4.903f, 5.131f, 5.412f, 5.494f, 5.54f,
                                      5.651f, 5.977f, 6.209f, 6.248f};
    float bar[NMODE], cant[NMODE], pl[64];
    int k, m, n, np = 0;
    for (k = 0; k < NMODE; k++) {
        float b = k == 0 ? 4.7300f : k == 1 ? 7.8532f : k == 2 ? 10.9956f : (float)(2 * k + 3) * 1.5707963f;
        float c = k == 0 ? 1.8751f : k == 1 ? 4.6941f : k == 2 ? 7.8548f : (float)(2 * k + 1) * 1.5707963f;
        bar[k] = b * b / (4.7300f * 4.7300f);
        cant[k] = c * c / (1.8751f * 1.8751f);
    }
    for (m = 1; m <= 8; m++)             /* a plate 1.37 times as long as wide, its edges free to turn */
        for (n = 1; n <= 8; n++)
            if (np < 64)
                pl[np++] = (float)(m * m) / (1.37f * 1.37f) + (float)(n * n);
    for (m = 1; m < np; m++) {           /* (in order) */
        float t = pl[m];
        for (n = m - 1; n >= 0 && pl[n] > t; n--)
            pl[n + 1] = pl[n];
        pl[n + 1] = t;
    }
    for (k = 0; k < NMODE; k++) {
        float j = (float)(k + 2), ring = j * (j * j - 1.0f) / fm_sqrtf(j * j + 1.0f) / (6.0f / fm_sqrtf(5.0f));
        md_ratio[MD_BAR][k] = bar[k];
        md_ratio[MD_MARIMBA][k] = k == 0 ? 1.0f : k == 1 ? 3.99f : k == 2 ? 9.95f : bar[k] * (9.95f / 5.404f);
        md_ratio[MD_XYLO][k] = k == 0 ? 1.0f : k == 1 ? 3.0f : k == 2 ? 6.5f : bar[k] * (6.5f / 5.404f);
        md_ratio[MD_BELL][k] = BELL[k];
        md_ratio[MD_BOWL][k] = ring;
        md_ratio[MD_GLASS][k] = j * j * 0.25f;
        md_ratio[MD_PLATE][k] = pl[k] / pl[0];
        md_ratio[MD_DRUM][k] = DRUM[k];
        md_ratio[MD_TINE][k] = cant[k];
        md_ratio[MD_REED][k] = k ? cant[k] * 0.93f : 1.0f;
        md_ratio[MD_KALIMBA][k] = k ? cant[k] * 0.85f : 1.0f;
        md_ratio[MD_STRING][k] = (float)(k + 1) * fm_sqrtf(1.0f + 0.0004f * (float)((k + 1) * (k + 1))) / fm_sqrtf(1.0004f);
        md_ratio[MD_TUBE][k] = (float)(2 * k + 1);
        md_ratio[MD_GONG][k] = 1.0f + 0.38f * (float)k + 0.035f * fm_sinf(2.39f * (float)k) * fm_sqrtf((float)k);
        md_ratio[MD_CHIME][k] = bar[k] / bar[3] * 2.0f;   /* (the strike note an octave under the 4th mode) */
        md_ratio[MD_HARMONIC][k] = (float)(k + 1);
    }
    for (m = 0; m < NMODEL; m++)
        for (k = 0; k < NMODE; k++)
            md_l2[m][k] = fm_log2f(md_ratio[m][k]);
}

/* the sympathetic strings' chords (semitones over the root) */
#define NSY 4
static const int8_t SY_CHORD[NSYCHORD][NSY] = {{0, 12, 19, 24}, {0, 7, 12, 19}, {0, 4, 7, 12}, {0, 3, 7, 12},
                                               {0, 2, 7, 12}, {0, 5, 7, 12}, {0, 4, 7, 11}, {0, 3, 7, 10},
                                               {0, 4, 7, 14}, {0, 5, 10, 15}};
static const char *const SY_NAME[NSYCHORD] = {"OCTAVES", "FIFTHS", "MAJOR", "MINOR", "SUS2", "SUS4", "MAJ7", "MIN7",
                                              "ADD9", "QUARTAL"};
const char *eng_sy_chord_name(int c) { return SY_NAME[(uint32_t)c % NSYCHORD]; }
/* ---------------------------------------------------------- envelopes --- */
/* delay, attack (linear), hold, decay and release (exponential), stepped once a sub-block */
enum { ENV_IDLE, ENV_DLY, ENV_ATK, ENV_HOLD, ENV_DEC, ENV_SUS, ENV_REL };
typedef struct {
    uint8_t stage;
    float lvl, t;                        /* t: seconds into a timed stage (delay, hold) */
} env_t;
typedef struct { float dly, atk, hold, dec, sus, rel; } envc_t;   /* per sub-block */
static envc_t ec[NENV];

static void env_coefs(envc_t *c, const int8_t *p)
{
    c->dly = p[E_DLY] ? env_time(p[E_DLY]) - 0.001f : 0.0f;
    c->atk = SUB_DT / env_time(p[E_ATK]);
    c->hold = p[E_HOLD] ? env_time(p[E_HOLD]) - 0.001f : 0.0f;
    c->dec = fm_expf(-SUB_DT * 4.0f / env_time(p[E_DEC]));   /* ~-35 dB over the time */
    c->sus = u7(p[E_SUS]);
    c->rel = fm_expf(-SUB_DT * 4.0f / env_time(p[E_REL]));
}
static inline void env_gate(env_t *e, const envc_t *c)
{
    e->t = 0.0f;
    e->stage = c->dly > 0.0f ? ENV_DLY : ENV_ATK;
}
static inline float env_step(env_t *e, const envc_t *c)
{
    switch (e->stage) {
    case ENV_DLY:
        if ((e->t += SUB_DT) >= c->dly)
            e->stage = ENV_ATK;
        break;
    case ENV_ATK:
        if ((e->lvl += c->atk) >= 1.0f) {
            e->lvl = 1.0f;
            e->t = 0.0f;
            e->stage = c->hold > 0.0f ? ENV_HOLD : ENV_DEC;
        }
        break;
    case ENV_HOLD:
        if ((e->t += SUB_DT) >= c->hold)
            e->stage = ENV_DEC;
        break;
    case ENV_DEC:
        e->lvl = c->sus + (e->lvl - c->sus) * c->dec;
        if (e->lvl - c->sus < 0.0005f)
            e->stage = ENV_SUS;
        break;
    case ENV_SUS: e->lvl = c->sus; break;
    case ENV_REL:
        e->lvl *= c->rel;
        if (e->lvl < 0.0002f) {
            e->lvl = 0.0f;
            e->stage = ENV_IDLE;
        }
        break;
    default: break;
    }
    return e->lvl;
}

/* ------------------------------------------------------------- voices --- */
#define WG_N 2048u                       /* object B's delay line: a period down to 21.5 Hz */
static int16_t wg_buf[NVOICE][WG_N];     /* (int16: 32 KB; a float line would be 64) */
#define WG_ONE 16384.0f                  /* the line's 1.0 */
typedef struct {
    int note;                            /* -1 free */
    uint32_t age;
    int32_t gate_left;                   /* samples until an arpeggiated note lets go (-1: held until note off) */
    float vel, pitch, pitch_target;      /* pitch in semitones (MIDI note numbers), glided */
    /* the exciter */
    float x_t, x_len, x_amp;             /* the strike: samples into it, its length, its height (its area is 1) */
    float nz_lp, ex_lp;                  /* the bow's colour, the dust's softening */
    float bl;                            /* object B's pluck: a burst of noise a period long, softened by HARDNESS */
    int32_t wg_left;                     /* (its samples still to come) */
    float swell;                         /* the bow: 0..1, rising at SWELL's rate while held */
    /* object A: its modes' states and coefficients (2 r cos w, r^2, the input's gain), the ratios in use, the decay
     * factors and the levels, and what those were worked out for */
    float y1[NMODE], y2[NMODE], c1[NMODE], c2[NMODE], cb[NMODE], rt[NMODE], rr[NMODE], g[NMODE];
    float k_ih, k_beat, k_t60, k_mat, k_hz, k_pos, k_bri, k_f;   /* (k_f: the pitch the coefficients are for) */
    int k_model, k_nm;
    /* object B */
    uint32_t wg_w;
    float wg_lp, wg_ax, wg_ay;
    uint32_t life;                       /* samples since the strike (a voice is never freed in its first 0.1 s) */
    float pk;                            /* the block's loudest (before the amp): a voice that has died away is freed */
    env_t env[NENV];
    float amp_prev;                      /* the amp's gain at the end of the last sub-block (ramped across the next) */
    svf_t fa[2], fb[2];                  /* the filter, left [0] and right [1] (the ladder takes both) */
    float pan;
    float drift, drift_v;
    float rnd;                           /* the matrix's RANDOM: one value a note, -1..1 */
    float press;                         /* its own key's pressure (poly aftertouch), 0..1 */
    uint8_t ch;                          /* MPE: its member channel (0: none, the whole sound's controls) */
    uint8_t sus, released, strike;
    /* (0.3) a drum kit's drum: which, choked, and its layer's state (the tone's phase, its sweep still to go, its
     * level; the noise's level, its filters, the bursts still to come and the samples to the next) */
    uint8_t kd, choked, n_left;
    int32_t n_next;
    float t_ph, t_df, t_a, n_a, n_hl, n_z;
    /* (0.3.1) a voice taken for a new note (or shed) fades out over FADE_SUB sub-blocks (3 ms) before the new note
     * starts on it from rest: a ringing body retuned at once clicked. fade: sub-blocks left, fade_a its gain then;
     * the note waiting (p_pend), and whether it was let go while it waited (p_off) */
    uint8_t fade, p_pend, p_off, p_leg, p_ch;
    int p_note;
    int32_t p_gate;
    float p_vel, fade_a;
} voice_t;
#define FADE_SUB 8

static voice_t vc[NVOICE];
static uint32_t age_clock;
static uint8_t sustain;
static float bend_semi, wheel, pressure, slide;
static float mpe_bend[16], mpe_press[16], mpe_slide[16];   /* MPE: each member channel's own, -1..1 / 0..1 / 0..1 */
static uint8_t start_ch, off_ch;         /* the channel of the note being started / let go (MPE; 0 otherwise) */
static float gmod[ND];                   /* the whole sound's modulation (the effects' mixes), once a sub-block */
static int nvoice_live = 6;
static float sy_root = 48.0f;            /* the sympathetic strings' root: the newest note (or the scale's root) */
/* the notes sounding, as keys from base (27 of them), each folded by octaves onto the keys: *gated the ones still
 * held (or the arpeggiator's), the result those ringing out after release (above -26 dB) */
uint32_t eng_note_keys(int base, uint32_t *gated)
{
    uint32_t g = 0, r = 0;
    int i;
    for (i = 0; i < NVOICE; i++) {
        int n = vc[i].note, st = vc[i].env[0].stage;
        if (n < 0 || st == ENV_IDLE)
            continue;
        while (n < base)
            n += 12;
        while (n > base + 26)
            n -= 12;
        if (st != ENV_REL)
            g |= 1u << (n - base);
        else if (vc[i].env[0].lvl > 0.05f)
            r |= 1u << (n - base);
    }
    *gated = g;
    return r & ~g;
}

/* the note limit the FM-1's own processor sets (Chapmania 0.13.4): each block's render time is measured; with no
 * voice sounding it gives the fixed part (the effects), with some the share of a voice; a new note may take a free
 * voice only while the fixed part and one voice more stay under LD_BUDGET of the time a block has, else it takes the
 * place of the oldest note (a released one first). The host renders with every voice (its tests are the same each run). */
#define LD_BUDGET 0.72f                  /* (of the PEAK load; the estimates below follow the peaks) */
uint32_t eng_t0;                         /* when the audio interrupt began (app_render): the MIDI read counted too */
static float ld_idle = 0.25f, ld_voice = 0.10f;
static int ld_cap = NVOICE;

static int held_count;                   /* keys down (for the LFOs' key sync and the delay / fade) */
static float lfo_since;                  /* seconds since the LFOs were last restarted by a key */
static uint8_t lfo_restart;

/* ---------------------------------------------------------- the drum kits --- */
/* (0.3) KIT: each key a drum, by its place in the octave (C kick .. B), the same in every octave. A drum is the
 * strike into object A (a model, its own pitch, decay, material, position, brightness and modes) plus a layer the
 * modes can't make: a tone whose pitch sweeps from f0 to f1 (a kick's thump, a tom's fall, a bayan's rise) and a
 * noise burst through a high pass and a low pass (snare wires, hats, claps: several bursts). Hats choke: a closed
 * one (group 1) stops an open one (group 2). TUNE, DECAY, SNAP (the noise), TONE (brightness) and CRUNCH (drive and
 * fewer levels) act on the whole kit. */
typedef struct {
    const char *name;
    int8_t model, nm;                    /* object A: its model and modes (0: no body) */
    uint8_t note;                        /* the body's pitch */
    float t60, mat, pos, bri, ih, la;    /* decay (s), material 0..8, strike position, brightness, inharm, level */
    float hard, contact;                 /* the strike: its length (samples), the noise on it */
    float f0, f1, sw, tdec, tl;          /* the tone: Hz from, Hz to, the sweep's time (s), its decay (s), its level */
    float nl, ndec, hp, lp;              /* the noise: level, decay (s), high pass, low pass (Hz) */
    uint8_t bursts, choke;               /* the noise's bursts (a clap's), the hats' choke group */
} drum_t;
#define NB_ 0, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f   /* (no noise) */
static const drum_t KIT[NKIT - 1][12] = {
    {   /* STUDIO: an acoustic-electric kit */
        {"KICK", MD_DRUM, 8, 31, 0.30f, 2.0f, 0.10f, 0.25f, 0.5f, 0.45f, 22, 0.1f, 160, 48, 0.035f, 0.40f, 0.95f,
         0.12f, 0.006f, 2000, 8000, 1, 0},
        {"RIM", MD_BAR, 6, 79, 0.06f, 3.0f, 0.20f, 0.80f, 0.5f, 1.00f, 3, 0.3f,
         0, 0, 0, 0, 0, 0.40f, 0.010f, 3000, 10000, 1, 0},
        {"SNARE", MD_DRUM, 10, 55, 0.22f, 4.0f, 0.25f, 0.60f, 0.5f, 0.55f, 10, 0.2f, 240, 185, 0.020f, 0.12f, 0.35f,
         0.60f, 0.180f, 1500, 9000, 1, 0},
        {"CLAP", MD_DRUM, 0, 60, 0.05f, 0.0f, 0.20f, 0.50f, 0.5f, 0.00f, 4, 0.0f,
         0, 0, 0, 0, 0, 1.60f, 0.120f, 900, 3500, 4, 0},
        {"LOW TOM", MD_DRUM, 8, 45, 0.50f, 2.0f, 0.18f, 0.40f, 0.5f, 0.70f, 14, 0.1f, 140, 100, 0.080f, 0.30f, 0.40f,
         0.08f, 0.020f, 1500, 6000, 1, 0},
        {"MID TOM", MD_DRUM, 8, 50, 0.45f, 2.0f, 0.18f, 0.40f, 0.5f, 0.70f, 12, 0.1f, 190, 135, 0.070f, 0.26f, 0.40f,
         0.08f, 0.020f, 1500, 6000, 1, 0},
        {"CLOSED HAT", MD_PLATE, 12, 96, 0.05f, 1.0f, 0.30f, 0.90f, 0.8f, 0.25f, 2, 0.2f,
         0, 0, 0, 0, 0, 1.40f, 0.035f, 7000, 14000, 1, 1},
        {"HIGH TOM", MD_DRUM, 8, 57, 0.40f, 2.0f, 0.18f, 0.40f, 0.5f, 0.70f, 10, 0.1f, 250, 180, 0.060f, 0.22f, 0.40f,
         0.08f, 0.020f, 1500, 6000, 1, 0},
        {"OPEN HAT", MD_PLATE, 12, 96, 0.50f, 1.0f, 0.30f, 0.90f, 0.8f, 0.25f, 2, 0.2f,
         0, 0, 0, 0, 0, 1.00f, 0.450f, 7000, 14000, 1, 2},
        {"CRASH", MD_GONG, 18, 84, 1.60f, 1.0f, 0.30f, 0.90f, 0.75f, 0.30f, 3, 0.2f, 0, 0, 0, 0, 0,
         0.45f, 1.200f, 5000, 13000, 1, 0},
        {"RIDE", MD_BELL, 16, 88, 2.00f, 1.0f, 0.25f, 0.85f, 0.6f, 0.35f, 2, 0.1f, 0, 0, 0, 0, 0,
         0.15f, 0.600f, 6000, 14000, 1, 0},
        {"COWBELL", MD_BAR, 6, 72, 0.25f, 2.0f, 0.20f, 0.70f, 0.5f, 0.70f, 4, 0.1f, 800, 800, 0.01f, 0.20f, 0.25f,
         NB_},
    },
    {   /* LOFI: a drum machine through an old sampler (with CRUNCH and the lo-fi effect in its presets) */
        {"BOOM KICK", MD_DRUM, 4, 29, 0.40f, 3.0f, 0.10f, 0.20f, 0.5f, 0.30f, 30, 0.0f,
         120, 45, 0.050f, 0.70f, 1.60f, 0.06f, 0.004f, 1500, 5000, 1, 0},
        {"CLICK", MD_BAR, 4, 84, 0.03f, 3.0f, 0.20f, 0.70f, 0.5f, 0.70f, 3, 0.4f, 0, 0, 0, 0, 0,
         0.15f, 0.006f, 2000, 7000, 1, 0},
        {"DUSTY SNARE", MD_DRUM, 8, 54, 0.18f, 4.0f, 0.25f, 0.45f, 0.5f, 0.40f, 14, 0.2f, 210, 175, 0.020f, 0.10f, 0.40f,
         0.55f, 0.140f, 1200, 5000, 1, 0},
        {"SOFT CLAP", MD_DRUM, 0, 60, 0.05f, 0.0f, 0.20f, 0.50f, 0.5f, 0.00f, 6, 0.0f,
         0, 0, 0, 0, 0, 1.40f, 0.140f, 800, 2500, 3, 0},
        {"LOW TOM", MD_DRUM, 4, 43, 0.30f, 3.0f, 0.15f, 0.30f, 0.5f, 0.35f, 18, 0.0f, 110, 80, 0.090f, 0.45f, 0.60f,
         NB_},
        {"MID TOM", MD_DRUM, 4, 48, 0.28f, 3.0f, 0.15f, 0.30f, 0.5f, 0.35f, 16, 0.0f, 150, 110, 0.080f, 0.40f, 0.60f,
         NB_},
        {"CLOSED HAT", MD_PLATE, 8, 94, 0.04f, 1.0f, 0.30f, 0.60f, 0.8f, 0.15f, 3, 0.2f,
         0, 0, 0, 0, 0, 1.40f, 0.030f, 6000, 9000, 1, 1},
        {"HIGH TOM", MD_DRUM, 4, 53, 0.26f, 3.0f, 0.15f, 0.30f, 0.5f, 0.35f, 14, 0.0f, 200, 150, 0.070f, 0.35f, 0.60f,
         NB_},
        {"OPEN HAT", MD_PLATE, 8, 94, 0.30f, 1.0f, 0.30f, 0.60f, 0.8f, 0.15f, 3, 0.2f,
         0, 0, 0, 0, 0, 1.00f, 0.250f, 6000, 9000, 1, 2},
        {"SWISH", MD_GONG, 8, 82, 0.80f, 2.0f, 0.30f, 0.50f, 0.75f, 0.15f, 4, 0.2f, 0, 0, 0, 0, 0,
         0.40f, 0.700f, 3000, 8000, 1, 0},
        {"SHAKER", MD_DRUM, 0, 60, 0.05f, 0.0f, 0.20f, 0.50f, 0.5f, 0.00f, 4, 0.0f,
         0, 0, 0, 0, 0, 1.00f, 0.060f, 4000, 9000, 2, 0},
        {"COWBELL", MD_BAR, 2, 73, 0.20f, 2.0f, 0.20f, 0.50f, 0.5f, 0.50f, 5, 0.0f, 540, 540, 0.01f, 0.18f, 0.35f,
         NB_},
    },
    {   /* HAND: congas, bongos, tabla, frame drums, udu, shaker */
        {"CONGA LOW", MD_DRUM, 10, 52, 0.45f, 3.0f, 0.15f, 0.40f, 0.5f, 0.90f, 18, 0.1f, 200, 188, 0.020f, 0.20f, 0.20f,
         0.05f, 0.010f, 1500, 6000, 1, 0},
        {"CONGA SLAP", MD_DRUM, 12, 57, 0.12f, 4.0f, 0.40f, 0.80f, 0.5f, 1.00f, 3, 0.5f,
         0, 0, 0, 0, 0, 0.80f, 0.030f, 1500, 7000, 1, 0},
        {"CONGA HIGH", MD_DRUM, 10, 57, 0.40f, 3.0f, 0.15f, 0.45f, 0.5f, 0.90f, 16, 0.1f, 230, 220, 0.020f, 0.18f, 0.20f,
         0.05f, 0.010f, 1500, 6000, 1, 0},
        {"BONGO LOW", MD_DRUM, 10, 64, 0.25f, 3.0f, 0.20f, 0.55f, 0.5f, 1.40f, 6, 0.2f,
         0, 0, 0, 0, 0, 0.08f, 0.010f, 2000, 8000, 1, 0},
        {"BONGO HIGH", MD_DRUM, 10, 70, 0.20f, 3.0f, 0.20f, 0.60f, 0.5f, 1.40f, 5, 0.2f,
         0, 0, 0, 0, 0, 0.08f, 0.010f, 2000, 8000, 1, 0},
        {"TABLA NA", MD_DRUM, 10, 62, 0.90f, 1.0f, 0.08f, 0.70f, 0.10f, 0.80f, 4, 0.1f, 0, 0, 0, 0, 0, NB_},
        {"TABLA TIN", MD_DRUM, 10, 62, 0.15f, 2.0f, 0.30f, 0.60f, 0.10f, 0.80f, 5, 0.2f, 0, 0, 0, 0, 0, NB_},
        {"TABLA GE", MD_DRUM, 8, 43, 0.60f, 2.0f, 0.15f, 0.30f, 0.5f, 0.80f, 14, 0.0f, 85, 112, 0.150f, 0.50f, 0.60f,
         NB_},
        {"FRAME DRUM", MD_DRUM, 10, 41, 0.70f, 4.0f, 0.12f, 0.25f, 0.5f, 1.00f, 30, 0.0f, 70, 65, 0.050f, 0.40f, 0.30f,
         NB_},
        {"FRAME TEK", MD_DRUM, 12, 69, 0.10f, 4.0f, 0.45f, 0.70f, 0.5f, 1.20f, 3, 0.4f,
         0, 0, 0, 0, 0, 0.50f, 0.020f, 2500, 9000, 1, 0},
        {"UDU", MD_BOWL, 6, 48, 0.70f, 2.0f, 0.20f, 0.30f, 0.5f, 0.70f, 25, 0.0f, 100, 150, 0.200f, 0.50f, 0.50f,
         NB_},
        {"SHAKER", MD_DRUM, 0, 60, 0.05f, 0.0f, 0.20f, 0.50f, 0.5f, 0.00f, 4, 0.0f,
         0, 0, 0, 0, 0, 1.00f, 0.070f, 4000, 11000, 2, 0},
    },
};
const char *eng_kit_drum(int kit, int k)
{
    if (kit <= KIT_OFF || kit >= NKIT)
        return "";
    return KIT[kit - 1][(uint32_t)k % 12u].name;
}

static void voice_init(int best, int note, float vel, int32_t gate, int legato, uint8_t ch);

static void voice_start(int note, float vel, int32_t gate, int legato)
{
    int i, best = 0, mode = weft_p[P_V_MODE], n = mode == VM_POLY ? nvoice_live : 1;
    uint32_t oldest = 0xFFFFFFFFu;
    if (mode != VM_POLY) {
        best = 0;
    } else {
        int sounding = 0;
        for (i = 0; i < n; i++)          /* the same note again: that voice (struck again, still ringing) */
            if (vc[i].note == note && vc[i].ch == start_ch)
                goto found;
        for (i = 0; i < n; i++)
            sounding += vc[i].env[0].stage != ENV_IDLE || vc[i].p_pend;
        if (sounding < ld_cap)           /* (the processor's limit: at it, the oldest gives way) */
            for (i = 0; i < n; i++)
                if (vc[i].env[0].stage == ENV_IDLE && !vc[i].p_pend)
                    goto found;
        /* (0.3.1) the oldest SOUNDING voice gives way, a released one first. Before, a voice at rest could be taken
         * here (at rest, a voice keeps its last released flag and age), so the limit never held */
        for (i = 0; i < n; i++)
            if (vc[i].env[0].stage != ENV_IDLE && (vc[i].released || vc[i].p_pend) && vc[i].age < oldest) {
                oldest = vc[i].age;
                best = i;
            }
        if (oldest == 0xFFFFFFFFu)
            for (i = 0; i < n; i++)
                if (vc[i].env[0].stage != ENV_IDLE && vc[i].age < oldest) {
                    oldest = vc[i].age;
                    best = i;
                }
        if (oldest == 0xFFFFFFFFu)       /* (none sounding: any at rest) */
            for (i = 0; i < n; i++)
                if (vc[i].env[0].stage == ENV_IDLE && !vc[i].p_pend) {
                    best = i;
                    break;
                }
        {                                /* (0.3.1) a voice still heard fades out first; the note waits 3 ms for it */
            voice_t *v = &vc[best];
            if (v->env[0].stage != ENV_IDLE && (v->p_pend || v->amp_prev > 1e-4f)) {
                if (!v->p_pend) {
                    v->fade = FADE_SUB;
                    v->fade_a = v->amp_prev;
                }
                v->p_pend = 1;
                v->p_off = 0;
                v->p_note = note;
                v->p_vel = vel;
                v->p_gate = gate;
                v->p_leg = (uint8_t)legato;
                v->p_ch = start_ch;
                v->note = note;          /* (its note off finds it) */
                v->ch = start_ch;
                v->released = 0;
                v->age = ++age_clock;    /* (not taken again at once) */
                return;
            }
        }
        i = best;
    found:
        best = i;
        if (vc[best].p_pend) {           /* (the same note again while it waits: it starts as it was going to) */
            vc[best].p_off = 0;
            vc[best].p_vel = vel;
            return;
        }
    }
    voice_init(best, note, vel, gate, legato, start_ch);
}

/* a note started on voice best (fresh from rest, or a ringing one struck again) */
static void voice_init(int best, int note, float vel, int32_t gate, int legato, uint8_t ch)
{
    int i, mode = weft_p[P_V_MODE];
    float glide_from = -1.0f;
    for (i = 0; i < NVOICE; i++)         /* the newest voice sounding: where a glide starts */
        if (i != best && vc[i].env[0].stage != ENV_IDLE && vc[i].age == age_clock && age_clock)
            glide_from = vc[i].pitch;
    if (vc[best].age == age_clock && age_clock && vc[best].env[0].stage != ENV_IDLE)
        glide_from = vc[best].pitch;
    {
        voice_t *v = &vc[best];
        int fresh = v->env[0].stage == ENV_IDLE, e;
        v->note = note;
        v->age = ++age_clock;
        v->gate_left = gate;
        v->vel = vel;
        v->strike = 1;                   /* (struck at its first block) */
        v->kd = (uint8_t)(note % 12);
        v->choked = 0;
        if (weft_p[P_KIT] > KIT_OFF && weft_p[P_KIT] < NKIT && KIT[weft_p[P_KIT] - 1][v->kd].choke == 1) {
            int c;                       /* a closed hat stops an open one */
            for (c = 0; c < NVOICE; c++)
                if (c != best && vc[c].env[0].stage != ENV_IDLE && KIT[weft_p[P_KIT] - 1][vc[c].kd].choke == 2)
                    vc[c].choked = 1;
        }
        v->life = 0;
        weft_view.since = 0.0f;
        weft_view.vel = vel;
        weft_view.note = (uint8_t)note;
        weft_view.notes_n++;
        if (weft_p[P_SC_MODE] == 0)
            sy_root = (float)(36 + note % 12);
        v->rnd = noise();
        v->press = 0.0f;
        v->ch = ch;
        v->fade = v->p_pend = v->p_off = 0;
        v->pitch_target = (float)note;
        if (weft_p[P_V_GLIDE] > 0 && glide_from >= 0.0f && (mode != VM_LEGATO || !fresh))
            v->pitch = glide_from;
        else
            v->pitch = (float)note;
        if (fresh) {                     /* a voice from rest: its objects still (a stolen one rings on, struck again) */
            uint32_t k;
            for (k = 0; k < NMODE; k++)
                v->y1[k] = v->y2[k] = 0.0f;
            for (k = 0; k < WG_N; k++)
                wg_buf[best][k] = 0;
            v->wg_lp = v->wg_ax = v->wg_ay = 0.0f;
            v->nz_lp = v->ex_lp = v->bl = 0.0f;
            v->wg_left = 0;
            v->swell = 0.0f;
            v->fa[0] = v->fa[1] = v->fb[0] = v->fb[1] = (svf_t){0.0f, 0.0f};
            for (e = 0; e < NENV; e++)
                v->env[e].lvl = 0.0f;
            v->amp_prev = 0.0f;
            v->k_model = -1;             /* (its modes worked out afresh) */
            v->drift = v->drift_v = 0.0f;
        }
        if (!(mode == VM_LEGATO && !fresh && !v->released && legato)) {   /* legato: the envelopes go on, no strike */
            for (e = 0; e < NENV; e++)
                env_gate(&v->env[e], &ec[e]);
        } else {
            v->strike = 0;
        }
        v->sus = 0;
        v->released = 0;
        {
            float sp = u7(weft_p[P_MX_SPREAD]);
            v->pan = (best & 1 ? -1.0f : 1.0f) * sp * (0.4f + 0.15f * (float)(best >> 1));
        }
    }
}

static void voice_release(voice_t *v)
{
    int e;
    if (v->p_pend) {                     /* (0.3.1) let go while it waits: it starts, and is let go at once */
        v->p_off = 1;
        v->released = 1;
        return;
    }
    for (e = 0; e < NENV; e++)
        if (v->env[e].stage != ENV_IDLE)
            v->env[e].stage = ENV_REL;
    v->released = 1;
}

/* the notes held, oldest first (mono's last-note priority, the arpeggiator's notes) */
#define NHELD 16
static uint8_t held[NHELD], held_vel[NHELD];
static int nheld;
static uint8_t latched;                  /* the arpeggiator latched: the held notes stay after the keys let go */
static int keys_down;

static void held_add(int note, int vel)
{
    int i;
    for (i = 0; i < nheld; i++)
        if (held[i] == note)
            return;
    if (nheld >= NHELD) {
        for (i = 1; i < NHELD; i++) {
            held[i - 1] = held[i];
            held_vel[i - 1] = held_vel[i];
        }
        nheld--;
    }
    held[nheld] = (uint8_t)note;
    held_vel[nheld++] = (uint8_t)vel;
}
static void held_remove(int note)
{
    int i, j = 0;
    for (i = 0; i < nheld; i++)
        if (held[i] != note) {
            held[j] = held[i];
            held_vel[j++] = held_vel[i];
        }
    nheld = j;
}

static void arp_restart(void);

static void note_on(int note, int vel)
{
    float v = (float)(vel ? vel : 100) / 127.0f;
    int mode = weft_p[P_V_MODE];
    if (!keys_down) {
        if (latched)                     /* a new chord after the keys let go: the latch starts again */
            nheld = 0;
        if (!eng_voices() || weft_p[P_A_ON])
            lfo_restart = 1;
    }
    keys_down++;
    held_count++;
    if (weft_p[P_A_ON]) {
        int was = nheld;
        held_add(note, vel);
        if (!was)
            arp_restart();
        return;
    }
    held_add(note, vel);
    voice_start(note, v, -1, mode != VM_POLY && nheld > 1);
}

static void note_off(int note)
{
    int i;
    if (keys_down > 0)
        keys_down--;
    if (held_count > 0)
        held_count--;
    if (weft_p[P_A_ON]) {
        if (!weft_p[P_A_LATCH])
            held_remove(note);
        else
            latched = 1;
        return;
    }
    held_remove(note);
    if (weft_p[P_V_MODE] != VM_POLY) {   /* mono: back to the last note still held */
        if (vc[0].note == note) {
            if (nheld) {
                voice_start(held[nheld - 1], (float)held_vel[nheld - 1] / 127.0f, -1, 1);
            } else if (sustain) {
                vc[0].sus = 1;
            } else {
                voice_release(&vc[0]);
                vc[0].note = -1;
            }
        }
        return;
    }
    for (i = 0; i < NVOICE; i++)
        if (vc[i].note == note && vc[i].ch == off_ch && !vc[i].released) {
            if (sustain) {
                vc[i].sus = 1;
                continue;
            }
            voice_release(&vc[i]);
            vc[i].note = -1;
        }
}

void eng_isr_note_on(int note, int vel) { start_ch = 0; note_on(note & 127, vel & 127); }
void eng_isr_note_off(int note) { off_ch = 0; note_off(note & 127); }
void eng_isr_note_on_ch(int note, int vel, int ch)
{
    start_ch = (uint8_t)(ch & 15);
    note_on(note & 127, vel & 127);
    start_ch = 0;
}
void eng_isr_note_off_ch(int note, int ch)
{
    off_ch = (uint8_t)(ch & 15);
    note_off(note & 127);
    off_ch = 0;
}
void eng_isr_mpe_bend(int ch, int v14) { mpe_bend[ch & 15] = (float)(v14 - 8192) * (1.0f / 8192.0f); }
void eng_isr_mpe_press(int ch, int v) { mpe_press[ch & 15] = u7(v); }
void eng_isr_mpe_slide(int ch, int v) { mpe_slide[ch & 15] = u7(v); }
void eng_isr_slide(int v) { slide = u7(v); }
void eng_isr_bend(int v14) { bend_semi = (float)(v14 - 8192) * (1.0f / 8192.0f); }   /* x the BEND range */
void eng_isr_wheel(int v) { wheel = u7(v); }
void eng_isr_pressure(int v) { pressure = u7(v); }
void eng_isr_poly_pressure(int note, int v)   /* a key's own: the voices playing it */
{
    int i;
    for (i = 0; i < NVOICE; i++)
        if (vc[i].note == note)
            vc[i].press = u7(v);
}
void eng_isr_sustain(int on)
{
    int i;
    sustain = (uint8_t)(on != 0);
    if (!sustain)
        for (i = 0; i < NVOICE; i++)
            if (vc[i].sus) {
                vc[i].sus = 0;
                if (vc[i].env[0].stage != ENV_IDLE) {
                    voice_release(&vc[i]);
                    vc[i].note = -1;
                }
            }
}
void eng_isr_all_off(void)
{
    int i;
    sustain = 0;
    nheld = 0;
    keys_down = held_count = 0;
    latched = 0;
    for (i = 0; i < NVOICE; i++) {
        vc[i].sus = 0;
        if (vc[i].env[0].stage != ENV_IDLE && !vc[i].released) {
            voice_release(&vc[i]);
            vc[i].note = -1;
        }
    }
}

int eng_voices(void)
{
    int i, n = 0;
    for (i = 0; i < NVOICE; i++)
        n += vc[i].env[0].stage != ENV_IDLE;
    return n;
}
int eng_held(void) { return nheld; }

void eng_overload(void)                  /* the oldest voice let go at once (a quick fade, not a click) */
{
    int i, best = -1;
    uint32_t oldest = 0xFFFFFFFFu;
    for (i = 0; i < NVOICE; i++)
        if (vc[i].env[0].stage != ENV_IDLE && !vc[i].fade && vc[i].age < oldest) {
            oldest = vc[i].age;
            best = i;
        }
    if (best >= 0) {                     /* (0.3.1) faded out over 3 ms (it was cut 12 dB at once: a click) */
        vc[best].fade = FADE_SUB;
        vc[best].fade_a = vc[best].amp_prev;
        vc[best].p_pend = 0;
        vc[best].released = 1;
        vc[best].note = -1;
        weft_view.shed++;
    }
}

/* the UI's notes, queued: the audio interrupt takes them at its next block */
static volatile uint32_t q_head, q_tail;
static uint32_t q_ev[64];
static void q_push(uint32_t e)
{
    uint32_t h = q_head;
    if (h - q_tail >= 64u)
        return;
    q_ev[h & 63u] = e;
    q_head = h + 1u;
}
void eng_note_on(int note, int vel) { q_push((1u << 24) | (uint32_t)(note & 127) << 8 | (uint32_t)(vel & 127)); }
void eng_note_off(int note) { q_push((2u << 24) | (uint32_t)(note & 127) << 8); }

static void take_queue(void)
{
    while (q_tail != q_head) {
        uint32_t e = q_ev[q_tail & 63u], a = (e >> 8) & 127u, b = e & 127u;
        q_tail++;
        if (e >> 24 == 1u)
            note_on((int)a, (int)b);
        else if (e >> 24 == 2u)
            note_off((int)a);
    }
}

/* ------------------------------------------------------- arpeggiator --- */
/* Each step picks from the held notes spread over the octaves (lowest first; ORDER and REV ORDER keep the order they
 * were played in). A mode is a pattern over that list; RATCHET repeats a step 1..4 times within it, CHANCE skips steps,
 * LENGTH starts the pattern again after that many steps, VELOCITY says how hard each step plays. */
static const float ARP_DIV[NARP_DIV] = {4.0f, 2.0f, 4.0f / 3.0f, 1.0f, 2.0f / 3.0f, 0.5f};   /* in 16ths */
static uint32_t arp_pos, arp_len, arp_n;
static int arp_idx, arp_walk, arp_cnt;
static uint8_t arp_on_was;
#define ARP_MAXN (NHELD * 4)
static uint8_t arp_perm[ARP_MAXN];       /* SHUFFLE: this round's order */
static int arp_perm_n;
static uint8_t last_note[NHELD + 1], last_vel[NHELD + 1];
static int last_n;                       /* the step's notes (what a ratchet plays again) */
static int rat_left;                     /* ratchet repeats still to play in this step */
static uint32_t rat_len, rat_pos;
static uint8_t strum_note[NHELD], strum_vel[NHELD];
static int strum_n, strum_i;             /* STRUM: the chord's notes still to come, one every STRUM_GAP samples */
static int32_t strum_wait, strum_gate;
#define STRUM_GAP 700

volatile float eng_ext_bpm;                 /* MIDI clock's tempo while it comes (0: none, the TEMPO setting's) */
static float tempo_bpm(void) { return eng_ext_bpm > 0.0f ? eng_ext_bpm : 60.0f + (float)weft_p[P_A_TEMPO]; }
static float sixteenth(void) { return WEFT_SR * 60.0f / tempo_bpm() / 4.0f; }
static uint32_t rnd(uint32_t n) { (void)noise(); return n ? (rng >> 8) % n : 0u; }

static uint32_t arp_step_len(void)
{
    float len = sixteenth() * ARP_DIV[(uint32_t)weft_p[P_A_DIV] % NARP_DIV];
    float sw = (float)weft_p[P_A_SWING] * 0.01f * 0.5f;
    return (uint32_t)(len * (arp_n & 1u ? 1.0f - sw : 1.0f + sw));
}

static void sorted_notes(uint8_t *s, uint8_t *v)   /* the notes held, lowest first, with their velocities */
{
    int a, b, n = nheld;
    for (a = 0; a < n; a++) {
        s[a] = held[a];
        v[a] = held_vel[a];
    }
    for (a = 1; a < n; a++)
        for (b = a; b > 0 && s[b - 1] > s[b]; b--) {
            uint8_t t = s[b], u = v[b];
            s[b] = s[b - 1];
            v[b] = v[b - 1];
            s[b - 1] = t;
            v[b - 1] = u;
        }
}

/* the pattern's length over t notes, and its idx-th entry (*up: an octave more, OCT ECHO) */
static int pat_len(int mode, int t)
{
    switch (mode) {
    case AM_UPDOWN: case AM_DOWNUP: return t > 1 ? 2 * t - 2 : 1;
    case AM_UPDOWN2: case AM_OCTECHO: return 2 * t;
    case AM_PINKY: case AM_THUMB: return t > 1 ? 2 * (t - 1) : 1;
    case AM_SKIP: return t > 2 ? 2 * (t - 2) : t;
    case AM_CRAWL: return t > 2 ? 3 * (t - 2) : t;
    case AM_SPIRAL: return t * t;
    default: return t;
    }
}
static int converge(int i, int t) { return i & 1 ? t - 1 - i / 2 : i / 2; }
static int pat_at(int mode, int t, int i, int *up)
{
    *up = 0;
    switch (mode) {
    case AM_DOWN: case AM_REVORDER: return t - 1 - i;
    case AM_UPDOWN: return i < t ? i : 2 * t - 2 - i;
    case AM_DOWNUP: return t - 1 - (i < t ? i : 2 * t - 2 - i);
    case AM_UPDOWN2: return i < t ? i : 2 * t - 1 - i;
    case AM_CONVERGE: return converge(i, t);
    case AM_DIVERGE: return converge(t - 1 - i, t);
    case AM_PINKY: return t < 2 ? 0 : i & 1 ? t - 1 : i / 2;
    case AM_THUMB: return t < 2 ? 0 : i & 1 ? i / 2 + 1 : 0;
    case AM_SKIP: return t > 2 ? i / 2 + (i & 1) * 2 : i;
    case AM_CRAWL: return t > 2 ? i / 3 + i % 3 : i;
    case AM_OCTECHO: *up = i & 1; return i / 2;
    case AM_SPIRAL: return (i % t + i / t) % t;
    default: return i;
    }
}

static int arp_vel(int v, int step, int len)
{
    switch (weft_p[P_A_VEL]) {
    case AV_FIXED: return 100;
    case AV_ACCENT: return step % 4 == 0 ? 127 : 76;
    case AV_RISE: return 50 + (len > 1 ? 77 * step / (len - 1) : 77);
    case AV_RANDOM: return 45 + (int)rnd(83);
    default: return v;
    }
}

static int fold_note(int note)
{
    while (note > 127)
        note -= 12;
    return note;
}

static void arp_play(int32_t gate)       /* the step's notes, now */
{
    int i;
    for (i = 0; i < last_n && i < nvoice_live; i++)
        voice_start(last_note[i], (float)last_vel[i] / 127.0f, gate, 0);
}

static int32_t arp_gate(uint32_t len)
{
    int32_t g = (int32_t)((float)len * (0.05f + 0.95f * u7(weft_p[P_A_GATE])));
    return g < 64 ? 64 : g;
}

static void arp_fire(void)
{
    uint8_t s[NHELD], sv[NHELD];
    int n = nheld, oct = 1 + weft_p[P_A_OCT], mode = weft_p[P_A_MODE], t, len, i, k, up = 0, rat;
    int32_t gate;
    if (!n)
        return;
    rat = 1 + weft_p[P_A_RATCH];
    rat_len = arp_len / (uint32_t)rat;
    rat_left = rat - 1;
    rat_pos = 0;
    gate = arp_gate(rat > 1 ? rat_len : arp_len);
    if (weft_p[P_A_LEN] && arp_cnt >= weft_p[P_A_LEN]) {   /* LENGTH: the pattern from its start again */
        arp_cnt = 0;
        arp_idx = 0;
        arp_walk = 0;
        arp_perm_n = 0;
    }
    arp_cnt++;
    if (mode == AM_ORDER || mode == AM_REVORDER) {
        for (i = 0; i < n; i++) {
            s[i] = held[i];
            sv[i] = held_vel[i];
        }
    } else {
        sorted_notes(s, sv);
    }
    t = n * oct;
    last_n = 0;
    if (mode == AM_CHORD || mode == AM_BASSCHORD || mode == AM_STRUM) {
        int o, from = 0, to = n;
        len = mode == AM_BASSCHORD ? 2 * oct : oct;
        if (arp_idx >= len)
            arp_idx = 0;
        o = mode == AM_BASSCHORD ? arp_idx / 2 : arp_idx;
        if (mode == AM_BASSCHORD && n > 1) {    /* the lowest note, then the rest of the chord */
            if (arp_idx & 1)
                from = 1;
            else
                to = 1;
        }
        for (i = from; i < to; i++) {
            last_note[last_n] = (uint8_t)fold_note(s[i] + 12 * o);
            last_vel[last_n++] = (uint8_t)arp_vel(sv[i], arp_idx, len);
        }
        arp_idx++;
    } else {
        if (mode == AM_RANDOCT)
            t = n;
        len = pat_len(mode, t);
        if (arp_idx >= len)
            arp_idx = 0;
        switch (mode) {
        case AM_RANDOM: k = (int)rnd((uint32_t)t); break;
        case AM_WALK:                    /* a step up or down, or stay, bouncing off the ends */
            arp_walk += (int)rnd(3) - 1;
            if (arp_walk < 0)
                arp_walk = t > 1 ? 1 : 0;
            if (arp_walk >= t)
                arp_walk = t > 1 ? t - 2 : 0;
            k = arp_walk;
            break;
        case AM_SHUFFLE:                 /* every note once a round, in a new order each round */
            if (arp_perm_n != t || arp_idx == 0) {
                for (i = 0; i < t; i++)
                    arp_perm[i] = (uint8_t)i;
                for (i = t - 1; i > 0; i--) {
                    int j = (int)rnd((uint32_t)i + 1u);
                    uint8_t x = arp_perm[i];
                    arp_perm[i] = arp_perm[j];
                    arp_perm[j] = x;
                }
                arp_perm_n = t;
            }
            k = arp_perm[arp_idx % t];
            break;
        default: k = pat_at(mode, t, arp_idx, &up); break;
        }
        if (k < 0)
            k = 0;
        if (k >= t)
            k = t - 1;
        i = k % n;
        last_note[0] = (uint8_t)fold_note(s[i] + 12 * (mode == AM_RANDOCT ? (int)rnd((uint32_t)oct) : k / n) + 12 * up);
        last_vel[0] = (uint8_t)arp_vel(sv[i], arp_idx, len);
        last_n = 1;
        arp_idx++;
    }
    if (weft_p[P_A_CHANCE] < 100 && (int)rnd(100) >= weft_p[P_A_CHANCE]) {   /* CHANCE: this step rests */
        last_n = 0;
        rat_left = 0;
        return;
    }
    weft_view.arp_step++;
    if (mode == AM_STRUM) {              /* the chord rolled upward */
        for (i = 0; i < last_n; i++) {
            strum_note[i] = last_note[i];
            strum_vel[i] = last_vel[i];
        }
        strum_n = last_n;
        strum_i = 0;
        strum_wait = 0;
        strum_gate = gate;
        rat_left = 0;
        return;
    }
    arp_play(gate);
}

static void arp_restart(void)
{
    arp_idx = 0;
    arp_walk = 0;
    arp_cnt = 0;
    arp_perm_n = 0;
    arp_n = 0;
    arp_pos = 0;
    strum_n = 0;
    arp_len = arp_step_len();
    arp_fire();
}

static void arp_block(uint32_t n)        /* once a block: whole-block steps are enough at 5.8 ms (the swing is coarse) */
{
    int i;
    if (!weft_p[P_A_ON]) {
        if (arp_on_was) {                /* switched off: its notes let go, the keys still down play again */
            for (i = 0; i < NVOICE; i++)
                if (vc[i].gate_left >= 0 && !vc[i].released) {
                    voice_release(&vc[i]);
                    vc[i].note = -1;
                }
            if (latched || !keys_down)
                nheld = 0;
            latched = 0;
            strum_n = 0;
        }
        arp_on_was = 0;
        return;
    }
    if (!arp_on_was) {
        arp_on_was = 1;
        if (nheld)
            arp_restart();
    }
    if (!weft_p[P_A_LATCH] && latched) { /* latch switched off: what is no longer held goes */
        latched = 0;
        if (!keys_down)
            nheld = 0;
    }
    if (!nheld) {
        strum_n = 0;
        return;
    }
    if (strum_i < strum_n) {             /* STRUM's next note */
        strum_wait -= (int32_t)n;
        if (strum_wait <= 0) {
            if (strum_i < nvoice_live)
                voice_start(strum_note[strum_i], (float)strum_vel[strum_i] / 127.0f, strum_gate, 0);
            strum_i++;
            strum_wait += STRUM_GAP;
        }
    }
    arp_pos += n;
    if (rat_left > 0) {                  /* RATCHET: the step again */
        rat_pos += n;
        if (rat_pos >= rat_len) {
            rat_pos -= rat_len;
            rat_left--;
            arp_play(arp_gate(rat_len));
        }
    }
    if (arp_pos >= arp_len) {
        arp_pos -= arp_len;
        arp_n++;
        arp_len = arp_step_len();
        arp_fire();
    }
}

/* ---------------------------------------------------------------- LFOs --- */
static float lfo_ph[NLFO], lfo_sh[NLFO], lfo_sm[NLFO], lfo_out[NLFO];

static void lfos_tick(float dt)          /* once a sub-block: each LFO's value, with its delay and fade-in */
{
    int l;
    if (lfo_restart) {
        lfo_restart = 0;
        lfo_since = 0.0f;
        for (l = 0; l < NLFO; l++)
            if (weft_p[P_L1 + 8 * l + L_KEY])
                lfo_ph[l] = u7(weft_p[P_L1 + 8 * l + L_PHASE]);
    }
    lfo_since += dt;
    for (l = 0; l < NLFO; l++) {
        const int8_t *p = &weft_p[P_L1 + 8 * l];
        float r = 0.02f * fm_exp2f(u7(p[L_RATE]) * 10.5f), prev = lfo_ph[l], v, g = 1.0f;
        float dly = p[L_DLY] ? env_time(p[L_DLY]) : 0.0f, fade = p[L_FADE] ? env_time(p[L_FADE]) : 0.0f;
        lfo_ph[l] = wrap1(lfo_ph[l] + r * dt);
        if (lfo_ph[l] < prev)
            lfo_sh[l] = noise();
        switch (p[L_SHAPE]) {
        case LS_TRI: v = 1.0f - 4.0f * fm_fabsf(lfo_ph[l] - 0.5f); break;
        case LS_SAWUP: v = 2.0f * lfo_ph[l] - 1.0f; break;
        case LS_SAWDN: v = 1.0f - 2.0f * lfo_ph[l]; break;
        case LS_SQUARE: v = lfo_ph[l] < 0.5f ? 1.0f : -1.0f; break;
        case LS_SH: v = lfo_sh[l]; break;
        case LS_DRIFT:                   /* the S+H's steps, smoothed: a slow wander */
            lfo_sm[l] += (lfo_sh[l] - lfo_sm[l]) * fm_minf(1.0f, r * dt * 6.0f);
            v = lfo_sm[l];
            break;
        default: v = fm_sin_pi(2.0f * lfo_ph[l] - 1.0f) * -1.0f; break;
        }
        if (lfo_since < dly)
            g = 0.0f;
        else if (fade > 0.0f && lfo_since - dly < fade)
            g = (lfo_since - dly) / fade;
        lfo_out[l] = v * g;
        weft_view.lfo[l] = lfo_out[l];
    }
}

/* ------------------------------------------------------------ effects --- */
/* The bus, in order: lo-fi (bits, sample rate), phaser, chorus (chorus / ensemble / flanger / vibrato), tape (wow,
 * flutter, saturation), a tempo-synced delay (ping-pong / stereo / mono, at half rate: darker repeats, half the RAM),
 * the reverb (pre-delay, low cut, a 4-line feedback delay network with a wobble, FREEZE, and SHIMMER: an octave up fed
 * back into it), then a 3-band EQ and stereo width. Each one costs nothing while it is off. */
#define CH_N 2048u
#define DL_N 32768u
#define TP_N 1024u
#define SH_N 4096u
#define PRE_N 8192u
#define RV_LINES 4
static const uint16_t RV_LEN[RV_LINES] = {2203, 2797, 3307, 3911};
#define RV_MAXLEN 3968u
static const uint16_t AP_LEN[4] = {142, 107, 379, 277};
static float ch_buf[2][CH_N] PLAT_POOL;
static int16_t dl_buf[2][DL_N] PLAT_POOL;
static float rv_buf[RV_LINES][RV_MAXLEN] PLAT_POOL;
static float ap_buf[4][384] PLAT_POOL;
static float tp_buf[2][TP_N] PLAT_POOL;
static int16_t sh_buf[SH_N] PLAT_POOL;
static int16_t pre_buf[PRE_N] PLAT_POOL;
static uint32_t ch_w, dl_w, rv_w, ap_w[4], tp_w, sh_w, pre_w;
static float ch_ph, dl_lp[2], dl_out[2], dl_prev[2], dl_in_acc, rv_lp[RV_LINES], rv_mod_ph;
static float ph_ph, ph_z[2][6], ph_fbk[2], tp_ph[2], tp_sat_lp[2], lo_hold[2], lo_cnt, sh_rd, sh_out, rv_hp;
static float eq_lo[2], eq_hi[2], eq_b[2], eq_l[2];
static uint8_t dl_half;
static const float DL_DIV[NDLY_DIV] = {1.0f, 4.0f / 3.0f, 2.0f, 3.0f, 4.0f, 8.0f / 3.0f, 6.0f, 8.0f};

static inline float frac_read(const float *b, uint32_t n, uint32_t w, float d)
{
    float p = (float)w - d;
    int32_t i;
    float u;
    if (p < 0.0f)
        p += (float)n;
    i = (int32_t)p;
    u = p - (float)i;
    {                                    /* (0.13.4) i is below 2n: a compare, not a divide */
        uint32_t i0 = (uint32_t)i >= n ? (uint32_t)i - n : (uint32_t)i, i1 = i0 + 1u >= n ? 0u : i0 + 1u;
        return b[i0] + (b[i1] - b[i0]) * u;
    }
}
static inline float frac_read16(const int16_t *b, uint32_t n, uint32_t w, float d)   /* n a power of 2 */
{
    float p = (float)w - d, u;
    int32_t i;
    if (p < 0.0f)
        p += (float)n;
    i = (int32_t)p;
    u = p - (float)i;
    return ((float)b[(uint32_t)i & (n - 1u)] * (1.0f - u) + (float)b[(uint32_t)(i + 1) & (n - 1u)] * u) *
           (1.0f / 16384.0f);
}
static inline int16_t to16(float x) { return (int16_t)(fm_clampf(x, -1.99f, 1.99f) * 16384.0f); }

typedef struct {
    float ch_mix, ch_d0, ch_d1, ch_d2, ch_fb, ch_dry, dl_mix, dl_fb, dl_damp, rv_mix, rv_g[RV_LINES], rv_damp, rv_in,
        rv_mod;
    float ph_mix, ph_a, ph_fb, tp_d[2], tp_sat, tp_gain, tp_div, lo_q, lo_qi, lo_step, sh_amt, rv_pre, rv_hp, eq_gl, eq_gm, eq_gh,
        eq_f, width;
    uint32_t dl_len;
    uint8_t ch_mode, dl_mode, tape, lofi, eq;
} fxc_t;

static float db_gain(int v) { return fm_exp2f((float)v * (12.0f / 64.0f) * 0.16609640f); }   /* -64..63: ±12 dB */

static void fx_coefs(fxc_t *c)
{
    float len, t60, depth;
    int i, freeze = weft_p[P_RV_FREEZE] != 0;
    c->ch_mix = u7(weft_p[P_CH_MIX]);
    c->ch_mode = (uint8_t)weft_p[P_CH_MODE];
    c->dl_mix = fm_clampf(u7(weft_p[P_DL_MIX]) + gmod[D_DLMIX], 0.0f, 1.0f) * 0.8f;
    c->dl_fb = u7(weft_p[P_DL_FB]) * 0.92f;
    c->dl_damp = 0.15f + 0.8f * u7(weft_p[P_DL_TONE]);
    c->dl_mode = (uint8_t)weft_p[P_DL_MODE];
    len = sixteenth() * DL_DIV[(uint32_t)weft_p[P_DL_TIME] % NDLY_DIV] * 0.5f;
    while (len > (float)(DL_N - 4u))
        len *= 0.5f;
    c->dl_len = (uint32_t)len;
    c->rv_mix = fm_clampf(u7(weft_p[P_RV_MIX]) + gmod[D_RVMIX], 0.0f, 1.0f);
    t60 = 0.8f * fm_exp2f(u7(weft_p[P_RV_SIZE]) * 5.2f);   /* 0.8 s .. 30 s */
    for (i = 0; i < RV_LINES; i++)
        c->rv_g[i] = freeze ? 1.0f : fm_exp2f(-9.9657843f * (float)RV_LEN[i] / (WEFT_SR * t60));
    c->rv_damp = freeze ? 1.0f : 0.12f + 0.83f * u7(weft_p[P_RV_TONE]);
    c->rv_in = freeze ? 0.0f : 1.0f;
    c->rv_mod = 1.0f + 14.0f * u7(weft_p[P_RV_MOD]);
    c->sh_amt = freeze ? 0.0f : u7(weft_p[P_RV_SHIM]) * (0.3f - 0.22f * u7(weft_p[P_RV_SIZE]));   /* less as the tail grows: it must die away */
    c->rv_pre = (float)weft_p[P_RV_PRE] * (float)(PRE_N - 8u) / 127.0f;
    c->rv_hp = weft_p[P_RV_LOCUT] ? g_of(20.0f * fm_exp2f(u7(weft_p[P_RV_LOCUT]) * 5.6f)) : 0.0f;   /* 20 Hz .. 1 kHz */
    c->rv_hp = c->rv_hp / (1.0f + c->rv_hp);
    /* chorus: two (ensemble: three) swept taps; the flanger short with feedback; vibrato the wet alone */
    depth = 40.0f + 400.0f * u7(weft_p[P_CH_DEPTH]);
    {
        float base = 600.0f, fb = 0.0f, rate = 0.05f + 2.5f * u7(weft_p[P_CH_RATE]) * u7(weft_p[P_CH_RATE]);
        float p = 6.2831853f * ch_ph;
        switch (c->ch_mode) {
        case CHM_ENSEMBLE: base = 700.0f; depth *= 0.6f; rate *= 0.7f; break;
        case CHM_FLANGE: base = 60.0f; depth = 10.0f + 380.0f * u7(weft_p[P_CH_DEPTH]); fb = 0.72f; rate *= 0.4f; break;
        case CHM_VIBRATO: base = 260.0f; depth *= 0.5f; break;
        default: break;
        }
        c->ch_d0 = base - 40.0f + depth * fm_sinf(p);
        c->ch_d1 = base + 40.0f + depth * fm_cosf(p + 1.3f);
        c->ch_d2 = base + depth * fm_sinf(p + 4.2f);
        if (c->ch_mode == CHM_FLANGE) {
            c->ch_d0 = base + depth * (0.5f + 0.5f * fm_sinf(p));
            c->ch_d1 = base + depth * (0.5f + 0.5f * fm_sinf(p + 0.5f));
        }
        c->ch_fb = fb;
        c->ch_dry = c->ch_mode == CHM_VIBRATO ? 1.0f - c->ch_mix : 1.0f - 0.35f * c->ch_mix;
        ch_ph += rate * SUB_DT;
        if (ch_ph >= 1.0f)
            ch_ph -= 1.0f;
    }
    /* phaser: six allpasses swept together */
    c->ph_mix = u7(weft_p[P_PH_MIX]);
    if (c->ph_mix > 0.0f) {
        float sw = 0.5f + 0.5f * fm_sinf(6.2831853f * ph_ph), hz, g;
        hz = 200.0f * fm_exp2f(u7(weft_p[P_PH_DEPTH]) * 4.5f * sw);
        g = g_of(hz);
        c->ph_a = (g - 1.0f) / (g + 1.0f);
        c->ph_fb = u7(weft_p[P_PH_FB]) * 0.85f;
        ph_ph += (0.03f + 3.0f * u7(weft_p[P_PH_RATE]) * u7(weft_p[P_PH_RATE])) * SUB_DT;
        if (ph_ph >= 1.0f)
            ph_ph -= 1.0f;
    }
    /* tape: a slow wow and a quick flutter on a short delay, and saturation */
    c->tape = weft_p[P_TP_WOW] || weft_p[P_TP_FLUT] || weft_p[P_TP_SAT];
    if (c->tape) {
        float wow = 160.0f * u7(weft_p[P_TP_WOW]), fl = 10.0f * u7(weft_p[P_TP_FLUT]);
        tp_ph[0] += 0.55f * SUB_DT;
        tp_ph[1] += 6.5f * SUB_DT;
        for (i = 0; i < 2; i++)
            if (tp_ph[i] >= 1.0f)
                tp_ph[i] -= 1.0f;
        c->tp_d[0] = 200.0f + wow * fm_sinf(6.2831853f * tp_ph[0]) + fl * fm_sinf(6.2831853f * tp_ph[1]);
        c->tp_d[1] = 200.0f + wow * fm_sinf(6.2831853f * tp_ph[0] + 0.4f) + fl * fm_sinf(6.2831853f * tp_ph[1] + 1.1f);
        c->tp_sat = u7(weft_p[P_TP_SAT]);
        c->tp_gain = 1.0f + 5.0f * c->tp_sat;
        c->tp_div = 1.0f / (1.0f + c->tp_sat * 1.5f);   /* (0.15.5: a multiply a sample, not a divide) */
    }
    /* lo-fi: bits 16 down to 3, the sample rate down to 1/24 */
    c->lofi = weft_p[P_LO_BITS] || weft_p[P_LO_RATE];
    c->lo_q = weft_p[P_LO_BITS] ? fm_exp2f(15.0f - 12.0f * u7(weft_p[P_LO_BITS])) : 0.0f;
    c->lo_qi = c->lo_q > 0.0f ? 1.0f / c->lo_q : 0.0f;
    c->lo_step = 1.0f / (1.0f + 23.0f * u7(weft_p[P_LO_RATE]) * u7(weft_p[P_LO_RATE]));
    /* EQ: shelves at 250 Hz and 4 kHz, a bell in between */
    c->eq = weft_p[P_EQ_LOW] || weft_p[P_EQ_MID] || weft_p[P_EQ_HIGH];
    if (c->eq) {
        c->eq_gl = db_gain(weft_p[P_EQ_LOW]) - 1.0f;
        c->eq_gm = db_gain(weft_p[P_EQ_MID]) - 1.0f;
        c->eq_gh = db_gain(weft_p[P_EQ_HIGH]) - 1.0f;
        c->eq_f = g_of(150.0f * fm_exp2f(u7(weft_p[P_EQ_FREQ]) * 5.4f));   /* 150 Hz .. 6.3 kHz */
    }
    c->width = (float)weft_p[P_WIDTH] * (1.0f / 64.0f);
}



/* the sympathetic strings: four strings tuned to a chord over the root, rung by the whole sound (after the voices,
 * before the effects), as a piano's or a sitar's free strings ring when others play */
#define SY_N 1024u                       /* the sympathetic strings' lines: down to 43 Hz (their root is C2 or higher) */
static int16_t sy_buf[NSY][SY_N] PLAT_POOL;
static uint32_t sy_w;
static float sy_lp[NSY];
typedef struct { float d[NSY], g[NSY], c, amt, in; } syc_t;
/* a matrix source's value now (x: the voice; NULL for the whole sound's, where a voice's own sources are 0) */
static float msrc(const voice_t *x, int s)
{
    switch (s) {
    case MS_LFO1: case MS_LFO2: case MS_LFO3: case MS_LFO4: return lfo_out[s - MS_LFO1];
    case MS_ENV1: case MS_ENV2: case MS_ENV3: case MS_ENV4: return x ? x->env[s - MS_ENV1].lvl : 0.0f;
    case MS_VEL: return x ? x->vel : 0.0f;
    case MS_KEY: return x ? fm_clampf((x->pitch - 60.0f) * (1.0f / 36.0f), -1.0f, 1.0f) : 0.0f;
    case MS_WHEEL: return wheel;
    case MS_PRESS: return x ? fm_maxf(pressure, x->ch ? mpe_press[x->ch] : x->press) : pressure;
    case MS_SLIDE: return x && x->ch ? mpe_slide[x->ch] : slide;
    case MS_BEND: return bend_semi;
    case MS_RAND: return x ? x->rnd : 0.0f;
    default: return s >= MS_MAC1 && s < NMS ? u7(weft_p[P_MAC + s - MS_MAC1]) : 0.0f;
    }
}
static int global_dst(int d) { return d == D_RVMIX || d == D_DLMIX; }
static void matrix_add(const voice_t *x, float *md)   /* the matrix's slots, into md[] */
{
    int k;
    for (k = 0; k < NMT; k++) {
        const int8_t *p = &weft_p[P_MT + 4 * k];
        int d = p[MT_DST];
        float v;
        if (p[MT_SRC] <= MS_NONE || p[MT_SRC] >= NMS || d <= D_NONE || d >= ND || !p[MT_AMT] || global_dst(d) != !x)
            continue;
        v = msrc(x, p[MT_SRC]) * s64(p[MT_AMT]);
        if (p[MT_VIA] > MS_NONE && p[MT_VIA] < NMS)
            v *= msrc(x, p[MT_VIA]);
        md[d] += v;
    }
}

/* what a voice's modulation adds this sub-block, by destination (D_*) */
static void voice_mods(const voice_t *x, float *md)
{
    int k, e, l;
    for (k = 0; k < ND; k++)
        md[k] = 0.0f;
    for (e = 0; e < NENV; e++) {
        int d = weft_p[P_E1 + 8 * e + E_DEST];
        if (d > D_NONE && d < ND)
            md[d] += x->env[e].lvl * s64(weft_p[P_E1 + 8 * e + E_AMT]);
    }
    for (l = 0; l < NLFO; l++) {
        int d = weft_p[P_L1 + 8 * l + L_DEST];
        float depth = u7(weft_p[P_L1 + 8 * l + L_DEPTH]);
        if (l == 0)
            depth = fm_minf(1.0f, depth + wheel);
        if (d > D_NONE && d < ND)
            md[d] += lfo_out[l] * depth;
    }
    matrix_add(x, md);
    {                                    /* pressure and slide's own routes (per note with MPE) */
        int pd = weft_p[P_PRESS_DST], sd = weft_p[P_SLIDE_DST];
        if (pd > D_NONE && pd < ND && !global_dst(pd) && weft_p[P_PRESS_AMT])
            md[pd] += msrc(x, MS_PRESS) * s64(weft_p[P_PRESS_AMT]);
        if (sd > D_NONE && sd < ND && !global_dst(sd) && weft_p[P_SLIDE_AMT])
            md[sd] += msrc(x, MS_SLIDE) * s64(weft_p[P_SLIDE_AMT]);
    }
}


/* ------------------------------------------------------------- object A --- */
typedef struct {                         /* object A's settings for a voice's block */
    float t60, mat, pos, bri, ih, beat;
    int model, nm;
} ac_t;
/* a voice's modes for this block: the ratios (when the model, INHARM, BEAT or MODES changed), each mode's decay (when
 * the decay, the material or the pitch moved enough), its level (strike position and brightness), then the
 * coefficients for the pitch now. Modes over 0.45 of the sample rate (or under 20 Hz) are left out. In the flash,
 * once a block: the per-sample work is voice_block's */
static __attribute__((noinline)) void modes_coefs(voice_t *x, float hz, const ac_t *a)
{
    int k, nm = a->nm, re_r = 0, re_g = 0;
    if (a->model != x->k_model || fm_fabsf(a->ih - x->k_ih) > 0.003f || a->beat != x->k_beat || nm != x->k_nm) {
        float st = 1.0f + (a->ih - 0.5f) * 0.8f;
        for (k = 0; k < nm; k++) {
            int j = a->beat > 0.0f ? k >> 1 : k;
            float r;
            if (a->ih < 0.5f)            /* INHARM under the middle: toward the harmonic series */
                r = (float)(j + 1) + (md_ratio[a->model][j] - (float)(j + 1)) * a->ih * 2.0f;
            else                         /* over it: the model stretched */
                r = fm_exp2f(md_l2[a->model][j] * st);
            x->rt[k] = r;
        }
        for (; k < NMODE; k++) {
            x->y1[k] = x->y2[k] = 0.0f;
            x->rt[k] = 0.0f;
        }
        x->k_model = a->model;
        x->k_ih = a->ih;
        x->k_beat = a->beat;
        x->k_nm = nm;
        re_r = re_g = 1;
    }
    if (re_r || fm_fabsf(a->t60 - x->k_t60) > 0.01f * x->k_t60 || a->mat != x->k_mat
        || fm_fabsf(hz - x->k_hz) > 0.03f * x->k_hz) {
        float d = -9.966f * INV_SR;     /* (a 60 dB fall over T60: 2^-9.966 a second) */
        for (k = 0; k < nm; k++) {
            float rel = x->rt[k], t = a->t60;
            if (rel > 1.0f)              /* the material: higher modes die sooner */
                t = t / (1.0f + a->mat * (rel - 1.0f));
            x->rr[k] = fm_exp2f(d / t);
        }
        x->k_t60 = a->t60;
        x->k_mat = a->mat;
        x->k_hz = hz;
        re_g = 1;                        /* (the decay is in the coefficients: worked out again below) */
    }
    if (re_g || fm_fabsf(a->pos - x->k_pos) > 0.002f || fm_fabsf(a->bri - x->k_bri) > 0.002f) {
        /* (0.3.1: a step under 0.002 left as it was; a modulated POSITION or BRIGHT worked every mode out again
         * each sub-block) */
        float sum = 0.0f, tilt = (1.0f - a->bri) * 3.0f, norm;
        for (k = 0; k < nm; k++) {
            int j = a->beat > 0.0f ? k >> 1 : k;
            float gp = tsin((float)(j + 1) * a->pos * 0.5f), rel = fm_maxf(x->rt[k], 0.25f);
            float gk = gp * fm_exp2f(-tilt * fm_log2f(rel));
            x->g[k] = gk;
            if (hz * x->rt[k] < 0.45f * WEFT_SR)
                sum += gk * gk;
        }
        norm = sum > 1e-9f ? 1.0f / fm_sqrtf(sum) : 0.0f;
        for (k = 0; k < nm; k++)
            x->g[k] *= norm;
        x->k_pos = a->pos;
        x->k_bri = a->bri;
    }
    if (!re_g && fm_fabsf(hz - x->k_f) < 2e-4f * hz)
        return;                          /* (the pitch has not moved by a third of a cent: as they were) */
    x->k_f = hz;
    for (k = 0; k < nm; k++) {           /* the pitch now */
        float f = hz * x->rt[k], t, r = x->rr[k];
        if (a->beat > 0.0f)              /* BEAT: each ratio twice, a few Hz apart (left and right) */
            f += (k & 1) ? 0.5f * a->beat : -0.5f * a->beat;
        if (f >= 0.45f * WEFT_SR || f < 20.0f) {
            x->c1[k] = x->c2[k] = x->cb[k] = 0.0f;
            x->y1[k] = x->y2[k] = 0.0f;
            continue;
        }
        t = f * INV_SR;
        {                                /* cos w as 1 - 2 sin^2(w/2): the table's error stays relative, so low modes
                                          * keep their tuning (a table cosine near 1 was cents off under ~100 Hz) */
            float h = tsin_p(0.5f * t);
            x->c1[k] = 2.0f * r * (1.0f - 2.0f * h * h);
        }
        x->c2[k] = r * r;
        x->cb[k] = x->g[k] * tsin_p(t);  /* (an impulse of area 1 rings mode k at level g[k]) */
    }
}

int eng_modes_view(float *ratio, float *level, int n)   /* the newest voice's modes, for the pictures */
{
    int v, k, best = -1, nm;
    uint32_t age = 0;
    for (v = 0; v < NVOICE; v++)
        if (vc[v].env[0].stage != ENV_IDLE && vc[v].age > age) {
            age = vc[v].age;
            best = v;
        }
    if (best < 0)
        return 0;
    nm = vc[best].k_nm < n ? vc[best].k_nm : n;
    for (k = 0; k < nm; k++) {
        const voice_t *x = &vc[best];
        float a = x->y1[k], b = x->y2[k];
        ratio[k] = x->rt[k];
        level[k] = fm_sqrtf(a * a + b * b);
    }
    return nm;
}

/* ------------------------------------------------------- the voice's block --- */
typedef struct {        /* a voice's sub-block, for voice_block (engine_hot.inc) */
    float x_inv, contact, bow, ncol, dust_p, dust_a, hard_c;   /* the exciter */
    float nsa, nsb, sb, feed_ab, feed_ba;                     /* what reaches the objects */
    float la, lb, direct, spread, pk_d, pk_q, pk_c;           /* the mix; the pickup */
    float wg_d, wg_c, wg_g, wg_ap, wg_tap, buzz_t, burst, burst_c;   /* object B */
    float drive, drive_n, g1, k1, a0, da, pan;
    int v, nm, route, wg_t, f1t, live_in, f_open;   /* f_open: a low pass wide open, left out */
    /* (0.3) a drum's layer: the tone's end pitch (cycles a sample), sweep and decay factors; the noise's decay, its
     * filters, a burst's level and spacing; CRUNCH's levels (0: none); the layer's gain */
    int kit, n_space;
    float t_f1, t_sw, t_dec, n_dec, n_hp, n_lp, n_a0, crush, k_gain;
} vb_t;

typedef struct {        /* a block's settings for the voices, shared by both cores */
    float hard_len, contact, bow, ncol, ncomp, swell, dust_p, dust_a, velhard, strike;
    ac_t a;
    float a_semi, keydec, a_spread, pickup, la;
    float b_semi, b_t60, b_damp, b_pos, b_char, lb;
    float feed, mute, direct, drive, drive_n, spread_pan;
    float f1_cut, f1_k, f1_env, f1_key, f1_lfo, f1_vel, amp_lvl, amp_vel;
    float glide_c, bend_range, drift_amt, tune;
    int route, wg_t, f1t, trans, reed;
    int kit;                             /* (0.3) the drum kit (KIT_OFF: none) */
    float kit_tune, kit_dk, kit_snap, kit_tone, kit_crunch;
} eb_t;

#define LIM_T 0.65f                      /* the master limiter: where it begins (tanh(0.65) is 1.5 dB under) */
#define LIM_REL 0.00012f                 /* (its release: about 190 ms) */
static float lim_env;
static float dc_l, dc_r;
#ifdef PLAT_HOST
float eng_pk;                            /* the loudest sample before the limiter, since last read (host checks) */
#endif
int eng_code_ram = 1;                    /* 1: the per-sample loops from RAM, 0: from the flash (the MPE page's CODE) */

#define HOT(n) n##_r
#define HOT_AT PLAT_RAM_CODE
#include "engine_hot.inc"
#undef HOT
#undef HOT_AT
#define HOT(n) n##_f
#define HOT_AT
#include "engine_hot.inc"
#undef HOT
#undef HOT_AT

static inline float t60_of(int v) { return 0.03f * fm_exp2f(u7(v) * 10.0f); }   /* DECAY: 30 ms .. 30 s */

/* one voice's sub-block: on either core (a voice's own state, wg_buf[v] and the sum it adds into lr) */
static void voice_sub(int v, const eb_t *g, int32_t *lr, uint32_t j, uint32_t m, float inv_m, int newest)
{
    voice_t *x = &vc[v];
    float md[ND], pitch, a1, oct, t60a, t60b, bowl, hz, per, c, ap, d;
    ac_t ac;
    vb_t vb;
    int e;
    if (x->env[0].stage == ENV_IDLE)
        return;
    if (x->gate_left > 0) {              /* an arpeggiated note's gate */
        x->gate_left -= (int32_t)m;
        if (x->gate_left <= 0) {
            x->gate_left = -1;
            if (!x->released) {
                voice_release(x);
                x->note = -1;
            }
        }
    }
    for (e = 0; e < NENV; e++)
        env_step(&x->env[e], &ec[e]);
    voice_mods(x, md);
    if (g->glide_c > 0.0f)
        x->pitch = x->pitch_target + (x->pitch - x->pitch_target) * g->glide_c;
    else
        x->pitch = x->pitch_target;
    if (g->drift_amt > 0.0f) {
        x->drift_v += (noise() * 0.004f - x->drift_v * 0.002f);
        x->drift += x->drift_v * 0.01f;
        x->drift = fm_clampf(x->drift, -1.0f, 1.0f);
    }
    pitch = x->pitch + (float)g->trans + g->tune + bend_semi * g->bend_range + x->drift * g->drift_amt
            + md[D_PITCH] * 12.0f + (x->ch ? mpe_bend[x->ch] * (float)weft_p[P_MPE_RANGE] : 0.0f);
    if (g->kit && x->strike) {           /* (0.3) a drum: its own strike, its layer started */
        const drum_t *dr = &KIT[g->kit - 1][x->kd];
        float len = fm_clampf(dr->hard * fm_exp2f(-g->velhard * (x->vel - 0.6f) * 3.0f), 1.0f, 600.0f);
        float vf = 1.0f - g->amp_vel * (1.0f - x->vel);
        x->strike = 0;
        x->x_t = 0.0f;
        x->x_len = len;
        x->x_amp = g->strike * vf * 1.5707963f / len;
        x->t_ph = 0.0f;
        x->t_df = (dr->f0 - dr->f1) * fm_exp2f(g->kit_tune * (1.0f / 12.0f)) * INV_SR;
        x->t_a = dr->tl * vf;
        x->n_a = dr->nl * g->kit_snap * vf;
        x->n_left = dr->bursts > 1 ? (uint8_t)(dr->bursts - 1) : 0;
        x->n_next = (int32_t)((dr->bursts > 2 ? 0.011f : 0.035f) * WEFT_SR);
        x->n_hl = x->n_z = 0.0f;
        x->wg_left = 0;
    }
    /* the strike: its length from HARDNESS (and harder with velocity), its height so its area is STRIKE's level */
    if (x->strike) {
        float len = fm_clampf(g->hard_len * fm_exp2f(-g->velhard * (x->vel - 0.6f) * 3.0f), 1.0f, 600.0f);
        x->strike = 0;
        x->x_t = 0.0f;
        x->x_len = len;
        x->x_amp = g->strike * (1.0f - g->amp_vel * (1.0f - x->vel)) * 1.5707963f / len;
    }
    vb.x_inv = 0.5f / fm_maxf(x->x_len, 1.0f);
    vb.hard_c = fm_minf(1.0f, 2.0f / g->hard_len);
    vb.contact = g->contact;
    vb.ncol = g->ncol;
    /* the bow swells while the key is held and dies with the amp's release */
    if (!x->released)
        x->swell += (1.0f - x->swell) * g->swell;
    else
        x->swell *= ec[0].rel;
    bowl = fm_clampf(g->bow + md[D_BOW], 0.0f, 1.5f) * x->swell * (1.0f - g->amp_vel * (1.0f - x->vel));
    vb.dust_p = x->released ? 0.0f : fm_clampf(g->dust_p * fm_exp2f(md[D_DUST] * 3.0f) * (g->dust_p > 0.0f), 0.0f, 0.05f);
    if (g->dust_p <= 0.0f && md[D_DUST] > 0.0f)
        vb.dust_p = x->released ? 0.0f : md[D_DUST] * 20.0f * INV_SR;
    vb.dust_a = g->dust_a;
    /* object A */
    t60a = g->a.t60 * fm_exp2f(md[D_A_DECAY] * 4.0f - g->keydec * (pitch - 60.0f) * (1.0f / 12.0f));
    if (x->released)
        t60a *= g->mute;
    ac = g->a;
    ac.t60 = fm_maxf(t60a, 0.005f);
    ac.bri = fm_clampf(g->a.bri + md[D_A_BRIGHT], 0.0f, 1.0f);
    ac.pos = fm_clampf(g->a.pos + md[D_A_POS] * 0.25f, 0.02f, 0.5f);
    ac.ih = fm_clampf(g->a.ih + md[D_A_INHARM] * 0.5f, 0.0f, 1.0f);
    if (g->kit) {                        /* (0.3) a drum's own body */
        const drum_t *dr = &KIT[g->kit - 1][x->kd];
        float dk = g->kit_dk * (x->choked ? 0.06f : 1.0f);
        ac.model = dr->model;
        ac.nm = dr->nm;
        ac.t60 = fm_maxf(dr->t60 * dk, 0.005f);
        ac.mat = dr->mat;
        ac.pos = dr->pos;
        ac.bri = fm_clampf(dr->bri + g->kit_tone * 0.4f + md[D_A_BRIGHT], 0.0f, 1.0f);
        ac.ih = dr->ih;
        ac.beat = 0.0f;
        if (ac.nm > 0 && dr->la > 0.0f)
            modes_coefs(x, midi_hz((float)dr->note + g->kit_tune + md[D_A_PITCH] * 12.0f), &ac);
        else
            ac.nm = 0;
    } else if (g->la > 0.0f || md[D_A_LVL] > 0.0f || g->route != RT_PARALLEL)
        modes_coefs(x, midi_hz(pitch + g->a_semi + md[D_A_PITCH] * 12.0f), &ac);
    else
        ac.nm = 0;
    vb.nm = ac.nm;
    vb.nsa = fm_minf(1.0f, 2.0f * fm_sqrtf(6.9f * INV_SR / ac.t60));   /* (a steady drive, to the modes' bandwidth) */
    vb.bow = bowl * g->ncomp;
    /* object B */
    t60b = g->b_t60 * fm_exp2f(md[D_B_DECAY] * 4.0f - g->keydec * (pitch - 60.0f) * (1.0f / 12.0f));
    if (x->released)
        t60b *= g->mute;
    hz = midi_hz(pitch + g->b_semi + md[D_B_PITCH] * 12.0f);
    per = WEFT_SR / fm_maxf(hz, 20.0f);
    if (g->wg_t == WG_TUBE)
        per *= 0.5f;                     /* (inverted at its end: a period is two trips) */
    c = 1.0f - fm_clampf(g->b_damp + md[D_B_DAMP] * 0.5f, 0.0f, 1.0f) * 0.95f;
    ap = g->wg_t == WG_BUZZ ? 0.0f : -g->b_char * 0.6f;
    d = per - (1.0f - c) / c - (1.0f - ap) / (1.0f + ap) + 1.0f;   /* (less the loop filter's and the allpass's delay) */
    d = fm_clampf(d, 2.0f, (float)(WG_N - 4u));
    vb.wg_d = d;
    vb.wg_c = c;
    vb.wg_ap = ap;
    vb.wg_g = fm_exp2f(-9.966f * per / (fm_maxf(t60b, 0.005f) * WEFT_SR));
    vb.wg_tap = g->b_pos > 0.01f ? fm_maxf(1.0f, g->b_pos * d) : 0.0f;
    vb.buzz_t = 0.6f - g->b_char * 0.55f;
    vb.wg_t = g->wg_t;
    vb.nsb = 4.0f * fm_sqrtf(fm_maxf(1.0f - vb.wg_g * vb.wg_g, 0.0f));
    vb.sb = fm_minf(0.25f * fm_sqrtf(x->x_len * per), 1.2f / fm_maxf(x->x_amp, 1e-6f));
    if (x->life == 0 && x->x_len > 0.0f && x->x_t == 0.0f)   /* (struck this block: B plucked, a period's noise) */
        x->wg_left = (int32_t)per;
    {
        float h = 1.0f / fm_clampf(g->hard_len, 1.5f, 270.0f);   /* 1 hard .. ~0 soft */
        vb.burst_c = 0.05f + 0.95f * fm_sqrtf(h * 1.5f > 1.0f ? 1.0f : h * 1.5f);
        vb.burst = g->strike * (1.0f - g->amp_vel * (1.0f - x->vel)) * 0.9f / fm_sqrtf(vb.burst_c / (2.0f - vb.burst_c));
    }
    vb.feed_ab = g->feed * vb.nsb * 2.0f;
    vb.feed_ba = g->feed;
    vb.route = g->route;
    /* the mix, the pickup, the filter, the amp */
    vb.la = fm_clampf(g->la + md[D_A_LVL], 0.0f, 1.5f);
    vb.lb = fm_clampf(g->lb + md[D_B_LVL], 0.0f, 1.5f);
    vb.direct = g->direct;
    vb.spread = g->a_spread;
    vb.pk_d = 1.0f + g->pickup * 3.0f;
    vb.pk_q = g->reed ? 0.15f : 0.35f;
    vb.pk_c = g->reed ? 0.25f : 0.08f;
    vb.drive = g->drive;
    vb.drive_n = g->drive_n;
    vb.kit = g->kit;
    if (g->kit) {                        /* (0.3) a drum: object A and the layer, nothing else; CRUNCH */
        const drum_t *dr = &KIT[g->kit - 1][x->kd];
        float dk = g->kit_dk * (x->choked ? 0.06f : 1.0f), tf = fm_exp2f(g->kit_tune * (1.0f / 12.0f));
        float lp = fm_minf(dr->lp * fm_exp2f(g->kit_tone * 1.5f), 0.45f * WEFT_SR);
        vb.la = dr->la * (1.0f + md[D_A_LVL]);
        vb.lb = 0.0f;
        vb.route = RT_PARALLEL;
        vb.direct = 0.0f;
        vb.pk_d = 1.0f;
        vb.contact = dr->contact;
        vb.hard_c = fm_minf(1.0f, 2.0f / dr->hard);
        vb.bow = 0.0f;
        vb.dust_p = 0.0f;
        vb.t_f1 = dr->f1 * tf * INV_SR;
        vb.t_sw = dr->sw > 0.0f ? fm_expf(-INV_SR / dr->sw) : 0.0f;
        vb.t_dec = dr->tdec > 0.0f ? fm_expf(-6.9f * INV_SR / (dr->tdec * dk)) : 0.0f;
        vb.n_dec = dr->ndec > 0.0f ? fm_expf(-6.9f * INV_SR / (dr->ndec * dk)) : 0.0f;
        vb.n_hp = 1.0f - fm_expf(-6.2831853f * dr->hp * INV_SR);
        vb.n_lp = 1.0f - fm_expf(-6.2831853f * lp * INV_SR);
        vb.n_a0 = dr->nl * g->kit_snap * (1.0f - g->amp_vel * (1.0f - x->vel));
        vb.n_space = (int32_t)((dr->bursts > 2 ? 0.011f : 0.035f) * WEFT_SR);
        vb.crush = g->kit_crunch > 0.02f ? fm_exp2f(8.0f - g->kit_crunch * 5.0f) : 0.0f;   /* 256 .. 8 levels */
        if (g->kit_crunch > 0.02f) {
            vb.drive = fm_maxf(g->drive, 1.0f + g->kit_crunch * 5.0f);
            vb.drive_n = 0.8f / fm_tanhf(vb.drive);
        }
        vb.k_gain = 1.0f;
    }
    oct = g->f1_cut + g->f1_env * x->env[1].lvl + g->f1_key * (pitch - 60.0f) + g->f1_lfo * lfo_out[0]
          + g->f1_vel * (x->vel - 1.0f) + md[D_CUT1] * 5.0f;
    vb.g1 = g_of(20.0f * fm_exp2f(oct));
    vb.k1 = fm_clampf(g->f1_k - md[D_RES1] * 1.5f, 0.04f, 2.0f);
    vb.f1t = g->f1t;
    vb.f_open = (g->f1t == F1_LP12 || g->f1t == F1_LP24) && oct > 9.85f && vb.k1 > 1.2f;
    if (vb.f_open)
        x->fa[0] = x->fa[1] = x->fb[0] = x->fb[1] = (svf_t){0.0f, 0.0f};
    vb.a0 = x->amp_prev;
    a1 = x->env[0].lvl * g->amp_lvl * fm_clampf(1.0f + md[D_LEVEL], 0.0f, 2.0f);
    if (x->fade)                         /* (0.3.1) fading out for a new note (or shed): to silence in FADE_SUB */
        a1 = x->fade_a * (float)(x->fade - 1) * (1.0f / (float)FADE_SUB);
    vb.da = (a1 - vb.a0) * inv_m;
    x->amp_prev = a1;
    vb.pan = fm_clampf(x->pan + g->spread_pan + md[D_PAN], -1.0f, 1.0f);
    vb.v = v;
    if (v == newest) {
        weft_view.pos[0] = ac.pos * 2.0f;
        weft_view.pos[1] = g->b_pos * 2.0f;
    }
    (eng_code_ram ? PLAT_FAR(voice_block_r) : voice_block_f)(&vb, x, lr, j, m);
    /* a voice whose sound has died away (struck, no bow, no dust) is free, held or not */
    x->life += m;
    if (x->fade && --x->fade == 0) {     /* (faded: at rest; a note waiting starts on it next sub-block) */
        for (e = 0; e < NENV; e++)
            x->env[e].stage = ENV_IDLE;
        x->amp_prev = 0.0f;
        if (x->p_pend)
            return;
    }
    if (x->p_pend)
        return;
    if (x->life > 4410u && x->x_t >= x->x_len && vb.bow * vb.bow < 1e-9f && vb.dust_p <= 0.0f && x->pk < 2e-5f
        && x->env[0].stage != ENV_DLY && x->env[0].stage != ENV_ATK) {
        for (e = 0; e < NENV; e++)
            x->env[e].stage = ENV_IDLE;
        x->amp_prev = 0.0f;
    }
    if (x->env[0].stage == ENV_IDLE) {
        x->note = -1;
        x->gate_left = -1;
    }
}
/* (0.15.6) the second core: in each sub-block it renders about half the sounding voices into its own buffer while
 * this core renders the rest, then this core adds them in and runs the effects. Integer sums: the order does not
 * change the result. One core when the second is off or failed (fm1.toml cpu2_fallback: it is given up, not a restart) */
static int32_t c2_lr[2 * SUB];
static struct { const eb_t *g; uint32_t m; float inv_m; int newest, n; int8_t v[NVOICE]; } c2_job;
static void c2_run(uint32_t arg)
{
    int k;
    (void)arg;
    for (k = 0; k < 2 * SUB; k++)
        c2_lr[k] = 0;
    for (k = 0; k < c2_job.n; k++)
        voice_sub(c2_job.v[k], c2_job.g, c2_lr, 0, c2_job.m, c2_job.inv_m, c2_job.newest);
}
int eng_two_cores;                       /* 1: the second core runs (app_init) */
static void voices_two_cores(const eb_t *g, int32_t *lr, uint32_t j, uint32_t m, float inv_m, int newest)
{
    int v, k = 0, act[NVOICE], na = 0, on2 = 0;
    uint32_t i;
    for (v = 0; v < NVOICE; v++)
        if (vc[v].env[0].stage != ENV_IDLE)
            act[na++] = v;
    if (eng_two_cores && na >= 2 && plat_cpu2_on()) {
        c2_job.g = g;
        c2_job.m = m;
        c2_job.inv_m = inv_m;
        c2_job.newest = newest;
        c2_job.n = 0;
        for (k = 0; k < na; k += 2)      /* every other voice, the first included: the larger half (this core also runs
                                          * the effects) */
            c2_job.v[c2_job.n++] = (int8_t)act[k];
        plat_cpu2_sync();
        on2 = plat_cpu2_run(c2_run, 0);
    }
    for (k = 0; k < na; k++)
        if (!on2 || (k & 1))
            voice_sub(act[k], g, lr, j, m, inv_m, newest);
    if (on2) {
        if (plat_cpu2_wait() != 0) {     /* (it dropped the job: those voices here, as one core) */
            for (k = 0; k < na; k += 2)
                voice_sub(act[k], g, lr, j, m, inv_m, newest);
            eng_two_cores = 0;
            return;
        }
        plat_cpu2_sync();
        for (i = 0; i < 2u * m; i++)
            lr[2 * j + i] += c2_lr[i];
    }
}


void eng_init(void)
{
    int i, e;
    ts_init();
    models_init();
    for (i = 0; i < NVOICE; i++) {
        vc[i].note = -1;
        for (e = 0; e < NENV; e++)
            vc[i].env[e].stage = ENV_IDLE;
        vc[i].gate_left = -1;
        vc[i].k_model = -1;
    }
}

void eng_panic(void)
{
    int i, e;
    for (i = 0; i < NVOICE; i++) {
        vc[i].note = -1;
        vc[i].fade = vc[i].p_pend = 0;
        for (e = 0; e < NENV; e++) {
            vc[i].env[e].stage = ENV_IDLE;
            vc[i].env[e].lvl = 0.0f;
        }
    }
    nheld = 0;
    keys_down = held_count = 0;
    latched = 0;
}

void eng_render(int32_t *lr, uint32_t n, float gain)
{
#ifndef PLAT_HOST
    uint32_t ld_t0 = eng_t0 ? eng_t0 : plat_ticks24();
#endif
    uint32_t i, j;
    int v, e;
    fxc_t fxc;
    eb_t g;
    syc_t sy;
    float u;
    take_queue();
    weft_view.since += (float)n * INV_SR;
    nvoice_live = weft_p[P_V_VOICES] >= 1 ? (weft_p[P_V_VOICES] <= NVOICE ? weft_p[P_V_VOICES] : NVOICE) : 1;
    arp_block(n);
    for (e = 0; e < NENV; e++)
        env_coefs(&ec[e], &weft_p[P_E1 + 8 * e]);
    /* the exciter */
    g.strike = u7(weft_p[P_X_STRIKE]);
    g.hard_len = 1.5f * fm_exp2f((1.0f - u7(weft_p[P_X_HARD])) * 7.5f);   /* 1.5 .. 270 samples (6 ms) */
    g.contact = u7(weft_p[P_X_CONTACT]) * 1.5f;
    u = u7(weft_p[P_X_BOW]);
    g.bow = u * u;
    u = u7(weft_p[P_X_COLOUR]);
    g.ncol = 0.02f + 0.98f * u * u;
    g.ncomp = 0.5f / fm_sqrtf(g.ncol / (2.0f - g.ncol));   /* (a darker bow as loud) */
    g.swell = 1.0f - fm_expf(-SUB_DT * 4.0f / (0.005f * fm_exp2f(u7(weft_p[P_X_SWELL]) * 10.0f)));
    u = u7(weft_p[P_X_DUST]);
    g.dust_p = weft_p[P_X_DUST] ? 0.25f * fm_exp2f(u * 7.5f) * INV_SR : 0.0f;   /* 0.25 .. 45 hits a second */
    g.dust_a = 0.6f * (0.4f + 0.6f * u);
    g.velhard = u7(weft_p[P_X_VELHARD]);
    /* object A */
    g.a.model = (int)((uint32_t)weft_p[P_OA_MODEL] % NMODEL);
    g.a.t60 = t60_of(weft_p[P_OA_DECAY]);
    u = u7(weft_p[P_OA_MATERIAL]);
    g.a.mat = u * u * 8.0f;
    g.a.ih = (float)weft_p[P_OA_INHARM] * (1.0f / 128.0f);
    g.a.pos = 0.03f + u7(weft_p[P_OA_POS]) * 0.47f;
    g.a.bri = u7(weft_p[P_OA_BRIGHT]);
    g.a.beat = weft_p[P_OA_BEAT] ? 0.1f * fm_exp2f(u7(weft_p[P_OA_BEAT]) * 6.3f) : 0.0f;   /* 0.1 .. 8 Hz */
    g.a.nm = weft_p[P_OA_MODES] < 2 ? 2 : weft_p[P_OA_MODES] > NMODE ? NMODE : weft_p[P_OA_MODES];
    g.a_semi = (float)weft_p[P_OA_SEMI] + (float)weft_p[P_OA_FINE] * 0.01f;
    g.keydec = u7(weft_p[P_OA_KEYDEC]);
    g.a_spread = u7(weft_p[P_OA_SPREAD]);
    g.pickup = u7(weft_p[P_OA_PICKUP]);
    g.reed = g.a.model == MD_REED;
    g.la = u7(weft_p[P_OA_LVL]);
    /* object B */
    g.wg_t = (int)((uint32_t)weft_p[P_OB_TYPE] % NWG);
    g.b_semi = (float)weft_p[P_OB_SEMI] + (float)weft_p[P_OB_FINE] * 0.01f;
    g.b_t60 = t60_of(weft_p[P_OB_DECAY]);
    g.b_damp = u7(weft_p[P_OB_DAMP]);
    g.b_pos = u7(weft_p[P_OB_POS]) * 0.5f;
    g.b_char = u7(weft_p[P_OB_CHAR]);
    g.lb = u7(weft_p[P_OB_LVL]);
    /* the coupling, the mixer */
    g.route = (int)((uint32_t)weft_p[P_CP_ROUTE] % NRT);
    g.feed = u7(weft_p[P_CP_FEED]);
    g.mute = fm_exp2f(-u7(weft_p[P_CP_MUTE]) * 8.0f);
    g.direct = u7(weft_p[P_CP_DIRECT]);
    g.drive = 1.0f + u7(weft_p[P_MX_DRIVE]) * 6.0f;
    g.drive_n = 0.8f / fm_tanhf(g.drive);
    g.spread_pan = s64(weft_p[P_AMP_PAN]);
    g.f1t = weft_p[P_F1_TYPE];
    g.f1_cut = u7(weft_p[P_F1_CUT]) * 10.0f;              /* octaves over 20 Hz */
    g.f1_k = 2.0f - 1.96f * u7(weft_p[P_F1_RES]);
    g.f1_env = s64(weft_p[P_F1_ENV]) * 7.0f;
    g.f1_key = u7(weft_p[P_F1_KEY]) / 12.0f;
    g.f1_lfo = u7(weft_p[P_F1_LFO]) * 4.0f;
    g.f1_vel = u7(weft_p[P_F1_VEL]) * 3.0f;
    g.amp_lvl = u7(weft_p[P_AMP_LVL]);
    g.amp_vel = u7(weft_p[P_AMP_VEL]);
    g.glide_c = weft_p[P_V_GLIDE] ? fm_expf(-SUB_DT * 4.0f / (0.005f + u7(weft_p[P_V_GLIDE]) * 1.5f)) : 0.0f;
    g.bend_range = (float)weft_p[P_V_BEND];
    g.drift_amt = u7(weft_p[P_V_DRIFT]) * u7(weft_p[P_V_DRIFT]) * 0.35f;
    g.trans = weft_p[P_V_TRANS];
    g.tune = (float)weft_p[P_V_TUNE] * 0.01f;
    g.kit = weft_p[P_KIT] > KIT_OFF && weft_p[P_KIT] < NKIT ? weft_p[P_KIT] : KIT_OFF;
    g.kit_tune = (float)weft_p[P_KIT_TUNE];
    g.kit_dk = fm_exp2f((float)(weft_p[P_KIT_DECAY] - 64) * (1.0f / 32.0f));   /* x0.25 .. x4 */
    g.kit_snap = fm_exp2f((float)(weft_p[P_KIT_SNAP] - 64) * (1.0f / 32.0f));
    g.kit_tone = (float)(weft_p[P_KIT_TONE] - 64) * (1.0f / 64.0f);            /* -1..1 */
    g.kit_crunch = u7(weft_p[P_KIT_CRUNCH]);
    /* the sympathetic strings */
    u = u7(weft_p[P_SY_AMT]);
    sy.amt = u * u * 0.5f;
    if (sy.amt > 0.0f) {
        int s, ch = (int)((uint32_t)weft_p[P_SY_CHORD] % NSYCHORD);
        float t60 = 0.3f * fm_exp2f(u7(weft_p[P_SY_DECAY]) * 6.0f), root;
        sy.c = 1.0f - u7(weft_p[P_SY_DAMP]) * 0.9f;
        root = weft_p[P_SC_MODE] ? (float)(36 + weft_p[P_SC_ROOT]) : sy_root;
        root += (float)g.trans + g.tune;
        for (s = 0; s < NSY; s++) {
            float per = WEFT_SR / midi_hz(root + (float)SY_CHORD[ch][s]);
            sy.d[s] = fm_clampf(per - (1.0f - sy.c) / sy.c, 2.0f, (float)(SY_N - 4u));
            sy.g[s] = fm_exp2f(-9.966f * per / (t60 * WEFT_SR));
        }
        sy.in = 0.5f * fm_sqrtf(1.0f - sy.g[0] * sy.g[0]);
    }
    for (j = 0; j < n; j += SUB) {
        uint32_t m = n - j < SUB ? n - j : SUB;
        float inv_m = 1.0f / (float)m;
        int newest = -1;
        uint32_t newest_age = 0;
        lfos_tick((float)m * INV_SR);
        {                                /* the whole sound's: the matrix's slots on the effects */
            int d;
            for (d = 0; d < ND; d++)
                gmod[d] = 0.0f;
            matrix_add(0, gmod);
        }
        fx_coefs(&fxc);
        for (i = j; i < j + m; i++) {
            lr[2 * i] = 0;
            lr[2 * i + 1] = 0;
        }
        for (v = 0; v < NVOICE; v++)      /* (the newest sounding voice: the pictures follow it) */
            if (vc[v].env[0].stage != ENV_IDLE && vc[v].age > newest_age) {
                newest_age = vc[v].age;
                newest = v;
            }
        for (v = 0; v < NVOICE; v++) {   /* (0.3.1) a note waiting for its voice to fade: started, from rest */
            voice_t *x = &vc[v];
            if (x->p_pend && (!x->fade || x->env[0].stage == ENV_IDLE)) {
                int off = x->p_off;
                for (e = 0; e < NENV; e++)
                    x->env[e].stage = ENV_IDLE;
                x->amp_prev = 0.0f;
                x->fade = x->p_pend = x->p_off = 0;
                voice_init(v, x->p_note, x->p_vel, x->p_gate, x->p_leg, x->p_ch);
                if (off) {
                    voice_release(x);
                    x->note = -1;
                }
            }
        }
        voices_two_cores(&g, lr, j, m, inv_m, newest);
        if (newest >= 0)
            for (e = 0; e < NENV; e++)
                weft_view.env[e] = vc[newest].env[e].lvl;
        if (sy.amt > 0.0f)
            (eng_code_ram ? PLAT_FAR(sym_block_r) : sym_block_f)(&sy, lr, j, m);
        (eng_code_ram ? PLAT_FAR(fx_block_r) : fx_block_f)(&fxc, lr, j, m, gain);
    }
    v = eng_voices();
    if (!v)
        for (e = 0; e < NENV; e++)
            weft_view.env[e] = 0.0f;
#ifndef PLAT_HOST
    {                                    /* (0.13.4) this block's share of its time: the note limit */
        float ld = (float)(plat_ticks24() - ld_t0) * (WEFT_SR / (1000000.0f * (float)PLAT_TICKS_PER_US)) / (float)n;
        float lm = (float)plat_cpu_pct() * 0.01f;   /* (0.15.4) the meter's own load: the whole audio interrupt (USB
                                                     * audio, the platform's work, interrupts that cut in), which this
                                                     * block's own time leaves out; the larger of the two */
        ld = lm > ld ? lm : ld;
        int cap;
        if (ld < 2.0f) {                 /* (a block held up by something else: not counted) */
            if (!v) {                    /* (0.15.3) fast up, slow down: the estimates follow the peaks, which are what
                                          * overload (the average was well under them: AVG 50 with PEAK 77) */
                ld_idle += (ld - ld_idle) * (ld > ld_idle ? 0.2f : 0.002f);
            } else {
                int un = eng_two_cores && v >= 2 ? (v + 1) / 2 : v;   /* (0.15.6) with two cores, the voices
                                                                * a core renders: the time goes with those */
                float pv = (ld - ld_idle) / (float)un;
                if (pv > 0.005f)
                    ld_voice += (pv - ld_voice) * (pv > ld_voice ? 0.2f : 0.002f);
            }
        }
        cap = (int)((LD_BUDGET - ld_idle) / ld_voice);
        if (eng_two_cores && cap >= 1)
            cap *= 2;                    /* (0.15.6) each core takes half */
        ld_cap = cap < 1 ? 1 : cap > NVOICE ? NVOICE : cap;
        weft_view.cap = (uint8_t)ld_cap;
    }
#else
    weft_view.cap = NVOICE;
#endif
}
