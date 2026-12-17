/* BLEEP FM1: the engine. See bleep.h. */
#include "bleep.h"
#include "fastmath.h"

#define CTL_N 16u                       /* samples between control updates (modulation, filter coefficients) */
#define ROOT_BIAS 0.25f                 /* the chance a random step lands on the root: the line keeps a home */

const BleepParam bleep_params[P_COUNT] = {
    /* name        lo     hi   def  discrete */
    {"M1 RATIO",   0.0f, 15.0f,  1.0f, 1},
    {"M2 RATIO",   0.0f, 15.0f,  6.0f, 1},
    {"M1 INDEX",   0.0f,  1.0f, 0.45f, 0},
    {"M2 INDEX",   0.0f,  1.0f, 0.12f, 0},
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
    {"FEEDBACK",   0.0f,  1.0f,  0.0f, 0},
    {"OCTAVE",    -2.0f,  2.0f,  0.0f, 1},
    {"MIDI CH",    0.0f, 16.0f,  0.0f, 1},
    {"LFO SYNC",   0.0f,  1.0f,  0.0f, 1},
    {"FOLD",       0.0f,  1.0f,  0.0f, 0},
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
const char *const bleep_target_name[NLT] = {"CUTOFF", "RESO", "M1 INDEX", "M2 INDEX", "M1 RATIO", "M2 RATIO", "PITCH",
                                            "DECAY", "LEVEL"};
const char *const bleep_shape_name[NLS] = {"SINE", "TRIANGLE", "SAW", "SQUARE", "S&H"};
const char *const bleep_ratio_text[NRATIOS] = {"0.25", "0.5", "0.75", "1", "1.41", "1.5", "2", "2.5", "2.76", "3",
                                               "3.5", "4", "5", "6", "7", "8"};
const char *const bleep_note_name[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
static const float RATIO[NRATIOS] = {0.25f, 0.5f, 0.75f, 1.0f, 1.41f, 1.5f, 2.0f, 2.5f, 2.76f, 3.0f, 3.5f, 4.0f,
                                     5.0f, 6.0f, 7.0f, 8.0f};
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

/* the voice presets: parameters P_M1_RATIO .. P_LFO_TARGET in order, then the carrier's feedback and the folder */
typedef struct { const char *name; float v[16]; float fb, fold; } Preset;
static const Preset PRESETS[BL_NPRESETS] = {
    /* darker and drier than a stock FM keyboard: low-ratio modulators for weight, a short pluck on the modulation,
       a pitch drop for the thump, and a resonant filter that closes with the modulation */
    {"BLEEP",  {1, 6, .45f, .12f, .42f, .20f, .30f, .12f, .62f, .35f, .45f, .70f, .30f, 0, 0, 0}, 0.0f, 0.0f},
    {"PING",   {3, 6, .28f, .10f, .50f, .30f, .20f, .10f, .72f, .20f, .30f, .70f, .30f, 0, 0, 0}, 0.0f, 0.45f},
    {"ZAP",    {1, 3, .50f, .15f, .30f, .22f, .75f, .15f, .55f, .45f, .50f, .65f, .30f, 0, 0, 0}, 0.35f, 0.0f},
    {"BELL",   {10, 8, .30f, .25f, .75f, .65f, .00f, .20f, .80f, .10f, .20f, .60f, .30f, 0, 0, 0}, 0.0f, 0.40f},
    {"ACID",   {1, 3, .40f, .20f, .30f, .20f, .10f, .10f, .40f, .65f, .65f, .70f, .30f, 0, 0, 0}, 0.50f, 0.50f},
    {"WOBBLE", {1, 6, .45f, .25f, .40f, .30f, .15f, .12f, .50f, .40f, .35f, .65f, .40f, .60f, 0, LT_CUTOFF},
     0.25f, 0.55f},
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
    b->project.p[P_FB] = PRESETS[i].fb;
    b->project.p[P_FOLD] = PRESETS[i].fold;
    b->project.p[P_SUB] = 0.0f;
    b->project.p[P_DRIVE] = i == 4 ? 0.62f : 0.5f;      /* ACID pushes the output harder */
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
static const uint8_t NICE_RATIO[] = {1, 3, 5, 6, 9, 11};      /* 0.5 1 1.5 2 3 4: the ratios that stay musical */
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
        setp(b, P_M1_RATIO, (float)NICE_RATIO[rndi(b, (int)sizeof NICE_RATIO)]);
        setp(b, P_M2_RATIO, (float)NICE_RATIO[rndi(b, (int)sizeof NICE_RATIO)]);
    }
    if (g & RG_OSCI) {
        setp(b, P_M1_IDX, rndr(b, 0.20f, 0.70f));
        setp(b, P_M2_IDX, rndr(b, 0.00f, 0.30f));
        setp(b, P_FB, rndr(b, 0.00f, 0.60f));
        setp(b, P_FOLD, rndr(b, 0.00f, 0.50f));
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
        int id = (rnd(b) & 1u) ? P_M1_RATIO : P_M2_RATIO;
        setp(b, id, b->project.p[id] + ((rnd(b) & 1u) ? 1.0f : -1.0f));
    }
    if (g & RG_OSCI) {
        nudge(b, P_M1_IDX, 0.10f);
        nudge(b, P_M2_IDX, 0.06f);
        nudge(b, P_FB, 0.08f);
        nudge(b, P_FOLD, 0.08f);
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
    b->lk_idx = 0.75f + 0.25f * b->lk_lvl;       /* a softer step is a little rounder too */
    b->note_pos = b->note_tgt = (float)note;
    b->fbz = 0.0f;
    b->phs = 0.0f;
    b->ph[0] = b->ph[1] = b->ph[2] = 0.0f;       /* the same attack every time: a percussive voice */
    b->a_env = 0.0f;
    b->attacking = 1;
    b->m_env = 1.0f;
    b->p_env = 1.0f;
    b->active = 1;
    voice_update(b);
    b->t1s = b->t1;
    b->t2s = b->t2;
}

void bleep_trigger(Bleep *b, int midi_note) { voice_on(b, midi_note < 0 ? 0 : midi_note > 127 ? 127 : midi_note, 0); }

static void step_advance(Bleep *b)
{
    int n = nsteps(b), np = b->pos + 1;
    if (np >= n || np < 0)
        np = 0;
    b->pos = np;
    b->steps_played++;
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

/* what the voice needs from its parameters, the envelopes and the LFO: frequencies, indexes, filter */
static void voice_update(Bleep *b)
{
    const float *p = b->project.p;
    float depth = p[P_LFO_DEPTH], v = b->lfo_val, l = v * depth;
    float cut_oct = 0.0f, res_add = 0.0f, i1 = 0.0f, i2 = 0.0f, r1_oct = 0.0f, r2_oct = 0.0f, pit_st = 0.0f,
          dec_oct = 0.0f, lvl = 1.0f;
    float t, st, f, fc, res, idx1, idx2;
    switch ((int)p[P_LFO_TARGET]) {
    case LT_CUTOFF: cut_oct = 3.0f * l; break;
    case LT_RESO: res_add = 0.5f * l; break;
    case LT_M1IDX: i1 = 0.5f * l; break;
    case LT_M2IDX: i2 = 0.5f * l; break;
    case LT_M1RATIO: r1_oct = 0.5f * l; break;
    case LT_M2RATIO: r2_oct = 0.5f * l; break;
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
    /* frequencies as phase increments per sample */
    st = b->p_env * p[P_PENV] * p[P_PENV] * 48.0f + pit_st;
    f = b->base_hz * fm_exp2f(st * (1.0f / 12.0f)) / b->sr;
    b->f0 = fm_minf(f, 0.45f);
    f = b->f0 * RATIO[(int)p[P_M1_RATIO]] * fm_exp2f(r1_oct);
    b->fr1 = fm_minf(f, 0.45f);
    f = b->f0 * RATIO[(int)p[P_M2_RATIO]] * fm_exp2f(r2_oct);
    b->fr2 = fm_minf(f, 0.45f);
    idx1 = fm_clampf(p[P_M1_IDX] + i1, 0.0f, 1.0f);
    idx2 = fm_clampf(p[P_M2_IDX] + i2, 0.0f, 1.0f);
    b->t1 = idx1 * idx1 * 1.6f * b->m_env * b->lk_idx;                           /* modulation depth in turns (1.6 = ~10 rad) */
    b->t2 = idx2 * idx2 * 1.6f * b->m_env * b->lk_idx;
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
    uint32_t i;
    int ext = (int)b->project.p[P_CLOCK] == CLK_EXT;
    float fb = b->project.p[P_FB], fold = b->project.p[P_FOLD], sub = b->project.p[P_SUB];
    float drive = 0.5f + 3.0f * b->project.p[P_DRIVE], dcomp = 0.6f / (0.5f + 0.25f * drive);   /* drive 0.5 = the old 2.0 */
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
    for (i = 0; i < n; i++) {
        float s = 0.0f, y;
        if (b->playing && !ext) {
            b->step_acc += 1.0f;
            if (b->step_acc >= step_len) {
                b->step_acc -= step_len;
                step_advance(b);
            }
        }
        if ((b->ctl++ & (CTL_N - 1u)) == 0u) {
            lfo_update(b);
            if (b->active)
                voice_update(b);
        }
        if (!b->active) {
            mono[i] = 0.0f;
            continue;
        }
        if (b->attacking) {                    /* a 32-sample ramp: no click on the attack */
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
                mono[i] = 0.0f;
                continue;
            }
        }
        b->m_env *= b->m_coef;
        b->p_env *= b->p_coef;
        b->t1s += (b->t1 - b->t1s) * 0.06f;      /* the control rate is 16 samples: smooth the indexes, no zipper */
        b->t2s += (b->t2 - b->t2s) * 0.06f;
        b->ph[0] += b->f0;
        b->ph[1] += b->fr1;
        b->ph[2] += b->fr2;
        b->phs += 0.5f * b->f0;
        if (b->phs >= 1.0f) b->phs -= 1.0f;
        if (b->ph[0] >= 1.0f) b->ph[0] -= 1.0f;
        if (b->ph[1] >= 1.0f) b->ph[1] -= 1.0f;
        if (b->ph[2] >= 1.0f) b->ph[2] -= 1.0f;
        {                                      /* M2 -> M1 -> C, the carrier feeding itself, then a sine folder */
            float m2 = fm_sin_turns(b->ph[2]);
            float m1 = fm_sin_turns(b->ph[1] + b->t2s * m2);
            float fbk = fb * fb * 0.55f * (0.35f + 0.65f * b->m_env);       /* turns: 0 = a sine, up to a rough saw */
            float g = 1.0f + fold * fold * 7.0f * (0.4f + 0.6f * b->m_env);        /* the fold opens with the modulation */
            s = fm_sin_turns(b->ph[0] + b->t1s * m1 + fbk * b->fbz);
            b->fbz = fm_flush(s);
            if (fold > 0.001f)
                s = fm_sin_turns(s * g * 0.25f);
        }
        if (sub > 0.001f)
            s += sub * 0.8f * fm_sin_turns(b->phs);
        s *= b->a_env * b->out_lvl;
        {                                      /* low-pass */
            float v3 = s - b->ic2, v1 = b->a1 * b->ic1 + b->a2 * v3, v2 = b->ic2 + b->a2 * b->ic1 + b->a3 * v3;
            b->ic1 = fm_flush(2.0f * v1 - b->ic1);
            b->ic2 = fm_flush(2.0f * v2 - b->ic2);
            y = v2;
        }
        mono[i] = dcomp * fm_tanhf(drive * y);      /* a little drive: weight and a rounder top */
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
    b->clk_port = -1;
    b->pos = -1;
    b->clk_idle = 0x7FFFFFFFu;                 /* no clock seen yet */
    b->since_tick = 0x7FFFFFFFu;
    b->project.magic = BL_MAGIC;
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
    if (b->pos >= nsteps(b))
        b->pos = nsteps(b) - 1;
}
void bleep_save(const Bleep *b, BleepProject *p) { *p = b->project; }
