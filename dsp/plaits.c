/* BLEEP FM1: sound engines adapted from Mutable Instruments Plaits. See plaits.h and LICENSE-PLAITS.txt.
 * Copyright 2016 Emilie Gillet (MIT licence) for the algorithms and constants; the C port is ours. */
#include "plaits.h"
#include "fastmath.h"
#include "plaits_tables.h"
#include "plaits_waves.h"

const char *const pl_engine_name[PE_COUNT] = {"ANALOG", "WAVESHAPER", "MODAL", "STRING", "KICK", "WAVETABLE", "HI-HAT"};

#define CLAMP(x, lo, hi) fm_clampf((x), (lo), (hi))

/* ---------------------------------------------------------------------- helpers --- */
static float rnd(Plaits *p)                          /* [0, 1) */
{
    p->rng ^= p->rng << 13;
    p->rng ^= p->rng >> 17;
    p->rng ^= p->rng << 5;
    return (float)(p->rng >> 8) * (1.0f / 16777216.0f);
}
static float semis(float st) { return fm_exp2f(st * (1.0f / 12.0f)); }
static float nfreq(const Plaits *p, float note) { return p->hz * fm_exp2f((note - 69.0f) * (1.0f / 12.0f)); }

static float blep_this(float t) { return 0.5f * t * t; }
static float blep_next(float t) { t = 1.0f - t; return -0.5f * t * t; }
static float iblep_next(float t)
{
    float t1 = 0.5f * t, t2 = t1 * t1, t4 = t2 * t2;
    return 0.1875f - t1 + 1.5f * t2 - t4;
}
static float iblep_this(float t) { return iblep_next(1.0f - t); }

static float soft_limit(float x) { return x * (27.0f + x * x) / (27.0f + 9.0f * x * x); }
static float soft_clip(float x) { return x < -3.0f ? -1.0f : x > 3.0f ? 1.0f : soft_limit(x); }

static void svf_fq(PlSvf *s, float f, float q)
{
    if (f > 0.495f) f = 0.495f;
    if (f < 1e-5f) f = 1e-5f;
    s->g = fm_tanf(FM_PI * f);
    s->r = 1.0f / q;
    s->h = 1.0f / (1.0f + s->r * s->g + s->g * s->g);
}
static inline void svf_step(PlSvf *s, float in, float *hp, float *bp, float *lp)
{
    float h = (in - (s->r + s->g) * s->s1 - s->s2) * s->h, b = s->g * h + s->s1, l;
    s->s1 = s->g * h + b;
    l = s->g * b + s->s2;
    s->s2 = s->g * b + l;
    *hp = h;
    *bp = b;
    *lp = l;
}
static void svf_flush(PlSvf *s) { s->s1 = fm_flush(s->s1); s->s2 = fm_flush(s->s2); }   /* once per block: no denormals when it rings out */
static float svf_lp(PlSvf *s, float in) { float h, b, l; svf_step(s, in, &h, &b, &l); return l; }
static float svf_bp(PlSvf *s, float in) { float h, b, l; svf_step(s, in, &h, &b, &l); return b; }
static float svf_hp(PlSvf *s, float in) { float h, b, l; svf_step(s, in, &h, &b, &l); return h; }

/* a table lookup with linear interpolation: the index is already scaled */
static float tab(const float *t, float idx)
{
    int i = (int)idx;
    float f = idx - (float)i;
    return t[i] + (t[i + 1] - t[i]) * f;
}
static float hermite(const float *t, float idx)       /* t[-1] .. t[+2] around the integer part must exist */
{
    int i = (int)idx;
    float f = idx - (float)i, xm1 = t[i - 1], x0 = t[i], x1 = t[i + 1], x2 = t[i + 2];
    float c = (x1 - xm1) * 0.5f, v = x0 - x1, w = c + v, a = w + v + (x2 - x0) * 0.5f, bn = w + a;
    return (((a * f) - bn) * f + c) * f + x0;
}

/* ------------------------------------------------------------------------- init --- */
void pl_reset(Plaits *p)
{
    float sr = p->sr, hz = p->hz;
    uint32_t rng = p->rng ? p->rng : 0x1234567u;
    {   /* zero by hand: no memset dependency on the device */
        unsigned char *q = (unsigned char *)p;
        unsigned n = (unsigned)sizeof(*p);
        while (n--) *q++ = 0;
    }
    p->sr = sr;
    p->hz = hz;
    p->rng = rng;
    p->sy_prev_pw = 0.5f; p->sy_mf = 0.01f; p->sy_sf = 0.01f; p->sy_pw = 0.5f;
    p->sw_prev_pw = 0.5f; p->sw_f = 0.01f; p->sw_pw = 0.5f;
    p->ws_ph = 0.5f; p->ws_high = 1; p->ws_f = 0.001f; p->ws_pw = 0.5f; p->ws_gain = 0.03f;
    p->st_delay = 100.0f;
    svf_fq(&p->mx_exc, 0.01f, 100.0f);
    svf_fq(&p->st_exc, 0.01f, 100.0f);
    svf_fq(&p->st_damp, 0.01f, 100.0f);
    svf_fq(&p->kd_res, 0.01f, 100.0f);
    svf_fq(&p->hh_col, 0.01f, 100.0f);
    svf_fq(&p->hh_hpf, 0.01f, 100.0f);
    p->st_src = 0.0f;
}

void pl_init(Plaits *p, float sr)
{
    p->sr = sr;
    p->hz = 440.0f / sr;
    p->rng = 0x2545F491u;
    pl_reset(p);
}

void pl_trigger(Plaits *p) { p->trig = 1; }

/* ----------------------------------------------------------------- analog (VA) --- */
static float va_detune(float d)
{
    static const float iv[5] = {0.0f, 7.01f, 12.01f, 19.01f, 24.01f};
    float sign, fr, a, b, sq;
    int i;
    d = CLAMP(2.05f * d - 1.025f, -1.0f, 1.0f);
    sign = d < 0.0f ? -1.0f : 1.0f;
    d = d * sign * 3.9999f;
    i = (int)d;
    fr = d - (float)i;
    a = iv[i];
    b = iv[i + 1];
    sq = fr * fr * (3.0f - 2.0f * fr);
    sq = sq * sq * (3.0f - 2.0f * sq);
    return (a + (b - a) * sq) * sign;
}

static void va_render(Plaits *p, float note, float harm, float timb, float morph, float *out, int n)
{
    float pf = nfreq(p, note), af = nfreq(p, note + va_detune(harm));
    float sq_pw = CLAMP(1.3f * timb - 0.15f, 0.005f, 0.5f);
    float ratio = timb < 0.5f ? 0.0f : (timb - 0.5f) * (timb - 0.5f) * 4.0f * 48.0f;
    float sq_gain = fm_minf(timb * 8.0f, 1.0f);
    float saw_pw = morph < 0.5f ? morph + 0.5f : 1.0f - (morph - 0.5f) * 2.0f;
    float saw_shape = CLAMP(10.0f - 21.0f * morph, 0.0f, 1.0f);
    float saw_gain = CLAMP(8.0f * (1.0f - morph), 0.02f, 1.0f);
    float sf = nfreq(p, note + ratio);
    float norm = 1.0f / fm_maxf(sq_gain, saw_gain);
    float sqg_t = sq_gain * 0.3f * norm, sawg_t = saw_gain * 0.5f * norm;
    float mf0, mf1, sf0, sf1, pw0, pw1, af0, af1, awp0, awp1, ash0, ash1, inv = 1.0f / (float)n;
    float dmf, dsf, dpw, daf, dawp, dash, dsq, dsaw, ns, sqg, sawg;
    float mf, sfq, pw, fq, apw, ash;
    int i;
    saw_pw = CLAMP(saw_pw * 1.1f, 0.005f, 1.0f);
    pf = fm_minf(pf, 0.25f);
    sf = fm_minf(sf, 0.25f);
    af = fm_minf(af, 0.25f);
    sq_pw = sf >= 0.25f ? 0.5f : CLAMP(sq_pw, sf * 2.0f, 1.0f - 2.0f * sf);
    saw_pw = af >= 0.25f ? 0.5f : CLAMP(saw_pw, af * 2.0f, 1.0f - 2.0f * af);
    if (p->trig) {                                    /* the same attack every time */
        p->sy_m = p->sy_s = 0.0f; p->sy_high = 0; p->sy_next = 0.0f; p->sy_prev_pw = sq_pw;
        p->sw_ph = 0.0f; p->sw_high = 0; p->sw_next = 0.0f; p->sw_prev_pw = saw_pw;
        p->va_sqg = sqg_t; p->va_sawg = sawg_t; p->sy_mf = pf; p->sy_sf = sf; p->sy_pw = sq_pw;
        p->sw_f = af; p->sw_pw = saw_pw; p->sw_shape = saw_shape;
    }
    mf0 = p->sy_mf; sf0 = p->sy_sf; pw0 = p->sy_pw; af0 = p->sw_f; awp0 = p->sw_pw; ash0 = p->sw_shape;
    mf1 = pf; sf1 = sf; pw1 = sq_pw; af1 = af; awp1 = saw_pw; ash1 = saw_shape;
    dmf = (mf1 - mf0) * inv; dsf = (sf1 - sf0) * inv; dpw = (pw1 - pw0) * inv;
    daf = (af1 - af0) * inv; dawp = (awp1 - awp0) * inv; dash = (ash1 - ash0) * inv;
    dsq = (sqg_t - p->va_sqg) * inv; dsaw = (sawg_t - p->va_sawg) * inv;
    mf = mf0; sfq = sf0; pw = pw0; fq = af0; apw = awp0; ash = ash0; sqg = p->va_sqg; sawg = p->va_sawg;
    for (i = 0; i < n; i++) {
        float this_s, next_s, sq, sw, ts, ns2;
        int reset = 0, trans = 0;
        float reset_time = 0.0f;
        mf += dmf; sfq += dsf; pw += dpw; fq += daf; apw += dawp; ash += dash; sqg += dsq; sawg += dsaw;
        /* the square: a slave oscillator hard-synced to the master (variable shape oscillator, waveshape = square) */
        this_s = p->sy_next;
        next_s = 0.0f;
        p->sy_m += mf;
        if (p->sy_m >= 1.0f) {
            float at, v;
            p->sy_m -= 1.0f;
            reset_time = p->sy_m / mf;
            at = p->sy_s + (1.0f - reset_time) * sfq;
            reset = 1;
            if (at >= 1.0f) { at -= 1.0f; trans = 1; }
            if (!p->sy_high && at >= pw) trans = 1;
            v = at < pw ? 0.0f : 1.0f;
            this_s -= v * blep_this(reset_time);
            next_s -= v * blep_next(reset_time);
        }
        p->sy_s += sfq;
        while (trans || !reset) {
            if (!p->sy_high) {
                float t;
                if (p->sy_s < pw) break;
                t = (p->sy_s - pw) / (p->sy_prev_pw - pw + sfq);
                this_s += blep_this(t);
                next_s += blep_next(t);
                p->sy_high = 1;
            }
            if (p->sy_high) {
                float t;
                if (p->sy_s < 1.0f) break;
                p->sy_s -= 1.0f;
                t = p->sy_s / sfq;
                this_s -= blep_this(t);
                next_s -= blep_next(t);
                p->sy_high = 0;
            }
        }
        if (reset) { p->sy_s = reset_time * sfq; p->sy_high = 0; }
        next_s += p->sy_s < pw ? 0.0f : 1.0f;
        p->sy_prev_pw = pw;
        p->sy_next = next_s;
        sq = 2.0f * this_s - 1.0f;
        /* the notched saw (variable saw oscillator) */
        ts = p->sw_next;
        ns = 0.0f;
        {
            float su = 1.0f / apw, sd = 1.0f / (1.0f - apw), tri = ash, notch_amt = 1.0f - ash, naive;
            p->sw_ph += fq;
            if (!p->sw_high && p->sw_ph >= apw) {
                float tstep = (su + sd) * fq * tri, notch = (0.2f + 1.0f - apw) * notch_amt;
                float t = (p->sw_ph - apw) / (p->sw_prev_pw - apw + fq);
                ts += notch * blep_this(t);
                ns += notch * blep_next(t);
                ts -= tstep * iblep_this(t);
                ns -= tstep * iblep_next(t);
                p->sw_high = 1;
            } else if (p->sw_ph >= 1.0f) {
                float tstep = (su + sd) * fq * tri, notch = (0.2f + 1.0f) * notch_amt, t;
                p->sw_ph -= 1.0f;
                t = p->sw_ph / fq;
                ts -= notch * blep_this(t);
                ns -= notch * blep_next(t);
                ts += tstep * iblep_this(t);
                ns += tstep * iblep_next(t);
                p->sw_high = 0;
            }
            naive = (p->sw_ph < apw ? p->sw_ph : 1.2f) * notch_amt +
                    (p->sw_ph < apw ? p->sw_ph * su : 1.0f - (p->sw_ph - apw) * sd) * tri;
            ns += naive;
            p->sw_prev_pw = apw;
            p->sw_next = ns;
            sw = (2.0f * ts - 1.0f) / 1.2f;
        }
        ns2 = sw * sawg + sqg * sq;
        out[i] = ns2;
    }
    p->sy_mf = mf1; p->sy_sf = sf1; p->sy_pw = pw1; p->sw_f = af1; p->sw_pw = awp1; p->sw_shape = ash1;
    p->va_sqg = sqg_t; p->va_sawg = sawg_t;
}

/* ------------------------------------------------------------------- waveshaper --- */
static float tame(float f0, float harmonics, float order)
{
    float max_f, a;
    f0 *= harmonics;
    max_f = 0.5f / order;
    a = CLAMP(1.0f - (f0 - max_f) / (0.5f - max_f), 0.0f, 1.0f);
    return a * a * a;
}

static void ws_render(Plaits *p, float note, float harm, float timb, float morph, float *out, int n)
{
    float f0 = fm_minf(nfreq(p, note), 0.25f);
    float pw_t = morph * 0.45f + 0.5f;
    float slope = 3.0f + fm_fabsf(morph - 0.5f) * 5.0f;
    float shape_amount = fm_fabsf(harm - 0.5f) * 2.0f;
    float sh_att = tame(f0, slope, 16.0f);
    float wf_att = tame(f0, slope * (3.0f + shape_amount * sh_att * 5.0f), 12.0f);
    float shape_t = 0.5f + (harm - 0.5f) * sh_att;
    float gain_t = 0.03f + 0.46f * timb * wf_att;
    float inv = 1.0f / (float)n, f = p->ws_f, pw = p->ws_pw, sh = p->ws_shape, gn = p->ws_gain;
    float df, dpw, dsh, dgn;
    int i;
    f0 = fm_maxf(f0, 1e-6f);
    pw_t = CLAMP(pw_t, f0 * 2.0f, 1.0f - 2.0f * f0);
    if (p->trig) { p->ws_ph = 0.5f; p->ws_high = 1; p->ws_next = 0.0f; f = p->ws_f = f0; pw = p->ws_pw = pw_t; sh = p->ws_shape = shape_t; gn = p->ws_gain = gain_t; }
    df = (f0 - f) * inv; dpw = (pw_t - pw) * inv; dsh = (shape_t - sh) * inv; dgn = (gain_t - gn) * inv;
    for (i = 0; i < n; i++) {
        float this_s = p->ws_next, next_s = 0.0f, su, sd, x, shape, ws_idx, a, b, x0, x1, y0, y1, fr, mix, index;
        const int16_t *t1, *t2;
        int si, wi;
        f += df; pw += dpw; sh += dsh; gn += dgn;
        su = 1.0f / pw;
        sd = 1.0f / (1.0f - pw);
        p->ws_ph += f;
        if (p->ws_high ^ (p->ws_ph < pw)) {
            float t = (p->ws_ph - pw) / f, disc = (su + sd) * f;
            this_s -= iblep_this(t) * disc;
            next_s -= iblep_next(t) * disc;
            p->ws_high = p->ws_ph < pw;
        }
        if (p->ws_ph >= 1.0f) {
            float t, disc = (su + sd) * f;
            p->ws_ph -= 1.0f;
            t = p->ws_ph / f;
            this_s += iblep_this(t) * disc;
            next_s += iblep_next(t) * disc;
            p->ws_high = 1;
        }
        next_s += p->ws_high ? p->ws_ph * su : 1.0f - (p->ws_ph - pw) * sd;
        p->ws_next = next_s;
        x = 2.0f * this_s - 1.0f;
        shape = sh * 3.9999f;
        si = (int)shape;
        fr = shape - (float)si;
        t1 = pl_ws + si * 257;
        t2 = pl_ws + (si + 1) * 257;
        ws_idx = 127.0f * x + 128.0f;
        wi = (int)ws_idx;
        a = ws_idx - (float)wi;
        wi &= 255;
        x0 = (float)t1[wi] * (1.0f / 32768.0f);
        x1 = (float)t1[wi + 1] * (1.0f / 32768.0f);
        y0 = (float)t2[wi] * (1.0f / 32768.0f);
        y1 = (float)t2[wi + 1] * (1.0f / 32768.0f);
        b = x0 + (x1 - x0) * a;
        mix = b + ((y0 + (y1 - y0) * a) - b) * fr;
        index = mix * gn + 0.5f;
        out[i] = hermite(pl_fold + 1, index * 512.0f);
    }
    p->ws_f = f; p->ws_pw = pw; p->ws_shape = sh; p->ws_gain = gn;
}

/* ------------------------------------------------------------------------ modal --- */
static void modal_render(Plaits *p, float note, float harm, float timb, float morph, float accent, float *out, int n)
{
    float f0 = nfreq(p, note), structure, brightness = timb, damping = morph, cutoff, temp[PL_MAX_BLOCK];
    float stiffness, stretch, harmonic, q_sqrt, q, q_loss, amp, nth;
    int i, m;
    p->mx_harm += 0.01f * (harm - p->mx_harm);
    structure = p->mx_harm;
    brightness += 0.25f * accent * (1.0f - brightness);
    damping += 0.25f * accent * (1.0f - damping);
    cutoff = fm_minf(2.0f * f0 * semis((brightness * (2.0f - brightness) - 0.5f) * 60.0f), 0.499f);
    for (i = 0; i < n; i++) temp[i] = 0.0f;
    if (p->trig) {
        amp = (0.12f + 0.08f * accent) * (1.0f - damping * 0.5f);
        temp[0] = amp * semis(cutoff * cutoff * 24.0f) / cutoff;
    }
    svf_fq(&p->mx_exc, cutoff, 1.5f);
    for (i = 0; i < n; i++) temp[i] = svf_lp(&p->mx_exc, temp[i]);
    svf_flush(&p->mx_exc);
    /* the resonator: up to 24 band-pass modes, spread by the stiffness curve */
    stiffness = tab(pl_stiffness, structure * 64.0f);
    {
        float s = stiffness, st = 1.0f;
        int k;
        for (k = 0; k < 2; k++) { st += s; s *= s < 0.0f ? 0.93f : 0.98f; }
        nth = 1.0f / st;
    }
    f0 *= nth;
    harmonic = f0;
    stretch = 1.0f;
    q_sqrt = semis(damping * 79.7f);
    q = 500.0f * q_sqrt * q_sqrt;
    brightness *= 1.0f - structure * 0.3f;
    brightness *= 1.0f - damping * 0.3f;
    q_loss = brightness * (2.0f - brightness) * 0.85f + 0.15f;
    for (i = 0; i < n; i++) out[i] = 0.0f;
    {   /* the coefficients of every mode, then the modes four at a time (the filters are independent: the CPU can overlap them) */
        float G[PL_MODES], RG[PL_MODES], H[PL_MODES], A[PL_MODES];
        int nm = 0;
        for (m = 0; m < PL_MODES; m++) {
            float mf = harmonic * stretch, att, g, r;
            if (mf >= 0.45f) break;                    /* the modes above are inaudible: the attenuation goes to zero at 0.5 */
            att = 1.0f - mf * 2.0f;
            g = fm_tanf(FM_PI * mf);
            r = 1.0f / (1.0f + mf * q);
            G[m] = g;
            RG[m] = r + g;
            H[m] = 1.0f / (1.0f + r * g + g * g);
            A[m] = 0.25f * (0.5f + 0.5f * fm_sin_turns(0.015f * (float)m + 0.25f)) * att;
            nm++;
            stretch += stiffness;
            stiffness *= stiffness < 0.0f ? 0.93f : 0.98f;
            harmonic += f0;
            q *= q_loss;
        }
        for (m = nm; m < ((nm + 3) & ~3); m++) { G[m] = 0.0f; RG[m] = 0.0f; H[m] = 1.0f; A[m] = 0.0f; }     /* padding */
        for (m = 0; m < nm; m += 4) {
            float *s1 = p->mx_s1 + m, *s2 = p->mx_s2 + m;
            for (i = 0; i < n; i++) {
                float x = temp[i], acc = 0.0f;
                int k;
                for (k = 0; k < 4; k++) {
                    float hp = (x - RG[m + k] * s1[k] - s2[k]) * H[m + k], bp = G[m + k] * hp + s1[k], lp;
                    s1[k] = G[m + k] * hp + bp;
                    lp = G[m + k] * bp + s2[k];
                    s2[k] = G[m + k] * bp + lp;
                    acc += A[m + k] * bp;
                }
                out[i] += acc;
            }
            for (i = 0; i < 4; i++) { s1[i] = fm_flush(s1[i]); s2[i] = fm_flush(s2[i]); }
        }
    }
}

/* ----------------------------------------------------------------------- string --- */
static float dl_read(const float *b, int mask, int wp, float d)
{
    int di = (int)d;
    float fr = d - (float)di, x = b[(wp + di) & mask], y = b[(wp + di + 1) & mask];
    return x + (y - x) * fr;
}
static float dl_hermite(const float *b, int mask, int wp, float d)
{
    int di = (int)d;
    float f = d - (float)di, xm1 = b[(wp + di - 1) & mask], x0 = b[(wp + di) & mask], x1 = b[(wp + di + 1) & mask],
          x2 = b[(wp + di + 2) & mask];
    float c = (x1 - xm1) * 0.5f, v = x0 - x1, w = c + v, a = w + v + (x2 - x0) * 0.5f, bn = w + a;
    return (((a * f) - bn) * f + c) * f + x0;
}

static void string_render(Plaits *p, float note, float harm, float timb, float morph, float accent, float *out, int n)
{
    float f0 = nfreq(p, note), structure = harm, brightness = timb, damping = morph;
    float temp[PL_MAX_BLOCK], nl, delay, src_ratio, damping_cutoff, damping_f, dcomp, target, d0;
    float stretch_point, stretch_corr, noise_sqrt, noise_amount, noise_filter, bridge_curv, ap_gain;
    int i, curved;
    f0 = fm_maxf(f0, 0.0005f);
    brightness += 0.25f * accent * (1.0f - brightness);
    damping += 0.25f * accent * (1.0f - damping);
    if (p->trig) {
        float cutoff = fm_minf(4.0f * f0 * semis((brightness * (2.0f - brightness) - 0.5f) * 72.0f), 0.499f);
        p->st_remaining = (int)(1.0f / f0);
        svf_fq(&p->st_exc, cutoff, 0.5f);
    }
    for (i = 0; i < n; i++) {
        float x = 0.0f;
        if (p->st_remaining > 0) { x = 2.0f * rnd(p) - 1.0f; p->st_remaining--; }
        temp[i] = svf_lp(&p->st_exc, x);
    }
    nl = structure < 0.24f ? (structure - 0.24f) * 4.166f : (structure > 0.26f ? (structure - 0.26f) * 1.35135f : 0.0f);
    curved = nl <= 0.0f;
    if (curved) nl = -nl;
    delay = CLAMP(1.0f / f0, 4.0f, (float)PL_STRING_N - 4.0f);
    src_ratio = delay * f0;
    if (src_ratio >= 0.9999f) { p->st_src = 1.0f; src_ratio = 1.0f; }
    damping_cutoff = fm_minf(12.0f + damping * damping * 60.0f + brightness * 24.0f, 84.0f);
    damping_f = fm_minf(f0 * semis(damping_cutoff), 0.499f);
    if (damping >= 0.95f) {
        float to_inf = 20.0f * (damping - 0.95f);
        brightness += to_inf * (1.0f - brightness);
        damping_f += to_inf * (0.4999f - damping_f);
        damping_cutoff += to_inf * (128.0f - damping_cutoff);
    }
    svf_fq(&p->st_damp, damping_f, 0.5f);
    dcomp = tab(pl_svf_shift, damping_cutoff);
    target = delay * dcomp;
    d0 = p->st_delay;
    stretch_point = nl * (2.0f - nl) * 0.225f;
    stretch_corr = CLAMP((160.0f / p->sr) * delay, 1.0f, 2.1f);
    noise_sqrt = nl > 0.75f ? 4.0f * (nl - 0.75f) : 0.0f;
    noise_amount = noise_sqrt * noise_sqrt * 0.1f;
    noise_filter = 0.06f + 0.94f * brightness * brightness;
    bridge_curv = nl * nl * 0.01f;
    ap_gain = -0.618f * nl / (0.15f + fm_fabsf(nl));
    for (i = 0; i < n; i++) {
        p->st_src += src_ratio;
        if (p->st_src > 1.0f) {
            float dly = d0 + (target - d0) * ((float)(i + 1) / (float)n), s = 0.0f, hp;
            p->st_src -= 1.0f;
            if (!curved) {
                float noise = rnd(p) - 0.5f;
                p->st_noise += noise_filter * (noise - p->st_noise);
                dly *= 1.0f + p->st_noise * noise_amount;
                {
                    float ap_delay = dly * stretch_point;
                    float main_delay = dly - ap_delay * (0.408f - stretch_point * 0.308f) * stretch_corr;
                    if (ap_delay >= 4.0f && main_delay >= 4.0f) {
                        float rd, wr;
                        s = dl_read(p->st_line.buf, PL_STRING_N - 1, p->st_line.wp, main_delay);
                        rd = dl_read(p->st_stretch.buf, PL_STRING_N / 4 - 1, p->st_stretch.wp, ap_delay);
                        wr = s + ap_gain * rd;
                        p->st_stretch.buf[p->st_stretch.wp] = wr;
                        p->st_stretch.wp = (p->st_stretch.wp - 1) & (PL_STRING_N / 4 - 1);
                        s = -wr * ap_gain + rd;
                    } else {
                        s = dl_hermite(p->st_line.buf, PL_STRING_N - 1, p->st_line.wp, dly);
                    }
                }
            } else {
                dly *= 1.0f - p->st_bridge * bridge_curv;
                s = dl_hermite(p->st_line.buf, PL_STRING_N - 1, p->st_line.wp, dly);
                {
                    float value = fm_fabsf(s) - 0.025f, sign = s > 0.0f ? 1.0f : -1.5f;
                    p->st_bridge = (fm_fabsf(value) + value) * sign;
                }
            }
            s += temp[i];
            s = CLAMP(s, -20.0f, 20.0f);
            hp = s - p->st_dcx + (1.0f - 20.0f / p->sr) * p->st_dcy;       /* DC blocker */
            p->st_dcx = s;
            p->st_dcy = fm_flush(hp);
            s = svf_lp(&p->st_damp, hp);
            p->st_line.buf[p->st_line.wp] = s;
            p->st_line.wp = (p->st_line.wp - 1) & (PL_STRING_N - 1);
            p->st_out1 = p->st_out0;
            p->st_out0 = s;
        }
        out[i] = p->st_out1 + (p->st_out0 - p->st_out1) * p->st_src;
    }
    p->st_delay = target;
    svf_flush(&p->st_exc);
    svf_flush(&p->st_damp);
    p->st_dcy = fm_flush(p->st_dcy);
}

/* ----------------------------------------------------------------------- drums --- */
static float diode(float x)
{
    if (x >= 0.0f) return x;
    x *= 2.0f;
    return 0.7f * x / (1.0f + fm_fabsf(x));
}

static void kick_render(Plaits *p, float note, float harm, float timb, float morph, float accent, float *out, int n)
{
    float f0 = nfreq(p, note), tone = timb, decay = morph, sr = p->sr;
    float attack_fm = fm_minf(harm * 4.0f, 1.0f), self_fm = fm_maxf(fm_minf(harm * 4.0f - 1.0f, 1.0f), 0.0f);
    float drive = fm_maxf(harm * 2.0f - 1.0f, 0.0f) * fm_maxf(1.0f - 16.0f * f0, 0.0f);
    float pulse_decay = 0.2e-3f * sr, pulse_filt = 0.1e-3f * sr, retrig_dur = 0.05f * sr;
    float scale = 0.001f / f0, q = 1500.0f * semis(decay * 80.0f);
    float tone_f = fm_minf(4.0f * f0 * semis(tone * 108.0f), 1.0f), leak = 0.08f * (tone + 0.25f);
    int i;
    if (p->trig) {
        p->kd_pulse_n = (int)(1.0e-3f * sr);
        p->kd_fm_n = (int)(6.0e-3f * sr);
        p->kd_height = 3.0f + 7.0f * accent;
        p->kd_lp = 0.0f;
    }
    for (i = 0; i < n; i++) {
        float pulse, fm_pulse = 0.0f, punch, afm, sfm, f, bp, lp, hp, res;
        if (p->kd_pulse_n) {
            --p->kd_pulse_n;
            pulse = p->kd_pulse_n ? p->kd_height : p->kd_height - 1.0f;
            p->kd_pulse = pulse;
        } else {
            p->kd_pulse = fm_flush(p->kd_pulse * (1.0f - 1.0f / pulse_decay));
            pulse = p->kd_pulse;
        }
        p->kd_plp = fm_flush(p->kd_plp + (pulse - p->kd_plp) * (1.0f / pulse_filt));
        pulse = diode((pulse - p->kd_plp) + pulse * 0.044f);
        if (p->kd_fm_n) {
            --p->kd_fm_n;
            fm_pulse = 1.0f;
            p->kd_retrig = p->kd_fm_n ? 0.0f : -0.8f;
        } else {
            p->kd_retrig = fm_flush(p->kd_retrig * (1.0f - 1.0f / retrig_dur));
        }
        p->kd_fmlp = fm_flush(p->kd_fmlp + (fm_pulse - p->kd_fmlp) * (1.0f / pulse_filt));
        punch = 0.7f + diode(10.0f * p->kd_lp - 1.0f);
        afm = p->kd_fmlp * 1.7f * attack_fm;
        sfm = punch * 0.08f * self_fm;
        f = CLAMP(f0 * (1.0f + afm + sfm), 0.0001f, 0.4f);
        if ((i & 3) == 0)                               /* the frequency moves in steps (6 ms pulse): every 4 samples is plenty */
            svf_fq(&p->kd_res, f, 1.0f + q * f);
        svf_step(&p->kd_res, (pulse - p->kd_retrig * 0.2f) * scale, &hp, &bp, &lp);
        p->kd_lp = lp;
        res = bp;
        p->kd_tone = fm_flush(p->kd_tone + (pulse * leak + res - p->kd_tone) * tone_f);
        out[i] = p->kd_tone;
    }
    svf_flush(&p->kd_res);
    p->kd_tone = fm_flush(p->kd_tone);
    if (drive > 0.0f) {                                 /* Plaits's overdrive stage */
        float d = 0.5f + 0.5f * drive, d2 = d * d, pa = d * 0.5f, pb = d2 * d2 * d * 24.0f;
        float pg = pa + (pb - pa) * d2, sq = d * (2.0f - d), post = 1.0f / soft_clip(0.33f + sq * (pg - 0.33f));
        for (i = 0; i < n; i++) out[i] = soft_clip(pg * out[i]) * post;
    }
}

/* the wavetable engine: three axes (HARMONICS picks the bank, TIMBRE and MORPH walk inside it) over 192 integrated waves */
static float wt_read(const int16_t *t, int pi, float pf)
{
    float xm1 = (float)t[pi], x0 = (float)t[pi + 1], x1 = (float)t[pi + 2], x2 = (float)t[pi + 3];
    float cc = (x1 - xm1) * 0.5f, v = x0 - x1, w = cc + v, a = w + v + (x2 - x0) * 0.5f, bn = w + a;
    return (((a * pf) - bn) * pf + cc) * pf + x0;
}
static float wt_clamp(float x, float amount) { return fm_clampf((x - 0.5f) * amount, -0.5f, 0.5f) + 0.5f; }
static const int16_t *wt_wave(int x, int y, int z)
{
    int i = x + y * 8 + z * 64;
    return pl_waves + (z == 3 ? (i * 101) % 192 : i) * 132;     /* the fourth bank is the factory scramble of the first three */
}

static void wave_render(Plaits *p, float note, float harm, float timb, float morph, float *out, int n)
{
    float f0 = fm_minf(nfreq(p, note), 0.2f), inv = 1.0f / (float)n;
    float xt, yt, zt, quant, lpc, xi, yi, zi, xf, yf, zf, tx, ty, tz;
    float x0 = p->wt_px, y0 = p->wt_py, z0 = p->wt_pz, f_0 = p->wt_pf;
    int i, first = p->trig;
    f0 = fm_maxf(f0, 1e-5f);
    if (p->trig) {                                    /* the same start every time: the walk jumps to where the knobs are */
        p->wt_ph = 0.0f; p->wt_dlp = 0.0f; p->wt_dprev = 0.0f;
        p->wt_xlp = p->wt_xpre = timb * 6.9999f; p->wt_ylp = p->wt_ypre = morph * 6.9999f; p->wt_zlp = p->wt_zpre = harm * 6.9999f;
        x0 = p->wt_xlp; y0 = p->wt_ylp; z0 = p->wt_zlp; f_0 = f0;
    }
    p->wt_xpre += 0.2f * (timb * 6.9999f - p->wt_xpre);
    p->wt_ypre += 0.2f * (morph * 6.9999f - p->wt_ypre);
    p->wt_zpre += 0.05f * (harm * 6.9999f - p->wt_zpre);
    xt = p->wt_xpre; yt = p->wt_ypre; zt = p->wt_zpre;
    quant = fm_minf(fm_maxf(zt - 3.0f, 0.0f), 1.0f);
    lpc = fm_minf(fm_maxf(2.0f * f0 * (4.0f - 3.0f * quant), 0.01f), 0.1f);
    xi = fm_floorf(xt); yi = fm_floorf(yt); zi = fm_floorf(zt);
    xf = xt - xi; yf = yt - yi; zf = zt - zi;
    xf += quant * (wt_clamp(xf, 16.0f) - xf);
    yf += quant * (wt_clamp(yf, 16.0f) - yf);
    zf += quant * (wt_clamp(zf, 16.0f) - zf);
    tx = xi + xf; ty = yi + yf; tz = zi + zf;
    for (i = 0; i < n; i++) {
        float f, gain, cutoff, x, y, z, pf, mix, a, b, c0, c1, xy0, xy1, xyz0, xyz1;
        int xI, yI, zI, pI, xa, xb, ya, yb, za, zb;
        x0 += (tx - x0) * inv; y0 += (ty - y0) * inv; z0 += (tz - z0) * inv; f_0 += (f0 - f_0) * inv;
        f = f_0;
        gain = (1.0f / (f * 131072.0f)) * (0.95f - f);
        cutoff = fm_minf(128.0f * f, 1.0f);
        p->wt_xlp += lpc * (x0 - p->wt_xlp); p->wt_ylp += lpc * (y0 - p->wt_ylp); p->wt_zlp += lpc * (z0 - p->wt_zlp);
        x = p->wt_xlp; y = p->wt_ylp; z = p->wt_zlp;
        xI = (int)x; yI = (int)y; zI = (int)z;
        xf = x - (float)xI; yf = y - (float)yI; zf = z - (float)zI;
        p->wt_ph += f;
        if (p->wt_ph >= 1.0f) p->wt_ph -= 1.0f;
        pf = p->wt_ph * 128.0f;
        pI = (int)pf;
        pf -= (float)pI;
        xa = xI; xb = xI + 1; ya = yI; yb = yI + 1; za = zI; zb = zI + 1;
        if (xb > 7) xb = 7;
        if (yb > 7) yb = 7;
        if (za >= 4) za = 7 - za;
        if (zb >= 4) zb = 7 - zb;
        a = wt_read(wt_wave(xa, ya, za), pI, pf); b = wt_read(wt_wave(xb, ya, za), pI, pf); c0 = a + (b - a) * xf;
        a = wt_read(wt_wave(xa, yb, za), pI, pf); b = wt_read(wt_wave(xb, yb, za), pI, pf); c1 = a + (b - a) * xf;
        xy0 = c0 + (c1 - c0) * yf;
        a = wt_read(wt_wave(xa, ya, zb), pI, pf); b = wt_read(wt_wave(xb, ya, zb), pI, pf); c0 = a + (b - a) * xf;
        a = wt_read(wt_wave(xa, yb, zb), pI, pf); b = wt_read(wt_wave(xb, yb, zb), pI, pf); c1 = a + (b - a) * xf;
        xy1 = c0 + (c1 - c0) * yf;
        xyz0 = xy0; xyz1 = xy1;
        mix = xyz0 + (xyz1 - xyz0) * zf;
        if (first && i == 0) p->wt_dprev = mix;                         /* no step from silence on a new note */
        p->wt_dlp += cutoff * ((mix - p->wt_dprev) - p->wt_dlp);       /* the differentiator undoes the wave's integration */
        p->wt_dprev = mix;
        out[i] = p->wt_dlp * gain;
    }
    p->wt_px = x0; p->wt_py = y0; p->wt_pz = z0; p->wt_pf = f_0;
    p->wt_dlp = fm_flush(p->wt_dlp);
}

static void hat_render(Plaits *p, float note, float harm, float timb, float morph, float accent, float *out, int n)
{
    static const float RT[6] = {1.0f, 1.304f, 1.466f, 1.787f, 1.932f, 2.536f};
    float f0 = nfreq(p, note), tone = timb, decay = morph, noisiness = harm * harm, sr = p->sr, k48 = 48000.0f / sr;
    float env_decay = 1.0f - 0.003f * k48 * semis(-decay * 84.0f);
    float cutoff = CLAMP(150.0f / sr * semis(tone * 72.0f), 0.0001f, 16000.0f / sr), noise_f;
    uint32_t inc[6];
    int i, k;
    if (p->trig) p->hh_env = (1.5f + 0.5f * (1.0f - decay)) * (0.3f + 0.7f * accent);
    for (k = 0; k < 6; k++) {
        float f = fm_minf(2.0f * f0 * RT[k], 0.499f);
        inc[k] = (uint32_t)(f * 4294967296.0f);
    }
    svf_fq(&p->hh_col, cutoff, 3.0f + 3.0f * tone);
    svf_fq(&p->hh_hpf, cutoff, 0.5f);
    noise_f = fm_minf(f0 * (16.0f + 16.0f * (1.0f - noisiness)), 0.5f);
    for (i = 0; i < n; i++) {
        uint32_t cnt = 0;
        float s;
        for (k = 0; k < 6; k++) { p->hh_ph[k] += inc[k]; cnt += p->hh_ph[k] >> 31; }
        s = svf_bp(&p->hh_col, 0.33f * (float)cnt - 1.0f);
        p->hh_clk += noise_f;
        if (p->hh_clk >= 1.0f) { p->hh_clk -= 1.0f; p->hh_smp = rnd(p) - 0.5f; }
        s += noisiness * (p->hh_smp - s);
        p->hh_env = fm_flush(p->hh_env * env_decay);
        s *= s > 0.0f ? 4.0f : 0.1f;                    /* the swing VCA */
        s = s / (1.0f + fm_fabsf(s));
        s = (s + 0.1f) * p->hh_env;
        out[i] = svf_hp(&p->hh_hpf, s);
    }
    svf_flush(&p->hh_col);
    svf_flush(&p->hh_hpf);
}

/* -------------------------------------------------------------------- front end --- */
void pl_render(Plaits *p, int engine, float note, float harm, float timb, float morph, float accent, float *out, int n)
{
    if (n > PL_MAX_BLOCK) n = PL_MAX_BLOCK;
    harm = CLAMP(harm, 0.0f, 1.0f);
    timb = CLAMP(timb, 0.0f, 1.0f);
    morph = CLAMP(morph, 0.0f, 1.0f);
    accent = CLAMP(accent, 0.0f, 1.0f);
    switch (engine) {
    case PE_WS: ws_render(p, note, harm, timb, morph, out, n); break;
    case PE_MODAL: modal_render(p, note, harm, timb, morph, accent, out, n); break;
    case PE_STRING: string_render(p, note, harm, timb, morph, accent, out, n); break;
    case PE_KICK: kick_render(p, note - 24.0f, harm, timb, morph, accent, out, n); break;
    case PE_WAVE: wave_render(p, note, harm, timb, morph, out, n); break;
    case PE_HAT: hat_render(p, note, harm, timb, morph, accent, out, n); break;
    default: va_render(p, note, harm, timb, morph, out, n); break;
    }
    {   /* the engines come out at very different levels: bring them to about the same */
        static const float G[PE_COUNT] = {0.9f, 1.0f, 0.6f, 1.6f, 2.0f, 1.0f, 1.6f};
        int i;
        for (i = 0; i < n; i++) out[i] *= G[engine < 0 || engine >= PE_COUNT ? 0 : engine];
    }
    p->trig = 0;
}
