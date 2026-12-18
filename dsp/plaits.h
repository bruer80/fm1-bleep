/* BLEEP FM1: sound engines adapted from Mutable Instruments Plaits.
 *
 * Plaits is Copyright 2016 Emilie Gillet, released under the MIT licence (github.com/pichenettes/eurorack).
 * This is a C rewrite of seven of its engines for a single voice, single precision and no libm: the
 * virtual analog engine (variant with the sync'ed square and the notched saw), waveshaping, modal
 * resonator, string, analog bass drum, the 808 hi-hat and the wavetable engine. The algorithms, constants
 * and lookup tables are Plaits's; the plumbing is ours. See LICENSE-PLAITS.txt for the licence text. */
#pragma once
#include <stdint.h>

enum { PE_VA, PE_WS, PE_MODAL, PE_STRING, PE_KICK, PE_WAVE, PE_HAT, PE_COUNT };
extern const char *const pl_engine_name[PE_COUNT];

#define PL_MAX_BLOCK 64
#define PL_MODES 16
#define PL_STRING_N 1024

typedef struct { float g, r, h, s1, s2; } PlSvf;
typedef struct { float buf[PL_STRING_N]; int wp; } PlDelay;
typedef struct { float buf[PL_STRING_N / 4]; int wp; } PlDelayS;

typedef struct {
    float sr, hz;                                       /* hz: 440 / sr, the frequency of A4 in cycles per sample */
    uint32_t rng;
    int trig;                                           /* a trigger waiting for the next render */
    /* virtual analog */
    float sy_m, sy_s, sy_next, sy_prev_pw, sy_mf, sy_sf, sy_pw;  int sy_high;
    float sw_ph, sw_next, sw_prev_pw, sw_f, sw_pw, sw_shape;     int sw_high;
    float va_sqg, va_sawg;
    /* waveshaping */
    float ws_ph, ws_next, ws_f, ws_pw, ws_shape, ws_gain;        int ws_high;
    /* modal and string */
    PlSvf mx_exc;
    float mx_s1[PL_MODES], mx_s2[PL_MODES], mx_harm;
    PlSvf st_exc, st_damp;
    PlDelay st_line;
    PlDelayS st_stretch;
    float st_delay, st_dcx, st_dcy, st_noise, st_bridge, st_out0, st_out1, st_src;
    int st_remaining;
    /* drums */
    PlSvf kd_res;
    int kd_pulse_n, kd_fm_n;
    float kd_pulse, kd_height, kd_plp, kd_fmlp, kd_retrig, kd_lp, kd_tone;
    uint32_t hh_ph[6];
    PlSvf hh_col, hh_hpf;
    float hh_env, hh_clk, hh_smp;
    /* wavetable */
    float wt_ph, wt_xlp, wt_ylp, wt_zlp, wt_xpre, wt_ypre, wt_zpre, wt_px, wt_py, wt_pz, wt_pf, wt_dlp, wt_dprev;
} Plaits;

void pl_init(Plaits *p, float sr);                      /* everything silent, the generators at rest */
void pl_reset(Plaits *p);                               /* the same, but keeps sr and the random state */
void pl_trigger(Plaits *p);                             /* the next render starts a new note (oscillators restart) */
/* note: a MIDI note (fractional); harm, timb, morph: the three Plaits knobs, 0..1; accent: 0..1.
   Writes n <= PL_MAX_BLOCK samples at about unit level (the caller scales). */
void pl_render(Plaits *p, int engine, float note, float harm, float timb, float morph, float accent, float *out, int n);
