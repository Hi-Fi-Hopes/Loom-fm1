/* SPDX-License-Identifier: MPL-2.0 */
/* Resona's per-sample loops, included twice by engine.c: once into RAM (HOT(n) = n_r, HOT_AT = PLAT_RAM_CODE) and
 * once into the flash (n_f), so the MPE page's CODE switch can compare the two on the FM-1. Not compiled on its own. */

/* a voice's sound for a sub-block (m samples): the exciter into a buffer, object A's modes (mode by mode across the
 * block: each mode's state stays in registers, two modes at a time so the FPU has two chains to work on), object B
 * (sample by sample: its loop), then the mix, the pickup, the drive, the filter and the amp */
static HOT_AT __attribute__((noinline)) void HOT(voice_block)(vb_t *b, voice_t *x, int32_t *lr, uint32_t j, uint32_t m)
{
    float ex[SUB], bw[SUB], ina[SUB], se[SUB], so[SUB], bo[SUB], bb[SUB];
    uint32_t i;
    int k, nm = b->nm;
    float pk = 0.0f, quiet;
    /* the exciter: the strike (a half sine; contact noise rides on it), dust, the bow */
    for (i = 0; i < m; i++) {
        float e = 0.0f, w = 0.0f;
        if (x->x_t < x->x_len) {
            e = x->x_amp * tsin_p(x->x_t * b->x_inv) * (1.0f + b->contact * noise());
            x->x_t += 1.0f;
        }
        if (b->dust_p > 0.0f) {
            float u = noise(), h = 0.0f;
            if (u > 1.0f - 2.0f * b->dust_p)
                h = b->dust_a * (0.3f + 0.7f * fm_fabsf(noise()));
            x->ex_lp += (h - x->ex_lp) * b->hard_c;
            e += x->ex_lp;
        }
        if (b->bow > 0.0f) {
            x->nz_lp += (noise() - x->nz_lp) * b->ncol;
            w = x->nz_lp * b->bow;
        }
        ex[i] = e;
        bw[i] = w;
        bb[i] = 0.0f;
        if (x->wg_left > 0) {            /* B's pluck */
            x->wg_left--;
            x->bl += (noise() - x->bl) * b->burst_c;
            bb[i] = x->bl * b->burst;
        }
    }
    /* object B first when it feeds A */
    if ((b->lb > 0.0f || b->route == RT_B_INTO_A) && b->route != RT_A_INTO_B) {
        int16_t *buf = wg_buf[b->v];
        uint32_t w = x->wg_w, tap = (uint32_t)b->wg_tap;
        float d = b->wg_d, c = b->wg_c, g = b->wg_g, ap = b->wg_ap, lp = x->wg_lp, ax = x->wg_ax, ay = x->wg_ay;
        float inv = 1.0f / WG_ONE;
        int wt = b->wg_t;
        for (i = 0; i < m; i++) {
                float rp = (float)w - d, f, y, s;
                int32_t ri;
                if (rp < 0.0f)
                    rp += (float)WG_N;
                ri = (int32_t)rp;
                f = rp - (float)ri;
                y = ((float)buf[ri & (WG_N - 1)] * (1.0f - f) + (float)buf[(ri + 1) & (WG_N - 1)] * f) * inv;
                lp += (y - lp) * c;
                s = lp * g;
                if (ap != 0.0f) {        /* stiffness: an allpass in the loop (higher partials sharp) */
                    float o = ap * s + ax - ap * ay;
                    ax = s;
                    ay = o;
                    s = o;
                }
                if (wt == WG_TUBE)
                    s = -s;
                else if (wt == WG_BUZZ && s > b->buzz_t)
                    s = b->buzz_t + (s - b->buzz_t) * 0.2f;   /* a bridge it buzzes against, one side */
                s += bb[i] + ex[i] * b->sb + bw[i] * b->nsb;
                s = fm_clampf(s, -1.99f, 1.99f);
                buf[w] = (int16_t)(s * WG_ONE + (s < 0.0f ? -0.5f : 0.5f));   /* (rounded: cut, a quiet string dies early) */
                bo[i] = tap ? y - (float)buf[(w - tap) & (WG_N - 1)] * inv : y;
                w = (w + 1u) & (WG_N - 1);
        }
        x->wg_w = w;
        x->wg_lp = lp;
        x->wg_ax = ax;
        x->wg_ay = ay;
    } else {
        for (i = 0; i < m; i++)
            bo[i] = 0.0f;
    }
    for (i = 0; i < m; i++) {
        ina[i] = ex[i] + bw[i] * b->nsa;
        if (b->route == RT_B_INTO_A)
            ina[i] = ina[i] * (1.0f - b->feed_ba) + bo[i] * b->feed_ba * b->nsa * 4.0f;
        se[i] = so[i] = 0.0f;
    }
    /* object A: even modes to se, odd to so (SPREAD sets them apart). With nothing coming in (the strike over, no
     * bow, no dust), a pair of modes that has died away under -100 dB is left out: a struck sound's high modes go
     * quickly, and the work with them */
    {
        int live = 0;
        for (i = 0; i < m; i++)
            live |= ina[i] != 0.0f;
        b->live_in = live;
    }
    quiet = fm_maxf(2e-5f, x->pk * 3e-4f);
    for (k = 0; k + 3 < nm; k += 4) {   /* four modes at a time: four chains for the FPU, half the sums' traffic */
        float a1 = x->c1[k], a2 = x->c2[k], p1 = x->y1[k], p2 = x->y2[k];
        float b1 = x->c1[k + 1], b2 = x->c2[k + 1], q1 = x->y1[k + 1], q2 = x->y2[k + 1];
        float c1 = x->c1[k + 2], c2 = x->c2[k + 2], r1 = x->y1[k + 2], r2 = x->y2[k + 2];
        float d1 = x->c1[k + 3], d2 = x->c2[k + 3], s1 = x->y1[k + 3], s2 = x->y2[k + 3];
        if (a2 == 0.0f && b2 == 0.0f && c2 == 0.0f && d2 == 0.0f)
            continue;
        if (b->live_in) {
            float g0 = x->cb[k], h0 = x->cb[k + 1], g2 = x->cb[k + 2], h2 = x->cb[k + 3];
            for (i = 0; i < m; i++) {
                float in = ina[i];
                float ya = a1 * p1 - a2 * p2 + g0 * in, yb = b1 * q1 - b2 * q2 + h0 * in;
                float yc = c1 * r1 - c2 * r2 + g2 * in, yd = d1 * s1 - d2 * s2 + h2 * in;
                p2 = p1;
                p1 = ya;
                q2 = q1;
                q1 = yb;
                r2 = r1;
                r1 = yc;
                s2 = s1;
                s1 = yd;
                se[i] += ya + yc;
                so[i] += yb + yd;
            }
        } else {                         /* (nothing coming in: two products a mode, not three) */
            if (fm_fabsf(p1) + fm_fabsf(p2) + fm_fabsf(q1) + fm_fabsf(q2) + fm_fabsf(r1) + fm_fabsf(r2)
                + fm_fabsf(s1) + fm_fabsf(s2) < quiet) {   /* (70 dB under the voice, or 94 dB down: not heard) */
                x->y1[k] = x->y2[k] = x->y1[k + 1] = x->y2[k + 1] = 0.0f;
                x->y1[k + 2] = x->y2[k + 2] = x->y1[k + 3] = x->y2[k + 3] = 0.0f;
                continue;
            }
            for (i = 0; i < m; i++) {
                float ya = a1 * p1 - a2 * p2, yb = b1 * q1 - b2 * q2;
                float yc = c1 * r1 - c2 * r2, yd = d1 * s1 - d2 * s2;
                p2 = p1;
                p1 = ya;
                q2 = q1;
                q1 = yb;
                r2 = r1;
                r1 = yc;
                s2 = s1;
                s1 = yd;
                se[i] += ya + yc;
                so[i] += yb + yd;
            }
        }
        x->y1[k] = fm_flush(p1);
        x->y2[k] = fm_flush(p2);
        x->y1[k + 1] = fm_flush(q1);
        x->y2[k + 1] = fm_flush(q2);
        x->y1[k + 2] = fm_flush(r1);
        x->y2[k + 2] = fm_flush(r2);
        x->y1[k + 3] = fm_flush(s1);
        x->y2[k + 3] = fm_flush(s2);
    }
    for (; k + 1 < nm; k += 2) {           /* the rest: a pair, then one */
        float a1 = x->c1[k], a2 = x->c2[k], g0 = x->cb[k], p1 = x->y1[k], p2 = x->y2[k];
        float b1 = x->c1[k + 1], b2 = x->c2[k + 1], h0 = x->cb[k + 1], q1 = x->y1[k + 1], q2 = x->y2[k + 1];
        if (a2 == 0.0f && b2 == 0.0f)
            continue;
        if (!b->live_in && fm_fabsf(p1) + fm_fabsf(p2) + fm_fabsf(q1) + fm_fabsf(q2) < 1e-5f) {
            x->y1[k] = x->y2[k] = x->y1[k + 1] = x->y2[k + 1] = 0.0f;
            continue;
        }
        for (i = 0; i < m; i++) {
            float in = ina[i], ya = a1 * p1 - a2 * p2 + g0 * in, yb = b1 * q1 - b2 * q2 + h0 * in;
            p2 = p1;
            p1 = ya;
            q2 = q1;
            q1 = yb;
            se[i] += ya;
            so[i] += yb;
        }
        x->y1[k] = fm_flush(p1);
        x->y2[k] = fm_flush(p2);
        x->y1[k + 1] = fm_flush(q1);
        x->y2[k + 1] = fm_flush(q2);
    }
    if (k < nm && x->c2[k] != 0.0f && (b->live_in || fm_fabsf(x->y1[k]) + fm_fabsf(x->y2[k]) >= 1e-5f)) {
        float a1 = x->c1[k], a2 = x->c2[k], g0 = x->cb[k], p1 = x->y1[k], p2 = x->y2[k];
        for (i = 0; i < m; i++) {
            float ya = a1 * p1 - a2 * p2 + g0 * ina[i];
            p2 = p1;
            p1 = ya;
            se[i] += ya;
        }
        x->y1[k] = fm_flush(p1);
        x->y2[k] = fm_flush(p2);
    }
    /* object B after A, when A feeds it */
    if (b->route == RT_A_INTO_B) {
        int16_t *buf = wg_buf[b->v];
        uint32_t w = x->wg_w, tap = (uint32_t)b->wg_tap;
        float d = b->wg_d, c = b->wg_c, g = b->wg_g, ap = b->wg_ap, lp = x->wg_lp, ax = x->wg_ax, ay = x->wg_ay;
        float inv = 1.0f / WG_ONE;
        int wt = b->wg_t;
        for (i = 0; i < m; i++) {
            float rp = (float)w - d, f, y, s;
            int32_t ri;
            if (rp < 0.0f)
                rp += (float)WG_N;
            ri = (int32_t)rp;
            f = rp - (float)ri;
            y = ((float)buf[ri & (WG_N - 1)] * (1.0f - f) + (float)buf[(ri + 1) & (WG_N - 1)] * f) * inv;
            lp += (y - lp) * c;
            s = lp * g;
            if (ap != 0.0f) {
                float o = ap * s + ax - ap * ay;
                ax = s;
                ay = o;
                s = o;
            }
            if (wt == WG_TUBE)
                s = -s;
            else if (wt == WG_BUZZ && s > b->buzz_t)
                s = b->buzz_t + (s - b->buzz_t) * 0.2f;
            s += (bb[i] + ex[i] * b->sb + bw[i] * b->nsb) * (1.0f - b->feed_ab) + (se[i] + so[i]) * b->feed_ab;
            s = fm_clampf(s, -1.99f, 1.99f);
            buf[w] = (int16_t)(s * WG_ONE + (s < 0.0f ? -0.5f : 0.5f));   /* (rounded: cut, a quiet string dies early) */
            bo[i] = tap ? y - (float)buf[(w - tap) & (WG_N - 1)] * inv : y;
            w = (w + 1u) & (WG_N - 1);
        }
        x->wg_w = w;
        x->wg_lp = lp;
        x->wg_ax = ax;
        x->wg_ay = ay;
    }
    {                                    /* the mix, in passes (each a plain loop; the ones not needed left out) */
        float sp = b->spread, la = b->la, lb = b->lb, dir = b->direct, a0 = b->a0, da = b->da, pan = b->pan;
        float el = la * (1.0f + sp), ol = la * (1.0f - sp), *l = se, *r = so;   /* (in place: se becomes left) */
        float gl = 0.4f * (1.0f - pan) * 8388607.0f, gr = 0.4f * (1.0f + pan) * 8388607.0f;
        int f1t = b->f1t;
        for (i = 0; i < m; i++) {
            float e = se[i], o = so[i];
            l[i] = e * el + o * ol;
            r[i] = e * ol + o * el;
        }
        if (b->pk_d > 1.0f) {            /* the pickup: a magnet's (TINE) or a plate's (REED) bent response */
            float pd = b->pk_d, pq = b->pk_q, pc = b->pk_c, ipd = 1.0f / b->pk_d;
            for (i = 0; i < m; i++) {
                float u = fm_clampf(l[i] * pd, -1.5f, 1.5f), v = fm_clampf(r[i] * pd, -1.5f, 1.5f);
                l[i] = (u + pq * u * u - pc * u * u * u) * ipd;
                r[i] = (v + pq * v * v - pc * v * v * v) * ipd;
            }
        }
        if (b->kit) {                    /* (0.3) a drum's layer: the swept tone and the noise bursts, in the middle */
            float ph = x->t_ph, df = x->t_df, ta = x->t_a, na = x->n_a, hl = x->n_hl, z = x->n_z;
            float f1 = b->t_f1, sw = b->t_sw, td = b->t_dec, nd = b->n_dec, hp = b->n_hp, lpc = b->n_lp, cr = b->crush;
            int32_t nx = x->n_next;
            int left = x->n_left;
            if (ta > 1e-5f || na > 1e-5f || left)
                for (i = 0; i < m; i++) {
                    float c = 0.0f, nn;
                    if (ta > 1e-5f) {
                        ph += f1 + df;
                        df *= sw;
                        ph -= (float)(int32_t)ph;
                        c = tsin_p(ph) * ta;
                        ta *= td;
                    }
                    if (left && --nx <= 0) {   /* a clap's next burst */
                        na = b->n_a0;
                        nx = b->n_space;
                        left--;
                    }
                    if (na > 1e-5f) {
                        nn = noise();
                        hl += (nn - hl) * hp;
                        z += (nn - hl - z) * lpc;
                        c += z * na;
                        na *= nd;
                    }
                    if (cr > 0.0f)
                        c = fm_floorf(c * cr + 0.5f) / cr;
                    l[i] += c * b->k_gain;
                    r[i] += c * b->k_gain;
                }
            x->t_ph = ph;
            x->t_df = df;
            x->t_a = ta;
            x->n_a = na;
            x->n_hl = fm_flush(hl);
            x->n_z = fm_flush(z);
            x->n_next = nx;
            x->n_left = (uint8_t)left;
        }
        if (lb > 0.0f || dir > 0.0f)     /* object B and the exciter heard direct: in the middle */
            for (i = 0; i < m; i++) {
                float c = bo[i] * lb + (ex[i] * 2.0f + bw[i] * 0.3f) * dir;
                l[i] += c;
                r[i] += c;
            }
        if (b->drive > 1.01f)
            for (i = 0; i < m; i++) {
                l[i] = fm_tanhf(l[i] * b->drive) * b->drive_n;
                r[i] = fm_tanhf(r[i] * b->drive) * b->drive_n;
            }
        for (i = 0; i < m; i++) {        /* (the block's loudest: a voice gone silent is freed) */
            float a = fm_fabsf(l[i]) + fm_fabsf(r[i]);
            pk = a > pk ? a : pk;
        }
        if (!b->f_open) {
            int ch;
            if (f1t == F1_LADDER) {
                ladder_c lc;
                ladder_coefs(&lc, b->g1, (2.0f - b->k1) * 2.0f);
                for (ch = 0; ch < 2; ch++) {
                    float *y = ch ? r : l;
                    for (i = 0; i < m; i++)
                        y[i] = ladder(&x->fa[ch], &x->fb[ch], &lc, y[i]);
                }
            } else {
                svf_c sc, sc2;
                svf_coefs(&sc, b->g1, b->k1);
                if (f1t == F1_LP24)
                    svf_coefs(&sc2, b->g1, fm_maxf(b->k1, 1.0f));
                for (ch = 0; ch < 2; ch++) {
                    float *y = ch ? r : l, lp, bp, hp;
                    for (i = 0; i < m; i++) {
                        svf_run(&x->fa[ch], &sc, y[i], &lp, &bp, &hp);
                        switch (f1t) {
                        case F1_LP24: {
                            float lp2, bp2, hp2;
                            svf_run(&x->fb[ch], &sc2, lp, &lp2, &bp2, &hp2);
                            y[i] = lp2;
                            break;
                        }
                        case F1_BP: y[i] = bp; break;
                        case F1_HP: y[i] = hp; break;
                        case F1_NOTCH: y[i] = lp + hp; break;
                        default: y[i] = lp; break;
                        }
                    }
                }
            }
        }
        for (i = 0; i < m; i++) {
            a0 += da;
            lr[2 * (i + j)] += (int32_t)(l[i] * a0 * gl);
            lr[2 * (i + j) + 1] += (int32_t)(r[i] * a0 * gr);
        }
    }
    x->pk = pk;
    for (k = 0; k < 2; k++) {            /* the states that die away, once a block: under -400 dB to 0 */
        x->fa[k].ic1 = fm_flush(x->fa[k].ic1);
        x->fa[k].ic2 = fm_flush(x->fa[k].ic2);
        x->fb[k].ic1 = fm_flush(x->fb[k].ic1);
        x->fb[k].ic2 = fm_flush(x->fb[k].ic2);
    }
    x->nz_lp = fm_flush(x->nz_lp);
    x->ex_lp = fm_flush(x->ex_lp);
    x->bl = fm_flush(x->bl);
    x->wg_lp = fm_flush(x->wg_lp);
    x->wg_ax = fm_flush(x->wg_ax);
    x->wg_ay = fm_flush(x->wg_ay);
}

/* the sympathetic strings: rung by the voices' sum, heard beside it (two left, two right) */
static HOT_AT __attribute__((noinline)) void HOT(sym_block)(const syc_t *c, int32_t *lr, uint32_t j, uint32_t m)
{
    uint32_t i, w = sy_w;
    int s;
    float inv = 1.0f / WG_ONE;
    for (i = j; i < j + m; i++) {
        float in = (float)(lr[2 * i] + lr[2 * i + 1]) * (0.5f / 8388607.0f) * c->in, o[2] = {0.0f, 0.0f};
        for (s = 0; s < NSY; s++) {
            int16_t *buf = sy_buf[s];
            float rp = (float)w - c->d[s], f, y, t;
            int32_t ri;
            if (rp < 0.0f)
                rp += (float)SY_N;
            ri = (int32_t)rp;
            f = rp - (float)ri;
            y = ((float)buf[ri & (SY_N - 1)] * (1.0f - f) + (float)buf[(ri + 1) & (SY_N - 1)] * f) * inv;
            sy_lp[s] += (y - sy_lp[s]) * c->c;
            t = fm_clampf(sy_lp[s] * c->g[s] + in, -1.99f, 1.99f);
            buf[w] = (int16_t)(t * WG_ONE + (t < 0.0f ? -0.5f : 0.5f));
            o[s & 1] += y;
        }
        w = (w + 1u) & (SY_N - 1);
        lr[2 * i] += (int32_t)(o[0] * c->amt * 8388607.0f);
        lr[2 * i + 1] += (int32_t)(o[1] * c->amt * 8388607.0f);
    }
    sy_w = w;
    for (s = 0; s < NSY; s++)
        sy_lp[s] = fm_flush(sy_lp[s]);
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

/* the effects and the master's soft clip, a sample at a time */
static HOT_AT __attribute__((noinline)) void HOT(fx_block)(const fxc_t *c, int32_t *lr, uint32_t j, uint32_t m, float gain)
{
    uint32_t i;
    for (i = j; i < j + m; i++) {    /* the effects, the master's soft clip */
        float l = (float)lr[2 * i] * (1.0f / 8388607.0f), r = (float)lr[2 * i + 1] * (1.0f / 8388607.0f);
        HOT(fx_sample)(c, &l, &r);
#ifdef PLAT_HOST
        {                                /* (the host's level check: before the limiter and the soft clip) */
            float a = fm_fabsf(l) > fm_fabsf(r) ? fm_fabsf(l) : fm_fabsf(r);
            eng_pk = a > eng_pk ? a : eng_pk;
        }
#endif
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
