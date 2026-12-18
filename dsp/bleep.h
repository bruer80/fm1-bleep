/* BLEEP FM1: a bleep machine for the M-VAVE FM-1.
 * The engine: a random step sequencer (1-16 steps), a voice built on seven Plaits engines (dsp/plaits.c)
 * with a low-pass filter, and one assignable LFO. No libm, no double: it runs unchanged on the device, in the host
 * simulator and in the native test (tests/test_engine.c). */
#pragma once
#include <stdint.h>
#include "plaits.h"

#define BL_STEPS 16
#define BL_NPRESETS PE_COUNT       /* the PRESET encoder picks the engine: one preset per engine */
#define BL_LANES 6                      /* knob movements the box can remember at once */
#define BL_MAGIC 0x424C5039u            /* "BLP9": the project record; another magic loads nothing */

/* every parameter, in the order the project stores them: a new one goes at the end */
enum {
    P_ENGINE, P_HARM, P_TIMBRE, P_MORPH,                /* the engine and its three Plaits knobs */
    P_ADEC, P_MDEC, P_PENV, P_PDEC,                    /* the envelopes */
    P_CUTOFF, P_RESO, P_FENV, P_LEVEL,                 /* the filter and the output */
    P_LFO_RATE, P_LFO_DEPTH, P_LFO_SHAPE, P_LFO_TARGET,
    P_STEPS, P_TEMPO, P_DENSITY, P_TRIGMODE,           /* the sequencer; P_TRIGMODE is unused (the scope decides) */
    P_ROOT, P_SCALE, P_RANGE, P_CLOCK,
    P_TENV, P_OCT, P_MIDICH,                          /* P_TENV: how far the mod envelope opens TIMBRE. P_MIDICH: 0 = notes in are ignored, 1..16 = that channel */
    P_LFO_SYNC,                                        /* 0 = the LFO runs free, 1 = it is locked to the step clock */
    P_MENV,                                            /* how far the mod envelope opens MORPH */
    P_SUB, P_DRIVE,                                    /* a sine one octave down; the output drive */
    P_DL_WET, P_DL_TYPE, P_DL_TIME, P_DL_FB,           /* the delay (dsp/fx.c) */
    P_RV_WET, P_RV_TYPE, P_RV_DECAY, P_RV_TONE,        /* the reverb */
    P_COUNT
};
enum { LT_CUTOFF, LT_RESO, LT_TIMBRE, LT_MORPH, LT_HARM, LT_DRIVE, LT_PITCH, LT_DECAY, LT_LEVEL, NLT };
enum { LS_SINE, LS_TRI, LS_SAW, LS_SQUARE, LS_SH, NLS };
enum { CLK_INT, CLK_EXT };
enum { RND_ALL, RND_NOTES, RND_TRIGS };
/* the groups a random draw may touch (BleepProject.scope): the sequence, the scale and the sound */
enum {
    RG_TRIG = 1 << 0, RG_NOTE = 1 << 1, RG_SCALE = 1 << 2,                  /* triggers, notes, root and scale */
    RG_OSCR = 1 << 3, RG_OSCI = 1 << 4,                                     /* HARMONICS; TIMBRE, MORPH and their envelopes */
    RG_DEC = 1 << 5, RG_PENV = 1 << 6,                                      /* amp and mod decay, the pitch drop */
    RG_RESO = 1 << 7, RG_FENV = 1 << 8,                                     /* the filter's resonance and envelope */
    RG_LFO = 1 << 9,                                                        /* the LFO's rate, shape and destination */
    RG_ALL = (1 << 10) - 1
};                /* what bleep_randomize draws */
#define NSCALES 8

typedef struct {
    const char *name;                                  /* up to 10 characters: it is drawn in a small cell */
    float lo, hi, def;
    uint8_t discrete;                                  /* a whole number: a knob detent is one step */
} BleepParam;
extern const BleepParam bleep_params[P_COUNT];
extern const char *const bleep_scale_name[NSCALES];
extern const char *const bleep_target_name[NLT];
extern const char *const bleep_shape_name[NLS];
extern const char *const bleep_note_name[12];

/* deg: a scale degree, folded into the range when played. dec, cut: the step's offsets from the global decay and cutoff
   (hundredths of the parameter, -50..50); soft: how much quieter than full the step is (0..90, 0 = full): all zero
   is a plain step */
typedef struct { int8_t deg; uint8_t trig; int8_t dec, cut; uint8_t soft; } BleepStep;
enum { SL_DECAY, SL_CUTOFF, SL_VELOCITY, SL_NOTE, NSL };          /* what a held step lets you edit */

typedef struct {                                       /* what SAVE keeps: no pointers, no padding surprises */
    uint32_t magic;
    uint32_t scope;                                    /* RG_*: what a random draw touches */
    float p[P_COUNT];
    BleepStep step[BL_STEPS];
    int8_t lane_id[BL_LANES];                          /* the recorded knob movements: which parameter (-1 = free)... */
    uint8_t lane_v[BL_LANES][BL_STEPS];                /* ...and its value at each step, 0..255 across the parameter's range */
} BleepProject;

typedef struct {
    BleepProject project;
    float sr;
    uint32_t rng;
    /* transport */
    int playing, pos;                                  /* pos: the step last played, -1 before the first */
    float step_acc, step_len;                          /* internal clock, in samples */
    uint32_t tick_phase, clk_pending;                  /* external clock: ticks (24 per quarter), 6 to a step */
    float ext_tick_len;                                /* samples per external tick, smoothed (the synced LFO) */
    uint32_t win_ticks, win_samples;                   /* the tempo readout: a window of 96 ticks (4 beats) */
    float ext_bpm;                                     /* its result, 0 until the first window is full */
    uint32_t since_tick;                               /* samples since the last external tick */
    int clk_port;                                      /* the port the clock is taken from, -1 none yet */
    uint32_t clk_idle;                                 /* samples since that port sent a tick */
    uint32_t steps_played;                             /* a counter for the UI and the tests */
    /* voice */
    Plaits pl;                                         /* the sound engines (dsp/plaits.c) */
    int active, attacking;
    float note_pos, note_tgt;                          /* the voice's pitch in MIDI notes (note_tgt: the same, kept for the tests) */
    float base_hz, phs, a_env, m_env, p_env, a_coef, m_coef, p_coef;
    float c1, c2, ic1, ic2, g, a1, a2, a3, k;          /* the filter's coefficients and states */
    /* lfo */
    float lk_dec, lk_cut, lk_lvl, lk_idx;               /* the playing step's locks: decay and cutoff offsets, level, accent */
    float lfo_ph, lfo_val, lfo_sh;
    uint32_t ctl;                                      /* the control-rate counter */
    int rec, lane_rr;                                  /* knob recording armed; the lane to give up when all are used */
    uint32_t lane_touched;                             /* lanes being written in this recording pass */
    float out_lvl;                                     /* the level the voice is playing at (LFO may move it) */
    float f0, note_eff, e_harm, e_timb, e_morph, e_drv;      /* held between the control ticks: the sub's pitch, the engine's inputs */
} Bleep;

void bleep_init(Bleep *b, float sr);
void bleep_seed(Bleep *b, uint32_t seed);
void bleep_set(Bleep *b, int id, float v);             /* clamped, and rounded when the parameter is discrete */
void bleep_preset(Bleep *b, int i);                    /* the voice's parameters only: the sequence stays */
const char *bleep_preset_name(int i);
void bleep_randomize(Bleep *b, int what);
void bleep_randomize_scope(Bleep *b, uint32_t groups); /* a new draw of the groups: sequence, scale, sound */
void bleep_nudge_scope(Bleep *b, uint32_t groups);     /* a small move: steps mutate, sound parameters shift a little */
float bleep_step_samples(const Bleep *b);              /* one sixteenth in samples: the tempo, or the external clock */
float bleep_lfo_cycle(float rate);                     /* synced LFO: the cycle length in steps for the rate parameter */
void bleep_mutate(Bleep *b);                           /* one or two steps changed, the rest kept */
void bleep_toggle_trig(Bleep *b, int step);
void bleep_step_edit(Bleep *b, int step, int which, int detents);   /* SL_*: one step's decay, cutoff, velocity or note */
int bleep_step_value(const Bleep *b, int step, int which);          /* decay and cutoff offsets, velocity 10..100, MIDI note */
void bleep_clear_locks(Bleep *b);                                   /* every step back to a plain one */
void bleep_rec(Bleep *b, int on);                      /* arm or disarm the recording of knob movements */
void bleep_motion_touch(Bleep *b, int id);             /* parameter id was just moved by hand: recorded when armed and playing */
void bleep_motion_clear(Bleep *b);                     /* forget every recorded movement (and disarm) */
int bleep_motion_lane(const Bleep *b, int id);         /* the lane that moves a parameter, -1 if none */
int bleep_motion_ok(int id);                           /* can this parameter be recorded (the continuous sound ones) */
void bleep_all_trigs(Bleep *b, int on);                /* every step on, or every step off */
int bleep_note(const Bleep *b, int step);              /* the MIDI note a step plays now (scale, root, range, octave) */
void bleep_start(Bleep *b);
void bleep_stop(Bleep *b);
void bleep_panic(Bleep *b);                            /* stop, and silence the voice at once */
void bleep_trigger(Bleep *b, int midi_note);           /* the voice, played by hand or by MIDI */
void bleep_midi(Bleep *b, uint8_t status, uint8_t d1, uint8_t d2, int port);
float bleep_ext_bpm(const Bleep *b);                   /* the external clock's tempo, 0 if none yet */
int bleep_ext_alive(const Bleep *b);                   /* an external clock is arriving */
void bleep_process(Bleep *b, float *mono, uint32_t n); /* n samples, mono, about -1..1 */
int bleep_project_valid(const BleepProject *p);
void bleep_load(Bleep *b, const BleepProject *p);
void bleep_save(const Bleep *b, BleepProject *p);
