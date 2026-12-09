/* SPDX-License-Identifier: MPL-2.0 */
/* (0.13.3) Chapmania's per-sample loops, included twice by engine.c: once into RAM (HOT(n) = n_r, HOT_AT =
 * PLAT_RAM_CODE) and once into the flash (n_f), so the VOICE page's CODE switch can compare the two on the FM-1.
 * Not compiled on its own. */

static HOT_AT float HOT(misc_run)(misc_t *s, const misc_c *c, int t, float inc)
{
    int k;
    float out = 0.0f;
    switch (t) {
    case ENG_SAW:
        for (k = 0; k < 7; k++) {        /* (0.13.4) steps and gains from misc_coefs; the phase stays in 0..1 */
            float dt = c->mul[k], p = s->ph[k] + dt;
            p = p >= 1.0f ? p - 1.0f : p;
            s->ph[k] = p;
            out += saw_bl(p, dt) * c->amp[k];
        }
        if (c->sub > 0.0f) {
            float dt = c->mul[7], p = s->ph[7] + dt;
            p = p >= 1.0f ? p - 1.0f : p;
            s->ph[7] = p;
            out += saw_bl(p, dt) * c->sub;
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
            out = tsin_p(p + 0.25f);
            break;
        }
        case 1: {                            /* SQUARE: each half turns fast, then holds */
            float k2 = 1.0f - 0.95f * d, q = ph < 0.5f ? ph * 2.0f : ph * 2.0f - 1.0f;
            p = (ph < 0.5f ? 0.0f : 0.5f) + 0.5f * (q < k2 ? q / k2 : 1.0f);
            out = tsin_p(p + 0.25f);
            break;
        }
        case 2: {                            /* PULSE: one fast turn, then rest */
            float k2 = 1.0f - 0.95f * d;
            p = ph < k2 ? ph / k2 : 1.0f;
            out = tsin_p(p + 0.25f);
            break;
        }
        default:                             /* RESO SAW / TRI: a partial rising with POSITION, in a window */
            w = c->shape == 3 ? 1.0f - ph : 1.0f - fm_fabsf(2.0f * ph - 1.0f);
            out = w * tsin_p(ph * (1.0f + d * 14.0f) + 0.25f) * 1.4f;
            break;
        }
        if (c->b > 0.0f)
            out = fold(out, c->b);
        if (c->sub > 0.0f) {
            s->ph[1] = wrap1(s->ph[1] + inc * 0.5f);
            out += tsin_p(s->ph[1]) * c->sub;
        }
        return out;
    }
    case ENG_CHORD:
        for (k = 0; k < 4; k++) {
            float dt = inc * c->mul[k], sw;
            s->ph[k] = wrap1(s->ph[k] + dt);
            sw = c->a > 0.0f ? saw_bl(s->ph[k], dt) : 0.0f;
            out += (tsin_p(s->ph[k]) * (1.0f - c->a) + sw * c->a) * c->amp[k];
        }
        return out * 0.42f;
    case ENG_EP: {                           /* (0.15.5) the two decays by a step a sample (q[0], q[1]) instead of an
                                          * exp2 each; one phase for both sines (they were always in step); the
                                          * tine left out once it has died away under -80 dB */
        float idx, m, ph;
        if (s->hit) {
            s->hit = 0;
            s->ph[0] = s->ph[2] = 0.0f;
            s->q[0] = s->q[1] = 1.0f;
        }
        s->q[0] *= c->rc[0];
        s->q[1] *= c->rc[1];
        s->ph[0] = ph = wrap1(s->ph[0] + inc);
        idx = c->a * s->q[0] + c->c;                          /* the strike's brightness, fading, and what stays */
        if (idx > 1e-5f) {
            m = tsin_p(ph);
            out = tsin(ph + idx * (1.0f / 6.2831853f) * m);
        } else {
            out = tsin_p(ph);
        }
        if (c->sub > 0.0f && s->q[1] > 1e-4f && inc * 14.0f < 0.45f) {   /* the tine */
            s->ph[2] = wrap1(s->ph[2] + inc * 14.0f);
            out += tsin_p(s->ph[2]) * c->sub * s->q[1];
        }
        return out * 0.8f;
    }
    case ENG_ADD: {
        s->ph[0] = wrap1(s->ph[0] + inc);
        if (c->det <= 0.0f) {                /* in tune: the harmonics by the sines' recurrence */
            float s1 = tsin_p(s->ph[0]), c2 = 2.0f * tsin_p(s->ph[0] + 0.25f), sp = 0.0f, sn = s1;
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
        src = saw_bl(s->ph[0], dt) * (1.0f - c->c) + tsin_p(s->ph[0]) * c->c;   /* (SOFT) */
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
        out = tsin_p(s->ph[0]) * c->a * (1.0f + fl * 2.0f);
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

static HOT_AT __attribute__((noinline)) void HOT(kit_block)(kit_t *s, float *o, int m)
{                                        /* a sub-block of the drum at once; each part only while it is heard */
    const kit_c *c = &s->c;
    const drum_t *d = &DRUMS[s->drum % NDRUM];
    float bp, lp, hp, g = s->lvl * c->gain;
    int i, k;
    svf_t f1;
    svf_c kfc;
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
    svf_coefs(&kfc, c->g, c->k);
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
                    y = tsin_p(p0);
                    if (b2 > 0.0f) {
                        p1 += fm_minf(inc * rt, 0.45f);
                        p1 -= p1 >= 1.0f ? 1.0f : 0.0f;
                        y += b2 * tsin_p(p1);
                    }
                    y *= be;
                    be *= bm;
                    pe *= c->pm;
                }
                if (noisy) {
                    float n = noise();
                    svf_run(&f1, &kfc, n, &lp, &bp, &hp);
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
                svf_run(&f1, &kfc, sq * sc * be + noise() * ne * na, &lp, &bp, &hp);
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
                svf_run(&f1, &kfc, noise(), &lp, &bp, &hp);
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
                svf_run(&f1, &kfc, noise(), &lp, &bp, &hp);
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

static HOT_AT void HOT(fx_sample)(const fxc_t *c, float *l, float *r)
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
                lo_hold[0] = (float)(int32_t)(x * c->lo_q) * c->lo_qi;
                lo_hold[1] = (float)(int32_t)(y * c->lo_q) * c->lo_qi;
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
        ch_buf[0][ch_w] = x + wl * c->ch_fb + 1e-18f;    /* (0.15.5) a floor far under hearing (-360 dB), so a
                                                          * dying tail never reaches denormals (slow on some FPUs) */
        ch_buf[1][ch_w] = y + wr * c->ch_fb + 1e-18f;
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
            x = fm_tanhf(x * c->tp_gain) * c->tp_div;
            y = fm_tanhf(y * c->tp_gain) * c->tp_div;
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
        in += sh_out * c->sh_amt + 1e-18f;   /* (0.15.5) the same floor, for the reverb's tail */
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
            if (i & 1)                   /* (0.13.4) lines 1 and 3 are not modulated: a whole sample back */
                d[i] = rv_buf[i][rv_w >= RV_LEN[i] ? rv_w - RV_LEN[i] : rv_w + RV_MAXLEN - RV_LEN[i]];
            else
                d[i] = frac_read(rv_buf[i], RV_MAXLEN, rv_w, (float)RV_LEN[i] + (i == 0 ? mod : -mod));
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

/* the voice's sound, a sample at a time (HOT_AT: from RAM or the flash) */
static HOT_AT __attribute__((noinline)) void HOT(voice_block)(vb_t *b, voice_t *x, int32_t *lr, uint32_t j, uint32_t m)
{
    float inc1 = b->inc1, inc2 = b->inc2, inc3 = b->inc3, l1 = b->l1, l2 = b->l2, l3 = b->l3, ring = b->ring, ma1 = b->ma1, ma2 = b->ma2, rat1 = b->rat1, rat2 = b->rat2, fb1 = b->fb1, fb2 = b->fb2, ix1 = b->ix1, ix2 = b->ix2, p1 = b->p1, p2 = b->p2, lvl_n = b->lvl_n, ncol = b->ncol, drive = b->drive, drive_n = b->drive_n, g1 = b->g1, k1 = b->k1, g2 = b->g2, f2_k = b->f2_k, a0 = b->a0, da = b->da, pan = b->pan;
    int v = b->v, s1 = b->s1, s2 = b->s2, w3 = b->w3, m1 = b->m1, m2 = b->m2, t1 = b->t1, t2 = b->t2, mip1 = b->mip1, mip2 = b->mip2, f1_open = b->f1_open, f1t = b->f1t, f2t = b->f2t, route = b->route;
    const float *per = b->per, *loss = b->loss;
    float kb[2][SUB];
    ladder_c lc;
    uint32_t i;
    svf_c sa1, sb1, s2c;
    if (f1t == F1_LADDER)                /* (0.13.4) its coefficients once a block */
        ladder_coefs(&lc, g1, (2.0f - k1) * 2.0f);
    else {
        svf_coefs(&sa1, g1, k1);         /* (0.15.5) and the SVFs' */
        if (f1t == F1_LP24)
            svf_coefs(&sb1, g1, fm_maxf(k1, 1.0f));
    }
    if (f2t != F2_OFF)
        svf_coefs(&s2c, g2, f2_k);
            if (t1 == ENG_KIT)               /* DRUM KIT: its sub-block at once */
                HOT(kit_block)(&x->kt[0], kb[0], (int)m);
            if (t2 == ENG_KIT)
                HOT(kit_block)(&x->kt[1], kb[1], (int)m);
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
                            : t1 >= ENG_U1 ? uw_read(t1 - ENG_U1, mip1, p1, mutate(x->ph1, m1, ma1, fm1))
                            : t1 >= ENG_SAW ? HOT(misc_run)(&x->ms[0], &b->mc[0], t1, inc1)
                                         : wt_read(t1, mip1, p1, mutate(x->ph1, m1, ma1, fm1))) : 0.0f;
                sb = (l2 > 0.0f || ring > 0.0f || (m1 == MUT_FM && s1 == MSRC_OTHER))
                         ? (t2 == ENG_FM ? fm_op(&x->fmo[1], mutate(x->ph2, m2, ma2, fm2), inc2, rat2, fb2, ix2)
                            : t2 == ENG_PLUCK ? pluck_run(&x->pl[1], pl_buf[v][1], per[1], p2, loss[1])
                            : t2 == ENG_RESO ? reso_out(&x->rs[1], &b->rc[1], b->eo1[1])
                            : t2 == ENG_KIT ? kb[1][i - j]
                            : t2 >= ENG_U1 ? uw_read(t2 - ENG_U1, mip2, p2, mutate(x->ph2, m2, ma2, fm2))
                            : t2 >= ENG_SAW ? HOT(misc_run)(&x->ms[1], &b->mc[1], t2, inc2)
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
                    y = ladder(&x->f1a, &x->f1b, &lc, s);
                } else {
                svf_run(&x->f1a, &sa1, s, &lp, &bp, &hp);
                switch (f1t) {
                case F1_LP24: {
                    float lp2, bp2, hp2;
                    svf_run(&x->f1b, &sb1, lp, &lp2, &bp2, &hp2);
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
                    svf_run(&x->f2, &s2c, in2, &lp, &bp, &hp);
                    y2 = f2t == F2_HP ? hp : f2t == F2_BP ? bp : lp;
                    y = route == ROUTE_PARALLEL ? (y + y2) * 0.6f : y2;
                }
                a0 += da;
                y *= a0 * 0.4f;
                lr[2 * i] += (int32_t)(y * (1.0f - pan) * 8388607.0f);
                lr[2 * i + 1] += (int32_t)(y * (1.0f + pan) * 8388607.0f);
            }
    {                                    /* (0.15.5) the filters' and resonances' states, once a block: under -400 dB
                                          * to 0, so no denormals */
        int o, k;
        x->f1a.ic1 = fm_flush(x->f1a.ic1);
        x->f1a.ic2 = fm_flush(x->f1a.ic2);
        x->f1b.ic1 = fm_flush(x->f1b.ic1);
        x->f1b.ic2 = fm_flush(x->f1b.ic2);
        x->f2.ic1 = fm_flush(x->f2.ic1);
        x->f2.ic2 = fm_flush(x->f2.ic2);
        x->ncol = fm_flush(x->ncol);
        for (o = 0; o < 2; o++) {
            int t = o ? t2 : t1;
            if (t == ENG_EP) {
                x->ms[o].q[0] = fm_flush(x->ms[o].q[0]);
                x->ms[o].q[1] = fm_flush(x->ms[o].q[1]);
            } else if (t == ENG_VOX || t == ENG_WIND) {
                for (k = 1; k < 8; k++)
                    x->ms[o].ph[k] = fm_flush(x->ms[o].ph[k]);
                x->ms[o].nz = fm_flush(x->ms[o].nz);
            } else if (t == ENG_RESO) {
                for (k = 0; k < NRES; k++) {
                    x->rs[o].y1[k] = fm_flush(x->rs[o].y1[k]);
                    x->rs[o].y2[k] = fm_flush(x->rs[o].y2[k]);
                }
                x->rs[o].ex = fm_flush(x->rs[o].ex);
            } else if (t == ENG_PLUCK) {
                x->pl[o].lp = fm_flush(x->pl[o].lp);
                x->pl[o].ex_lp = fm_flush(x->pl[o].ex_lp);
            }
        }
    }
}

/* the effects and the master's soft clip, a sample at a time */
static HOT_AT __attribute__((noinline)) void HOT(fx_block)(const fxc_t *c, int32_t *lr, uint32_t j, uint32_t m, float gain)
{
    uint32_t i;
    for (i = j; i < j + m; i++) {    /* the effects, the master's soft clip */
        float l = (float)lr[2 * i] * (1.0f / 8388607.0f), r = (float)lr[2 * i + 1] * (1.0f / 8388607.0f);
        HOT(fx_sample)(c, &l, &r);
        dc_l += (l - dc_l) * 0.0005f;
        dc_r += (r - dc_r) * 0.0005f;
        l = (l - dc_l) * 1.1f;
        r = (r - dc_r) * 1.1f;
        {                                /* (0.15.2) a limiter before the soft clip: a chord turns down smoothly
                                          * instead of distorting; single notes pass as they were */
            float a = fm_fabsf(l) > fm_fabsf(r) ? fm_fabsf(l) : fm_fabsf(r);
            lim_env = a > lim_env ? a : lim_env + (a - lim_env) * LIM_REL;
            if (lim_env > LIM_T) {
                float g = LIM_T / lim_env;
                l *= g;
                r *= g;
            }
        }
        l = fm_tanhf(l);
        r = fm_tanhf(r);
        {
            uint32_t w = weft_scope_w;
            weft_scope[w & (SCOPE_N - 1u)] = (int16_t)((l + r) * 16383.0f);
            weft_scope_w = w + 1u;
        }
        lr[2 * i] = (int32_t)(l * gain);
        lr[2 * i + 1] = (int32_t)(r * gain);
    }
    {                                    /* (0.15.5) the one-pole states that die away, once a block: a value under
                                          * -400 dB to 0 (never heard), so the processor never works on denormals */
        float *f[] = {&dc_l, &dc_r, &lim_env, &rv_hp, &dl_lp[0], &dl_lp[1], &tp_sat_lp[0], &tp_sat_lp[1],
                      &eq_lo[0], &eq_lo[1], &eq_hi[0], &eq_hi[1], &eq_b[0], &eq_b[1], &eq_l[0], &eq_l[1], &ph_fbk[0], &ph_fbk[1]};
        uint32_t k;
        for (k = 0; k < sizeof f / sizeof f[0]; k++)
            *f[k] = fm_flush(*f[k]);
        for (k = 0; k < 6; k++) {
            ph_z[0][k] = fm_flush(ph_z[0][k]);
            ph_z[1][k] = fm_flush(ph_z[1][k]);
        }
    }
}
