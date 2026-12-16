/* BLEEP FM1: the effects. See fx.h. */
#include "fx.h"
#include "fastmath.h"

const char *const fx_dtype_name[NDT] = {"MONO", "STEREO", "PING PONG", "ECHO"};
const char *const fx_rtype_name[NRT] = {"SPRING", "HALL", "BIG HALL"};
const char *const fx_div_name[NDIV] = {"1/16", "1/8", "3/16", "1/4", "3/8", "1/2"};
const uint8_t fx_div_steps[NDIV] = {1, 2, 3, 4, 6, 8};

#define NC 6
static const uint16_t COMB[NC] = {1116, 1188, 1277, 1356, 1422, 1491};      /* Freeverb's lengths at 44.1 kHz */
static const uint16_t APL[2] = {556, 441};
static const uint16_t SAPL[3] = {151, 223, 337};                           /* the spring's extra, dispersive allpasses */
#define SPREAD 23u                                                         /* the right channel is a little longer */
static const float TSCALE[NRT] = {0.30f, 1.00f, 1.50f};                    /* the comb lengths by type */
static const float RV_GAIN[NRT] = {0.16f, 0.62f, 0.60f};                    /* the wet level by type: about the input's */
static const float T_MIN[NRT] = {0.4f, 0.6f, 1.2f}, T_MAX[NRT] = {3.0f, 6.0f, 12.0f};   /* RT60, in seconds, by decay 0..1 */

static uint32_t cap(uint32_t base) { return (base + SPREAD) * 3u / 2u + 2u; }

void fx_init(Fx *f, float sr, int16_t *dl_l, int16_t *dl_r, float *rv)
{
    uint32_t off = 0, k, c;
    uint8_t *z = (uint8_t *)f;
    for (k = 0; k < sizeof *f; k++)
        z[k] = 0;
    f->dl[0] = dl_l;
    f->dl[1] = dl_r;
    f->rv = rv;
    f->sr = sr;
    f->rv_type = -1;
    for (k = 0; k < FX_DL_N; k++)
        dl_l[k] = dl_r[k] = 0;
    for (k = 0; k < FX_RV_N; k++)
        rv[k] = 0.0f;
    for (c = 0; c < 2; c++) {
        for (k = 0; k < NC; k++) { f->coff[c][k] = off; off += cap(COMB[k]); }
        for (k = 0; k < 2; k++) { f->aoff[c][k] = off; off += cap(APL[k]); }
    }
    for (k = 0; k < 3; k++) { f->soff[k] = off; off += SAPL[k] + 2u; }
    /* off <= FX_RV_N (checked by the tests) */
}

static void rv_clear(Fx *f)
{
    uint32_t i;
    for (i = 0; i < FX_RV_N; i++)
        f->rv[i] = 0.0f;
    for (i = 0; i < NC; i++)
        f->clp[0][i] = f->clp[1][i] = 0.0f;
}

static void rv_setup(Fx *f, const FxParams *p)
{
    int t = p->rv_type < 0 ? 0 : p->rv_type >= NRT ? NRT - 1 : p->rv_type;
    float sc = TSCALE[t], sr_k = f->sr / 44100.0f, T;
    int c, k;
    if (t != f->rv_type) {                 /* a new space: new lengths, empty lines */
        rv_clear(f);
        f->rv_type = t;
        for (c = 0; c < 2; c++) {
            uint32_t sp = c ? SPREAD : 0u;
            for (k = 0; k < NC; k++) { f->cl[c][k] = (uint16_t)((float)(COMB[k] + sp) * sc * sr_k); f->ci[c][k] = 0; }
            for (k = 0; k < 2; k++) { f->apl[c][k] = (uint16_t)((float)(APL[k] + sp) * sr_k); f->ai[c][k] = 0; }
        }
        for (k = 0; k < 3; k++) { f->sapl[k] = SAPL[k]; f->si[k] = 0; }
        f->rv_decay_c = -1.0f;
    }
    if (p->rv_decay != f->rv_decay_c || p->rv_tone != f->rv_tone_c) {
        float d = p->rv_decay < 0.0f ? 0.0f : p->rv_decay > 1.0f ? 1.0f : p->rv_decay;
        float tn = p->rv_tone < 0.0f ? 0.0f : p->rv_tone > 1.0f ? 1.0f : p->rv_tone;
        T = T_MIN[t] * fm_exp2f(d * fm_log2f(T_MAX[t] / T_MIN[t]));
        for (c = 0; c < 2; c++)
            for (k = 0; k < NC; k++) {
                float g = fm_exp2f(-9.966f * (float)f->cl[c][k] / (T * f->sr));
                f->cfb[c][k] = g > 0.985f ? 0.985f : g;
            }
        f->damp = 0.05f + 0.80f * (1.0f - tn);
        f->rv_decay_c = p->rv_decay;
        f->rv_tone_c = p->rv_tone;
    }
}

static inline float dl_read(const int16_t *buf, uint32_t w, float delay)
{
    float rp = (float)w - delay;
    int32_t i0;
    float fr;
    if (rp < 0.0f)
        rp += (float)FX_DL_N;
    i0 = (int32_t)rp;
    fr = rp - (float)i0;
    {
        float a = (float)buf[(uint32_t)i0 & (FX_DL_N - 1u)], b = (float)buf[(uint32_t)(i0 + 1) & (FX_DL_N - 1u)];
        return (a + (b - a) * fr) * (1.0f / 32768.0f);
    }
}
static inline int16_t dl_q(float x)
{
    x *= 32767.0f;
    return (int16_t)(x > 32767.0f ? 32767.0f : x < -32767.0f ? -32767.0f : x);
}
static inline float softclip(float x)
{
    float a = fm_fabsf(x);
    if (a <= 0.75f)
        return x;
    a = 0.75f + 0.25f * fm_tanhf((a - 0.75f) * 4.0f);
    return x < 0.0f ? -a : a;
}

void fx_process(Fx *f, const FxParams *p, const float *in, float *l, float *r, uint32_t n)
{
    uint32_t i;
    float dw = p->dl_wet < 0.0f ? 0.0f : p->dl_wet > 1.0f ? 1.0f : p->dl_wet;
    float rw = p->rv_wet < 0.0f ? 0.0f : p->rv_wet > 1.0f ? 1.0f : p->rv_wet;
    float fbk = (p->dl_fb < 0.0f ? 0.0f : p->dl_fb > 1.0f ? 1.0f : p->dl_fb) * 0.92f;
    float ddry = 2.0f * (1.0f - dw) > 1.0f ? 1.0f : 2.0f * (1.0f - dw), rdry = 2.0f * (1.0f - rw) > 1.0f ? 1.0f : 2.0f * (1.0f - rw);
    int ty = p->dl_type < 0 ? 0 : p->dl_type >= NDT ? NDT - 1 : p->dl_type;
    int tm = p->dl_time < 0 ? 0 : p->dl_time >= NDIV ? NDIV - 1 : p->dl_time;
    float target = p->step_samples * (float)fx_div_steps[tm], sr = f->sr;
    int rv_on;
    if (target < 8.0f)
        target = 8.0f;
    while (target > (float)(FX_DL_N - 8u))      /* longer than the line: the next shorter musical value */
        target *= 0.5f;
    if (f->dsm < 1.0f)
        f->dsm = target;
    /* the reverb sleeps when it has been dry for a while (its tail is gone by then) */
    if (rw < 0.001f) {
        f->rv_idle += n;
        rv_on = f->rv_idle < (uint32_t)(sr * 6.0f);
        if (!rv_on && !f->idle_clear) {
            rv_clear(f);
            f->idle_clear = 1;
        }
    } else {
        f->rv_idle = 0;
        f->idle_clear = 0;
        rv_on = 1;
    }
    if (rv_on)
        rv_setup(f, p);
    for (i = 0; i < n; i++) {
        float x = in[i], dL, dR, wl, wr, sl, sr_, m;
        f->dsm += (target - f->dsm) * 0.0008f;
        {
            float t = f->dsm, tR = f->dsm;
            if (ty == DT_ECHO) {
                f->lfo += 0.6f / sr;
                if (f->lfo >= 1.0f) f->lfo -= 1.0f;
                t += 0.0007f * sr * fm_sin_turns(f->lfo);
            } else if (ty == DT_DUCK) {                 /* one loop, a second tap 11 ms later: width without a second rhythm */
                tR = f->dsm + 0.011f * sr;
                if (tR > (float)(FX_DL_N - 4u)) tR = (float)(FX_DL_N - 4u);
            }
            if (t < 2.0f) t = 2.0f;
            dL = dl_read(f->dl[0], f->w, t);
            dR = ty == DT_PINGPONG ? dl_read(f->dl[1], f->w, tR) : ty == DT_DUCK ? dl_read(f->dl[0], f->w, tR) : dL;
        }
        {
            float inL, inR = 0.0f;
            if (ty == DT_PINGPONG) {
                inL = x + fbk * dR;
                inR = fbk * dL;
            } else if (ty == DT_ECHO) {
                f->fbs[0] += 0.40f * (dL - f->fbs[0]);          /* each repeat a little darker and rounder */
                inL = x + fbk * fm_tanhf(f->fbs[0] * 1.3f) * (1.0f / 1.3f);
            } else {
                inL = x + fbk * dL;
            }
            f->dl[0][f->w] = dl_q(inL);
            f->dl[1][f->w] = dl_q(inR);
        }
        f->w = (f->w + 1u) & (FX_DL_N - 1u);
        wl = dL;
        wr = dR;
        if (ty == DT_DUCK) {                    /* the repeats step back while the voice plays and return as it dies away */
            float a = fm_fabsf(x), g;
            f->env += (a - f->env) * (a > f->env ? 0.01f : 0.0003f);
            g = 1.0f - 5.0f * f->env;
            g = g < 0.12f ? 0.12f : g;
            wl *= g;
            wr *= g;
        }
        sl = x * ddry + wl * dw;
        sr_ = x * ddry + wr * dw;
        if (rv_on) {
            float inp = (sl + sr_) * 0.5f * 0.20f, accl = 0.0f, accr = 0.0f;
            int k, c;
            if (f->rv_type == RT_SPRING) {                    /* a chain of allpasses first: the dispersive "drip" */
                for (k = 0; k < 3; k++) {
                    float *b = f->rv + f->soff[k], bo = b[f->si[k]];
                    float o = -inp + bo;
                    b[f->si[k]] = inp + bo * 0.62f;
                    if (++f->si[k] >= f->sapl[k]) f->si[k] = 0;
                    inp = o;
                }
            }
            for (c = 0; c < 2; c++) {
                float acc = 0.0f;
                for (k = 0; k < NC; k++) {
                    float *b = f->rv + f->coff[c][k], o = b[f->ci[c][k]];
                    f->clp[c][k] = o * (1.0f - f->damp) + f->clp[c][k] * f->damp;
                    b[f->ci[c][k]] = inp + f->clp[c][k] * f->cfb[c][k];
                    if (++f->ci[c][k] >= f->cl[c][k]) f->ci[c][k] = 0;
                    acc += o;
                }
                for (k = 0; k < 2; k++) {
                    float *b = f->rv + f->aoff[c][k], bo = b[f->ai[c][k]];
                    float o = -acc + bo;
                    b[f->ai[c][k]] = acc + bo * 0.5f;
                    if (++f->ai[c][k] >= f->apl[c][k]) f->ai[c][k] = 0;
                    acc = o;
                }
                if (c == 0) accl = acc; else accr = acc;
            }
            m = rw;
            sl = sl * rdry + accl * m * RV_GAIN[f->rv_type];
            sr_ = sr_ * rdry + accr * m * RV_GAIN[f->rv_type];
        } else {
            sl *= rdry;
            sr_ *= rdry;
        }
        l[i] = softclip(sl);
        r[i] = softclip(sr_);
    }
}
