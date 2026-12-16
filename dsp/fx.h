/* BLEEP FM1: the effects after the voice: a tempo-synced delay (mono, stereo, ping pong, echo), then a reverb
 * (spring, hall, big hall). The buffers belong to the app (the device's pool RAM): see FX_DL_N and FX_RV_N. */
#pragma once
#include <stdint.h>

#define FX_DL_N 32768u                  /* samples per delay line, int16: 64 KB each (0.74 s at 44.1 kHz) */
#define FX_RV_N 27900u                  /* floats for the reverb's lines (112 KB) */

enum { DT_MONO, DT_DUCK, DT_PINGPONG, DT_ECHO, NDT };
enum { RT_SPRING, RT_HALL, RT_BIGHALL, NRT };
#define NDIV 6                          /* delay times: 1/16, 1/8, 3/16, 1/4, 3/8, 1/2 */
extern const char *const fx_dtype_name[NDT];
extern const char *const fx_rtype_name[NRT];
extern const char *const fx_div_name[NDIV];
extern const uint8_t fx_div_steps[NDIV];     /* in sixteenths: 1 2 3 4 6 8 */

typedef struct {
    float dl_wet, dl_fb, rv_wet, rv_decay, rv_tone;
    int dl_type, dl_time, rv_type;
    float step_samples;                  /* one sixteenth, in samples (follows the tempo or the external clock) */
} FxParams;

typedef struct {
    int16_t *dl[2];                      /* FX_DL_N each */
    float *rv;                           /* FX_RV_N */
    float sr;
    uint32_t w;                          /* the delay lines' write position */
    float dsm, fbs[2], lfo, env;             /* the smoothed delay time, the echo's feedback filter, its wobble */
    int rv_type, rv_ready;
    float rv_decay_c, rv_tone_c;         /* what the feedback gains were computed for */
    uint32_t rv_idle;
    int idle_clear;
    uint16_t cl[2][6], apl[2][2], sapl[3];            /* the line lengths now */
    uint32_t coff[2][6], aoff[2][2], soff[3];         /* where each line starts in rv */
    uint16_t ci[2][6], ai[2][2], si[3];               /* the positions */
    float cfb[2][6], clp[2][6], damp;
} Fx;

void fx_init(Fx *f, float sr, int16_t *dl_l, int16_t *dl_r, float *rv);
/* in: the mono voice; l, r: the stereo result. All of them n samples. */
void fx_process(Fx *f, const FxParams *p, const float *in, float *l, float *r, uint32_t n);
