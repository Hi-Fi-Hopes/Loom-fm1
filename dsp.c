/* SPDX-License-Identifier: MPL-2.0 */
/* Loom's engine: the sequencer clock, the Serum-style wavetable voices and the drums. Runs in the audio interrupt
 * (app_render); compiled apart at -O2 (fm1.toml o2). Float only, no double (the FM-1's FPU is single precision). */
#include "loom.h"
#include "fastmath.h"
#include "wavetables.h"
#include "plat.h"                        /* PLAT_POOL */

_Static_assert(WT_TABLES == LOOM_TABLES, "loom.h LOOM_TABLES matches the generated tables");

int8_t loom_p[NPARAM];
pattern_t loom_pat[NPATS];
song_t loom_song;
transport_t loom_tr;
int16_t loom_scope_l[SCOPE_N], loom_scope_r[SCOPE_N];
volatile uint32_t loom_scope_w;

#define INV_SR (1.0f / LOOM_SR)
#define SUB 16u                          /* samples per control sub-block: filters and LFO updated this often */

/* ------------------------------------------------------------ helpers --- */
static uint32_t rng = 0x12345678u;
static inline float noise(void)          /* white, -1..1 */
{
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return (float)(int32_t)rng * (1.0f / 2147483648.0f);
}
static inline float wrap1(float x) { return x - fm_floorf(x); }
static inline float u7(int v) { return (float)v * (1.0f / 127.0f); }   /* 0..127 -> 0..1 */
static inline float env_time(int v)      /* 0..127 -> 1 ms .. ~8 s */
{
    return 0.001f * fm_exp2f(u7(v) * 13.0f);
}
static inline float midi_hz(float note) { return 440.0f * fm_exp2f((note - 69.0f) * (1.0f / 12.0f)); }

/* ---------------------------------------------------------- wavetable --- */
const char *eng_table_name(int t) { return WT_NAME[(uint32_t)t % WT_TABLES]; }
int eng_tables(void) { return WT_TABLES; }

static inline int mip_for(float hz)      /* the richest band limit whose top harmonic stays under ~20 kHz */
{
    int m;
    for (m = 0; m < WT_MIPS - 1; m++)
        if ((float)WT_MIP_H[m] * hz < 20000.0f)
            return m;
    return WT_MIPS - 1;
}

/* table t at mip m, position 0..1 across its frames, phase 0..1 */
static inline float wt_read(int t, int m, float pos, float ph)
{
    const int16_t(*fr)[WT_N] = WT[t][m];
    float fp = pos * (float)(WT_FRAMES - 1), x = ph * (float)WT_N, fu, u, a, b;
    int f0 = (int)fp, f1, i0, i1;
    if (f0 >= WT_FRAMES - 1)
        f0 = WT_FRAMES - 2;
    if (f0 < 0)
        f0 = 0;
    f1 = f0 + 1;
    fu = fp - (float)f0;
    i0 = (int)x;
    u = x - (float)i0;
    i0 &= WT_N - 1;
    i1 = (i0 + 1) & (WT_N - 1);
    a = (float)fr[f0][i0] + (float)(fr[f0][i1] - fr[f0][i0]) * u;
    b = (float)fr[f1][i0] + (float)(fr[f1][i1] - fr[f1][i0]) * u;
    return (a + (b - a) * fu) * (1.0f / 32768.0f);
}

/* the warp: the phase bent before the table is read (Serum's warp modes, simplified) */
static inline float warp(float ph, int mode, float amt, float fm_in)
{
    switch (mode) {
    case WARP_SYNC: return wrap1(ph * (1.0f + amt * 7.0f));
    case WARP_BEND: {
        float k = fm_exp2f(-5.0f * amt);   /* 1: straight; smaller: the cycle's start squeezed */
        float d = ph + (1.0f - ph) * k;
        return d > 1e-6f ? ph / d : 0.0f;
    }
    case WARP_PWM: {
        float w = 0.5f - 0.47f * amt;
        return ph < w ? ph * 0.5f / w : 0.5f + (ph - w) * 0.5f / (1.0f - w);
    }
    case WARP_MIRROR: {
        float m = ph < 0.5f ? 2.0f * ph : 2.0f - 2.0f * ph;
        return fm_clampf(ph + (m - ph) * amt, 0.0f, 0.99999f);
    }
    case WARP_FM: return wrap1(ph + amt * 1.5f * fm_in);
    default: return ph;
    }
}

void eng_frame(int t, float pos, int wmode, float amt, float *out, int n)
{
    int i;
    t = (int)((uint32_t)t % WT_TABLES);
    for (i = 0; i < n; i++) {
        float ph = (float)i / (float)n;
        float fm = wmode == WARP_FM ? fm_sinf(6.2831853f * ph) : 0.0f;   /* (the screen's FM: from a sine) */
        out[i] = wt_read(t, 0, pos, warp(ph, wmode, amt, fm));
    }
}

/* ------------------------------------------------------------- voices --- */
enum { ENV_IDLE, ENV_ATK, ENV_DEC, ENV_SUS, ENV_REL };
typedef struct {
    uint8_t stage;
    float lvl;
} env_t;

typedef struct {
    int note;                            /* -1 free */
    uint32_t age;
    int32_t gate_left;                   /* samples until a sequenced note releases (-1: held until note off) */
    float vel, hz, hz_target;
    float pha, phb, phs;                 /* oscillator A, B, sub phases */
    float outa, outb;                    /* last samples (the FM warps) */
    env_t amp, fenv;
    float ic1, ic2;                      /* the filter's state */
    float pan;
    float drift, drift_v;                /* the voice's own slow detune (DRIFT) */
    uint8_t sus;                         /* let go while the sustain pedal is down: released with the pedal */
} voice_t;

static voice_t vc[NVOICE];
static uint32_t age_clock;

typedef struct { float atk, dec, sus, rel; } envc_t;   /* per-sample increments / coefficients */
static inline void env_coefs(envc_t *c, int a, int d, int s, int r)
{
    c->atk = INV_SR / env_time(a);
    c->dec = fm_expf(-INV_SR * 4.0f / env_time(d));   /* ~-35 dB over the time */
    c->sus = u7(s);
    c->rel = fm_expf(-INV_SR * 4.0f / env_time(r));
}
static inline float env_step(env_t *e, const envc_t *c)
{
    switch (e->stage) {
    case ENV_ATK:
        e->lvl += c->atk;
        if (e->lvl >= 1.0f) {
            e->lvl = 1.0f;
            e->stage = ENV_DEC;
        }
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

static int8_t eff[NPARAM];               /* the parameters this block: the UI's, with the step's locks over them */
static int8_t lock_on[NPARAM], lock_v[NPARAM];

static void voice_on(int note, float vel, int32_t gate)
{
    int i, best = 0;
    uint32_t oldest = 0xFFFFFFFFu;
    float glide_from = -1.0f;
    for (i = 0; i < NVOICE; i++)         /* the same note again: that voice; else a free one; else the oldest */
        if (vc[i].note == note) {
            best = i;
            goto found;
        }
    for (i = 0; i < NVOICE; i++)
        if (vc[i].amp.stage == ENV_IDLE) {
            best = i;
            goto found;
        }
    for (i = 0; i < NVOICE; i++)
        if (vc[i].age < oldest) {
            oldest = vc[i].age;
            best = i;
        }
found:
    for (i = 0; i < NVOICE; i++)         /* glide from the newest sounding voice */
        if (vc[i].amp.stage != ENV_IDLE && vc[i].age == age_clock && age_clock)
            glide_from = vc[i].hz;
    {
        voice_t *v = &vc[best];
        int fresh = v->amp.stage == ENV_IDLE;
        v->note = note;
        v->age = ++age_clock;
        v->gate_left = gate;
        v->vel = vel;
        v->hz_target = midi_hz((float)note);
        v->hz = (eff[P_GLIDE] > 0 && glide_from > 0.0f) ? glide_from : v->hz_target;
        if (fresh) {
            v->pha = v->phb = v->phs = 0.0f;
            v->ic1 = v->ic2 = 0.0f;
            v->amp.lvl = v->fenv.lvl = 0.0f;
        }
        v->amp.stage = v->fenv.stage = ENV_ATK;
        v->sus = 0;
        v->pan = ((float)best - 2.5f) * 0.08f;   /* (spread across the field) */
    }
}
static uint8_t sustain;                  /* the pedal (MIDI CC 64) */
static float bend_semi;                  /* the pitch bend, semitones (MIDI) */
static void voice_off(int note)
{
    int i;
    for (i = 0; i < NVOICE; i++)
        if (vc[i].note == note && vc[i].amp.stage != ENV_IDLE && vc[i].amp.stage != ENV_REL) {
            if (sustain) {
                vc[i].sus = 1;
                continue;
            }
            vc[i].amp.stage = vc[i].fenv.stage = ENV_REL;
            vc[i].note = -1;
        }
}

/* MIDI from app_render, in the audio interrupt before eng_render: straight to the voices, not through the UI's queue */
void eng_isr_note_on(int note, int vel) { voice_on(note & 127, (float)(vel ? vel : 100) / 127.0f, -1); }
void eng_isr_note_off(int note) { voice_off(note & 127); }
void eng_isr_bend(int v14) { bend_semi = (float)(v14 - 8192) * (2.0f / 8192.0f); }   /* +-2 semitones */
void eng_isr_sustain(int on)
{
    int i;
    sustain = (uint8_t)(on != 0);
    if (!sustain)
        for (i = 0; i < NVOICE; i++)
            if (vc[i].sus) {
                vc[i].sus = 0;
                if (vc[i].amp.stage != ENV_IDLE) {
                    vc[i].amp.stage = vc[i].fenv.stage = ENV_REL;
                    vc[i].note = -1;
                }
            }
}
void eng_isr_all_off(void)
{
    int i;
    sustain = 0;
    for (i = 0; i < NVOICE; i++) {
        vc[i].sus = 0;
        if (vc[i].amp.stage != ENV_IDLE && vc[i].amp.stage != ENV_REL) {
            vc[i].amp.stage = vc[i].fenv.stage = ENV_REL;
            vc[i].note = -1;
        }
    }
}

int eng_voices(void)
{
    int i, n = 0;
    for (i = 0; i < NVOICE; i++)
        n += vc[i].amp.stage != ENV_IDLE;
    return n;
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
void eng_drum(int d, int vel) { q_push((3u << 24) | (uint32_t)(d & 3) << 8 | (uint32_t)(vel & 127)); }
void eng_play(int on) { q_push(on ? (4u << 24) : (5u << 24)); }

/* -------------------------------------------------------------- drums --- */
typedef struct {
    float lvl, dec;                      /* amplitude and its per-sample decay */
    float ph, penv, vel;
    float ph6[6];                        /* the perc's six square oscillators */
    float ic1, ic2, hp;                  /* a filter's state */
} drum_t;
static drum_t dr[NDRUM];
static const float METAL[6] = {1.0f, 1.4471f, 1.6170f, 1.9265f, 2.5028f, 2.6637f};   /* (808-style ratios) */

static void drum_hit(int d, float vel)
{
    drum_t *x = &dr[d];
    float t = 0.02f + u7(eff[P_D0_DECAY + 4 * d]) * (d == 0 ? 0.9f : d == 2 ? 0.4f : 0.6f);
    x->lvl = 1.0f;
    x->dec = fm_expf(-INV_SR * 5.0f / t);
    x->vel = vel;
    x->penv = 1.0f;
    if (d == 0)
        x->ph = 0.0f;
}

/* one SVF step (the TPT form): g = tan(pi fc / sr), k = 2 - 2 res; returns low, band, high in lp/bp/hp */
static inline void svf(float *ic1, float *ic2, float g, float k, float x, float *lp, float *bp, float *hp)
{
    float a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;
    float v3 = x - *ic2, v1 = a1 * *ic1 + a2 * v3, v2 = *ic2 + a2 * *ic1 + a3 * v3;
    *ic1 = 2.0f * v1 - *ic1;
    *ic2 = 2.0f * v2 - *ic2;
    *lp = v2;
    *bp = v1;
    *hp = x - k * v1 - v2;
}
static inline float g_of(float hz) { return fm_tanf(3.14159265f * fm_clampf(hz, 10.0f, 19000.0f) * INV_SR); }

static float drum_sample(int d)
{
    drum_t *x = &dr[d];
    float tune = u7(eff[P_D0_TUNE + 4 * d]), tone = u7(eff[P_D0_TONE + 4 * d]);
    float out = 0.0f, lp, bp, hp;
    if (x->lvl < 0.0001f)
        return 0.0f;
    switch (d) {
    case 0: {                            /* kick: a sine swept down, the tone a click and drive */
        float base = 38.0f + tune * 50.0f;
        x->penv *= 0.9985f;
        x->ph = wrap1(x->ph + base * (1.0f + 5.0f * x->penv * x->penv) * INV_SR);
        out = fm_sinf(6.2831853f * x->ph);
        out = fm_tanhf(out * (1.0f + tone * 4.0f)) + tone * 0.4f * x->penv * x->penv * noise();
        break;
    }
    case 1: {                            /* snare: a tone and band-passed noise */
        float hz = 150.0f + tune * 150.0f;
        x->penv *= 0.9992f;
        x->ph = wrap1(x->ph + hz * (1.0f + 0.5f * x->penv) * INV_SR);
        svf(&x->ic1, &x->ic2, g_of(1500.0f + tone * 5000.0f), 1.2f, noise(), &lp, &bp, &hp);
        out = 0.55f * fm_sinf(6.2831853f * x->ph) * x->penv + (0.5f + 0.5f * tone) * bp * 1.6f;
        break;
    }
    case 2: {                            /* hat: high-passed noise */
        svf(&x->ic1, &x->ic2, g_of(5000.0f + tune * 7000.0f), 1.0f, noise(), &lp, &bp, &hp);
        out = hp * (0.7f + 0.6f * tone) + bp * 0.3f;
        break;
    }
    default: {                           /* perc: six detuned squares through a band-pass, metallic */
        float base = 180.0f + tune * 700.0f, s = 0.0f;
        int i;
        for (i = 0; i < 6; i++) {
            x->ph6[i] = wrap1(x->ph6[i] + base * METAL[i] * INV_SR);
            s += x->ph6[i] < 0.5f ? 1.0f : -1.0f;
        }
        svf(&x->ic1, &x->ic2, g_of(2000.0f + tone * 8000.0f), 0.6f, s * 0.2f, &lp, &bp, &hp);
        out = bp * 1.4f;
        break;
    }
    }
    out *= x->lvl * x->vel * u7(eff[P_D0_LVL + 4 * d]) * 1.4f;
    x->lvl *= x->dec;
    return out;
}

/* ---------------------------------------------------------- sequencer --- */
static uint32_t step_samples(int odd)    /* a 16th at the tempo, swung: the odd steps late */
{
    float len = LOOM_SR * 60.0f / (float)(loom_song.tempo ? loom_song.tempo : 120) / 4.0f;
    float sw = (float)loom_song.swing * 0.01f * 0.5f;
    return (uint32_t)(len * (odd ? 1.0f - sw : 1.0f + sw));
}

static void locks_for_step(void)         /* the locks of the steps now playing, over the UI's parameters */
{
    int t, i;
    const pattern_t *p = &loom_pat[loom_tr.pat % NPATS];
    for (i = 0; i < NPARAM; i++)
        lock_on[i] = 0;
    for (t = 0; t < NTRK; t++) {
        const step_t *s = &p->s[t][loom_tr.step % NSTEPS];
        if (!s->note)
            continue;
        for (i = 0; i < 2; i++)
            if (s->lid[i] && s->lid[i] <= NPARAM) {
                lock_on[s->lid[i] - 1] = 1;
                lock_v[s->lid[i] - 1] = s->lval[i];
            }
    }
}

static void trigger_step(void)
{
    int t;
    const pattern_t *p = &loom_pat[loom_tr.pat % NPATS];
    int st = loom_tr.step % NSTEPS;
    locks_for_step();
    for (t = 0; t < NTRK; t++) {
        const step_t *s = &p->s[t][st];
        if (!s->note || (loom_song.mute >> t & 1u))
            continue;
        if (loom_tr.rec_skip[t] == st) { /* just recorded live: it is sounding already */
            loom_tr.rec_skip[t] = -1;
            continue;
        }
        loom_tr.trig_flash[t]++;
        if (t == 0)
            voice_on(s->note, (float)(s->vel ? s->vel : 100) / 127.0f, (int32_t)(loom_tr.step_len * 3u / 4u));
        else
            drum_hit(t - 1, (float)(s->vel ? s->vel : 100) / 127.0f);
    }
}

static void bar_end(void)                /* the pattern's last step played: the next pattern, the next song slot */
{
    if (loom_tr.song_mode) {
        const slot_t *sl = &loom_song.slot[loom_tr.slot % NSONG];
        if (++loom_tr.rep >= (sl->rep ? sl->rep : 1)) {
            loom_tr.rep = 0;
            loom_tr.slot = (uint8_t)((loom_tr.slot + 1u) % (loom_song.song_len ? loom_song.song_len : 1));
        }
        loom_tr.pat = loom_song.slot[loom_tr.slot % NSONG].pat % NPATS;
        loom_tr.next_pat = loom_tr.pat;
    } else {
        loom_tr.pat = loom_tr.next_pat % NPATS;
    }
}

static void transport_start(void)
{
    int t;
    loom_tr.step = 0;
    loom_tr.step_pos = 0;
    loom_tr.rep = 0;
    if (loom_tr.song_mode) {
        loom_tr.slot = 0;
        loom_tr.pat = loom_tr.next_pat = loom_song.slot[0].pat % NPATS;
    } else {
        loom_tr.pat = loom_tr.next_pat;
    }
    for (t = 0; t < NTRK; t++)
        loom_tr.rec_skip[t] = -1;
    loom_tr.step_len = step_samples(0);
    loom_tr.playing = 1;
    trigger_step();
}

static void seq_sample(void)             /* the clock, once a sample */
{
    int i;
    if (!loom_tr.playing)
        return;
    for (i = 0; i < NVOICE; i++)         /* the sequenced notes' gates */
        if (vc[i].gate_left > 0 && --vc[i].gate_left == 0)
            voice_off(vc[i].note);
    if (++loom_tr.step_pos < loom_tr.step_len)
        return;
    loom_tr.step_pos = 0;
    {
        uint32_t len = loom_pat[loom_tr.pat % NPATS].len;
        if (len < 1u || len > NSTEPS)
            len = NSTEPS;
        if ((uint32_t)loom_tr.step + 1u >= len) {
            loom_tr.step = 0;
            bar_end();
        } else {
            loom_tr.step++;
        }
    }
    loom_tr.step_len = step_samples(loom_tr.step & 1);
    trigger_step();
}

/* ------------------------------------------------------------- render --- */
static float lfo_ph, lfo_sh, lfo_val;
static float dc_l, dc_r;

void eng_init(void)
{
    int i;
    for (i = 0; i < NVOICE; i++) {
        vc[i].note = -1;
        vc[i].amp.stage = vc[i].fenv.stage = ENV_IDLE;
        vc[i].gate_left = -1;
    }
    loom_tr.playing = 0;
    loom_tr.pat = loom_tr.next_pat = 0;
    for (i = 0; i < NTRK; i++)
        loom_tr.rec_skip[i] = -1;
}

void eng_panic(void)
{
    int i;
    for (i = 0; i < NVOICE; i++) {
        vc[i].note = -1;
        vc[i].amp.stage = vc[i].fenv.stage = ENV_IDLE;
        vc[i].amp.lvl = vc[i].fenv.lvl = 0.0f;
    }
    for (i = 0; i < NDRUM; i++)
        dr[i].lvl = 0.0f;
    loom_tr.playing = 0;
}

static void take_queue(void)
{
    while (q_tail != q_head) {
        uint32_t e = q_ev[q_tail & 63u], a = (e >> 8) & 127u, b = e & 127u;
        q_tail++;
        switch (e >> 24) {
        case 1: voice_on((int)a, (float)(b ? b : 100) / 127.0f, -1); break;
        case 2: voice_off((int)a); break;
        case 3: drum_hit((int)a, (float)(b ? b : 100) / 127.0f); break;
        case 4: transport_start(); break;
        case 5:
            loom_tr.playing = 0;
            {
                int i;
                for (i = 0; i < NVOICE; i++)
                    if (vc[i].gate_left > 0)
                        voice_off(vc[i].note);
            }
            break;
        default: break;
        }
    }
}


/* ------------------------------------------------------------ effects --- */
/* The synth's bus runs through a stereo chorus, then a tempo-synced ping-pong delay (kept at half rate: darker repeats,
 * half the RAM), then a 4-line feedback-delay-network reverb that the delay feeds too. The drums stay dry. */
#define CH_N 2048u                       /* chorus lines (46 ms) */
#define DL_N 32768u                      /* delay lines at half rate: 1.48 s */
#define RV_LINES 4
static const uint16_t RV_LEN[RV_LINES] = {2203, 2797, 3307, 3911};   /* (75 .. 89 ms: a hall's first reflections) */
#define RV_MAXLEN 3968u
static const uint16_t AP_LEN[4] = {142, 107, 379, 277};
static float ch_buf[2][CH_N] PLAT_POOL;
static int16_t dl_buf[2][DL_N] PLAT_POOL;
static float rv_buf[RV_LINES][RV_MAXLEN] PLAT_POOL;
static float ap_buf[4][384] PLAT_POOL;
static uint32_t ch_w, dl_w, rv_w, ap_w[4];
static float ch_ph, dl_lp[2], dl_out[2], dl_prev[2], dl_in_acc, rv_lp[RV_LINES], rv_mod_ph;
static uint8_t dl_half;
static const float DL_DIV[NDLY_DIV] = {1.0f, 4.0f / 3.0f, 2.0f, 3.0f, 4.0f, 8.0f / 3.0f, 6.0f, 8.0f};   /* in 16ths */

static inline float frac_read(const float *b, uint32_t n, uint32_t w, float d)   /* d samples behind w */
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

typedef struct {
    float ch_mix, ch_d0, ch_d1, dl_mix, dl_fb, dl_damp, rv_mix, rv_g[RV_LINES], rv_damp;
    uint32_t dl_len;
} fxc_t;

static void fx_coefs(fxc_t *c)
{
    float sixteenth = LOOM_SR * 60.0f / (float)(loom_song.tempo ? loom_song.tempo : 120) / 4.0f, len, t60;
    int i;
    c->ch_mix = u7(eff[P_CHORUS]);
    c->dl_mix = u7(eff[P_DLY_MIX]) * 0.8f;
    c->dl_fb = u7(eff[P_DLY_FB]) * 0.92f;
    c->dl_damp = 0.25f + 0.6f * u7(eff[P_REV_TONE]);
    len = sixteenth * DL_DIV[(uint32_t)eff[P_DLY_TIME] % NDLY_DIV] * 0.5f;
    while (len > (float)(DL_N - 4u))     /* (too slow a tempo: half the time) */
        len *= 0.5f;
    c->dl_len = (uint32_t)len;
    c->rv_mix = u7(eff[P_REV_MIX]);
    t60 = 0.8f * fm_exp2f(u7(eff[P_REV_SIZE]) * 5.2f);  /* 0.8 s .. 30 s */
    for (i = 0; i < RV_LINES; i++)
        c->rv_g[i] = fm_exp2f(-9.9657843f * (float)RV_LEN[i] / (LOOM_SR * t60));   /* 10^(-3 len / (sr t60)) */
    c->rv_damp = 0.12f + 0.83f * u7(eff[P_REV_TONE]);
    {                                    /* the chorus's sweep, once a block */
        float m = fm_sinf(6.2831853f * ch_ph), m2 = fm_cosf(6.2831853f * ch_ph * 1.0f + 1.3f);
        c->ch_d0 = 530.0f + 220.0f * c->ch_mix * m;
        c->ch_d1 = 600.0f + 220.0f * c->ch_mix * m2;
        ch_ph += 0.23f * (float)SUB * INV_SR;
        if (ch_ph >= 1.0f)
            ch_ph -= 1.0f;
    }
}

static void fx_sample(const fxc_t *c, float *l, float *r)
{
    float x = *l, y = *r, in, wl, wr;
    int i;
    if (c->ch_mix > 0.0f) {              /* chorus */
        ch_buf[0][ch_w] = x;
        ch_buf[1][ch_w] = y;
        wl = frac_read(ch_buf[0], CH_N, ch_w, c->ch_d0);
        wr = frac_read(ch_buf[1], CH_N, ch_w, c->ch_d1);
        ch_w = (ch_w + 1u) & (CH_N - 1u);
        x = x * (1.0f - 0.35f * c->ch_mix) + wr * 0.7f * c->ch_mix;   /* (crossed: wider) */
        y = y * (1.0f - 0.35f * c->ch_mix) + wl * 0.7f * c->ch_mix;
    }
    wl = wr = 0.0f;
    if (c->dl_mix > 0.0f) {   /* ping-pong delay, at half rate */
        dl_in_acc += (x + y) * 0.25f;
        if (dl_half ^= 1u) {
            dl_prev[0] = dl_out[0];
            dl_prev[1] = dl_out[1];
        } else {
            uint32_t rd = (dl_w + DL_N - c->dl_len) & (DL_N - 1u);
            float o0 = (float)dl_buf[0][rd] * (1.0f / 16384.0f), o1 = (float)dl_buf[1][rd] * (1.0f / 16384.0f);
            float f0 = dl_in_acc + o1 * c->dl_fb, f1 = o0;
            dl_lp[0] += (f0 - dl_lp[0]) * c->dl_damp;
            dl_lp[1] += (f1 - dl_lp[1]) * c->dl_damp;
            dl_buf[0][dl_w] = (int16_t)(fm_clampf(dl_lp[0], -1.99f, 1.99f) * 16384.0f);
            dl_buf[1][dl_w] = (int16_t)(fm_clampf(dl_lp[1], -1.99f, 1.99f) * 16384.0f);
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
    if (c->rv_mix > 0.0f) {              /* reverb: diffused, then 4 lines through a Householder matrix */
        float d[RV_LINES], sum = 0.0f, mod;
        in = (x + y + wl + wr) * 0.25f;
        for (i = 0; i < 4; i++) {        /* allpass diffusers */
            float *b = ap_buf[i], v = b[ap_w[i]], u = in + v * 0.62f;
            b[ap_w[i]] = u;
            in = v - u * 0.62f;
            if (++ap_w[i] >= AP_LEN[i])
                ap_w[i] = 0;
        }
        rv_mod_ph += 0.6f * INV_SR;      /* a slow wobble on two lines: no metallic ring */
        if (rv_mod_ph >= 1.0f)
            rv_mod_ph -= 1.0f;
        mod = 6.0f * fm_sin_pi(2.0f * rv_mod_ph - 1.0f);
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
        x += (rv_lp[0] + rv_lp[2] - rv_lp[1] * 0.3f) * c->rv_mix * 0.7f;
        y += (rv_lp[1] + rv_lp[3] - rv_lp[0] * 0.3f) * c->rv_mix * 0.7f;
    }
    *l = x + wl;
    *r = y + wr;
}

static float lfo_tick(float dt)          /* the LFO, once a sub-block */
{
    float r = 0.05f * fm_exp2f(u7(eff[P_L_RATE]) * 9.0f), prev = lfo_ph, v;
    lfo_ph = wrap1(lfo_ph + r * dt);
    if (lfo_ph < prev)
        lfo_sh = noise();
    switch (eff[P_L_SHAPE]) {
    case LS_TRI: v = 1.0f - 4.0f * fm_fabsf(lfo_ph - 0.5f); break;
    case LS_SAW: v = 1.0f - 2.0f * lfo_ph; break;
    case LS_SQUARE: v = lfo_ph < 0.5f ? 1.0f : -1.0f; break;
    case LS_SH: v = lfo_sh; break;
    default: v = fm_sinf(6.2831853f * lfo_ph); break;
    }
    return v;
}

void eng_render(int32_t *lr, uint32_t n, float gain)
{
    uint32_t i, j, k;
    int v;
    envc_t ac, fc;
    float a_lvl, b_lvl, sub_lvl, noise_lvl, drive, res_k, f_env, cutoff_oct, b_ratio, glide_c;
    float a_amt, b_amt, a_pos0, b_pos0, depth, drift;
    int a_t, b_t, a_w, b_w, ftype, dest;
    fxc_t fxc;
    take_queue();
    for (k = 0; k < NPARAM; k++)
        eff[k] = lock_on[k] ? lock_v[k] : loom_p[k];
    env_coefs(&ac, eff[P_AA], eff[P_AD], eff[P_AS], eff[P_AR]);
    env_coefs(&fc, eff[P_FA], eff[P_FD], eff[P_FS], eff[P_FR]);
    a_t = (int)((uint32_t)eff[P_A_WAVE] % WT_TABLES);
    b_t = (int)((uint32_t)eff[P_B_WAVE] % WT_TABLES);
    a_w = eff[P_A_WARP];
    b_w = eff[P_B_WARP];
    a_amt = u7(eff[P_A_AMT]);
    b_amt = u7(eff[P_B_AMT]);
    a_pos0 = u7(eff[P_A_POS]);
    b_pos0 = u7(eff[P_B_POS]);
    a_lvl = u7(eff[P_A_LVL]);
    b_lvl = u7(eff[P_B_LVL]);
    sub_lvl = u7(eff[P_SUB]);
    noise_lvl = u7(eff[P_NOISE]) * u7(eff[P_NOISE]) * 1.6f;   /* (a curve: a touch of air low down, a wall at the top) */
    drive = 1.0f + u7(eff[P_DRIVE]) * 6.0f;
    res_k = 2.0f - 1.96f * u7(eff[P_RES]);
    f_env = (float)eff[P_F_ENV] / 64.0f * 6.0f;          /* +-6 octaves at full */
    cutoff_oct = u7(eff[P_CUTOFF]) * 10.0f;              /* 20 Hz .. 20 kHz */
    b_ratio = fm_exp2f(((float)eff[P_B_SEMI] + (float)eff[P_B_FINE] * 0.01f) / 12.0f);
    glide_c = eff[P_GLIDE] ? fm_expf(-INV_SR * 4.0f / (0.005f + u7(eff[P_GLIDE]) * 1.0f)) : 0.0f;
    ftype = eff[P_F_TYPE];
    dest = eff[P_L_DEST];
    depth = u7(eff[P_L_DEPTH]);
    drift = u7(eff[P_DRIFT]) * u7(eff[P_DRIFT]) * 0.35f;   /* up to a third of a semitone, wandering */

    for (j = 0; j < n; j += SUB) {
        uint32_t m = n - j < SUB ? n - j : SUB;
        float lfo = lfo_tick((float)m * INV_SR) * depth;
        float pa = a_pos0, pb = b_pos0, lfo_oct = 0.0f, lfo_semi = 0.0f;
        lfo_val = lfo;
        if (dest == LD_POS_A || dest == LD_POS_AB)
            pa = fm_clampf(pa + lfo * 0.5f, 0.0f, 1.0f);
        if (dest == LD_POS_B || dest == LD_POS_AB)
            pb = fm_clampf(pb + lfo * 0.5f, 0.0f, 1.0f);
        if (dest == LD_CUTOFF)
            lfo_oct = lfo * 4.0f;
        if (dest == LD_PITCH)
            lfo_semi = lfo * 12.0f;
        fx_coefs(&fxc);
        loom_tr.pos_a = pa;
        loom_tr.pos_b = pb;
        for (i = j; i < j + m; i++) {
            lr[2 * i] = 0;
            lr[2 * i + 1] = 0;
        }
        for (v = 0; v < NVOICE; v++) {
            voice_t *x = &vc[v];
            float g, pitch, hza, hzb, inca, incb, incs;
            int ma, mb;
            if (x->amp.stage == ENV_IDLE)
                continue;
            if (glide_c > 0.0f)          /* glide, once a sub-block */
                x->hz = x->hz_target + (x->hz - x->hz_target) * fm_powf(glide_c, (float)m);
            else
                x->hz = x->hz_target;
            if (drift > 0.0f) {          /* a slow random walk, its own for each voice */
                x->drift_v += (noise() * 0.004f - x->drift_v * 0.002f);
                x->drift += x->drift_v * 0.01f;
                x->drift = fm_clampf(x->drift, -1.0f, 1.0f);
            }
            pitch = (lfo_semi != 0.0f || drift > 0.0f || bend_semi != 0.0f)
                        ? fm_exp2f((lfo_semi + bend_semi + x->drift * drift) / 12.0f) : 1.0f;
            hza = x->hz * pitch;
            hzb = hza * b_ratio;
            inca = hza * INV_SR;
            incb = hzb * INV_SR;
            incs = hza * 0.5f * INV_SR;
            ma = mip_for(a_w == WARP_SYNC ? hza * (1.0f + a_amt * 7.0f) : hza);
            mb = mip_for(b_w == WARP_SYNC ? hzb * (1.0f + b_amt * 7.0f) : hzb);
            g = g_of(20.0f * fm_exp2f(cutoff_oct + f_env * x->fenv.lvl + lfo_oct));
            for (i = j; i < j + m; i++) {
                float sa, sb, s, lp, bp, hp, y, a;
                x->pha = wrap1(x->pha + inca);
                x->phb = wrap1(x->phb + incb);
                x->phs = wrap1(x->phs + incs);
                sa = (a_lvl > 0.0f || b_w == WARP_FM) ? wt_read(a_t, ma, pa, warp(x->pha, a_w, a_amt, x->outb)) : 0.0f;
                sb = (b_lvl > 0.0f || a_w == WARP_FM) ? wt_read(b_t, mb, pb, warp(x->phb, b_w, b_amt, x->outa)) : 0.0f;
                x->outa = sa;
                x->outb = sb;
                s = sa * a_lvl + sb * b_lvl + sub_lvl * fm_sinf(6.2831853f * x->phs) + noise_lvl * noise();
                if (drive > 1.01f)
                    s = fm_tanhf(s * drive) * (1.0f / fm_tanhf(drive)) * 0.8f;
                svf(&x->ic1, &x->ic2, g, res_k, s, &lp, &bp, &hp);
                y = ftype == FT_BP ? bp : ftype == FT_HP ? hp : lp;
                a = env_step(&x->amp, &ac) * x->vel;
                env_step(&x->fenv, &fc);
                y *= a * 0.42f;
                lr[2 * i] += (int32_t)(y * (1.0f - x->pan) * 8388607.0f);
                lr[2 * i + 1] += (int32_t)(y * (1.0f + x->pan) * 8388607.0f);
            }
            if (x->amp.stage == ENV_IDLE)
                x->note = -1;
        }
        for (i = j; i < j + m; i++) {    /* drums, the clock, and the master's soft clip */
            float d = 0.0f, l, r;
            int q;
            for (q = 0; q < NDRUM; q++)
                d += drum_sample(q);
            l = (float)lr[2 * i] * (1.0f / 8388607.0f);
            r = (float)lr[2 * i + 1] * (1.0f / 8388607.0f);
            fx_sample(&fxc, &l, &r);
            l += d * 0.65f;
            r += d * 0.65f;
            dc_l += (l - dc_l) * 0.0005f;    /* (a slow DC blocker) */
            dc_r += (r - dc_r) * 0.0005f;
            l = fm_tanhf((l - dc_l) * 1.1f);
            r = fm_tanhf((r - dc_r) * 1.1f);
            {                            /* the screen's copy */
                uint32_t w = loom_scope_w;
                loom_scope_l[w & (SCOPE_N - 1u)] = (int16_t)(l * 32767.0f);
                loom_scope_r[w & (SCOPE_N - 1u)] = (int16_t)(r * 32767.0f);
                loom_scope_w = w + 1u;
            }
            lr[2 * i] = (int32_t)(l * gain);
            lr[2 * i + 1] = (int32_t)(r * gain);
            seq_sample();
        }
    }
    loom_tr.lfo_out = lfo_val;
}

void eng_isr_drum(int d, int vel) { drum_hit(d & 3, (float)(vel ? vel : 100) / 127.0f); }
