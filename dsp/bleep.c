/* BLEEP FM1: the engine. See bleep.h. */
#include "bleep.h"
#include "fastmath.h"
#include "plaits.h"

#define CTL_N 16u                       /* samples between control updates (modulation, filter coefficients) */
#define ROOT_BIAS 0.25f                 /* the chance a random step lands on the root: the line keeps a home */

const BleepParam bleep_params[P_COUNT] = {
    /* name        lo     hi   def  discrete */
    {"ENGINE",     0.0f,  6.0f,  0.0f, 1},
    {"HARMONICS",  0.0f,  1.0f, 0.50f, 0},
    {"TIMBRE",     0.0f,  1.0f, 0.45f, 0},
    {"MORPH",      0.0f,  1.0f, 0.55f, 0},
    {"AMP DECAY",  0.0f,  1.0f, 0.42f, 0},
    {"MOD DECAY",  0.0f,  1.0f, 0.14f, 0},
    {"PITCH ENV",  0.0f,  1.0f, 0.30f, 0},
    {"PITCH DEC",  0.0f,  1.0f, 0.12f, 0},
    {"CUTOFF",     0.0f,  1.0f, 0.62f, 0},
    {"RESONANCE",  0.0f,  1.0f, 0.35f, 0},
    {"FILT ENV",   0.0f,  1.0f, 0.45f, 0},
    {"LEVEL",      0.0f,  1.0f, 0.70f, 0},
    {"LFO RATE",   0.0f,  1.0f, 0.30f, 0},
    {"LFO DEPTH",  0.0f,  1.0f, 0.00f, 0},
    {"LFO SHAPE",  0.0f,  4.0f,  0.0f, 1},
    {"LFO DEST",   0.0f,  8.0f,  0.0f, 1},
    {"STEPS",      1.0f, 16.0f, 16.0f, 1},
    {"TEMPO",     40.0f, 240.0f, 128.0f, 1},
    {"DENSITY",    0.0f,  1.0f, 0.60f, 0},
    {"(UNUSED)",   0.0f,  1.0f,  0.0f, 1},                   /* was RANDOM/MANUAL: the black key TRIG decides now; the slot keeps the file format */
    {"ROOT",       0.0f, 11.0f,  0.0f, 1},
    {"SCALE",      0.0f,  7.0f,  2.0f, 1},
    {"RANGE",      1.0f,  4.0f,  2.0f, 1},
    {"CLOCK",      0.0f,  1.0f,  0.0f, 1},
    {"TIMBRE ENV", 0.0f,  1.0f,  0.0f, 0},
    {"OCTAVE",    -2.0f,  2.0f,  0.0f, 1},
    {"MIDI CH",    0.0f, 16.0f,  0.0f, 1},
    {"LFO SYNC",   0.0f,  1.0f,  0.0f, 1},
    {"MORPH ENV",  0.0f,  1.0f,  0.0f, 0},
    {"SUB",        0.0f,  1.0f,  0.0f, 0},
    {"DRIVE",      0.0f,  1.0f,  0.5f, 0},
    {"DLY WET",    0.0f,  1.0f,  0.0f, 0},
    {"DLY TYPE",   0.0f,  3.0f,  2.0f, 1},
    {"DLY TIME",   0.0f,  5.0f,  2.0f, 1},
    {"DLY FDBK",   0.0f,  1.0f,  0.40f, 0},
    {"REV WET",    0.0f,  1.0f,  0.0f, 0},
    {"REV DEPTH",  0.0f,  2.0f,  1.0f, 1},
    {"REV DECAY",  0.0f,  1.0f,  0.50f, 0},
    {"REV TONE",   0.0f,  1.0f,  0.60f, 0},
};

const char *const bleep_scale_name[NSCALES] = {"CHROMATIC", "MAJOR", "MINOR", "PENT MIN", "PENT MAJ", "PHRYGIAN",
                                               "HARM MIN", "WHOLE"};
const char *const bleep_target_name[NLT] = {"CUTOFF", "RESO", "TIMBRE", "MORPH", "HARMONICS", "DRIVE", "PITCH",
                                            "DECAY", "LEVEL"};
const char *const bleep_shape_name[NLS] = {"SINE", "TRIANGLE", "SAW", "SQUARE", "S&H"};
const char *const bleep_note_name[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
static const uint8_t SC_LEN[NSCALES] = {12, 7, 7, 5, 5, 7, 7, 6};
static const uint8_t SC[NSCALES][12] = {
    {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11},
    {0, 2, 4, 5, 7, 9, 11},
    {0, 2, 3, 5, 7, 8, 10},
    {0, 3, 5, 7, 10},
    {0, 2, 4, 7, 9},
    {0, 1, 3, 5, 7, 8, 10},
    {0, 2, 3, 5, 7, 8, 11},
    {0, 2, 4, 6, 8, 10},
};

/* the presets: one per Plaits engine, in the order of the engine enum. Parameters P_ENGINE .. P_LFO_TARGET in order,
   then the envelopes' reach on TIMBRE and MORPH */
typedef struct { const char *name; float v[16]; float tenv, menv; } Preset;
static const Preset PRESETS[BL_NPRESETS] = {
    /*      engine  harm   timb   morph  adec   mdec   penv   pdec   cut    reso   fenv   level  lrate ld ls lt */
    {"ANALOG",   {0, .50f, .45f, .55f, .42f, .14f, .30f, .12f, .62f, .35f, .45f, .70f, .30f, 0, 0, 0}, 0.00f, 0.00f},
    {"WAVESHAPER", {1, .50f, .35f, .35f, .42f, .20f, .20f, .12f, .70f, .25f, .35f, .65f, .30f, 0, 0, 0}, 0.45f, 0.00f},
    {"MODAL",    {2, .30f, .55f, .45f, .55f, .20f, .00f, .12f, .80f, .15f, .15f, .60f, .30f, 0, 0, 0}, 0.00f, 0.00f},
    {"STRING",   {3, .10f, .55f, .50f, .60f, .20f, .00f, .12f, .80f, .15f, .15f, .65f, .30f, 0, 0, 0}, 0.00f, 0.00f},
    {"KICK",     {4, .30f, .35f, .45f, .40f, .20f, .00f, .12f, .95f, .10f, .00f, .75f, .30f, 0, 0, 0}, 0.00f, 0.00f},
    {"WAVETABLE", {5, .20f, .30f, .30f, .42f, .20f, .15f, .12f, .70f, .25f, .35f, .65f, .30f, 0, 0, 0}, 0.40f, 0.00f},
    {"HI-HAT",   {6, .50f, .60f, .30f, .30f, .20f, .00f, .12f, 1.00f, .10f, .00f, .65f, .30f, 0, 0, 0}, 0.00f, 0.00f},
};

/* ------------------------------------------------------------------ small things --- */
static uint32_t rnd(Bleep *b)
{
    uint32_t x = b->rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    b->rng = x;
    return x;
}
static float rnd01(Bleep *b) { return (float)(rnd(b) >> 8) * (1.0f / 16777216.0f); }
static int rndi(Bleep *b, int n) { return n <= 1 ? 0 : (int)((rnd(b) >> 8) % (uint32_t)n); }
static float pclamp(int id, float v)
{
    const BleepParam *q = &bleep_params[id];
    return v < q->lo ? q->lo : v > q->hi ? q->hi : v;
}
static int nsteps(const Bleep *b) { return (int)b->project.p[P_STEPS]; }
static int deg_total(const Bleep *b) { return (int)SC_LEN[(int)b->project.p[P_SCALE]] * (int)b->project.p[P_RANGE]; }

void bleep_seed(Bleep *b, uint32_t seed) { b->rng = seed ? seed : 0x9E3779B9u; }

void bleep_set(Bleep *b, int id, float v)
{
    if (id < 0 || id >= P_COUNT)
        return;
    if (!(v == v))                       /* NaN */
        return;
    if (bleep_params[id].discrete)
        v = fm_floorf(v + 0.5f);
    b->project.p[id] = pclamp(id, v);
    if (id == P_STEPS && b->pos >= nsteps(b))
        b->pos = nsteps(b) - 1;
}

void bleep_preset(Bleep *b, int i)
{
    int k;
    if (i < 0 || i >= BL_NPRESETS)
        return;
    for (k = 0; k < 16; k++)
        b->project.p[k] = pclamp(k, PRESETS[i].v[k]);
    b->project.p[P_TENV] = PRESETS[i].tenv;
    b->project.p[P_MENV] = PRESETS[i].menv;
    b->project.p[P_SUB] = 0.0f;
    b->project.p[P_DRIVE] = 0.5f;
}
const char *bleep_preset_name(int i) { return i >= 0 && i < BL_NPRESETS ? PRESETS[i].name : ""; }

/* ---------------------------------------------------------------------- sequence --- */
int bleep_note(const Bleep *b, int step)
{
    int n = (int)SC_LEN[(int)b->project.p[P_SCALE]], total = deg_total(b), d, note;
    if (step < 0 || step >= BL_STEPS)
        return 60;
    d = b->project.step[step].deg % total;
    if (d < 0)
        d += total;
    note = 60 + (int)b->project.p[P_ROOT] + 12 * (int)b->project.p[P_OCT] + 12 * (d / n) +
           (int)SC[(int)b->project.p[P_SCALE]][d % n];
    return note < 0 ? 0 : note > 127 ? 127 : note;
}

static void draw_trigs(Bleep *b)
{
    int s, n = nsteps(b), any = 0;
    float dens = b->project.p[P_DENSITY];
    for (s = 0; s < BL_STEPS; s++)
        b->project.step[s].trig = rnd01(b) < dens ? 1u : 0u;
    for (s = 0; s < n; s++)
        any |= b->project.step[s].trig;
    if (!any)                            /* never a silent sequence out of a random draw */
        b->project.step[rndi(b, n)].trig = 1u;
}

static void draw_notes(Bleep *b)
{
    int s, total = deg_total(b);
    for (s = 0; s < BL_STEPS; s++)
        b->project.step[s].deg = (int8_t)(rnd01(b) < ROOT_BIAS ? 0 : rndi(b, total));
}

void bleep_randomize(Bleep *b, int what)
{
    if (what != RND_TRIGS)
        draw_notes(b);
    if (what != RND_NOTES)
        draw_trigs(b);
}

void bleep_mutate(Bleep *b)
{
    int count = 1 + (int)(rnd(b) & 1u), k, n = nsteps(b), total = deg_total(b);
    for (k = 0; k < count; k++) {
        int s = rndi(b, n);
        if (rnd01(b) < 0.7f) {
            int d = b->project.step[s].deg + rndi(b, 7) - 3;
            d %= total;
            if (d < 0)
                d += total;
            b->project.step[s].deg = (int8_t)d;
        } else {
            int t, any = 0;
            b->project.step[s].trig ^= 1u;
            for (t = 0; t < n; t++)
                any |= b->project.step[t].trig;
            if (!any)
                b->project.step[s].trig = 1u;
        }
    }
}

/* ------------------------------------------------------------------ sound draws --- */
static float rndr(Bleep *b, float lo, float hi) { return lo + (hi - lo) * rnd01(b); }
static void setp(Bleep *b, int id, float v) { b->project.p[id] = pclamp(id, v); }
static void nudge(Bleep *b, int id, float amount) { setp(b, id, b->project.p[id] + (rnd01(b) * 2.0f - 1.0f) * amount); }

void bleep_randomize_scope(Bleep *b, uint32_t g)
{
    uint32_t seq = g & (RG_TRIG | RG_NOTE);
    if (seq == (RG_TRIG | RG_NOTE))
        bleep_randomize(b, RND_ALL);
    else if (seq == RG_TRIG)
        bleep_randomize(b, RND_TRIGS);
    else if (seq == RG_NOTE)
        bleep_randomize(b, RND_NOTES);
    if (g & RG_SCALE) {
        setp(b, P_ROOT, (float)rndi(b, 12));
        setp(b, P_SCALE, (float)rndi(b, NSCALES));
    }
    if (g & RG_OSCR) {
        setp(b, P_HARM, rndr(b, 0.10f, 0.90f));
    }
    if (g & RG_OSCI) {
        setp(b, P_TIMBRE, rndr(b, 0.15f, 0.85f));
        setp(b, P_MORPH, rndr(b, 0.15f, 0.85f));
        setp(b, P_TENV, rndr(b, 0.00f, 0.50f));
        setp(b, P_MENV, rndr(b, 0.00f, 0.40f));
    }
    if (g & RG_DEC) {
        setp(b, P_ADEC, rndr(b, 0.25f, 0.60f));
        setp(b, P_MDEC, rndr(b, 0.10f, 0.40f));
    }
    if (g & RG_PENV) {
        setp(b, P_PENV, rndr(b, 0.00f, 0.50f));
        setp(b, P_PDEC, rndr(b, 0.05f, 0.30f));
    }
    if (g & RG_RESO)
        setp(b, P_RESO, rndr(b, 0.10f, 0.70f));
    if (g & RG_FENV)
        setp(b, P_FENV, rndr(b, 0.10f, 0.70f));
    if (g & RG_LFO) {
        setp(b, P_LFO_RATE, rndr(b, 0.10f, 0.70f));
        setp(b, P_LFO_SHAPE, (float)rndi(b, NLS));
        setp(b, P_LFO_TARGET, (float)rndi(b, NLT));
        if (b->project.p[P_LFO_DEPTH] < 0.05f)         /* a draw that cannot be heard is no draw */
            setp(b, P_LFO_DEPTH, 0.4f);
    }
}

void bleep_nudge_scope(Bleep *b, uint32_t g)
{
    if (g & (RG_TRIG | RG_NOTE))
        bleep_mutate(b);
    if (g & RG_OSCR) {
        nudge(b, P_HARM, 0.12f);
    }
    if (g & RG_OSCI) {
        nudge(b, P_TIMBRE, 0.10f);
        nudge(b, P_MORPH, 0.10f);
        nudge(b, P_TENV, 0.08f);
        nudge(b, P_MENV, 0.08f);
    }
    if (g & RG_DEC) {
        nudge(b, P_ADEC, 0.10f);
        nudge(b, P_MDEC, 0.10f);
    }
    if (g & RG_PENV) {
        nudge(b, P_PENV, 0.10f);
        nudge(b, P_PDEC, 0.06f);
    }
    if (g & RG_RESO)
        nudge(b, P_RESO, 0.10f);
    if (g & RG_FENV)
        nudge(b, P_FENV, 0.10f);
    if (g & RG_LFO) {
        nudge(b, P_LFO_RATE, 0.10f);
        if (rnd01(b) < 0.3f)
            setp(b, P_LFO_TARGET, (float)rndi(b, NLT));
    }
}

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

void bleep_step_edit(Bleep *b, int step, int which, int detents)
{
    BleepStep *st;
    if (step < 0 || step >= BL_STEPS || detents == 0)
        return;
    st = &b->project.step[step];
    switch (which) {
    case SL_DECAY: st->dec = (int8_t)clampi(st->dec + 2 * detents, -50, 50); break;
    case SL_CUTOFF: st->cut = (int8_t)clampi(st->cut + 2 * detents, -50, 50); break;
    case SL_VELOCITY: st->soft = (uint8_t)clampi((int)st->soft - 5 * detents, 0, 90); break;
    case SL_NOTE: st->deg = (int8_t)clampi((int)st->deg + detents, 0, deg_total(b) - 1); break;
    default: break;
    }
}

int bleep_step_value(const Bleep *b, int step, int which)
{
    const BleepStep *st;
    if (step < 0 || step >= BL_STEPS)
        return 0;
    st = &b->project.step[step];
    switch (which) {
    case SL_DECAY: return st->dec;
    case SL_CUTOFF: return st->cut;
    case SL_VELOCITY: return 100 - (int)st->soft;
    default: return bleep_note(b, step);
    }
}

void bleep_clear_locks(Bleep *b)
{
    int s;
    for (s = 0; s < BL_STEPS; s++)
        b->project.step[s].dec = b->project.step[s].cut = b->project.step[s].soft = 0;
}

void bleep_toggle_trig(Bleep *b, int step)
{
    if (step >= 0 && step < BL_STEPS)
        b->project.step[step].trig ^= 1u;
}
void bleep_all_trigs(Bleep *b, int on)
{
    int s;
    for (s = 0; s < BL_STEPS; s++)
        b->project.step[s].trig = on ? 1u : 0u;
}

/* ------------------------------------------------------------------------ voice --- */
static void voice_update(Bleep *b);

static void voice_on(Bleep *b, int note, const BleepStep *st)
{
    b->lk_dec = st ? 0.01f * (float)st->dec : 0.0f;
    b->lk_cut = st ? 0.01f * (float)st->cut : 0.0f;
    b->lk_lvl = st ? 0.01f * (float)(100 - st->soft) : 1.0f;
    b->lk_idx = 0.2f + 0.8f * b->lk_lvl;          /* Plaits's accent: a softer step is a little duller and rounder too */
    b->note_pos = b->note_tgt = (float)note;
    if (!b->active)
        pl_reset(&b->pl);                          /* nothing left ringing in a resonator or a string: a clean start */
    pl_trigger(&b->pl);                            /* the oscillators restart: the same attack every time */
    b->phs = 0.0f;
    b->a_env = 0.0f;
    b->attacking = 1;
    b->m_env = 1.0f;
    b->p_env = 1.0f;
    b->active = 1;
    voice_update(b);
}

void bleep_trigger(Bleep *b, int midi_note) { voice_on(b, midi_note < 0 ? 0 : midi_note > 127 ? 127 : midi_note, 0); }

/* ------------------------------------------------------------------ recorded knob movements --- */
int bleep_motion_ok(int id) { return id >= 0 && id < P_COUNT && !bleep_params[id].discrete && id != P_DENSITY; }
int bleep_motion_lane(const Bleep *b, int id)
{
    int l;
    for (l = 0; l < BL_LANES; l++)
        if (b->project.lane_id[l] == id)
            return l;
    return -1;
}
static uint8_t motion_q8(const Bleep *b, int id)
{
    const BleepParam *q = &bleep_params[id];
    float n = (b->project.p[id] - q->lo) / (q->hi - q->lo);
    int k = (int)(n * 255.0f + 0.5f);
    return (uint8_t)(k < 0 ? 0 : k > 255 ? 255 : k);
}
static float motion_val(const Bleep *b, int l, int s)
{
    const BleepParam *q = &bleep_params[b->project.lane_id[l]];
    return q->lo + (q->hi - q->lo) * ((float)b->project.lane_v[l][s] * (1.0f / 255.0f));
}
void bleep_rec(Bleep *b, int on)
{
    b->rec = on ? 1 : 0;
    if (!on)
        b->lane_touched = 0;
}
void bleep_motion_clear(Bleep *b)
{
    int l, s;
    for (l = 0; l < BL_LANES; l++) {
        b->project.lane_id[l] = -1;
        for (s = 0; s < BL_STEPS; s++)
            b->project.lane_v[l][s] = 0;
    }
    b->lane_touched = 0;
    b->rec = 0;
}
void bleep_motion_touch(Bleep *b, int id)
{
    int l, s;
    if (!b->rec || !b->playing || b->pos < 0 || !bleep_motion_ok(id))
        return;
    l = bleep_motion_lane(b, id);
    if (l < 0) {                                     /* a new lane: a free one, or the oldest one's place */
        for (l = 0; l < BL_LANES && b->project.lane_id[l] >= 0; l++)
            ;
        if (l >= BL_LANES) {
            l = b->lane_rr;
            b->lane_rr = (b->lane_rr + 1) % BL_LANES;
        }
        b->project.lane_id[l] = (int8_t)id;
        for (s = 0; s < BL_STEPS; s++)               /* the steps not yet visited hold the value the knob has now */
            b->project.lane_v[l][s] = motion_q8(b, id);
    }
    b->project.lane_v[l][b->pos] = motion_q8(b, id);
    b->lane_touched |= 1u << l;
}
/* playback, once per control tick: each lane glides from the previous step's value to this step's across the step */
static void motion_apply(Bleep *b)
{
    int l, n = nsteps(b), prev;
    float frac;
    if (!b->playing || b->pos < 0)
        return;
    prev = b->pos > 0 ? b->pos - 1 : n - 1;
    if ((int)b->project.p[P_CLOCK] == CLK_EXT)
        frac = (float)b->tick_phase * (1.0f / 6.0f);
    else
        frac = b->step_len > 1.0f ? b->step_acc / b->step_len : 0.0f;
    frac = fm_clampf(frac, 0.0f, 1.0f);
    for (l = 0; l < BL_LANES; l++) {
        int id = b->project.lane_id[l];
        float a, z;
        if (id < 0 || (b->rec && ((b->lane_touched >> l) & 1u)))   /* the lane being recorded follows the hand */
            continue;
        a = motion_val(b, l, prev);
        z = motion_val(b, l, b->pos);
        b->project.p[id] = a + (z - a) * frac;
    }
}

static void step_advance(Bleep *b)
{
    int n = nsteps(b), np = b->pos + 1;
    if (np >= n || np < 0)
        np = 0;
    b->pos = np;
    b->steps_played++;
    if (b->rec && b->lane_touched) {                 /* a lane being recorded keeps writing where the knob stands, step after step */
        int l;
        for (l = 0; l < BL_LANES; l++)
            if (((b->lane_touched >> l) & 1u) && b->project.lane_id[l] >= 0)
                b->project.lane_v[l][np] = motion_q8(b, b->project.lane_id[l]);
    }
    if (b->project.step[np].trig)
        voice_on(b, bleep_note(b, np), &b->project.step[np]);
    else if (b->active)                            /* a note still ringing over a step with no trigger: legato, the pitch jumps to this
                                                      step's note and the envelope carries on, phase-continuous (no click, no new attack) */
        b->note_pos = b->note_tgt = (float)bleep_note(b, np);
}

/* the LFO, once per control tick */
static const float LFO_CYC[12] = {0.5f, 1.0f, 2.0f, 3.0f, 4.0f, 6.0f, 8.0f, 12.0f, 16.0f, 24.0f, 32.0f, 64.0f};
float bleep_step_samples(const Bleep *b)
{
    return (int)b->project.p[P_CLOCK] == CLK_EXT && b->ext_tick_len > 1.0f ? 6.0f * b->ext_tick_len
                                                                           : b->sr * 15.0f / b->project.p[P_TEMPO];
}

float bleep_lfo_cycle(float rate)
{
    int k = (int)(rate * 11.999f);
    return LFO_CYC[k < 0 ? 0 : k > 11 ? 11 : k];
}

static void lfo_update(Bleep *b)
{
    float rate = 0.05f * fm_exp2f(b->project.p[P_LFO_RATE] * 9.644f);      /* 0.05 .. 40 Hz */
    float ph, v;
    if ((int)b->project.p[P_LFO_SYNC]) {          /* locked to the step clock: one cycle is a whole number of steps */
        int ext = (int)b->project.p[P_CLOCK] == CLK_EXT;
        float spp = ext && b->ext_tick_len > 1.0f ? 6.0f * b->ext_tick_len : b->step_len;
        rate = spp > 1.0f ? b->sr / (spp * bleep_lfo_cycle(b->project.p[P_LFO_RATE])) : 0.0f;
    }
    b->lfo_ph += rate * ((float)CTL_N / b->sr);
    if (b->lfo_ph >= 1.0f) {
        b->lfo_ph -= 1.0f;
        b->lfo_sh = rnd01(b) * 2.0f - 1.0f;
    }
    ph = b->lfo_ph;
    switch ((int)b->project.p[P_LFO_SHAPE]) {
    case LS_TRI: v = ph < 0.5f ? 4.0f * ph - 1.0f : 3.0f - 4.0f * ph; break;
    case LS_SAW: v = 2.0f * ph - 1.0f; break;
    case LS_SQUARE: v = ph < 0.5f ? 1.0f : -1.0f; break;
    case LS_SH: v = b->lfo_sh; break;
    default: v = fm_sin_turns(ph); break;
    }
    b->lfo_val = v;
}

/* what the voice needs from its parameters, the envelopes and the LFO: the engine's inputs, the pitch, the filter */
static void voice_update(Bleep *b)
{
    const float *p = b->project.p;
    float depth = p[P_LFO_DEPTH], v = b->lfo_val, l = v * depth;
    float cut_oct = 0.0f, res_add = 0.0f, tim_add = 0.0f, mor_add = 0.0f, harm_add = 0.0f, drv_add = 0.0f, pit_st = 0.0f,
          dec_oct = 0.0f, lvl = 1.0f;
    float t, st, fc, res;
    switch ((int)p[P_LFO_TARGET]) {
    case LT_CUTOFF: cut_oct = 3.0f * l; break;
    case LT_RESO: res_add = 0.5f * l; break;
    case LT_TIMBRE: tim_add = 0.5f * l; break;
    case LT_MORPH: mor_add = 0.5f * l; break;
    case LT_HARM: harm_add = 0.5f * l; break;
    case LT_DRIVE: drv_add = 0.5f * l; break;
    case LT_PITCH: pit_st = 12.0f * depth * l; break;               /* the depth squared: fine control for vibrato */
    case LT_DECAY: dec_oct = 2.0f * l; break;
    case LT_LEVEL: lvl = 1.0f - depth * (0.5f - 0.5f * v); break;
    default: break;
    }
    /* decay per-sample multipliers: -60 dB over the decay time (2^-9.966 = 1e-3) */
    t = 0.02f * fm_exp2f(fm_clampf(p[P_ADEC] + b->lk_dec, 0.0f, 1.0f) * 6.644f + dec_oct);
    b->a_coef = fm_exp2f(-9.966f / (t * b->sr));
    b->base_hz = 440.0f * fm_exp2f((b->note_pos - 69.0f) * (1.0f / 12.0f));
    t = 0.01f * fm_exp2f(p[P_MDEC] * 7.229f);
    b->m_coef = fm_exp2f(-9.966f / (t * b->sr));
    t = 0.003f * fm_exp2f(p[P_PDEC] * 6.644f);
    b->p_coef = fm_exp2f(-9.966f / (t * b->sr));
    st = b->p_env * p[P_PENV] * p[P_PENV] * 48.0f + pit_st;
    b->note_eff = fm_clampf(b->note_pos + st, 0.0f, 132.0f);
    b->f0 = fm_minf(440.0f * fm_exp2f((b->note_eff - 69.0f) * (1.0f / 12.0f)) / b->sr, 0.45f);     /* the sub follows the pitch */
    b->e_harm = fm_clampf(p[P_HARM] + harm_add, 0.0f, 1.0f);
    b->e_timb = fm_clampf(p[P_TIMBRE] + p[P_TENV] * b->m_env + tim_add, 0.0f, 1.0f);
    b->e_morph = fm_clampf(p[P_MORPH] + p[P_MENV] * b->m_env + mor_add, 0.0f, 1.0f);
    b->e_drv = fm_clampf(p[P_DRIVE] + drv_add, 0.0f, 1.0f);
    /* the low-pass: a state-variable filter (trapezoidal), cutoff 80 Hz .. 20 kHz, env and LFO in octaves */
    fc = 80.0f * fm_exp2f(8.0f * fm_clampf(p[P_CUTOFF] + b->lk_cut, 0.0f, 1.0f) + 5.0f * p[P_FENV] * b->m_env + cut_oct);
    fc = fm_clampf(fc, 20.0f, 0.45f * b->sr);
    res = fm_clampf(p[P_RESO] + res_add, 0.0f, 1.0f);
    b->k = 2.0f - 1.9f * res;
    b->g = fm_tanf(FM_PI * fc / b->sr);
    b->a1 = 1.0f / (1.0f + b->g * (b->g + b->k));
    b->a2 = b->g * b->a1;
    b->a3 = b->g * b->a2;
    b->out_lvl = p[P_LEVEL] * lvl * b->lk_lvl;
}

/* --------------------------------------------------------------------- transport --- */
void bleep_start(Bleep *b)
{
    b->playing = 1;
    b->pos = -1;
    b->tick_phase = 0;
    b->clk_pending = 0;
    b->lfo_ph = 0.0f;
    b->step_acc = b->sr * 15.0f / b->project.p[P_TEMPO];   /* the first step on the first sample */
}
void bleep_stop(Bleep *b) { b->playing = 0; }
void bleep_panic(Bleep *b)
{
    b->playing = 0;
    b->active = 0;
    b->attacking = 0;
    b->a_env = 0.0f;
    b->ic1 = b->ic2 = 0.0f;
}

static int clock_accept(Bleep *b, int port)
{
    if ((int)b->project.p[P_CLOCK] != CLK_EXT)
        return 0;
    if (b->clk_port < 0 || port == b->clk_port || b->clk_idle > (uint32_t)(b->sr * 0.3f)) {
        b->clk_port = port;
        return 1;
    }
    return 0;                                  /* another port has the clock */
}

void bleep_midi(Bleep *b, uint8_t status, uint8_t d1, uint8_t d2, int port)
{
    if (status >= 0xF8u) {                     /* real-time: clock, start, continue, stop */
        if (!clock_accept(b, port))
            return;
        if (status == 0xF8u) {
            if (b->since_tick > 0u && b->since_tick < (uint32_t)(b->sr * 0.25f))     /* the tick's length, smoothed */
                b->ext_tick_len += ((float)b->since_tick - b->ext_tick_len) * (b->ext_tick_len > 0.0f ? 0.1f : 1.0f);
            if (b->since_tick > 0u && b->since_tick < (uint32_t)(b->sr * 0.25f)) {
                b->win_samples += b->since_tick;       /* the tempo readout averages 96 ticks, so the block size does not show */
                if (++b->win_ticks >= 96u) {
                    float est = 60.0f * b->sr * (float)b->win_ticks / (24.0f * (float)b->win_samples);
                    b->ext_bpm = b->ext_bpm > 0.0f ? b->ext_bpm + (est - b->ext_bpm) * 0.5f : est;
                    b->win_ticks = b->win_samples = 0;
                }
            } else {
                b->win_ticks = b->win_samples = 0;     /* a gap: a new clock */
                b->ext_bpm = 0.0f;
            }
            b->clk_idle = 0;
            b->since_tick = 0;
            if (b->playing && b->clk_pending < 24u)
                b->clk_pending++;
        } else if (status == 0xFAu) {
            bleep_start(b);                    /* the first tick after Start plays step 1 */
        } else if (status == 0xFBu) {
            b->playing = 1;
        } else if (status == 0xFCu) {
            b->playing = 0;
        }
        return;
    }
    if ((status & 0xF0u) == 0x90u && d2 != 0u) {
        int ch = (int)b->project.p[P_MIDICH];
        if (ch > 0 && (int)(status & 0x0Fu) == ch - 1)
            bleep_trigger(b, (int)d1);
    }
}

float bleep_ext_bpm(const Bleep *b)
{
    if (b->ext_bpm > 0.0f)
        return b->ext_bpm;
    return b->ext_tick_len > 1.0f ? b->sr * 60.0f / (24.0f * b->ext_tick_len) : 0.0f;     /* before the first window: the quick estimate */
}
int bleep_ext_alive(const Bleep *b) { return b->since_tick < (uint32_t)(b->sr * 0.5f); }

/* ------------------------------------------------------------------------ audio --- */
void bleep_process(Bleep *b, float *mono, uint32_t n)
{
    uint32_t done = 0;
    int ext = (int)b->project.p[P_CLOCK] == CLK_EXT;
    float sub = b->project.p[P_SUB];
    float step_len = b->sr * 15.0f / b->project.p[P_TEMPO];
    b->step_len = step_len;
    b->since_tick = b->since_tick > 0x7FFFFFFFu ? b->since_tick : b->since_tick + n;
    b->clk_idle = b->clk_idle > 0x7FFFFFFFu ? b->clk_idle : b->clk_idle + n;
    if (ext) {                                 /* the ticks that came in since the last block, at its first sample */
        while (b->clk_pending) {
            b->clk_pending--;
            if (b->playing) {
                if (b->tick_phase == 0u)
                    step_advance(b);
                b->tick_phase = (b->tick_phase + 1u) % 6u;
            }
        }
    }
    while (done < n) {                         /* the voice is rendered in runs of up to one control period (16 samples) */
        uint32_t seg = CTL_N - (b->ctl & (CTL_N - 1u)), i;
        float blk[CTL_N];
        float drive, dcomp;
        if (seg > n - done)
            seg = n - done;
        if (b->playing && !ext) {              /* the internal clock, sample by sample (a trigger lands at the start of its run) */
            for (i = 0; i < seg; i++) {
                b->step_acc += 1.0f;
                if (b->step_acc >= step_len) {
                    b->step_acc -= step_len;
                    step_advance(b);
                }
            }
        }
        if ((b->ctl & (CTL_N - 1u)) == 0u) {
            motion_apply(b);
            lfo_update(b);
            if (b->active)
                voice_update(b);
        }
        b->ctl += seg;
        if (!b->active) {
            for (i = 0; i < seg; i++)
                mono[done + i] = 0.0f;
            done += seg;
            continue;
        }
        pl_render(&b->pl, (int)b->project.p[P_ENGINE], b->note_eff, b->e_harm, b->e_timb, b->e_morph, b->lk_idx, blk, (int)seg);
        drive = 0.5f + 3.0f * b->e_drv;
        dcomp = 0.6f / (0.5f + 0.25f * drive);        /* drive 0.5 = the old 2.0 */
        for (i = 0; i < seg; i++) {
            float s = blk[i], y;
            if (!b->active) {                  /* the envelope ended earlier in this run */
                mono[done + i] = 0.0f;
                continue;
            }
            if (b->attacking) {                /* a 32-sample ramp: no click on the attack */
                b->a_env += 1.0f / 32.0f;
                if (b->a_env >= 1.0f) {
                    b->a_env = 1.0f;
                    b->attacking = 0;
                }
            } else {
                b->a_env *= b->a_coef;
                if (b->a_env < 1e-4f) {
                    b->active = 0;
                    b->ic1 = b->ic2 = 0.0f;
                    mono[done + i] = 0.0f;
                    continue;
                }
            }
            b->m_env *= b->m_coef;
            b->p_env *= b->p_coef;
            b->phs += 0.5f * b->f0;
            if (b->phs >= 1.0f) b->phs -= 1.0f;
            if (sub > 0.001f)
                s += sub * 0.8f * fm_sin_turns(b->phs);
            s *= b->a_env * b->out_lvl;
            {                                  /* low-pass */
                float v3 = s - b->ic2, v1 = b->a1 * b->ic1 + b->a2 * v3, v2 = b->ic2 + b->a2 * b->ic1 + b->a3 * v3;
                b->ic1 = fm_flush(2.0f * v1 - b->ic1);
                b->ic2 = fm_flush(2.0f * v2 - b->ic2);
                y = v2;
            }
            mono[done + i] = dcomp * fm_tanhf(drive * y);      /* a little drive: weight and a rounder top */
        }
        done += seg;
    }
}

/* ----------------------------------------------------------------------- project --- */
void bleep_init(Bleep *b, float sr)
{
    int k;
    uint8_t *z = (uint8_t *)b;
    uint32_t i;
    for (i = 0; i < sizeof *b; i++)
        z[i] = 0;
    b->sr = sr;
    pl_init(&b->pl, sr);
    b->clk_port = -1;
    b->pos = -1;
    b->clk_idle = 0x7FFFFFFFu;                 /* no clock seen yet */
    b->since_tick = 0x7FFFFFFFu;
    b->project.magic = BL_MAGIC;
    for (k = 0; k < BL_LANES; k++)
        b->project.lane_id[k] = -1;
    b->lk_lvl = b->lk_idx = 1.0f;
    b->project.scope = RG_TRIG | RG_NOTE;      /* a new sequence draws triggers and notes, the sound stays */
    for (k = 0; k < P_COUNT; k++)
        b->project.p[k] = bleep_params[k].def;
    bleep_seed(b, 0u);
    bleep_randomize(b, RND_ALL);               /* a first sequence that plays something */
}

int bleep_project_valid(const BleepProject *p)
{
    int k;
    if (p->magic != BL_MAGIC || (p->scope & ~(uint32_t)RG_ALL))
        return 0;
    for (k = 0; k < P_COUNT; k++)
        if (!(p->p[k] >= bleep_params[k].lo && p->p[k] <= bleep_params[k].hi))   /* also rejects NaN */
            return 0;
    for (k = 0; k < BL_LANES; k++)
        if (p->lane_id[k] != -1 && !bleep_motion_ok(p->lane_id[k]))
            return 0;
    for (k = 0; k < BL_STEPS; k++)
        if (p->step[k].deg < 0 || p->step[k].deg > 47 || p->step[k].trig > 1u || p->step[k].dec < -50 ||
            p->step[k].dec > 50 || p->step[k].cut < -50 || p->step[k].cut > 50 || p->step[k].soft > 90u)
            return 0;
    return 1;
}
void bleep_load(Bleep *b, const BleepProject *p)
{
    float clock = b->project.p[P_CLOCK], midich = b->project.p[P_MIDICH];
    b->project = *p;
    b->project.p[P_CLOCK] = clock;          /* the rig's setup, not part of a pattern: a recall keeps it */
    b->project.p[P_MIDICH] = midich;
    b->rec = 0;                             /* a recalled pattern is not being recorded over */
    b->lane_touched = 0;
    if (b->pos >= nsteps(b))
        b->pos = nsteps(b) - 1;
}
void bleep_save(const Bleep *b, BleepProject *p) { *p = b->project; }
