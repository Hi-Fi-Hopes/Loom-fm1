/* SPDX-License-Identifier: MPL-2.0 */
/* Weft's engine: the voices (two wavetable oscillators with mutators, a simple third oscillator, noise, ring), two
 * filters, four envelopes a voice, four LFOs, the arpeggiator and the effects. Runs in the audio interrupt (app_render);
 * compiled apart at -O2 (fm1.toml o2). Float only, no double (the FM-1's FPU is single precision).
 * The wavetables, the mutators (Loom's warps), the filter and the effects come from Loom (../dsp.c). */
#include "weft.h"
#include "fastmath.h"
#include "../wavetables.h"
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
const char *eng_table_name(int t) { return WT_NAME[(uint32_t)t % WT_TABLES]; }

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

void eng_frame(int t, float pos, int mode, float amt, float *out, int n)
{
    int i;
    t = (int)((uint32_t)t % WT_TABLES);
    for (i = 0; i < n; i++) {
        float ph = (float)i / (float)n;
        float fm = mode == MUT_FM ? fm_sinf(6.2831853f * ph) : 0.0f;
        float s = wt_read(t, 0, pos, mutate(ph, mode, amt, fm));
        out[i] = mode == MUT_FOLD ? fold(s, amt) : s;
    }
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
static inline float g_of(float hz) { return fm_tanf(3.14159265f * fm_clampf(hz, 10.0f, 19000.0f) * INV_SR); }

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
    float out1, out2, out3;              /* last samples (the FM mutators) */
    float scan_ph[2];                    /* each wavetable's own slow scan */
    float ncol;                          /* the noise's colour filter */
    env_t env[NENV];
    float amp_prev;                      /* the amp's gain at the end of the last sub-block (ramped across the next) */
    svf_t f1a, f1b, f2;
    float pan;
    float drift, drift_v;
    uint8_t sus, released;
} voice_t;

static voice_t vc[NVOICE];
static uint32_t age_clock;
static uint8_t sustain;
static float bend_semi, wheel;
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
            if (vc[i].note == note)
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
        v->pitch_target = (float)note;
        if (weft_p[P_V_GLIDE] > 0 && glide_from >= 0.0f && (mode != VM_LEGATO || !fresh))
            v->pitch = glide_from;
        else
            v->pitch = (float)note;
        if (fresh) {
            v->ph1 = v->ph2 = v->ph3 = 0.0f;
            v->f1a = v->f1b = v->f2 = (svf_t){0.0f, 0.0f};
            for (e = 0; e < NENV; e++)
                v->env[e].lvl = 0.0f;
            v->amp_prev = 0.0f;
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
        if (vc[i].note == note && !vc[i].released) {
            if (sustain) {
                vc[i].sus = 1;
                continue;
            }
            voice_release(&vc[i]);
            vc[i].note = -1;
        }
}

void eng_isr_note_on(int note, int vel) { note_on(note & 127, vel & 127); }
void eng_isr_note_off(int note) { note_off(note & 127); }
void eng_isr_bend(int v14) { bend_semi = (float)(v14 - 8192) * (1.0f / 8192.0f); }   /* x the BEND range */
void eng_isr_wheel(int v) { wheel = u7(v); }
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
static const float ARP_DIV[NARP_DIV] = {4.0f, 2.0f, 4.0f / 3.0f, 1.0f, 2.0f / 3.0f, 0.5f};   /* in 16ths */
static uint32_t arp_pos, arp_len, arp_n;
static int arp_idx, arp_dir = 1;
static uint8_t arp_on_was;

static float tempo_bpm(void) { return 60.0f + (float)weft_p[P_A_TEMPO]; }
static float sixteenth(void) { return WEFT_SR * 60.0f / tempo_bpm() / 4.0f; }

static uint32_t arp_step_len(void)
{
    float len = sixteenth() * ARP_DIV[(uint32_t)weft_p[P_A_DIV] % NARP_DIV];
    float sw = (float)weft_p[P_A_SWING] * 0.01f * 0.5f;
    return (uint32_t)(len * (arp_n & 1u ? 1.0f - sw : 1.0f + sw));
}

static int sorted_note(int i)            /* the i-th lowest note held */
{
    uint8_t s[NHELD];
    int a, b, n = nheld;
    for (a = 0; a < n; a++)
        s[a] = held[a];
    for (a = 1; a < n; a++)
        for (b = a; b > 0 && s[b - 1] > s[b]; b--) {
            uint8_t t = s[b];
            s[b] = s[b - 1];
            s[b - 1] = t;
        }
    return s[i % n];
}

static void arp_fire(void)
{
    int n = nheld, oct = 1 + weft_p[P_A_OCT], total = n * oct, mode = weft_p[P_A_MODE], i, note;
    int32_t gate;
    if (!n)
        return;
    gate = (int32_t)((float)arp_len * (0.05f + 0.95f * u7(weft_p[P_A_GATE])));
    if (gate < 64)
        gate = 64;
    weft_view.arp_step++;
    if (mode == AM_CHORD) {
        int o = arp_idx % oct;
        for (i = 0; i < n && i < nvoice_live; i++)
            voice_start(held[i] + 12 * o, (float)held_vel[i] / 127.0f, gate, 0);
        arp_idx = (arp_idx + 1) % oct;
        return;
    }
    if (arp_idx >= total)
        arp_idx = 0;
    switch (mode) {
    case AM_DOWN: i = total - 1 - arp_idx; break;
    case AM_RANDOM: i = (int)((rng >> 8) % (uint32_t)total); (void)noise(); break;
    default: i = arp_idx; break;
    }
    note = (mode == AM_ORDER ? held[i % n] : sorted_note(i % n)) + 12 * (i / n);
    if (note > 127)
        note -= 12 * ((note - 116) / 12 + 1);
    voice_start(note, (float)held_vel[i % n] / 127.0f, gate, 0);
    if (mode == AM_UPDOWN && total > 1) {   /* up then down, the ends once each */
        arp_idx += arp_dir;
        if (arp_idx >= total - 1)
            arp_dir = -1;
        if (arp_idx <= 0)
            arp_dir = 1;
    } else {
        arp_idx++;
    }
}

static void arp_restart(void)
{
    arp_idx = 0;
    arp_dir = 1;
    arp_n = 0;
    arp_pos = 0;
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
    if (!nheld)
        return;
    arp_pos += n;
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
/* the bus runs through a stereo chorus, a tempo-synced ping-pong delay (at half rate: darker repeats, half the RAM), and
 * a 4-line feedback-delay-network reverb that the delay feeds too (Loom's, with a rate and depth for the chorus, a tone
 * for the delay, the reverb's wobble, and FREEZE: the reverb holds what it has, nothing new in) */
#define CH_N 2048u
#define DL_N 32768u
#define RV_LINES 4
static const uint16_t RV_LEN[RV_LINES] = {2203, 2797, 3307, 3911};
#define RV_MAXLEN 3968u
static const uint16_t AP_LEN[4] = {142, 107, 379, 277};
static float ch_buf[2][CH_N] PLAT_POOL;
static int16_t dl_buf[2][DL_N] PLAT_POOL;
static float rv_buf[RV_LINES][RV_MAXLEN] PLAT_POOL;
static float ap_buf[4][384] PLAT_POOL;
static uint32_t ch_w, dl_w, rv_w, ap_w[4];
static float ch_ph, dl_lp[2], dl_out[2], dl_prev[2], dl_in_acc, rv_lp[RV_LINES], rv_mod_ph;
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

typedef struct {
    float ch_mix, ch_d0, ch_d1, dl_mix, dl_fb, dl_damp, rv_mix, rv_g[RV_LINES], rv_damp, rv_in, rv_mod;
    uint32_t dl_len;
} fxc_t;

static void fx_coefs(fxc_t *c)
{
    float len, t60, depth;
    int i, freeze = weft_p[P_RV_FREEZE] != 0;
    c->ch_mix = u7(weft_p[P_CH_MIX]);
    c->dl_mix = u7(weft_p[P_DL_MIX]) * 0.8f;
    c->dl_fb = u7(weft_p[P_DL_FB]) * 0.92f;
    c->dl_damp = 0.15f + 0.8f * u7(weft_p[P_DL_TONE]);
    len = sixteenth() * DL_DIV[(uint32_t)weft_p[P_DL_TIME] % NDLY_DIV] * 0.5f;
    while (len > (float)(DL_N - 4u))
        len *= 0.5f;
    c->dl_len = (uint32_t)len;
    c->rv_mix = u7(weft_p[P_RV_MIX]);
    t60 = 0.8f * fm_exp2f(u7(weft_p[P_RV_SIZE]) * 5.2f);   /* 0.8 s .. 30 s */
    for (i = 0; i < RV_LINES; i++)
        c->rv_g[i] = freeze ? 1.0f : fm_exp2f(-9.9657843f * (float)RV_LEN[i] / (WEFT_SR * t60));
    c->rv_damp = freeze ? 1.0f : 0.12f + 0.83f * u7(weft_p[P_RV_TONE]);
    c->rv_in = freeze ? 0.0f : 1.0f;
    c->rv_mod = 1.0f + 14.0f * u7(weft_p[P_RV_MOD]);
    depth = 40.0f + 400.0f * u7(weft_p[P_CH_DEPTH]);
    {
        float m = fm_sinf(6.2831853f * ch_ph), m2 = fm_cosf(6.2831853f * ch_ph + 1.3f);
        c->ch_d0 = 560.0f + depth * m;
        c->ch_d1 = 640.0f + depth * m2;
        ch_ph += (0.05f + 2.5f * u7(weft_p[P_CH_RATE]) * u7(weft_p[P_CH_RATE])) * SUB_DT;
        if (ch_ph >= 1.0f)
            ch_ph -= 1.0f;
    }
}

static void fx_sample(const fxc_t *c, float *l, float *r)
{
    float x = *l, y = *r, in, wl, wr;
    int i;
    if (c->ch_mix > 0.0f) {
        ch_buf[0][ch_w] = x;
        ch_buf[1][ch_w] = y;
        wl = frac_read(ch_buf[0], CH_N, ch_w, c->ch_d0);
        wr = frac_read(ch_buf[1], CH_N, ch_w, c->ch_d1);
        ch_w = (ch_w + 1u) & (CH_N - 1u);
        x = x * (1.0f - 0.35f * c->ch_mix) + wr * 0.7f * c->ch_mix;
        y = y * (1.0f - 0.35f * c->ch_mix) + wl * 0.7f * c->ch_mix;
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
    if (c->rv_mix > 0.0f) {
        float d[RV_LINES], sum = 0.0f, mod;
        in = (x + y + wl + wr) * 0.25f * c->rv_in;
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
        x += (rv_lp[0] + rv_lp[2] - rv_lp[1] * 0.3f) * c->rv_mix * 0.7f;
        y += (rv_lp[1] + rv_lp[3] - rv_lp[0] * 0.3f) * c->rv_mix * 0.7f;
    }
    *l = x + wl;
    *r = y + wr;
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
}

void eng_render(int32_t *lr, uint32_t n, float gain)
{
    uint32_t i, j;
    int v, e;
    float o1_ratio, o2_ratio, o3_ratio, lvl1, lvl2, lvl3, lvln, ring, drive, drive_n, ncol, spread_pan;
    float f1_cut, f1_k, f1_env, f1_key, f1_lfo, f1_vel, f2_cut, f2_k, f2_env, f2_key, amp_lvl, amp_vel;
    float glide_c, bend_range, drift_amt, tune;
    float m1_amt, m2_amt, pos1, pos2, scan1, scan2;
    int t1, t2, m1, m2, s1, s2, w3, f1t, f2t, route, trans;
    fxc_t fxc;
    take_queue();
    nvoice_live = weft_p[P_V_VOICES] >= 1 ? (weft_p[P_V_VOICES] <= NVOICE ? weft_p[P_V_VOICES] : NVOICE) : 1;
    arp_block(n);
    for (e = 0; e < NENV; e++)
        env_coefs(&ec[e], &weft_p[P_E1 + 8 * e]);
    t1 = (int)((uint32_t)weft_p[P_O1_TABLE] % WT_TABLES);
    t2 = (int)((uint32_t)weft_p[P_O2_TABLE] % WT_TABLES);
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
        fx_coefs(&fxc);
        for (i = j; i < j + m; i++) {
            lr[2 * i] = 0;
            lr[2 * i + 1] = 0;
        }
        for (v = 0; v < NVOICE; v++) {
            voice_t *x = &vc[v];
            float md[ND], a0, a1, da, pitch, inc1, inc2, inc3, p1, p2, ma1, ma2, g1, g2, oct, pan, lvl_n;
            int mip1, mip2;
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
            pitch = x->pitch + (float)trans + tune + bend_semi * bend_range + x->drift * drift_amt + md[D_PITCH] * 12.0f;
            {
                float h1 = midi_hz(pitch + o1_ratio + md[D_O1_PITCH] * 12.0f);
                float h2 = midi_hz(pitch + o2_ratio + md[D_O2_PITCH] * 12.0f);
                float h3 = midi_hz(pitch + o3_ratio);
                inc1 = h1 * INV_SR;
                inc2 = h2 * INV_SR;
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
            if (v == newest) {
                weft_view.pos[0] = p1;
                weft_view.pos[1] = p2;
            }
            oct = f1_cut + f1_env * x->env[1].lvl + f1_key * (pitch - 60.0f) + f1_lfo * lfo_out[0] + f1_vel * (x->vel - 1.0f)
                  + md[D_CUT1] * 5.0f;
            g1 = g_of(20.0f * fm_exp2f(oct));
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
                for (i = j; i < j + m; i++) {
                    float sa, sb, sc, s, lp, bp, hp, y, y2, fm1, fm2;
                    x->ph1 = wrap1(x->ph1 + inc1);
                    x->ph2 = wrap1(x->ph2 + inc2);
                    x->ph3 = wrap1(x->ph3 + inc3);
                    sc = (lvl3 > 0.0f || s1 == MSRC_OSC3 || s2 == MSRC_OSC3) ? osc3(x->ph3, inc3, w3) : 0.0f;
                    fm1 = s1 == MSRC_OSC3 ? sc : x->out2;
                    fm2 = s2 == MSRC_OSC3 ? sc : x->out1;
                    sa = (lvl1 > 0.0f || ring > 0.0f || (m2 == MUT_FM && s2 == MSRC_OTHER))
                             ? wt_read(t1, mip1, p1, mutate(x->ph1, m1, ma1, fm1)) : 0.0f;
                    sb = (lvl2 > 0.0f || ring > 0.0f || (m1 == MUT_FM && s1 == MSRC_OTHER))
                             ? wt_read(t2, mip2, p2, mutate(x->ph2, m2, ma2, fm2)) : 0.0f;
                    if (m1 == MUT_FOLD)
                        sa = fold(sa, ma1);
                    if (m2 == MUT_FOLD)
                        sb = fold(sb, ma2);
                    x->out1 = sa;
                    x->out2 = sb;
                    x->out3 = sc;
                    s = sa * lvl1 + sb * lvl2 + sc * lvl3 + sa * sb * ring;
                    if (lvl_n > 0.0f) {
                        x->ncol += (noise() - x->ncol) * ncol;
                        s += x->ncol * lvl_n * (1.0f + 1.5f * (1.0f - ncol));
                    }
                    if (drive > 1.01f)
                        s = fm_tanhf(s * drive) * drive_n;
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
            if (x->env[0].stage == ENV_IDLE) {
                x->note = -1;
                x->gate_left = -1;
            }
        }
        if (newest >= 0)
            for (e = 0; e < NENV; e++)
                weft_view.env[e] = vc[newest].env[e].lvl;
        for (i = j; i < j + m; i++) {    /* the effects, the master's soft clip */
            float l = (float)lr[2 * i] * (1.0f / 8388607.0f), r = (float)lr[2 * i + 1] * (1.0f / 8388607.0f);
            fx_sample(&fxc, &l, &r);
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
    if (!eng_voices())
        for (e = 0; e < NENV; e++)
            weft_view.env[e] = 0.0f;
}
