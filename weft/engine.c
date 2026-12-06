/* SPDX-License-Identifier: MPL-2.0 */
/* Weft's engine: the voices (two wavetable oscillators with mutators, a simple third oscillator, noise, ring), two
 * filters, four envelopes a voice, four LFOs, the arpeggiator and the effects. Runs in the audio interrupt (app_render);
 * compiled apart at -O2 (fm1.toml o2). Float only, no double (the FM-1's FPU is single precision).
 * The wavetables, the mutators (Loom's warps), the filter and the effects come from Loom (../dsp.c). */
/* (0.13.2) the per-sample loops run from RAM (PLAT_RAM_CODE: no flash cache misses): voice_block, fx_block, misc_run
 * and kit_block. Every helper they use is inlined (the always_inline below); eng_render's once-a-block work stays in
 * the flash and calls them through PLAT_FAR. The sound is unchanged (host renders bit-identical to 0.13.1). */
#define inline inline __attribute__((always_inline))
#include "weft.h"
#include "fastmath.h"
#include "wt_packed.h"                /* ../wavetables.h, packed: tools/pack_wt.py */
#include "plat.h"                        /* PLAT_POOL */

_Static_assert(WT_TABLES == WEFT_TABLES, "weft.h WEFT_TABLES matches the generated tables");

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

/* ---------------------------------------------------------- wavetable --- */
const char *eng_table_name(int t)
{
    t = (int)((uint32_t)t % NOSCT);
    switch (t) {
    case ENG_FM: return "FM";
    case ENG_PLUCK: return "STRING";
    case ENG_RESO: return "RESONATOR";
    case ENG_SAW: return "SUPERSAW";
    case ENG_PD: return "PHASE";
    case ENG_CHIP: return "CHIP";
    case ENG_CHORD: return "CHORD";
    case ENG_EP: return "E-PIANO";
    case ENG_ADD: return "ADDITIVE";
    case ENG_VOX: return "FORMANT";
    case ENG_KIT: return "DRUM KIT";
    case ENG_WIND: return "WIND";
    default: return WT_NAME[t];
    }
}
const float ENG_RATIO[NRATIO] = {0.5f, 1.0f, 1.5f, 2.0f, 2.5f, 3.0f, 3.5f, 4.0f, 5.0f, 6.0f, 7.0f, 8.0f, 9.0f, 11.0f,
                                 13.0f, 1.414f, 2.76f, 5.4f};

/* the FM engine: a sine modulator (its own feedback) bends a sine carrier; the index is the oscillator's POSITION,
 * held down where the sidebands would pass ~18 kHz */
typedef struct { float ph, out; } fmop_t;
static inline float fm_index(float pos, float hz, float ratio)
{
    float i = pos * pos * 8.0f, lim = (18000.0f / fm_maxf(hz, 20.0f) - 1.0f) / ratio - 1.0f;
    return fm_clampf(i, 0.0f, fm_maxf(lim, 0.0f));
}
/* STRING: a plucked string (Karplus-Strong). A line one period long, filled with a burst of noise at the pluck
 * (TONE: its brightness, PICK: where along the string, a comb), round and round through a soft low pass
 * (POSITION: the brightness it keeps) losing a little each time (DECAY). 1024 samples: down to ~43 Hz */
#define PL_N 1024
typedef struct { float lp, ex_lp; uint16_t w; uint8_t pluck; } pluck_t;
static int16_t pl_buf[NVOICE][2][PL_N];
static inline float pluck_run(pluck_t *s, int16_t *buf, float period, float bright, float loss)
{
    float rd = (float)s->w - period, u, y, a;
    int i0;
    if (rd < 0.0f)
        rd += (float)PL_N;
    i0 = (int)rd;
    u = rd - (float)i0;
    y = ((float)buf[i0 & (PL_N - 1)] + ((float)buf[(i0 + 1) & (PL_N - 1)] - (float)buf[i0 & (PL_N - 1)]) * u) * (1.0f / 32767.0f);
    a = 0.5f + 0.5f * bright;            /* 0.5: the classic average, 1: no damping */
    s->lp = a * y + (1.0f - a) * s->lp;
    buf[s->w] = (int16_t)(fm_clampf(s->lp * loss, -1.0f, 1.0f) * 32767.0f);
    s->w = (uint16_t)((s->w + 1) & (PL_N - 1));
    return y * 1.2f;
}
static void pluck_excite(pluck_t *s, int16_t *buf, int period, float tone, float pick, float vel)
{
    int i;
    float lp = 0.0f, a = 0.1f + 0.9f * tone * tone, pk = 0.08f + 0.42f * pick, mean = 0.0f;
    if (period > PL_N - 2)
        period = PL_N - 2;
    for (i = 0; i < period; i++)         /* the string's shape at the pluck (a bend at PICK), its mean taken out */
        mean += (float)i < pk * (float)period ? (float)i / (pk * (float)period)
                                              : (float)(period - i) / ((1.0f - pk) * (float)period);
    mean /= (float)period;
    for (i = 0; i < period; i++) {       /* .. and a little of the pick's own noise (TONE: brighter, more) */
        float tri = (float)i < pk * (float)period ? (float)i / (pk * (float)period)
                                                  : (float)(period - i) / ((1.0f - pk) * (float)period);
        lp += (noise() - lp) * a;
        buf[(s->w + i) & (PL_N - 1)] = (int16_t)(fm_clampf(((tri - mean) * 1.2f + lp * tone * 0.8f) * vel, -1.0f, 1.0f) * 32767.0f);
    }
    s->w = (uint16_t)((s->w + period) & (PL_N - 1));
    s->lp = 0.0f;
}

/* RESONATOR: noise, struck or blown (EXCITE: a strike's short burst .. a bow's or breath's steady noise), rings
 * four tuned partials. POSITION morphs their tuning: string, wood bar, handpan, bell, glass. DECAY: how long they
 * ring (the higher ones shorter), BRIGHT: how loud the higher ones are */
#define NRES 4
#define RES_GAIN 0.4f
typedef struct { float y1[NRES], y2[NRES], ex; uint8_t strike; } reso_t;
static const float RES_SET[5][NRES] = {{1.0f, 2.0f, 3.0f, 4.0f}, {1.0f, 3.93f, 9.54f, 16.1f},
                                       {1.0f, 2.0f, 2.98f, 4.21f}, {1.0f, 2.76f, 5.40f, 8.93f},
                                       {1.0f, 1.59f, 2.14f, 2.65f}};
typedef struct { float a1[NRES], a2[NRES], g[NRES]; } reso_c;
static void reso_coefs(reso_c *c, float hz, float pos, float decay, float bright)
{
    int k;
    float fp = pos * 3.999f, u;
    int s = (int)fp;
    u = fp - (float)s;
    for (k = 0; k < NRES; k++) {
        float r = RES_SET[s][k] + (RES_SET[s + 1][k] - RES_SET[s][k]) * u, f = hz * r, t60, rr, w;
        if (f > 18000.0f) {
            c->a1[k] = c->a2[k] = c->g[k] = 0.0f;
            continue;
        }
        t60 = (0.05f + decay * decay * 12.0f) / (1.0f + (float)k * 1.5f * (1.0f - decay * 0.5f));
        rr = fm_exp2f(-9.97f / (t60 * WEFT_SR));          /* -60 dB over t60 */
        w = 6.2831853f * f * INV_SR;
        c->a1[k] = 2.0f * rr * fm_cosf(w);
        c->a2[k] = rr * rr;
        c->g[k] = fm_sinf(w) * RES_GAIN * fm_exp2f(-(1.6f - 1.5f * bright) * fm_log2f((float)(k + 1)));
    }
}
static inline float reso_run(reso_t *s, const reso_c *c, float x)
{
    int k;
    float out = 0.0f;
    for (k = 0; k < NRES; k++) {
        float y = c->g[k] * x + c->a1[k] * s->y1[k] - c->a2[k] * s->y2[k];
        s->y2[k] = s->y1[k];
        s->y1[k] = y;
        out += y;
    }
    return out;
}

static inline float reso_out(reso_t *s, const reso_c *c, float excite)   /* a strike's burst, a bow's steady noise */
{
    float x = noise() * (s->ex + excite * excite * 0.25f);
    s->ex *= 0.9965f;                    /* (the burst: ~6 ms) */
    return reso_run(s, c, x) * 0.5f;
}

static inline float fm_op(fmop_t *m, float ph, float inc, float ratio, float fb, float index)
{
    m->ph = wrap1(m->ph + inc * ratio);
    m->out = fm_sinf(6.2831853f * m->ph + fb * 3.0f * m->out);
    return fm_sinf(6.2831853f * ph + index * m->out);
}

static inline int mip_for(float hz)      /* the richest band limit whose top harmonic stays under ~20 kHz */
{
    int m;
    for (m = 0; m < WT_MIPS - 1; m++)
        if ((float)WT_MIP_H[m] * hz < 20000.0f)
            return m;
    return WT_MIPS - 1;
}

static inline float wt_read(int t, int m, float pos, float ph)
{
    const int16_t(*fr)[WTP_LEN] = WTP[t];
    int sh = WTP_SHIFT[m], n = 1 << sh, off = WTP_OFF[m];
    float fp = pos * (float)(WT_FRAMES - 1), x = ph * (float)n, fu, u, a, b;
    int f0 = (int)fp, f1, i0, i1;
    if (f0 >= WT_FRAMES - 1)
        f0 = WT_FRAMES - 2;
    if (f0 < 0)
        f0 = 0;
    f1 = f0 + 1;
    fu = fp - (float)f0;
    i0 = (int)x;
    u = x - (float)i0;
    i0 &= n - 1;
    i1 = ((i0 + 1) & (n - 1)) + off;
    i0 += off;
    a = (float)fr[f0][i0] + (float)(fr[f0][i1] - fr[f0][i0]) * u;
    b = (float)fr[f1][i0] + (float)(fr[f1][i1] - fr[f1][i0]) * u;
    return (a + (b - a) * fu) * (1.0f / 32768.0f);
}

/* the mutator: the phase bent before the table is read (FOLD bends the sample after) */
static inline float mutate(float ph, int mode, float amt, float fm_in)
{
    switch (mode) {
    case MUT_SYNC: return wrap1(ph * (1.0f + amt * 7.0f));
    case MUT_BEND: {
        float k = fm_exp2f(-5.0f * amt);
        float d = ph + (1.0f - ph) * k;
        return d > 1e-6f ? ph / d : 0.0f;
    }
    case MUT_PWM: {
        float w = 0.5f - 0.47f * amt;
        return ph < w ? ph * 0.5f / w : 0.5f + (ph - w) * 0.5f / (1.0f - w);
    }
    case MUT_MIRROR: {
        float m = ph < 0.5f ? 2.0f * ph : 2.0f - 2.0f * ph;
        return fm_clampf(ph + (m - ph) * amt, 0.0f, 0.99999f);
    }
    case MUT_FM: return wrap1(ph + amt * 1.5f * fm_in);
    case MUT_CRUSH: {                    /* the cycle in fewer steps: 256 down to 4 */
        float n = fm_exp2f(8.0f - amt * 6.0f);
        return fm_floorf(ph * n) / n;
    }
    default: return ph;
    }
}
static inline float fold(float s, float amt)   /* a sine folder: soft at 0, more folds as it opens */
{
    return fm_sin_pi(fm_clampf(s * (0.5f + amt * 3.5f), -8.0f, 8.0f) * 0.5f);
}


/* polyBLEP: the step's corner rounded over a sample either side (oscillator 3's saw and square) */
static inline float blep(float t, float dt)
{
    if (t < dt) {
        t /= dt;
        return t + t - t * t - 1.0f;
    }
    if (t > 1.0f - dt) {
        t = (t - 1.0f) / dt;
        return t * t + t + t + 1.0f;
    }
    return 0.0f;
}
static inline float osc3(float ph, float dt, int wave)
{
    switch (wave) {
    case O3_TRI: return 1.0f - 4.0f * fm_fabsf(ph - 0.5f);
    case O3_SAW: return 1.0f - 2.0f * ph + blep(ph, dt);
    case O3_SQUARE: return (ph < 0.5f ? 1.0f : -1.0f) + blep(ph, dt) - blep(wrap1(ph + 0.5f), dt);
    default: return fm_sin_pi(2.0f * ph - 1.0f) * -1.0f;
    }
}

/* SUPERSAW: seven saws spread around the note (POSITION: how far), the middle one against the six (MIX), a saw an
 * octave down (SUB), and a slow wander of the spread (DRIFT). PHASE: a sine whose phase is bent (POSITION: how far):
 * SAW, SQUARE, PULSE, and two resonant shapes (a rising partial inside a falling window); FOLD after, a SUB sine.
 * CHIP: a pulse in four widths (POSITION), fewer BITS, a fast ARP (octave, major, minor) and NOISE */
static const float SAW_OFF[7] = {0.0f, -0.110023f, -0.062884f, -0.019524f, 0.019912f, 0.062165f, 0.107452f};
typedef struct { float ph[8], aux, nz, t, q[16]; uint8_t hit; } misc_t;   /* each oscillator's: phases, a slow phase, a
                                                                     * noise hold, the time since the note (E-PIANO) */
typedef struct { float det, cg, sg, sub, norm, a, b, c; int shape; float f[9], amp[8], mul[8], rc[8], rs[8]; } misc_c;
/* CHORD: four voices a chord apart (POSITION picks the chord), WAVE sine .. saw, SPREAD (open voicing), DETUNE.
 * E-PIANO: a sine bent by another at the same pitch, brightest at the strike and fading (TONE, DECAY), harder when
 * played harder (BARK), a high TINE ringing briefly. ADDITIVE: eight harmonics, POSITION from one to all of them,
 * ODD/EVEN, STRETCH (out of tune, bell-like), SHIMMER (each slowly coming and going). FORMANT: a voice: a pulse and
 * BREATH through three formants, POSITION the vowel (A E I O U), SIZE (smaller, higher), SOFT (a rounder source) */
static const int8_t CHORDS[NCHORD][4] = {{0, 12, 19, 24}, {0, 7, 12, 19}, {0, 5, 7, 12}, {0, 4, 7, 12},
                                         {0, 3, 7, 12}, {0, 4, 7, 11}, {0, 3, 7, 10}, {0, 4, 7, 14},
                                         {0, 7, 14, 16}, {0, 2, 5, 7}};
const char *eng_chord_name(float pos)
{
    static const char *const N[NCHORD] = {"OCTAVES", "FIFTHS", "SUS4", "MAJOR", "MINOR", "MAJ 7", "MIN 7", "ADD 9",
                                          "OPEN 9", "CLUSTER"};
    int i = (int)(pos * (float)NCHORD);
    return N[i < 0 ? 0 : i >= NCHORD ? NCHORD - 1 : i];
}
static const float VOWEL[5][3][2] = {      /* Hz, gain: A E I O U */
    {{800.0f, 1.0f}, {1150.0f, 0.5f}, {2900.0f, 0.025f}}, {{350.0f, 1.0f}, {2000.0f, 0.1f}, {2800.0f, 0.18f}},
    {{270.0f, 1.0f}, {2140.0f, 0.25f}, {2950.0f, 0.05f}}, {{450.0f, 1.0f}, {800.0f, 0.28f}, {2830.0f, 0.08f}},
    {{325.0f, 1.0f}, {700.0f, 0.16f}, {2700.0f, 0.02f}}};
float eng_res_ratio(float pos, int k)    /* (the picture) RESONATOR's partial k, as POSITION tunes it */
{
    float fp = fm_clampf(pos, 0.0f, 1.0f) * 3.999f, u;
    int st = (int)fp;
    u = fp - (float)st;
    k &= 3;
    return RES_SET[st][k] + (RES_SET[st + 1][k] - RES_SET[st][k]) * u;
}
float eng_chord_ratio(float pos, int k)  /* (the picture) CHORD's voice k */
{
    int i = (int)(pos * (float)NCHORD);
    i = i < 0 ? 0 : i >= NCHORD ? NCHORD - 1 : i;
    return fm_exp2f((float)CHORDS[i][k & 3] * (1.0f / 12.0f));
}
const char *eng_pd_name(int v)
{
    static const char *const N[NPD] = {"SAW", "SQUARE", "PULSE", "RESO SAW", "RESO TRI"};
    return N[(uint32_t)v * NPD / 128u];
}
const char *eng_chip_arp_name(int v)
{
    static const char *const N[4] = {"OFF", "OCTAVE", "MAJOR", "MINOR"};
    return N[(uint32_t)v * 4u / 128u];
}
static inline float saw_bl(float ph, float dt) { return 1.0f - 2.0f * ph + blep(ph, dt); }
static PLAT_RAM_CODE float misc_run(misc_t *s, const misc_c *c, int t, float inc)
{
    int k;
    float out = 0.0f;
    switch (t) {
    case ENG_SAW:
        for (k = 0; k < 7; k++) {
            float dt = inc * (1.0f + SAW_OFF[k] * c->det);
            s->ph[k] = wrap1(s->ph[k] + dt);
            out += saw_bl(s->ph[k], dt) * (k ? c->sg : c->cg);
        }
        if (c->sub > 0.0f) {
            s->ph[7] = wrap1(s->ph[7] + inc * 0.5f);
            out += saw_bl(s->ph[7], inc * 0.5f) * c->sub;
        }
        return out * c->norm;
    case ENG_PD: {
        float ph, p, d = c->a, w;
        s->ph[0] = wrap1(s->ph[0] + inc);
        ph = s->ph[0];
        switch (c->shape) {
        case 0: {                            /* SAW: the first half of the cycle squeezed */
            float k2 = 0.5f - 0.49f * d;
            p = ph < k2 ? 0.5f * ph / k2 : 0.5f + 0.5f * (ph - k2) / (1.0f - k2);
            out = fm_cosf(6.2831853f * p);
            break;
        }
        case 1: {                            /* SQUARE: each half turns fast, then holds */
            float k2 = 1.0f - 0.95f * d, q = ph < 0.5f ? ph * 2.0f : ph * 2.0f - 1.0f;
            p = (ph < 0.5f ? 0.0f : 0.5f) + 0.5f * (q < k2 ? q / k2 : 1.0f);
            out = fm_cosf(6.2831853f * p);
            break;
        }
        case 2: {                            /* PULSE: one fast turn, then rest */
            float k2 = 1.0f - 0.95f * d;
            p = ph < k2 ? ph / k2 : 1.0f;
            out = fm_cosf(6.2831853f * p);
            break;
        }
        default:                             /* RESO SAW / TRI: a partial rising with POSITION, in a window */
            w = c->shape == 3 ? 1.0f - ph : 1.0f - fm_fabsf(2.0f * ph - 1.0f);
            out = w * fm_cosf(6.2831853f * ph * (1.0f + d * 14.0f)) * 1.4f;
            break;
        }
        if (c->b > 0.0f)
            out = fold(out, c->b);
        if (c->sub > 0.0f) {
            s->ph[1] = wrap1(s->ph[1] + inc * 0.5f);
            out += fm_sinf(6.2831853f * s->ph[1]) * c->sub;
        }
        return out;
    }
    case ENG_CHORD:
        for (k = 0; k < 4; k++) {
            float dt = inc * c->mul[k], sw;
            s->ph[k] = wrap1(s->ph[k] + dt);
            sw = c->a > 0.0f ? saw_bl(s->ph[k], dt) : 0.0f;
            out += (fm_sinf(6.2831853f * s->ph[k]) * (1.0f - c->a) + sw * c->a) * c->amp[k];
        }
        return out * 0.42f;
    case ENG_EP: {
        float idx, m;
        if (s->hit) {
            s->hit = 0;
            s->t = 0.0f;
            s->ph[0] = s->ph[1] = s->ph[2] = 0.0f;
        }
        s->t += INV_SR;
        s->ph[0] = wrap1(s->ph[0] + inc);
        s->ph[1] = wrap1(s->ph[1] + inc);
        idx = c->a * fm_exp2f(-s->t * c->b) + c->c;           /* the strike's brightness, fading, and what stays */
        m = fm_sinf(6.2831853f * s->ph[1]);
        out = fm_sinf(6.2831853f * s->ph[0] + idx * m);
        if (c->sub > 0.0f && inc * 14.0f < 0.45f) {          /* the tine */
            s->ph[2] = wrap1(s->ph[2] + inc * 14.0f);
            out += fm_sinf(6.2831853f * s->ph[2]) * c->sub * fm_exp2f(-s->t * 22.0f);
        }
        return out * 0.8f;
    }
    case ENG_ADD: {
        s->ph[0] = wrap1(s->ph[0] + inc);
        if (c->det <= 0.0f) {                /* in tune: the harmonics by the sines' recurrence */
            float th = 6.2831853f * s->ph[0], s1 = fm_sinf(th), c2 = 2.0f * fm_cosf(th), sp = 0.0f, sn = s1;
            for (k = 0; k < 8; k++) {
                out += sn * c->amp[k];
                {
                    float nx = c2 * sn - sp;
                    sp = sn;
                    sn = nx;
                }
            }
        } else {                             /* stretched: each partial a turning pair (cos, sin), no sines to work out */
            for (k = 0; k < 8; k++) {
                float x = s->q[2 * k], y = s->q[2 * k + 1];
                s->q[2 * k] = x * c->rc[k] - y * c->rs[k];
                s->q[2 * k + 1] = y = x * c->rs[k] + y * c->rc[k];
                out += y * c->amp[k];
            }
        }
        return out * c->norm;
    }
    case ENG_VOX: {
        float src, dt = inc;
        s->ph[0] = wrap1(s->ph[0] + dt);
        src = saw_bl(s->ph[0], dt) * (1.0f - c->c) + fm_sinf(6.2831853f * s->ph[0]) * c->c;   /* (SOFT) */
        s->nz += (noise() - s->nz) * 0.5f;
        src = src * (1.0f - c->b * 0.6f) + s->nz * c->b;
        for (k = 0; k < 3; k++) {            /* three formants in parallel (two-pole resonators) */
            float y = c->f[3 * k + 2] * src + c->f[3 * k] * s->ph[2 + 2 * k] - c->f[3 * k + 1] * s->ph[3 + 2 * k];
            s->ph[3 + 2 * k] = s->ph[2 + 2 * k];
            s->ph[2 + 2 * k] = y;
            out += y;
        }
        return out * 0.3f;
    }
    case ENG_WIND: {                         /* (0.13) WIND: breath through a pipe */
        float fl, br;
        if (s->hit) {
            s->hit = 0;
            s->ph[7] = 1.0f;                 /* (the chiff: the breath's first puff) */
        }
        fl = c->sub;                         /* (FLUTTER's slow wander, once a block) */
        s->nz += (noise() - s->nz) * 0.35f;
        br = s->nz * (c->b * (1.0f + fl * 3.0f) + s->ph[7] * c->c);
        s->ph[7] *= 0.9993f;
        s->ph[0] = wrap1(s->ph[0] + inc * (1.0f + fl * 0.02f));
        out = fm_sinf(6.2831853f * s->ph[0]) * c->a * (1.0f + fl * 2.0f);
        for (k = 0; k < 3; k++) {            /* the pipe: three tuned resonances, the breath through them */
            float y = c->f[3 * k + 2] * br + c->f[3 * k] * s->ph[1 + 2 * k] - c->f[3 * k + 1] * s->ph[2 + 2 * k];
            s->ph[2 + 2 * k] = s->ph[1 + 2 * k];
            s->ph[1 + 2 * k] = y;
            out += y;
        }
        return (out + br * 0.12f) * 0.7f;
    }
    default: {                               /* CHIP */
        static const float ARPS[4][4] = {{1.0f, 1.0f, 1.0f, 1.0f}, {1.0f, 2.0f, 1.0f, 2.0f},
                                         {1.0f, 1.259921f, 1.498307f, 2.0f}, {1.0f, 1.189207f, 1.498307f, 2.0f}};
        float dt, duty = c->a, q = c->b;
        int step;
        s->aux = wrap1(s->aux + 4.5f * INV_SR);     /* (the arpeggio: 18 steps a second, 4 to a turn) */
        step = (int)(s->aux * 4.0f) & 3;
        dt = inc * ARPS[c->shape][step];
        s->ph[0] = wrap1(s->ph[0] + dt);
        out = (s->ph[0] < duty ? 1.0f : -1.0f) + blep(s->ph[0], dt) - blep(wrap1(s->ph[0] + 1.0f - duty), dt);
        if (c->c > 0.0f) {                   /* noise, held for a short while (its pitch follows the note) */
            s->ph[1] += dt * 8.0f;
            if (s->ph[1] >= 1.0f) {
                s->ph[1] -= fm_floorf(s->ph[1]);
                s->nz = noise();
            }
            out = out * (1.0f - c->c) + s->nz * c->c;
        }
        if (q < 127.0f)
            out = fm_floorf(out * q * 0.5f + 0.5f) / (q * 0.5f);
        return out * 0.6f;
    }
    }
}
static void misc_coefs(misc_c *c, misc_t *s, int t, float pos, const float *ep, float hz)
{
    switch (t) {
    case ENG_SAW:
        s->aux = wrap1(s->aux + SUB_DT * 0.13f);
        c->det = pos * pos * 0.9f + pos * 0.1f + ep[2] * 0.08f * fm_sinf(6.2831853f * s->aux) * (0.2f + pos);
        c->cg = 1.0f - 0.55f * ep[0];
        c->sg = 0.2f + 0.6f * ep[0];
        c->sub = ep[1] * 0.8f;
        c->norm = 1.0f / (c->cg + 2.4f * c->sg + c->sub * 0.7f);
        break;
    case ENG_PD:
        c->a = pos;
        c->shape = (int)(ep[0] * 127.0f + 0.5f) * NPD / 128;
        c->b = ep[1];
        c->sub = ep[2] * ep[2] * 0.7f;
        break;
    case ENG_CHORD: {
        int ch = (int)(pos * (float)NCHORD), k;
        if (ch >= NCHORD)
            ch = NCHORD - 1;
        c->a = ep[0];
        for (k = 0; k < 4; k++) {
            float semi = (float)CHORDS[ch][k] + ((k & 1) && ep[1] > 0.5f ? 12.0f : 0.0f)
                         + (k == 3 && ep[1] > 0.8f ? 12.0f : 0.0f);
            semi += ep[2] * 0.3f * (k == 0 ? 0.0f : (k & 1) ? 1.0f : -1.0f);
            c->mul[k] = fm_exp2f(semi * (1.0f / 12.0f));
            c->amp[k] = k ? 0.8f : 1.0f;
        }
        break;
    }
    case ENG_EP:
        c->a = (0.5f + pos * 4.5f) * (1.0f + ep[1] * 1.5f * (s->nz - 0.5f));   /* (nz: the note's velocity, at the hit) */
        c->b = 0.4f + (1.0f - ep[2]) * 6.0f;
        c->c = pos * 0.35f;
        c->sub = ep[0] * 0.5f;
        break;
    case ENG_ADD: {
        int k;
        float tot = 0.0f, bright = pos * pos * 3.0f + 0.05f;
        c->det = ep[1] * 0.06f;
        s->aux = wrap1(s->aux + SUB_DT * 0.21f);
        {
            static const float LOG2H[8] = {0.0f, 1.0f, 1.5849625f, 2.0f, 2.3219281f, 2.5849625f, 2.8073549f, 3.0f};
            float r = fm_exp2f(-1.5f / bright), ak = 1.0f, inc = hz * INV_SR;
            for (k = 0; k < 8; k++) {
                float h = (float)(k + 1), a = ak, odd = (k & 1) ? 0.0f : 1.0f;
                float sh = ep[2] > 0.0f ? 1.0f - ep[2] * 0.5f * (1.0f + fm_sinf(6.2831853f * wrap1(s->aux * (1.0f + 0.37f * h) + 0.13f * h)))
                                        : 1.0f;
                ak *= r;
                c->mul[k] = c->det > 0.0f ? h * fm_exp2f(LOG2H[k] * c->det) : h;
                a *= ep[0] < 0.5f ? (odd + (1.0f - odd) * ep[0] * 2.0f) : ((1.0f - odd) + odd * (2.0f - ep[0] * 2.0f));
                a *= k ? sh : 1.0f;
                if (c->mul[k] * inc > 0.45f)     /* (above the top: silent) */
                    a = 0.0f;
                c->amp[k] = a;
                tot += a;
                if (c->det > 0.0f) {             /* the pair's turn a sample, and its length kept at 1 */
                    float w = 6.2831853f * fm_minf(inc * c->mul[k], 0.45f), x = s->q[2 * k], y = s->q[2 * k + 1];
                    float n2 = x * x + y * y;
                    c->rc[k] = fm_cosf(w);
                    c->rs[k] = fm_sinf(w);
                    if (n2 < 0.25f) {
                        s->q[2 * k] = 1.0f;
                        s->q[2 * k + 1] = 0.0f;
                    } else {
                        n2 = 1.5f - 0.5f * n2;
                        s->q[2 * k] = x * n2;
                        s->q[2 * k + 1] = y * n2;
                    }
                }
            }
        }
        c->norm = 1.0f / fm_maxf(tot * 0.7f, 1.0f);
        break;
    }
    case ENG_VOX: {
        int k, v0;
        float fp = pos * 3.999f, u, size = 0.75f + ep[1] * 0.6f;
        v0 = (int)fp;
        u = fp - (float)v0;
        c->b = ep[0];
        c->c = ep[2];
        for (k = 0; k < 3; k++) {
            float hz = (VOWEL[v0][k][0] + (VOWEL[v0 + 1][k][0] - VOWEL[v0][k][0]) * u) * size;
            float g = VOWEL[v0][k][1] + (VOWEL[v0 + 1][k][1] - VOWEL[v0][k][1]) * u, bw = 60.0f + 20.0f * (float)k;
            float r = fm_exp2f(-3.14159265f * bw * INV_SR * 1.442695f), w = 6.2831853f * fm_minf(hz, 18000.0f) * INV_SR;
            c->f[3 * k] = 2.0f * r * fm_cosf(w);
            c->f[3 * k + 1] = r * r;
            c->f[3 * k + 2] = (1.0f - r) * g * 2.5f;
        }
        break;
    }
    case ENG_WIND: {
        int k;
        static const float HG[3] = {1.0f, 0.45f, 0.2f};
        c->a = pos * 0.8f;                   /* POSITION: air .. tone */
        c->b = 0.15f + ep[0] * 1.2f;         /* BREATH */
        c->c = ep[1] * 3.0f;                 /* CHIFF */
        c->det = ep[2] * 1.5f;               /* FLUTTER: a slow wander, moved on once a block */
        s->aux += (noise() - s->aux) * 0.0128f;
        c->sub = s->aux * c->det;
        for (k = 0; k < 3; k++) {
            float f = fm_minf(hz * (float)(k + 1), 16000.0f), bw = f * 0.02f + 15.0f;
            float r = fm_exp2f(-3.14159265f * bw * INV_SR * 1.442695f), w = 6.2831853f * f * INV_SR;
            c->f[3 * k] = 2.0f * r * fm_cosf(w);
            c->f[3 * k + 1] = r * r;
            c->f[3 * k + 2] = (1.0f - r) * HG[k] * 6.0f * (1.0f - pos * 0.6f);
        }
        break;
    }
    default:
        c->a = pos < 0.25f ? 0.125f : pos < 0.5f ? 0.25f : pos < 0.75f ? 0.5f : 0.75f;
        c->b = ep[0] >= 0.99f ? 127.0f : fm_exp2f(1.0f + ep[0] * 6.0f);   /* 2 .. 128 steps */
        c->shape = (int)(ep[1] * 127.0f + 0.5f) * 4 / 128;
        c->c = ep[2];
        break;
    }
}

void eng_frame(int t, float pos, int mode, float amt, float *out, int n, int o)
{
    int i;
    float ratio = ENG_RATIO[(uint32_t)weft_p[o ? P_O2_RATIO : P_O1_RATIO] % NRATIO];
    t = (int)((uint32_t)t % NOSCT);
    for (i = 0; i < n; i++) {
        float ph = (float)i / (float)n;
        float fm = mode == MUT_FM ? fm_sinf(6.2831853f * ph) : 0.0f, s;
        if (t == ENG_KIT) {              /* a hit: a falling sine, dying away */
            s = fm_sinf(6.2831853f * (ph * 3.0f + (1.0f - fm_exp2f(-ph * 6.0f)) * 1.5f)) * fm_exp2f(-ph * 4.0f);
        } else if (t >= ENG_SAW) {       /* one cycle of it, run (the supersaw's saws in step) */
            static misc_t st;
            misc_c c;
            float ep[3];
            int k;
            if (i == 0) {
                for (k = 0; k < 8; k++)
                    st.ph[k] = 0.0f;
                for (k = 0; k < 16; k++)
                    st.q[k] = 0.0f;
                st.aux = st.nz = 0.0f;
            }
            for (k = 0; k < 3; k++)
                ep[k] = u7(weft_p[(o ? P_O2_E1 : P_O1_E1) + k]);
            misc_coefs(&c, &st, t, pos, ep, WEFT_SR / (float)n);
            if (t == ENG_SAW)
                c.det = 0.0f;
            s = PLAT_FAR(misc_run)(&st, &c, t, 1.0f / (float)n);
        } else if (t == ENG_PLUCK) {     /* the string at its pluck: a bend at PICK */
            float pk = 0.08f + 0.42f * u7(weft_p[o ? P_O2_E2 : P_O1_E2]);
            s = ph < pk ? ph / pk : (1.0f - ph) / (1.0f - pk);
            s = (s * 2.0f - 1.0f) * (0.3f + 0.7f * pos);
        } else if (t == ENG_RESO) {      /* its four partials, as POSITION tunes them */
            float fp = pos * 3.999f, u;
            int st = (int)fp, k;
            u = fp - (float)st;
            s = 0.0f;
            for (k = 0; k < NRES; k++)
                s += fm_sinf(6.2831853f * ph * (RES_SET[st][k] + (RES_SET[st + 1][k] - RES_SET[st][k]) * u)) / (float)(k + 1);
            s *= 0.55f;
        } else if (t == ENG_FM) {        /* one cycle, the modulator in step (no feedback: a picture) */
            float mp = mutate(ph, mode, amt, fm);
            s = fm_sinf(6.2831853f * mp + pos * pos * 8.0f * fm_sinf(6.2831853f * ph * (ratio < 1.0f ? 1.0f : fm_floorf(ratio))));
        } else {
            s = wt_read(t, 0, pos, mutate(ph, mode, amt, fm));
        }
        out[i] = mode == MUT_FOLD ? fold(s, amt) : s;
    }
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
/* a four-pole transistor-style ladder (zero-delay feedback, solved each sample; the drive before it
 * rounds it off): states in the voice's two SVFs, which LADDER leaves free. k 0..~4: 4 sings */
static inline float ladder(svf_t *a, svf_t *b, float g, float k, float x)
{
    float G = g / (1.0f + g), r = 1.0f / (1.0f + g), G2 = G * G;
    float S = G2 * G * a->ic1 * r + G2 * a->ic2 * r + G * b->ic1 * r + b->ic2 * r;
    float y4 = (G2 * G2 * x + S) / (1.0f + k * G2 * G2), u, v, y;
    u = fm_tanhf(x - k * y4);           /* the feedback's own saturation */
    v = (u - a->ic1) * G; y = v + a->ic1; a->ic1 = y + v; u = y;
    v = (u - a->ic2) * G; y = v + a->ic2; a->ic2 = y + v; u = y;
    v = (u - b->ic1) * G; y = v + b->ic1; b->ic1 = y + v; u = y;
    v = (u - b->ic2) * G; y = v + b->ic2; b->ic2 = y + v;
    return y * (1.25f + 0.5f * k);          /* (the bass a high resonance takes, given back) */
}
static inline float g_of(float hz) { return fm_tanf(3.14159265f * fm_clampf(hz, 10.0f, 19000.0f) * INV_SR); }

/* ----------------------------------------------------------- DRUM KIT --- */
/* the note picks the drum, 24 over two octaves (C3-B3: an electronic kit; C4-B4: hand drums), again every two
 * octaves. TONE: a sine and an overtone, their pitch falling (or rising) from the hit, and band-passed noise and a
 * click; METAL: six square waves at clashing ratios, high-passed (hats, ride), or two (BELL: a cowbell); CLAP: noise
 * in three quick bursts then a tail; SHAKE: noise with a soft attack. POSITION tunes the kit (+-12 semitones),
 * DECAY stretches or shortens it, SNAP the noise and click, HUMAN changes each hit's tuning and level a little */
enum { DR_TONE, DR_METAL, DR_BELL, DR_CLAP, DR_SHAKE };
typedef struct {
    uint8_t type;
    float f0, ratio, b2, pamt, pdec, bdec, namt, ndec, nf, nk, click;
} drum_t;
static const drum_t DRUMS[NDRUM] = {
    {DR_TONE, 50.0f, 1.5f, 0.0f, 4.0f, 0.12f, 0.55f, 0.05f, 0.02f, 3000.0f, 1.4f, 0.5f},      /* KICK */
    {DR_TONE, 480.0f, 3.5f, 0.7f, 0.3f, 0.01f, 0.05f, 0.4f, 0.015f, 2500.0f, 0.8f, 0.6f},     /* RIM */
    {DR_TONE, 185.0f, 1.76f, 0.6f, 0.5f, 0.03f, 0.18f, 0.9f, 0.28f, 5000.0f, 1.6f, 0.3f},     /* SNARE */
    {DR_CLAP, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.2f, 0.35f, 1100.0f, 0.9f, 0.0f},          /* CLAP */
    {DR_TONE, 95.0f, 1.5f, 0.15f, 0.6f, 0.15f, 0.6f, 0.12f, 0.05f, 1500.0f, 1.2f, 0.2f},      /* LOW TOM */
    {DR_TONE, 135.0f, 1.5f, 0.15f, 0.6f, 0.15f, 0.5f, 0.12f, 0.05f, 1800.0f, 1.2f, 0.2f},     /* MID TOM */
    {DR_METAL, 410.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.08f, 0.5f, 0.06f, 7500.0f, 1.2f, 0.0f},      /* CLOSED HAT */
    {DR_TONE, 190.0f, 1.5f, 0.15f, 0.6f, 0.15f, 0.45f, 0.12f, 0.05f, 2200.0f, 1.2f, 0.2f},    /* HIGH TOM */
    {DR_METAL, 410.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.6f, 0.5f, 0.5f, 7500.0f, 1.2f, 0.0f},        /* OPEN HAT */
    {DR_METAL, 330.0f, 0.0f, 0.0f, 0.0f, 0.0f, 2.2f, 0.6f, 1.6f, 5000.0f, 1.0f, 0.0f},        /* RIDE */
    {DR_BELL, 540.0f, 1.48f, 0.0f, 0.0f, 0.0f, 0.35f, 0.0f, 0.1f, 800.0f, 0.7f, 0.0f},        /* COWBELL */
    {DR_TONE, 42.0f, 1.5f, 0.0f, 1.5f, 0.2f, 2.5f, 0.02f, 0.02f, 2000.0f, 1.4f, 0.2f},        /* SUB BOOM */
    {DR_TONE, 70.0f, 2.3f, 0.2f, 0.8f, 0.04f, 0.4f, 0.25f, 0.03f, 800.0f, 1.2f, 0.3f},        /* DJEMBE BASS */
    {DR_TONE, 390.0f, 1.9f, 0.5f, 0.3f, 0.01f, 0.07f, 1.0f, 0.08f, 2200.0f, 0.6f, 0.6f},      /* DJEMBE SLAP */
    {DR_TONE, 260.0f, 1.6f, 0.35f, 0.15f, 0.02f, 0.25f, 0.3f, 0.03f, 1500.0f, 0.9f, 0.3f},    /* DJEMBE TONE */
    {DR_TONE, 330.0f, 2.1f, 0.4f, 0.25f, 0.01f, 0.06f, 0.9f, 0.06f, 1800.0f, 0.6f, 0.5f},     /* CONGA SLAP */
    {DR_TONE, 180.0f, 1.59f, 0.25f, 0.12f, 0.03f, 0.45f, 0.2f, 0.02f, 1200.0f, 1.0f, 0.3f},   /* CONGA LOW */
    {DR_TONE, 240.0f, 1.59f, 0.25f, 0.12f, 0.03f, 0.4f, 0.2f, 0.02f, 1500.0f, 1.0f, 0.3f},    /* CONGA HIGH */
    {DR_TONE, 330.0f, 1.59f, 0.2f, 0.12f, 0.02f, 0.22f, 0.25f, 0.02f, 2500.0f, 1.0f, 0.4f},   /* BONGO LOW */
    {DR_TONE, 460.0f, 1.59f, 0.2f, 0.12f, 0.02f, 0.17f, 0.25f, 0.02f, 3000.0f, 1.0f, 0.4f},   /* BONGO HIGH */
    {DR_TONE, 520.0f, 2.0f, 0.5f, 0.05f, 0.02f, 0.8f, 0.3f, 0.02f, 3000.0f, 1.0f, 0.4f},      /* TABLA NA */
    {DR_TONE, 85.0f, 2.0f, 0.15f, -0.25f, 0.25f, 0.9f, 0.1f, 0.03f, 600.0f, 1.2f, 0.2f},      /* TABLA GE */
    {DR_SHAKE, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.12f, 7000.0f, 1.0f, 0.0f},         /* SHAKER */
    {DR_TONE, 110.0f, 1.5f, 0.1f, -0.4f, 0.15f, 0.6f, 0.05f, 0.02f, 400.0f, 1.3f, 0.0f}};     /* UDU */
const char *eng_drum_name(int d)
{
    static const char *const N[NDRUM] = {"KICK", "RIM", "SNARE", "CLAP", "LOW TOM", "MID TOM", "CLOSED HAT",
                                         "HIGH TOM", "OPEN HAT", "RIDE", "COWBELL", "SUB BOOM", "DJEMBE BASS",
                                         "DJEMBE SLAP", "DJEMBE TONE", "CONGA SLAP", "CONGA LOW", "CONGA HIGH",
                                         "BONGO LOW", "BONGO HIGH", "TABLA NA", "TABLA GE", "SHAKER", "UDU"};
    return N[(uint32_t)d % NDRUM];
}
static const float DR_GAIN[NDRUM] = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 12.0f, 1.0f, 8.0f, 4.0f, 1.0f, 1.0f,
                                     1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 2.5f, 1.0f};
static const float HAT_R[6] = {1.0f, 1.483f, 1.800f, 2.546f, 2.630f, 3.897f};   /* (an analogue kit's six) */
typedef struct { float f, bm, nm, pm, cm, cm3, g, k, namt, click, hum, gain; int key; } kit_c;
typedef struct {
    float ph[6], be, ne, pe, ce, ic1, ic2, var, lvl, vel;
    int32_t t;
    uint8_t hit, drum, choke, cdrum;
    int8_t cpk;                          /* (the drum's own tuning and level, packed: P_DK) */
    float cpos, cep[3];                  /* what its set-up (c) was worked out for */
    kit_c c;
} kit_t;
static __attribute__((noinline)) int kit_quiet(kit_t *s, int on)   /* (once a block) its drum died away; tiny values let go */
{
    if (!on)
        return 1;
    if (s->hit || s->be > 1e-3f || s->ne > 1e-3f || (s->ce > 1e-3f && s->t > 1000) || s->t < 2000)
        return 0;
    s->be = s->ne = s->pe = s->ce = s->ic1 = s->ic2 = 0.0f;
    return 1;
}
static __attribute__((noinline)) void kit_prep(kit_t *s, float pos, const float *ep)
{                                        /* (once a block: worked out again only when something changed) */
    kit_c *c = &s->c;
    int8_t pk = weft_p[P_DK + s->drum % NDRUM];
    if (s->cdrum == s->drum + 1u && s->cpk == pk && s->cpos == pos && s->cep[0] == ep[0] && s->cep[1] == ep[1]
        && s->cep[2] == ep[2])
        return;
    s->cpk = pk;
    s->cdrum = (uint8_t)(s->drum + 1u);
    s->cpos = pos;
    s->cep[0] = ep[0];
    s->cep[1] = ep[1];
    s->cep[2] = ep[2];
    const drum_t *d = &DRUMS[s->drum % NDRUM];
    float tune = fm_exp2f((pos - 0.5f) * 2.0f), ds = fm_exp2f((ep[0] - 0.5f) * 4.0f), snap = ep[1] * 2.0f;
    c->f = d->f0 * tune;
    c->bm = d->bdec > 0.0f ? fm_exp2f(-9.97f / (d->bdec * ds * WEFT_SR)) : 0.0f;
    c->nm = fm_exp2f(-9.97f / (d->ndec * ds * WEFT_SR));
    c->pm = d->pdec > 0.0f ? fm_exp2f(-9.97f / (d->pdec * WEFT_SR)) : 0.0f;
    c->cm = fm_exp2f(-9.97f / (0.004f * WEFT_SR));
    c->g = g_of(d->nf * fm_sqrtf(tune));
    c->k = d->nk;
    c->namt = d->namt * (d->type == DR_TONE ? snap : 0.5f + 0.5f * snap);
    c->click = d->click * snap;
    c->hum = ep[2];
    c->cm3 = fm_exp2f(-9.97f / (0.012f * WEFT_SR));
    c->gain = DR_GAIN[s->drum % NDRUM] * 0.32f;   /* (0.12.1: under the master's soft clip) */
    {                                    /* (0.13) the drum's own tuning and level */
        static const float LV[10] = {0.0f, 0.158f, 0.251f, 0.355f, 0.501f, 0.631f, 0.794f, 1.0f, 1.259f, 1.585f};
        int v = pk + 125, st = v / 10 - 12;
        float tf = fm_exp2f((float)st * (1.0f / 12.0f));
        c->f *= tf;
        c->g = g_of(d->nf * fm_sqrtf(tune * tf));
        c->gain *= LV[(v % 10 + 10) % 10];
    }
}
static PLAT_RAM_CODE __attribute__((noinline)) void kit_block(kit_t *s, float *o, int m)
{                                        /* a sub-block of the drum at once; each part only while it is heard */
    const kit_c *c = &s->c;
    const drum_t *d = &DRUMS[s->drum % NDRUM];
    float bp, lp, hp, g = s->lvl * c->gain;
    int i, k;
    svf_t f1;
    if (s->hit) {
        s->hit = 0;
        s->choke = 0;
        s->be = s->ne = s->pe = s->ce = 1.0f;
        s->t = 0;
        for (k = 0; k < 6; k++)
            s->ph[k] = 0.0f;
        s->var = fm_exp2f(noise() * c->hum * 0.08f);
        s->lvl = 1.0f - c->hum * 0.35f * fm_fabsf(noise());
        g = s->lvl * c->gain;
    }
    f1.ic1 = s->ic1;
    f1.ic2 = s->ic2;
    {
        float bm = s->choke ? c->bm * 0.995f : c->bm, nm = s->choke ? c->nm * 0.995f : c->nm;
        switch (d->type) {
        case DR_TONE: {
            float be = s->be, ne = s->ne, pe = s->pe, ce = s->ce, f0 = c->f * s->var * INV_SR, pa = d->pamt;
            float b2 = d->b2, rt = d->ratio, na = c->namt * (0.5f + 0.5f * s->vel), cl = c->click;
            float p0 = s->ph[0], p1 = s->ph[1];
            int noisy = ne * na > 1e-4f || ce * cl > 1e-4f, body = be > 1e-5f;
            for (i = 0; i < m; i++) {
                float y = 0.0f;
                if (body) {
                    float inc = fm_minf(f0 * (1.0f + pa * pe), 0.45f);
                    p0 += inc;
                    p0 -= p0 >= 1.0f ? 1.0f : 0.0f;
                    y = fm_sinf(6.2831853f * p0);
                    if (b2 > 0.0f) {
                        p1 += fm_minf(inc * rt, 0.45f);
                        p1 -= p1 >= 1.0f ? 1.0f : 0.0f;
                        y += b2 * fm_sinf(6.2831853f * p1);
                    }
                    y *= be;
                    be *= bm;
                    pe *= c->pm;
                }
                if (noisy) {
                    float n = noise();
                    svf(&f1, c->g, c->k, n, &lp, &bp, &hp);
                    y += bp * ne * na + n * ce * cl;
                    ne *= nm;
                    ce *= c->cm;
                }
                o[i] = y * g;
            }
            s->be = be;
            s->ne = ne;
            s->pe = pe;
            s->ce = ce;
            s->ph[0] = p0;
            s->ph[1] = p1;
            break;
        }
        case DR_METAL:
        case DR_BELL: {
            float be = s->be, ne = s->ne, f = c->f * s->var * INV_SR, na = c->namt, r[6], sc;
            int nk = d->type == DR_BELL ? 2 : 6, bell = d->type == DR_BELL;
            for (k = 0; k < nk; k++)
                r[k] = fm_minf(f * (bell ? (k ? d->ratio : 1.0f) : HAT_R[k]), 0.45f);
            sc = bell ? 0.5f : 1.0f / 6.0f;
            for (i = 0; i < m; i++) {
                float sq = 0.0f;
                for (k = 0; k < nk; k++) {
                    float p = s->ph[k] + r[k];
                    p -= p >= 1.0f ? 1.0f : 0.0f;
                    s->ph[k] = p;
                    sq += p < 0.5f ? 1.0f : -1.0f;
                }
                svf(&f1, c->g, c->k, sq * sc * be + noise() * ne * na, &lp, &bp, &hp);
                o[i] = (bell ? bp * 2.0f : hp) * g;
                be *= bm;
                ne *= nm;
            }
            s->be = be;
            s->ne = ne;
            break;
        }
        case DR_CLAP: {
            int sp = (int)(0.011f * WEFT_SR);
            float ne = s->ne, ce = s->ce, cm = c->cm3;
            for (i = 0; i < m; i++) {
                if (s->t < 3 * sp && s->t % sp == 0)
                    ce = 1.0f;
                svf(&f1, c->g, c->k, noise(), &lp, &bp, &hp);
                o[i] = bp * c->namt * (ce * 1.3f + (s->t >= 2 * sp ? ne : 0.0f)) * 1.6f * g;
                ce *= cm;
                ne *= nm;
                s->t++;
            }
            s->ne = ne;
            s->ce = ce;
            break;
        }
        default: {                       /* SHAKE */
            float ne = s->ne, ce = s->ce;
            for (i = 0; i < m; i++) {
                svf(&f1, c->g, c->k, noise(), &lp, &bp, &hp);
                o[i] = bp * c->namt * ne * (1.0f - ce) * 1.6f * g;
                ne *= nm;
                ce *= c->cm;
            }
            s->ne = ne;
            s->ce = ce;
            break;
        }
        }
        if (s->choke) {
            s->be *= 0.9f;               /* (a choked one: gone within a few blocks) */
            s->ne *= 0.9f;
        }
    }
    s->ic1 = f1.ic1;
    s->ic2 = f1.ic2;
    if (d->type != DR_CLAP)
        s->t += m;
}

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
typedef struct {
    int note;                            /* -1 free */
    uint32_t age;
    int32_t gate_left;                   /* samples until an arpeggiated note lets go (-1: held until note off) */
    float vel, pitch, pitch_target;      /* pitch in semitones (MIDI note numbers), glided */
    float ph1, ph2, ph3;
    fmop_t fmo[2];                       /* the FM engine's modulators */
    pluck_t pl[2];                       /* STRING's */
    reso_t rs[2];                        /* RESONATOR's */
    misc_t ms[2];                        /* SUPERSAW's, PHASE's, CHIP's */
    kit_t kt[2];                         /* DRUM KIT's */
    float out1, out2, out3;              /* last samples (the FM mutators) */
    float scan_ph[2];                    /* each wavetable's own slow scan */
    float ncol;                          /* the noise's colour filter */
    env_t env[NENV];
    float amp_prev;                      /* the amp's gain at the end of the last sub-block (ramped across the next) */
    svf_t f1a, f1b, f2;
    float pan;
    float drift, drift_v;
    float rnd;                           /* the matrix's RANDOM: one value a note, -1..1 */
    float press;                         /* its own key's pressure (poly aftertouch), 0..1 */
    uint8_t ch;                          /* MPE: its member channel (0: none, the whole sound's controls) */
    uint8_t sus, released;
} voice_t;

static voice_t vc[NVOICE];
static uint32_t age_clock;
static uint8_t sustain;
static float bend_semi, wheel, pressure, slide;
static float mpe_bend[16], mpe_press[16], mpe_slide[16];   /* MPE: each member channel's own, -1..1 / 0..1 / 0..1 */
static uint8_t start_ch, off_ch;         /* the channel of the note being started / let go (MPE; 0 otherwise) */
static float gmod[ND];                   /* the whole sound's modulation (the effects' mixes), once a sub-block */
static int nvoice_live = 6;

static int held_count;                   /* keys down (for the LFOs' key sync and the delay / fade) */
static float lfo_since;                  /* seconds since the LFOs were last restarted by a key */
static uint8_t lfo_restart;

static void voice_start(int note, float vel, int32_t gate, int legato)
{
    int i, best = 0, mode = weft_p[P_V_MODE], n = mode == VM_POLY ? nvoice_live : 1;
    uint32_t oldest = 0xFFFFFFFFu;
    float glide_from = -1.0f;
    for (i = 0; i < NVOICE; i++)         /* the newest voice sounding: where a glide starts */
        if (vc[i].env[0].stage != ENV_IDLE && vc[i].age == age_clock && age_clock)
            glide_from = vc[i].pitch;
    if (mode != VM_POLY) {
        best = 0;
    } else {
        for (i = 0; i < n; i++)          /* the same note again: that voice; else a free one; else the oldest */
            if (vc[i].note == note && vc[i].ch == start_ch)
                goto found;
        for (i = 0; i < n; i++)
            if (vc[i].env[0].stage == ENV_IDLE)
                goto found;
        for (i = 0; i < n; i++)          /* (a released voice before a held one) */
            if (vc[i].released && vc[i].age < oldest) {
                oldest = vc[i].age;
                best = i;
            }
        if (oldest == 0xFFFFFFFFu)
            for (i = 0; i < n; i++)
                if (vc[i].age < oldest) {
                    oldest = vc[i].age;
                    best = i;
                }
        i = best;
    found:
        best = i;
    }
    {
        voice_t *v = &vc[best];
        int fresh = v->env[0].stage == ENV_IDLE, e;
        v->note = note;
        v->age = ++age_clock;
        v->gate_left = gate;
        v->vel = vel;
        v->pl[0].pluck = v->pl[1].pluck = 1;   /* (a string plucked, a resonator struck, at every note) */
        v->rs[0].strike = v->rs[1].strike = 1;
        v->ms[0].hit = v->ms[1].hit = 1;   /* (E-PIANO's strike: its time from 0, its velocity kept) */
        v->ms[0].nz = v->ms[1].nz = vel;
        weft_view.since = 0.0f;
        weft_view.vel = vel;
        weft_view.note = (uint8_t)note;
        for (e = 0; e < 2; e++) {        /* DRUM KIT: the drum this key plays; a closed hat cuts an open one */
            v->kt[e].hit = 1;
            v->kt[e].vel = vel;
            v->kt[e].drum = (uint8_t)((unsigned)note % NDRUM);
        }
        if ((unsigned)note % NDRUM == 6u)
            for (e = 0; e < NVOICE; e++)
                if (vc[e].note >= 0 && (unsigned)vc[e].note % NDRUM == 8u) {
                    vc[e].kt[0].choke = 1;
                    vc[e].kt[1].choke = 1;
                }
        v->rnd = noise();
        v->press = 0.0f;
        v->ch = start_ch;
        v->pitch_target = (float)note;
        if (weft_p[P_V_GLIDE] > 0 && glide_from >= 0.0f && (mode != VM_LEGATO || !fresh))
            v->pitch = glide_from;
        else
            v->pitch = (float)note;
        if (fresh) {
            v->ph1 = v->ph2 = v->ph3 = 0.0f;
            v->fmo[0] = v->fmo[1] = (fmop_t){0.0f, 0.0f};
            v->f1a = v->f1b = v->f2 = (svf_t){0.0f, 0.0f};
            for (e = 0; e < NENV; e++)
                v->env[e].lvl = 0.0f;
            v->amp_prev = 0.0f;
            for (e = 0; e < 8; e++) {    /* (the supersaw's saws start anywhere; WIND's pipe at rest) */
                v->ms[0].ph[e] = weft_p[P_O1_TABLE] == ENG_WIND ? 0.0f : wrap1(noise());
                v->ms[1].ph[e] = weft_p[P_O2_TABLE] == ENG_WIND ? 0.0f : wrap1(noise());
            }
            v->scan_ph[0] = (float)(rng & 1023u) * (1.0f / 1024.0f);
            v->scan_ph[1] = (float)((rng >> 10) & 1023u) * (1.0f / 1024.0f);
            (void)noise();
        }
        if (!(mode == VM_LEGATO && !fresh && !v->released && legato))   /* legato: the envelopes go on */
            for (e = 0; e < NENV; e++)
                env_gate(&v->env[e], &ec[e]);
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
        if (vc[i].env[0].stage != ENV_IDLE && vc[i].age < oldest) {
            oldest = vc[i].age;
            best = i;
        }
    if (best >= 0) {
        vc[best].env[0].stage = ENV_REL;
        vc[best].env[0].lvl *= 0.25f;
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

static float tempo_bpm(void) { return 60.0f + (float)weft_p[P_A_TEMPO]; }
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
    return b[(uint32_t)i % n] + (b[(uint32_t)(i + 1) % n] - b[(uint32_t)i % n]) * u;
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
    float ph_mix, ph_a, ph_fb, tp_d[2], tp_sat, tp_gain, lo_q, lo_step, sh_amt, rv_pre, rv_hp, eq_gl, eq_gm, eq_gh,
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
    }
    /* lo-fi: bits 16 down to 3, the sample rate down to 1/24 */
    c->lofi = weft_p[P_LO_BITS] || weft_p[P_LO_RATE];
    c->lo_q = weft_p[P_LO_BITS] ? fm_exp2f(15.0f - 12.0f * u7(weft_p[P_LO_BITS])) : 0.0f;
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

static PLAT_RAM_CODE void fx_sample(const fxc_t *c, float *l, float *r)
{
    float x = *l, y = *r, in, wl, wr;
    int i;
    if (c->lofi) {
        lo_cnt += c->lo_step;
        if (lo_cnt >= 1.0f) {
            lo_cnt -= 1.0f;
            lo_hold[0] = x;
            lo_hold[1] = y;
            if (c->lo_q > 0.0f) {
                lo_hold[0] = (float)(int32_t)(x * c->lo_q) / c->lo_q;
                lo_hold[1] = (float)(int32_t)(y * c->lo_q) / c->lo_q;
            }
        }
        x = lo_hold[0];
        y = lo_hold[1];
    }
    if (c->ph_mix > 0.0f) {
        float s[2] = {x + ph_fbk[0] * c->ph_fb, y + ph_fbk[1] * c->ph_fb};
        int ch;
        for (ch = 0; ch < 2; ch++) {
            float v = s[ch];
            for (i = 0; i < 6; i++) {    /* first-order allpass: y = a x + z; z = x - a y */
                float o = c->ph_a * v + ph_z[ch][i];
                ph_z[ch][i] = v - c->ph_a * o;
                v = o;
            }
            ph_fbk[ch] = fm_fabsf(v) < 1e-6f ? 0.0f : v;
        }
        x += ph_fbk[0] * c->ph_mix;
        y += ph_fbk[1] * c->ph_mix;
        x *= 1.0f - 0.3f * c->ph_mix;
        y *= 1.0f - 0.3f * c->ph_mix;
    }
    if (c->ch_mix > 0.0f) {
        wl = frac_read(ch_buf[0], CH_N, ch_w, c->ch_d0);
        wr = frac_read(ch_buf[1], CH_N, ch_w, c->ch_d1);
        if (c->ch_mode == CHM_ENSEMBLE) {
            float w3 = frac_read(ch_buf[0], CH_N, ch_w, c->ch_d2);
            wl = (wl + w3) * 0.6f;
            wr = (wr + w3) * 0.6f;
        }
        ch_buf[0][ch_w] = x + wl * c->ch_fb;
        ch_buf[1][ch_w] = y + wr * c->ch_fb;
        ch_w = (ch_w + 1u) & (CH_N - 1u);
        if (c->ch_mode == CHM_FLANGE || c->ch_mode == CHM_VIBRATO) {
            x = x * c->ch_dry + wl * c->ch_mix;
            y = y * c->ch_dry + wr * c->ch_mix;
        } else {
            x = x * c->ch_dry + wr * 0.7f * c->ch_mix;
            y = y * c->ch_dry + wl * 0.7f * c->ch_mix;
        }
    }
    if (c->tape) {
        tp_buf[0][tp_w] = x;
        tp_buf[1][tp_w] = y;
        x = frac_read(tp_buf[0], TP_N, tp_w, c->tp_d[0]);
        y = frac_read(tp_buf[1], TP_N, tp_w, c->tp_d[1]);
        tp_w = (tp_w + 1u) & (TP_N - 1u);
        if (c->tp_sat > 0.0f) {          /* soft clip, a little darker the harder it is pushed */
            x = fm_tanhf(x * c->tp_gain) / (1.0f + c->tp_sat * 1.5f);
            y = fm_tanhf(y * c->tp_gain) / (1.0f + c->tp_sat * 1.5f);
            tp_sat_lp[0] += (x - tp_sat_lp[0]) * (1.0f - 0.6f * c->tp_sat);
            tp_sat_lp[1] += (y - tp_sat_lp[1]) * (1.0f - 0.6f * c->tp_sat);
            x = tp_sat_lp[0];
            y = tp_sat_lp[1];
        }
    }
    wl = wr = 0.0f;
    if (c->dl_mix > 0.0f) {
        dl_in_acc += (x + y) * 0.25f;
        if (dl_half ^= 1u) {
            dl_prev[0] = dl_out[0];
            dl_prev[1] = dl_out[1];
        } else {
            uint32_t rd = (dl_w + DL_N - c->dl_len) & (DL_N - 1u);
            float o0 = (float)dl_buf[0][rd] * (1.0f / 16384.0f), o1 = (float)dl_buf[1][rd] * (1.0f / 16384.0f);
            float f0, f1;
            switch (c->dl_mode) {
            case DLM_STEREO: f0 = dl_in_acc + o0 * c->dl_fb; f1 = dl_in_acc + o1 * c->dl_fb; break;
            case DLM_MONO: f0 = f1 = dl_in_acc + (o0 + o1) * 0.5f * c->dl_fb; break;
            default: f0 = dl_in_acc + o1 * c->dl_fb; f1 = o0; break;
            }
            dl_lp[0] += (f0 - dl_lp[0]) * c->dl_damp;
            dl_lp[1] += (f1 - dl_lp[1]) * c->dl_damp;
            dl_buf[0][dl_w] = to16(dl_lp[0]);
            dl_buf[1][dl_w] = to16(dl_lp[1]);
            dl_w = (dl_w + 1u) & (DL_N - 1u);
            dl_in_acc = 0.0f;
            dl_out[0] = fm_fabsf(o0) < 1e-5f ? 0.0f : o0;
            dl_out[1] = fm_fabsf(o1) < 1e-5f ? 0.0f : o1;
        }
        wl = dl_half ? dl_out[0] : (dl_prev[0] + dl_out[0]) * 0.5f;
        wr = dl_half ? dl_out[1] : (dl_prev[1] + dl_out[1]) * 0.5f;
        wl *= c->dl_mix;
        wr *= c->dl_mix;
    }
    if (c->rv_mix > 0.0f) {
        float d[RV_LINES], sum = 0.0f, mod;
        in = (x + y + wl + wr) * 0.25f * c->rv_in;
        if (c->rv_pre > 0.0f) {          /* pre-delay */
            pre_buf[pre_w] = to16(in);
            in = frac_read16(pre_buf, PRE_N, pre_w, c->rv_pre);
            pre_w = (pre_w + 1u) & (PRE_N - 1u);
        }
        if (c->rv_hp > 0.0f) {           /* low cut: what a one-pole low pass keeps, taken away */
            rv_hp += (in - rv_hp) * c->rv_hp;
            in -= rv_hp;
        }
        in += sh_out * c->sh_amt;
        for (i = 0; i < 4; i++) {
            float *b = ap_buf[i], v = b[ap_w[i]], u = in + v * 0.62f;
            b[ap_w[i]] = u;
            in = v - u * 0.62f;
            if (++ap_w[i] >= AP_LEN[i])
                ap_w[i] = 0;
        }
        rv_mod_ph += 0.6f * INV_SR;
        if (rv_mod_ph >= 1.0f)
            rv_mod_ph -= 1.0f;
        mod = c->rv_mod * fm_sin_pi(2.0f * rv_mod_ph - 1.0f);
        for (i = 0; i < RV_LINES; i++) {
            float dd = (float)RV_LEN[i] + (i == 0 ? mod : i == 2 ? -mod : 0.0f);
            d[i] = frac_read(rv_buf[i], RV_MAXLEN, rv_w, dd);
            rv_lp[i] += (d[i] - rv_lp[i]) * c->rv_damp;
            d[i] = rv_lp[i] * c->rv_g[i];
            sum += d[i];
        }
        sum *= 0.5f;
        for (i = 0; i < RV_LINES; i++)
            rv_buf[i][rv_w] = d[i] - sum + in;
        rv_w = rv_w + 1u >= RV_MAXLEN ? 0u : rv_w + 1u;
        if (c->sh_amt > 0.0f) {          /* shimmer: the tail read back twice as fast (an octave up), two crossfaded
                                          * windows, fed into the reverb's input next sample */
            float ph, a, b, wa;
            sh_buf[sh_w] = to16((rv_lp[0] + rv_lp[1]) * 0.5f);
            sh_rd += 1.0f;               /* the read point falls behind by one a sample: double speed */
            if (sh_rd >= 2048.0f)
                sh_rd -= 2048.0f;
            ph = sh_rd * (1.0f / 2048.0f);
            a = frac_read16(sh_buf, SH_N, sh_w, 2049.0f - sh_rd);
            b = frac_read16(sh_buf, SH_N, sh_w, 2049.0f - (sh_rd >= 1024.0f ? sh_rd - 1024.0f : sh_rd + 1024.0f));
            wa = ph < 0.5f ? 2.0f * ph : 2.0f - 2.0f * ph;   /* a's window; b's is the other half */
            sh_out = a * wa + b * (1.0f - wa);
            sh_w = (sh_w + 1u) & (SH_N - 1u);
        } else {
            sh_out = 0.0f;
        }
        x += (rv_lp[0] + rv_lp[2] - rv_lp[1] * 0.3f) * c->rv_mix * 0.7f;
        y += (rv_lp[1] + rv_lp[3] - rv_lp[0] * 0.3f) * c->rv_mix * 0.7f;
    }
    x += wl;
    y += wr;
    if (c->eq) {
        float s[2] = {x, y};
        int ch;
        for (ch = 0; ch < 2; ch++) {
            float v = s[ch], hp, bp;
            eq_lo[ch] += (v - eq_lo[ch]) * 0.0356f;         /* ~250 Hz */
            eq_hi[ch] += (v - eq_hi[ch]) * 0.4365f;         /* ~4 kHz */
            hp = v - eq_l[ch] - 0.7f * eq_b[ch];            /* the bell: a gentle state-variable band pass */
            bp = eq_b[ch] + c->eq_f * hp;
            eq_l[ch] += c->eq_f * bp;
            eq_b[ch] = bp;
            s[ch] = v + c->eq_gl * eq_lo[ch] + c->eq_gh * (v - eq_hi[ch]) + c->eq_gm * 0.7f * bp;
        }
        x = s[0];
        y = s[1];
    }
    if (c->width != 1.0f) {
        float m = (x + y) * 0.5f, sd = (x - y) * 0.5f * c->width;
        x = m + sd;
        y = m - sd;
    }
    *l = x;
    *r = y;
}

/* ------------------------------------------------------------- render --- */
static float dc_l, dc_r;

void eng_init(void)
{
    int i, e;
    for (i = 0; i < NVOICE; i++) {
        vc[i].note = -1;
        for (e = 0; e < NENV; e++)
            vc[i].env[e].stage = ENV_IDLE;
        vc[i].gate_left = -1;
    }
}

void eng_panic(void)
{
    int i, e;
    for (i = 0; i < NVOICE; i++) {
        vc[i].note = -1;
        for (e = 0; e < NENV; e++) {
            vc[i].env[e].stage = ENV_IDLE;
            vc[i].env[e].lvl = 0.0f;
        }
    }
    nheld = 0;
    keys_down = held_count = 0;
    latched = 0;
}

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

typedef struct {        /* (0.13.2) a voice's sub-block, for voice_block */
    float inc1, inc2, inc3, l1, l2, l3, ring, ma1, ma2, rat1, rat2, fb1, fb2, ix1, ix2, p1, p2, lvl_n, ncol, drive, drive_n, g1, k1, g2, f2_k, a0, da, pan;
    float per[2], loss[2], eo1[2];
    int v, s1, s2, w3, m1, m2, t1, t2, mip1, mip2, f1_open, f1t, f2t, route;
    reso_c rc[2];
    misc_c mc[2];
} vb_t;

/* the voice's sound, a sample at a time (from RAM: the hot loop) */
static PLAT_RAM_CODE __attribute__((noinline)) void voice_block(vb_t *b, voice_t *x, int32_t *lr, uint32_t j, uint32_t m)
{
    float inc1 = b->inc1, inc2 = b->inc2, inc3 = b->inc3, l1 = b->l1, l2 = b->l2, l3 = b->l3, ring = b->ring, ma1 = b->ma1, ma2 = b->ma2, rat1 = b->rat1, rat2 = b->rat2, fb1 = b->fb1, fb2 = b->fb2, ix1 = b->ix1, ix2 = b->ix2, p1 = b->p1, p2 = b->p2, lvl_n = b->lvl_n, ncol = b->ncol, drive = b->drive, drive_n = b->drive_n, g1 = b->g1, k1 = b->k1, g2 = b->g2, f2_k = b->f2_k, a0 = b->a0, da = b->da, pan = b->pan;
    int v = b->v, s1 = b->s1, s2 = b->s2, w3 = b->w3, m1 = b->m1, m2 = b->m2, t1 = b->t1, t2 = b->t2, mip1 = b->mip1, mip2 = b->mip2, f1_open = b->f1_open, f1t = b->f1t, f2t = b->f2t, route = b->route;
    const float *per = b->per, *loss = b->loss;
    float kb[2][SUB];
    uint32_t i;
            if (t1 == ENG_KIT)               /* DRUM KIT: its sub-block at once */
                kit_block(&x->kt[0], kb[0], (int)m);
            if (t2 == ENG_KIT)
                kit_block(&x->kt[1], kb[1], (int)m);
            for (i = j; i < j + m; i++) {
                float sa, sb, sc, s, lp, bp, hp, y, y2, fm1, fm2;
                x->ph1 = wrap1(x->ph1 + inc1);
                x->ph2 = wrap1(x->ph2 + inc2);
                x->ph3 = wrap1(x->ph3 + inc3);
                sc = (l3 > 0.0f || s1 == MSRC_OSC3 || s2 == MSRC_OSC3) ? osc3(x->ph3, inc3, w3) : 0.0f;
                fm1 = s1 == MSRC_OSC3 ? sc : x->out2;
                fm2 = s2 == MSRC_OSC3 ? sc : x->out1;
                sa = (l1 > 0.0f || ring > 0.0f || (m2 == MUT_FM && s2 == MSRC_OTHER))
                         ? (t1 == ENG_FM ? fm_op(&x->fmo[0], mutate(x->ph1, m1, ma1, fm1), inc1, rat1, fb1, ix1)
                            : t1 == ENG_PLUCK ? pluck_run(&x->pl[0], pl_buf[v][0], per[0], p1, loss[0])
                            : t1 == ENG_RESO ? reso_out(&x->rs[0], &b->rc[0], b->eo1[0])
                            : t1 == ENG_KIT ? kb[0][i - j]
                            : t1 >= ENG_SAW ? misc_run(&x->ms[0], &b->mc[0], t1, inc1)
                                         : wt_read(t1, mip1, p1, mutate(x->ph1, m1, ma1, fm1))) : 0.0f;
                sb = (l2 > 0.0f || ring > 0.0f || (m1 == MUT_FM && s1 == MSRC_OTHER))
                         ? (t2 == ENG_FM ? fm_op(&x->fmo[1], mutate(x->ph2, m2, ma2, fm2), inc2, rat2, fb2, ix2)
                            : t2 == ENG_PLUCK ? pluck_run(&x->pl[1], pl_buf[v][1], per[1], p2, loss[1])
                            : t2 == ENG_RESO ? reso_out(&x->rs[1], &b->rc[1], b->eo1[1])
                            : t2 == ENG_KIT ? kb[1][i - j]
                            : t2 >= ENG_SAW ? misc_run(&x->ms[1], &b->mc[1], t2, inc2)
                                         : wt_read(t2, mip2, p2, mutate(x->ph2, m2, ma2, fm2))) : 0.0f;
                if (m1 == MUT_FOLD)
                    sa = fold(sa, ma1);
                if (m2 == MUT_FOLD)
                    sb = fold(sb, ma2);
                x->out1 = sa;
                x->out2 = sb;
                x->out3 = sc;
                s = sa * l1 + sb * l2 + sc * l3 + sa * sb * ring;
                if (lvl_n > 0.0f) {
                    x->ncol += (noise() - x->ncol) * ncol;
                    s += x->ncol * lvl_n * (1.0f + 1.5f * (1.0f - ncol));
                }
                if (drive > 1.01f)
                    s = fm_tanhf(s * drive) * drive_n;
                if (f1_open) {           /* (a drum kit through a filter wide open: straight through) */
                    y = s;
                } else if (f1t == F1_LADDER) {
                    lp = bp = hp = 0.0f;
                    y = ladder(&x->f1a, &x->f1b, g1, (2.0f - k1) * 2.0f, s);
                } else {
                svf(&x->f1a, g1, k1, s, &lp, &bp, &hp);
                switch (f1t) {
                case F1_LP24: {
                    float lp2, bp2, hp2;
                    svf(&x->f1b, g1, fm_maxf(k1, 1.0f), lp, &lp2, &bp2, &hp2);
                    y = lp2;
                    break;
                }
                case F1_BP: y = bp; break;
                case F1_HP: y = hp; break;
                case F1_NOTCH: y = lp + hp; break;
                default: y = lp; break;
                }
                }
                if (f2t != F2_OFF) {
                    float in2 = route == ROUTE_PARALLEL ? s : y;
                    svf(&x->f2, g2, f2_k, in2, &lp, &bp, &hp);
                    y2 = f2t == F2_HP ? hp : f2t == F2_BP ? bp : lp;
                    y = route == ROUTE_PARALLEL ? (y + y2) * 0.6f : y2;
                }
                a0 += da;
                y *= a0 * 0.4f;
                lr[2 * i] += (int32_t)(y * (1.0f - pan) * 8388607.0f);
                lr[2 * i + 1] += (int32_t)(y * (1.0f + pan) * 8388607.0f);
            }
}

/* the effects and the master's soft clip, a sample at a time (from RAM) */
static PLAT_RAM_CODE __attribute__((noinline)) void fx_block(const fxc_t *c, int32_t *lr, uint32_t j, uint32_t m, float gain)
{
    uint32_t i;
    for (i = j; i < j + m; i++) {    /* the effects, the master's soft clip */
        float l = (float)lr[2 * i] * (1.0f / 8388607.0f), r = (float)lr[2 * i + 1] * (1.0f / 8388607.0f);
        fx_sample(c, &l, &r);
        dc_l += (l - dc_l) * 0.0005f;
        dc_r += (r - dc_r) * 0.0005f;
        l = fm_tanhf((l - dc_l) * 1.1f);
        r = fm_tanhf((r - dc_r) * 1.1f);
        {
            uint32_t w = weft_scope_w;
            weft_scope[w & (SCOPE_N - 1u)] = (int16_t)((l + r) * 16383.0f);
            weft_scope_w = w + 1u;
        }
        lr[2 * i] = (int32_t)(l * gain);
        lr[2 * i + 1] = (int32_t)(r * gain);
    }
}

void eng_render(int32_t *lr, uint32_t n, float gain)
{
    uint32_t i, j;
    int v, e;
    float o1_ratio, o2_ratio, o3_ratio, lvl1, lvl2, lvl3, lvln, ring, drive, drive_n, ncol, spread_pan;
    float f1_cut, f1_k, f1_env, f1_key, f1_lfo, f1_vel, f2_cut, f2_k, f2_env, f2_key, amp_lvl, amp_vel;
    float glide_c, bend_range, drift_amt, tune;
    float m1_amt, m2_amt, pos1, pos2, scan1, scan2, rat1, rat2, fb1, fb2, eo[2][3];
    int t1, t2, m1, m2, s1, s2, w3, f1t, f2t, route, trans, f1_open;
    fxc_t fxc;
    take_queue();
    weft_view.since += (float)n * INV_SR;
    nvoice_live = weft_p[P_V_VOICES] >= 1 ? (weft_p[P_V_VOICES] <= NVOICE ? weft_p[P_V_VOICES] : NVOICE) : 1;
    arp_block(n);
    for (e = 0; e < NENV; e++)
        env_coefs(&ec[e], &weft_p[P_E1 + 8 * e]);
    t1 = (int)((uint32_t)weft_p[P_O1_TABLE] % NOSCT);
    t2 = (int)((uint32_t)weft_p[P_O2_TABLE] % NOSCT);
    rat1 = ENG_RATIO[(uint32_t)weft_p[P_O1_RATIO] % NRATIO];
    rat2 = ENG_RATIO[(uint32_t)weft_p[P_O2_RATIO] % NRATIO];
    fb1 = u7(weft_p[P_O1_FB]);
    fb2 = u7(weft_p[P_O2_FB]);
    for (e = 0; e < 3; e++) {
        eo[0][e] = u7(weft_p[P_O1_E1 + e]);
        eo[1][e] = u7(weft_p[P_O2_E1 + e]);
    }
    m1 = weft_p[P_M1_MODE];
    m2 = weft_p[P_M2_MODE];
    s1 = weft_p[P_M1_SRC];
    s2 = weft_p[P_M2_SRC];
    m1_amt = u7(weft_p[P_M1_AMT]);
    m2_amt = u7(weft_p[P_M2_AMT]);
    pos1 = u7(weft_p[P_O1_POS]);
    pos2 = u7(weft_p[P_O2_POS]);
    scan1 = weft_p[P_O1_SCAN] ? 0.02f * fm_exp2f(u7(weft_p[P_O1_SCAN]) * 7.5f) : 0.0f;
    scan2 = weft_p[P_O2_SCAN] ? 0.02f * fm_exp2f(u7(weft_p[P_O2_SCAN]) * 7.5f) : 0.0f;
    o1_ratio = (float)weft_p[P_O1_SEMI] + (float)weft_p[P_O1_FINE] * 0.01f;
    o2_ratio = (float)weft_p[P_O2_SEMI] + (float)weft_p[P_O2_FINE] * 0.01f;
    o3_ratio = (float)weft_p[P_O3_SEMI] + (float)weft_p[P_O3_FINE] * 0.01f;
    w3 = weft_p[P_O3_WAVE];
    lvl1 = u7(weft_p[P_MX_O1]);
    lvl2 = u7(weft_p[P_MX_O2]);
    lvl3 = u7(weft_p[P_MX_O3]);
    lvln = u7(weft_p[P_MX_NOISE]);
    lvln *= lvln * 1.6f;
    ring = u7(weft_p[P_MX_RING]);
    ncol = 1.0f - 0.97f * u7(weft_p[P_NOISE_COL]);
    drive = 1.0f + u7(weft_p[P_MX_DRIVE]) * 6.0f;
    drive_n = 0.8f / fm_tanhf(drive);
    spread_pan = s64(weft_p[P_AMP_PAN]);
    route = weft_p[P_MX_ROUTE];
    f1t = weft_p[P_F1_TYPE];
    f1_cut = u7(weft_p[P_F1_CUT]) * 10.0f;              /* octaves over 20 Hz */
    f1_k = 2.0f - 1.96f * u7(weft_p[P_F1_RES]);
    f1_env = s64(weft_p[P_F1_ENV]) * 7.0f;
    f1_key = u7(weft_p[P_F1_KEY]) / 12.0f;
    f1_lfo = u7(weft_p[P_F1_LFO]) * 4.0f;
    f1_vel = u7(weft_p[P_F1_VEL]) * 3.0f;
    f2t = weft_p[P_F2_TYPE];
    f2_cut = u7(weft_p[P_F2_CUT]) * 10.0f;
    f2_k = 2.0f - 1.96f * u7(weft_p[P_F2_RES]);
    f2_env = s64(weft_p[P_F2_ENV]) * 7.0f;
    f2_key = u7(weft_p[P_F2_KEY]) / 12.0f;
    amp_lvl = u7(weft_p[P_AMP_LVL]);
    amp_vel = u7(weft_p[P_AMP_VEL]);
    glide_c = weft_p[P_V_GLIDE] ? fm_expf(-SUB_DT * 4.0f / (0.005f + u7(weft_p[P_V_GLIDE]) * 1.5f)) : 0.0f;
    bend_range = (float)weft_p[P_V_BEND];
    drift_amt = u7(weft_p[P_V_DRIFT]) * u7(weft_p[P_V_DRIFT]) * 0.35f;
    trans = weft_p[P_V_TRANS];
    tune = (float)weft_p[P_V_TUNE] * 0.01f;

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
        for (v = 0; v < NVOICE; v++) {
            voice_t *x = &vc[v];
            float md[ND], l1, l2, l3, a0, a1, da, pitch, inc1, inc2, inc3, p1, p2, ma1, ma2, g1, g2, oct, pan, lvl_n;
            int mip1, mip2;
            float ix1 = 0.0f, ix2 = 0.0f, hz1 = 0.0f, hz2 = 0.0f, per[2] = {0}, loss[2] = {0};
            reso_c rc[2];
            misc_c mc[2];
            int o;
            if (x->env[0].stage == ENV_IDLE)
                continue;
            if (x->gate_left > 0) {      /* an arpeggiated note's gate */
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
            if (x->age > newest_age) {
                newest_age = x->age;
                newest = v;
            }
            voice_mods(x, md);
            if (glide_c > 0.0f)
                x->pitch = x->pitch_target + (x->pitch - x->pitch_target) * glide_c;
            else
                x->pitch = x->pitch_target;
            if (drift_amt > 0.0f) {
                x->drift_v += (noise() * 0.004f - x->drift_v * 0.002f);
                x->drift += x->drift_v * 0.01f;
                x->drift = fm_clampf(x->drift, -1.0f, 1.0f);
            }
            pitch = x->pitch + (float)trans + tune + bend_semi * bend_range + x->drift * drift_amt + md[D_PITCH] * 12.0f
                    + (x->ch ? mpe_bend[x->ch] * (float)weft_p[P_MPE_RANGE] : 0.0f);
            {
                float h1 = midi_hz(pitch + o1_ratio + md[D_O1_PITCH] * 12.0f);
                float h2 = midi_hz(pitch + o2_ratio + md[D_O2_PITCH] * 12.0f);
                float h3 = midi_hz(pitch + o3_ratio);
                inc1 = h1 * INV_SR;
                inc2 = h2 * INV_SR;
                hz1 = h1;
                hz2 = h2;
                inc3 = fm_minf(h3 * INV_SR, 0.45f);
                ma1 = fm_clampf(m1_amt + md[D_MUT1], 0.0f, 1.0f);
                ma2 = fm_clampf(m2_amt + md[D_MUT2], 0.0f, 1.0f);
                mip1 = mip_for(m1 == MUT_SYNC ? h1 * (1.0f + ma1 * 7.0f) : h1);
                mip2 = mip_for(m2 == MUT_SYNC ? h2 * (1.0f + ma2 * 7.0f) : h2);
            }
            p1 = pos1 + md[D_O1_POS] * 0.5f;
            p2 = pos2 + md[D_O2_POS] * 0.5f;
            if (scan1 > 0.0f) {
                x->scan_ph[0] = wrap1(x->scan_ph[0] + scan1 * (float)m * INV_SR);
                p1 += 0.35f * (1.0f - 4.0f * fm_fabsf(x->scan_ph[0] - 0.5f));
            }
            if (scan2 > 0.0f) {
                x->scan_ph[1] = wrap1(x->scan_ph[1] + scan2 * (float)m * INV_SR);
                p2 += 0.35f * (1.0f - 4.0f * fm_fabsf(x->scan_ph[1] - 0.5f));
            }
            p1 = fm_clampf(p1, 0.0f, 1.0f);
            p2 = fm_clampf(p2, 0.0f, 1.0f);
            if (t1 == ENG_FM)
                ix1 = fm_index(p1, hz1, rat1);
            if (t2 == ENG_FM)
                ix2 = fm_index(p2, hz2, rat2);
            for (o = 0; o < 2; o++) {        /* STRING and RESONATOR: their block's set-up */
                int t = o ? t2 : t1;
                float hz = o ? hz2 : hz1, pp = o ? p2 : p1;
                const float *ep = &eo[o][0];
                if (t == ENG_PLUCK) {
                    per[o] = fm_clampf(WEFT_SR / fm_maxf(hz, 20.0f), 2.0f, (float)(PL_N - 3));
                    per[o] -= (0.5f - 0.5f * pp) / (0.5f + 0.5f * pp);   /* (the loop filter's own delay: (1-a)/a) */
                    loss[o] = fm_exp2f(-9.97f / ((0.15f + ep[0] * ep[0] * 14.0f) * WEFT_SR));   /* a sample's share of -60 dB */
                    if (x->pl[o].pluck) {
                        x->pl[o].pluck = 0;
                        pluck_excite(&x->pl[o], pl_buf[v][o], (int)(per[o] + 0.5f), ep[2], ep[1], 0.4f + 0.6f * x->vel);
                    }
                } else if (t == ENG_KIT) {
                    kit_prep(&x->kt[o], pp, ep);
                } else if (t >= ENG_SAW) {
                    misc_coefs(&mc[o], &x->ms[o], t, pp, ep, hz);
                } else if (t == ENG_RESO) {
                    reso_coefs(&rc[o], hz, pp, ep[0], ep[2]);
                    if (x->rs[o].strike) {
                        x->rs[o].strike = 0;
                        x->rs[o].ex = 0.4f + 0.6f * x->vel;
                    }
                }
            }
            if (v == newest) {
                weft_view.pos[0] = p1;
                weft_view.pos[1] = p2;
            }
            oct = f1_cut + f1_env * x->env[1].lvl + f1_key * (pitch - 60.0f) + f1_lfo * lfo_out[0] + f1_vel * (x->vel - 1.0f)
                  + md[D_CUT1] * 5.0f;
            g1 = g_of(20.0f * fm_exp2f(oct));
            f1_open = (t1 == ENG_KIT || t2 == ENG_KIT) && (f1t == F1_LP12 || f1t == F1_LP24) && oct > 9.7f;
            if (f1_open)
                x->f1a = x->f1b = (svf_t){0.0f, 0.0f};
            {
                float k1 = fm_clampf(f1_k - md[D_RES1] * 1.5f, 0.04f, 2.0f);
                oct = f2_cut + f2_env * x->env[1].lvl + f2_key * (pitch - 60.0f) + md[D_CUT2] * 5.0f;
                g2 = g_of(20.0f * fm_exp2f(oct));
                a0 = x->amp_prev;
                a1 = x->env[0].lvl * (1.0f - amp_vel * (1.0f - x->vel)) * amp_lvl * fm_clampf(1.0f + md[D_LEVEL], 0.0f, 2.0f);
                da = (a1 - a0) * inv_m;
                x->amp_prev = a1;
                pan = fm_clampf(x->pan + spread_pan + md[D_PAN], -1.0f, 1.0f);
                lvl_n = fm_clampf(lvln + md[D_NOISE] * 0.8f, 0.0f, 1.6f);
                l1 = fm_clampf(lvl1 + md[D_MIX1], 0.0f, 1.0f);
                l2 = fm_clampf(lvl2 + md[D_MIX2], 0.0f, 1.0f);
                l3 = fm_clampf(lvl3 + md[D_MIX3], 0.0f, 1.0f);
                {
                    vb_t vb;
                    vb.inc1 = inc1;
                    vb.inc2 = inc2;
                    vb.inc3 = inc3;
                    vb.l1 = l1;
                    vb.l2 = l2;
                    vb.l3 = l3;
                    vb.ring = ring;
                    vb.ma1 = ma1;
                    vb.ma2 = ma2;
                    vb.rat1 = rat1;
                    vb.rat2 = rat2;
                    vb.fb1 = fb1;
                    vb.fb2 = fb2;
                    vb.ix1 = ix1;
                    vb.ix2 = ix2;
                    vb.p1 = p1;
                    vb.p2 = p2;
                    vb.lvl_n = lvl_n;
                    vb.ncol = ncol;
                    vb.drive = drive;
                    vb.drive_n = drive_n;
                    vb.g1 = g1;
                    vb.k1 = k1;
                    vb.g2 = g2;
                    vb.f2_k = f2_k;
                    vb.a0 = a0;
                    vb.da = da;
                    vb.pan = pan;
                    vb.v = v;
                    vb.s1 = s1;
                    vb.s2 = s2;
                    vb.w3 = w3;
                    vb.m1 = m1;
                    vb.m2 = m2;
                    vb.t1 = t1;
                    vb.t2 = t2;
                    vb.mip1 = mip1;
                    vb.mip2 = mip2;
                    vb.f1_open = f1_open;
                    vb.f1t = f1t;
                    vb.f2t = f2t;
                    vb.route = route;
                    vb.per[0] = per[0]; vb.per[1] = per[1]; vb.loss[0] = loss[0]; vb.loss[1] = loss[1];
                    vb.eo1[0] = eo[0][1]; vb.eo1[1] = eo[1][1];
                    if (t1 == ENG_RESO) vb.rc[0] = rc[0];
                    if (t2 == ENG_RESO) vb.rc[1] = rc[1];
                    if (t1 >= ENG_SAW && t1 != ENG_KIT) vb.mc[0] = mc[0];
                    if (t2 >= ENG_SAW && t2 != ENG_KIT) vb.mc[1] = mc[1];
                    PLAT_FAR(voice_block)(&vb, x, lr, j, m);
                }
            }
            if ((t1 == ENG_KIT || l1 <= 0.0f) && (t2 == ENG_KIT || l2 <= 0.0f) && (t1 == ENG_KIT || t2 == ENG_KIT)
                && l3 <= 0.0f && lvl_n <= 0.0f && kit_quiet(&x->kt[0], t1 == ENG_KIT && l1 > 0.0f)
                && kit_quiet(&x->kt[1], t2 == ENG_KIT && l2 > 0.0f)) {
                for (e = 0; e < NENV; e++)      /* DRUM KIT: the drum has died away: the voice is free (held or not) */
                    x->env[e].stage = ENV_IDLE;
                x->amp_prev = 0.0f;
            }
            if (x->env[0].stage == ENV_IDLE) {
                x->note = -1;
                x->gate_left = -1;
            }
        }
        if (newest >= 0)
            for (e = 0; e < NENV; e++)
                weft_view.env[e] = vc[newest].env[e].lvl;
        PLAT_FAR(fx_block)(&fxc, lr, j, m, gain);
    }
    if (!eng_voices())
        for (e = 0; e < NENV; e++)
            weft_view.env[e] = 0.0f;
}
