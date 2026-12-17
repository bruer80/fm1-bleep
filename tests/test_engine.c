/* Native tests of the BLEEP engine: cc -O2 -ffp-contract=off -Ibase/include -Idsp dsp/bleep.c tests/test_engine.c -lm */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "bleep.h"
#include "fx.h"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static float buf[48000 * 12];

static void run(Bleep *b, float *out, uint32_t n)       /* in 128-sample blocks, as the app does */
{
    uint32_t o = 0;
    while (o < n) {
        uint32_t k = n - o > 128 ? 128 : n - o;
        bleep_process(b, out + o, k);
        o += k;
    }
}
static int finite_all(const float *x, uint32_t n, float *peak)
{
    uint32_t i;
    float pk = 0;
    for (i = 0; i < n; i++) {
        if (!isfinite(x[i])) return 0;
        if (fabsf(x[i]) > pk) pk = fabsf(x[i]);
    }
    *peak = pk;
    return 1;
}
static int in_scale(const Bleep *b, int note)
{
    static const uint8_t len[8] = {12, 7, 7, 5, 5, 7, 7, 6};
    static const uint8_t sc[8][12] = {{0,1,2,3,4,5,6,7,8,9,10,11},{0,2,4,5,7,9,11},{0,2,3,5,7,8,10},{0,3,5,7,10},
        {0,2,4,7,9},{0,1,3,5,7,8,10},{0,2,3,5,7,8,11},{0,2,4,6,8,10}};
    int sci = (int)b->project.p[P_SCALE], rel = ((note - 60 - (int)b->project.p[P_ROOT] - 12 * (int)b->project.p[P_OCT]) % 12 + 12) % 12, k;
    for (k = 0; k < len[sci]; k++) if (sc[sci][k] == rel) return 1;
    return 0;
}

static void test_params(void)
{
    Bleep b; BleepProject pr; int k;
    bleep_init(&b, 44100.0f);
    CHECK(bleep_project_valid(&b.project), "defaults are a valid project");
    for (k = 0; k < P_COUNT; k++)
        CHECK(bleep_params[k].def >= bleep_params[k].lo && bleep_params[k].def <= bleep_params[k].hi, "default of %s in range", bleep_params[k].name);
    bleep_set(&b, P_STEPS, 99); CHECK(b.project.p[P_STEPS] == BL_STEPS, "steps clamp high");
    bleep_set(&b, P_STEPS, -3); CHECK(b.project.p[P_STEPS] == 1, "steps clamp low");
    bleep_set(&b, P_STEPS, 3.4f); CHECK(b.project.p[P_STEPS] == 3, "steps rounds");
    bleep_set(&b, P_CUTOFF, NAN); CHECK(b.project.p[P_CUTOFF] == bleep_params[P_CUTOFF].def, "NaN ignored");
    bleep_set(&b, P_OCT, -7); CHECK(b.project.p[P_OCT] == -2, "octave clamp");
    bleep_set(&b, 999, 1); /* no crash */
    bleep_save(&b, &pr); CHECK(bleep_project_valid(&pr), "saved project valid");
    pr.p[P_CUTOFF] = NAN; CHECK(!bleep_project_valid(&pr), "NaN param rejected");
    bleep_save(&b, &pr); pr.step[2].deg = 48; CHECK(!bleep_project_valid(&pr), "degree 48 rejected");
    bleep_save(&b, &pr); pr.magic ^= 1; CHECK(!bleep_project_valid(&pr), "bad magic rejected");
    bleep_save(&b, &pr); pr.step[0].trig = 2; CHECK(!bleep_project_valid(&pr), "trig 2 rejected");
    bleep_save(&b, &pr); bleep_set(&b, P_TEMPO, 77); bleep_load(&b, &pr); CHECK(b.project.p[P_TEMPO] == 128, "load restores");
}

static void test_random(void)
{
    Bleep b; int scale, range, steps, seed, s;
    long trigs = 0, draws = 0;
    bleep_init(&b, 44100.0f);
    for (scale = 0; scale < 8; scale++)
      for (range = 1; range <= 4; range++)
        for (steps = 1; steps <= BL_STEPS; steps++) {
            bleep_set(&b, P_SCALE, scale); bleep_set(&b, P_RANGE, range); bleep_set(&b, P_STEPS, steps);
            for (seed = 1; seed <= 20; seed++) {
                int any = 0, total;
                bleep_seed(&b, (uint32_t)(seed * 7919 + scale * 31 + range));
                bleep_randomize(&b, RND_ALL);
                total = (scale == 0 ? 12 : scale == 1 || scale == 2 || scale == 5 || scale == 6 ? 7 : scale == 7 ? 6 : 5) * range;
                for (s = 0; s < BL_STEPS; s++) {
                    int note = bleep_note(&b, s);
                    CHECK(b.project.step[s].deg >= 0 && b.project.step[s].deg < total, "deg %d within %d", b.project.step[s].deg, total);
                    CHECK(note >= 0 && note <= 127, "note %d in MIDI range", note);
                    CHECK(in_scale(&b, note), "note %d in scale %d", note, scale);
                    CHECK(b.project.step[s].trig <= 1, "trig 0/1");
                    if (s < steps) any |= b.project.step[s].trig;
                }
                CHECK(any, "at least one trigger in the active steps (steps=%d)", steps);
            }
        }
    /* density */
    bleep_set(&b, P_STEPS, BL_STEPS); bleep_set(&b, P_DENSITY, 0.6f);
    for (seed = 1; seed <= 2000; seed++) { bleep_randomize(&b, RND_TRIGS); for (s = 0; s < BL_STEPS; s++) { trigs += b.project.step[s].trig; draws++; } }
    CHECK(fabs((double)trigs / draws - 0.6) < 0.03, "density 0.6 gives %.3f", (double)trigs / draws);
    bleep_set(&b, P_DENSITY, 1.0f); bleep_randomize(&b, RND_TRIGS);
    for (s = 0; s < BL_STEPS; s++) CHECK(b.project.step[s].trig == 1, "density 1: all on");
    bleep_set(&b, P_DENSITY, 0.0f); bleep_randomize(&b, RND_TRIGS);
    for (trigs = 0, s = 0; s < BL_STEPS; s++) trigs += b.project.step[s].trig;
    CHECK(trigs == 1, "density 0: exactly one forced trigger, got %ld", trigs);
    /* a new sequence keeps what the scope leaves alone */
    bleep_set(&b, P_DENSITY, 0.5f);
    {   BleepStep before[BL_STEPS]; int differs = 0;
        bleep_all_trigs(&b, 1); memcpy(before, b.project.step, sizeof before);
        bleep_randomize(&b, RND_NOTES);
        for (s = 0; s < BL_STEPS; s++) CHECK(b.project.step[s].trig == before[s].trig, "notes-only keeps triggers");
        for (s = 0; s < BL_STEPS; s++) differs |= b.project.step[s].deg != before[s].deg;
        CHECK(differs, "notes-only redraws notes");
    }
    /* mutate: changes a little, stays valid, keeps a trigger */
    for (seed = 0; seed < 500; seed++) {
        BleepStep before[BL_STEPS]; int changed = 0, any = 0;
        memcpy(before, b.project.step, sizeof before);
        bleep_mutate(&b);
        for (s = 0; s < BL_STEPS; s++) changed += before[s].deg != b.project.step[s].deg || before[s].trig != b.project.step[s].trig;
        CHECK(changed <= 2, "mutate changed %d steps", changed);
        for (s = 0; s < (int)b.project.p[P_STEPS]; s++) any |= b.project.step[s].trig;
        CHECK(any, "mutate keeps a trigger");
        CHECK(bleep_project_valid(&b.project), "mutate keeps project valid");
    }
    /* changing the scale after the draw keeps the contour and re-pitches */
    bleep_set(&b, P_SCALE, 3); CHECK(in_scale(&b, bleep_note(&b, 0)), "re-scale: in new scale");
    bleep_set(&b, P_RANGE, 1); for (s = 0; s < BL_STEPS; s++) CHECK(bleep_note(&b, s) - 60 < 12, "range 1 folds into one octave (%d)", bleep_note(&b, s));
    bleep_set(&b, P_ROOT, 7); bleep_set(&b, P_OCT, 1);
    for (s = 0; s < BL_STEPS; s++) CHECK(bleep_note(&b, s) >= 60 + 7 + 12, "root+octave raise notes");
}

static void test_clock_internal(void)
{
    static const int tempos[] = {60, 90, 128, 175, 240};
    int t, k;
    for (t = 0; t < 5; t++) {
        Bleep b; int expected, seconds = 8;
        bleep_init(&b, 44100.0f);
        bleep_set(&b, P_TEMPO, (float)tempos[t]);
        bleep_start(&b);
        run(&b, buf, 44100 * seconds);
        expected = tempos[t] * 4 * seconds / 60;
        CHECK(abs((int)b.steps_played - expected) <= 1, "tempo %d: %u steps in %d s, expected %d", tempos[t], b.steps_played, seconds, expected);
    }
    {   Bleep b; int last = -1, ok = 1, n;
        bleep_init(&b, 44100.0f); bleep_set(&b, P_STEPS, 3); bleep_start(&b);
        for (k = 0; k < 400; k++) { bleep_process(&b, buf, 128); if (b.pos != last) { if (last == -1) ok &= b.pos == 0; else ok &= b.pos == (last + 1) % 3; last = b.pos; } }
        CHECK(ok, "steps=3 cycles 0,1,2,0,...");
        bleep_set(&b, P_STEPS, 1);
        for (k = 0; k < 400; k++) { bleep_process(&b, buf, 128); }
        CHECK(b.pos == 0, "steps=1 stays on step 0, pos=%d", b.pos);
        n = (int)b.steps_played; bleep_stop(&b); run(&b, buf, 44100); CHECK((int)b.steps_played == n, "stopped: no more steps");
    }
    /* the first step plays on the first sample after start */
    {   Bleep b; bleep_init(&b, 44100.0f); bleep_all_trigs(&b, 1); bleep_start(&b); bleep_process(&b, buf, 128);
        CHECK(b.pos == 0 && b.steps_played == 1, "start plays step 0 at once"); }
    /* tempo change mid-run takes effect */
    {   Bleep b; unsigned a; bleep_init(&b, 44100.0f); bleep_set(&b, P_TEMPO, 60); bleep_start(&b); run(&b, buf, 44100 * 4);
        a = b.steps_played; bleep_set(&b, P_TEMPO, 240); run(&b, buf, 44100 * 4);
        CHECK(abs((int)(b.steps_played - a) - 64) <= 2, "tempo 240 for 4 s: %u steps", b.steps_played - a); }
}

static void tick(Bleep *b, int port, int n) { int i; for (i = 0; i < n; i++) { bleep_midi(b, 0xF8, 0, 0, port); } }

static void test_clock_external(void)
{
    Bleep b; int i, port_usb = 0, port_trs = 2;
    bleep_init(&b, 44100.0f); bleep_set(&b, P_CLOCK, CLK_EXT); bleep_set(&b, P_STEPS, 4); bleep_all_trigs(&b, 1);
    /* internal clock is not running in EXT */
    bleep_start(&b); run(&b, buf, 44100); CHECK(b.steps_played == 0, "EXT: no internal steps, got %u", b.steps_played);
    bleep_midi(&b, 0xFA, 0, 0, port_trs);           /* Start from TRS locks the clock port */
    CHECK(b.playing && b.pos == -1, "start resets");
    tick(&b, port_trs, 1); bleep_process(&b, buf, 128);
    CHECK(b.pos == 0 && b.steps_played == 1, "first tick after start plays step 0 (pos %d)", b.pos);
    for (i = 0; i < 5; i++) { tick(&b, port_trs, 1); bleep_process(&b, buf, 128); }
    CHECK(b.pos == 0, "ticks 2..6 stay on step 0 (pos %d)", b.pos);
    tick(&b, port_trs, 1); bleep_process(&b, buf, 128); CHECK(b.pos == 1, "7th tick: step 1");
    for (i = 0; i < 6 * 6; i++) { tick(&b, port_trs, 1); bleep_process(&b, buf, 128); }
    CHECK(b.pos == 3 && b.steps_played == 8, "after 6 more steps: pos %d played %u", b.pos, b.steps_played);   /* 1+... wraps over 4 steps */
    /* a second port sending clock at the same time is ignored: no double speed */
    {   unsigned before = b.steps_played;
        for (i = 0; i < 12; i++) { tick(&b, port_trs, 1); tick(&b, port_usb, 1); bleep_process(&b, buf, 128); }
        CHECK(b.steps_played - before == 2, "two ports: 12 ticks = 2 steps, got %u", b.steps_played - before); }
    CHECK(bleep_ext_alive(&b), "clock alive");
    run(&b, buf, 44100); CHECK(!bleep_ext_alive(&b), "clock lost after 1 s of silence");
    /* after the locked port is idle, the other port may take over */
    {   unsigned before = b.steps_played;
        tick(&b, port_usb, 6); bleep_process(&b, buf, 128);
        CHECK(b.steps_played - before == 1, "idle lock handed to the other port (%u)", b.steps_played - before); }
    bleep_midi(&b, 0xFC, 0, 0, port_usb); CHECK(!b.playing, "stop"); 
    { unsigned before = b.steps_played; tick(&b, port_usb, 12); bleep_process(&b, buf, 128); CHECK(b.steps_played == before, "stopped: ticks ignored"); }
    bleep_midi(&b, 0xFB, 0, 0, port_usb); CHECK(b.playing, "continue");
    /* in INT mode, real-time messages are ignored */
    bleep_set(&b, P_CLOCK, CLK_INT); bleep_stop(&b); bleep_midi(&b, 0xFA, 0, 0, port_usb); CHECK(!b.playing, "INT ignores start");
    /* MIDI notes: off by default, per channel when set */
    bleep_init(&b, 44100.0f);
    bleep_midi(&b, 0x90, 60, 100, 0); CHECK(!b.active, "MIDI notes off by default");
    bleep_set(&b, P_MIDICH, 3); bleep_midi(&b, 0x90, 60, 100, 0); CHECK(!b.active, "wrong channel ignored");
    bleep_midi(&b, 0x92, 60, 100, 0); CHECK(b.active, "channel 3 plays");
    bleep_panic(&b); CHECK(!b.active, "panic silences");
    bleep_midi(&b, 0x92, 60, 0, 0); CHECK(!b.active, "note-on velocity 0 is a note-off");
}

static double hf_energy(const float *x, int n)    /* the share of energy above 12 kHz, 2048 points, Hann */
{
    static float w[2048]; double tot = 0, hf = 0; int k, i, N = 2048;
    for (i = 0; i < N; i++) w[i] = (i < n ? x[i] : 0) * (0.5f - 0.5f * cosf(6.2831853f * i / N));
    for (k = 1; k < N / 2; k += 2) {
        double re = 0, im = 0;
        for (i = 0; i < N; i++) { double a = 6.283185307 * k * i / N; re += w[i] * cos(a); im += w[i] * sin(a); }
        tot += re * re + im * im; if (k * 44100.0 / N > 12000.0) hf += re * re + im * im;
    }
    return tot > 0 ? hf / tot : 0;
}

static void test_voice(void)
{
    int pr, note;
    for (pr = 0; pr < BL_NPRESETS; pr++) {
        Bleep b; float peak; int i, silent_at = -1; double rms_head = 0, rms_tail = 0;
        for (note = 48; note <= 96; note += 24) {
            bleep_init(&b, 44100.0f); bleep_preset(&b, pr);
            bleep_trigger(&b, note); run(&b, buf, 44100 * 4);
            CHECK(finite_all(buf, 44100 * 4, &peak), "preset %d note %d finite", pr, note);
            CHECK(peak > 0.03f && peak <= 1.0f, "preset %d note %d peak %.3f", pr, note, peak);
            for (i = 0; i < 2000; i++) rms_head += (double)buf[i] * buf[i];
            for (i = 44100 * 4 - 2000; i < 44100 * 4; i++) rms_tail += (double)buf[i] * buf[i];
            CHECK(rms_tail == 0.0, "preset %d note %d: silent after 4 s", pr, note);
            for (i = 44100 * 4 - 1; i >= 0; i--) if (fabsf(buf[i]) > 1e-3f) { silent_at = i; break; }
            printf("  preset %-7s note %2d: peak %.2f  audible %.0f ms  HF(>12k) %.1f%%\n", bleep_preset_name(pr), note, peak, silent_at * 1000.0 / 44100, 100.0 * hf_energy(buf, 2048));
            rms_head = rms_tail = 0;
        }
        CHECK(!b.active, "voice goes inactive");
    }
    /* the attack has no click: the first samples ramp */
    {   Bleep b; bleep_init(&b, 44100.0f); bleep_trigger(&b, 60); bleep_process(&b, buf, 64);
        CHECK(fabsf(buf[0]) < 0.02f, "first sample near zero: %f", buf[0]); }
    /* decay parameter lengthens the sound */
    {   Bleep b; int i, s1 = 0, s2 = 0;
        bleep_init(&b, 44100.0f); bleep_set(&b, P_ADEC, 0.1f); bleep_trigger(&b, 60); run(&b, buf, 44100 * 3);
        for (i = 44100 * 3 - 1; i >= 0; i--) if (fabsf(buf[i]) > 1e-3f) { s1 = i; break; }
        bleep_init(&b, 44100.0f); bleep_set(&b, P_ADEC, 0.7f); bleep_trigger(&b, 60); run(&b, buf, 44100 * 3);
        for (i = 44100 * 3 - 1; i >= 0; i--) if (fabsf(buf[i]) > 1e-3f) { s2 = i; break; }
        CHECK(s2 > s1 * 2, "longer decay param, longer sound (%d vs %d)", s1, s2); }
    /* FM index brightens: more energy above 4 kHz with a higher index */
    {   Bleep b; double lo, hi; int i;
        bleep_init(&b, 44100.0f); bleep_set(&b, P_M1_RATIO, 15); bleep_set(&b, P_MDEC, 0.8f); bleep_set(&b, P_M1_IDX, 0.0f); bleep_set(&b, P_M2_IDX, 0.0f); bleep_set(&b, P_CUTOFF, 1.0f); bleep_trigger(&b, 60); run(&b, buf, 4096);
        lo = hf_energy(buf, 2048);
        bleep_init(&b, 44100.0f); bleep_set(&b, P_M1_RATIO, 15); bleep_set(&b, P_MDEC, 0.8f); bleep_set(&b, P_M1_IDX, 0.8f); bleep_set(&b, P_CUTOFF, 1.0f); bleep_trigger(&b, 60); run(&b, buf, 4096);
        hi = hf_energy(buf, 2048); (void)i;
        CHECK(hi > lo * 5 + 1e-6, "index adds partials (%.5f vs %.5f)", lo, hi); }
    /* the filter closes the sound: cutoff low, little energy above 4 kHz */
    {   Bleep b; double open, shut;
        bleep_init(&b, 44100.0f); bleep_set(&b, P_M1_IDX, 0.8f); bleep_set(&b, P_CUTOFF, 1.0f); bleep_set(&b, P_FENV, 0); bleep_trigger(&b, 72); run(&b, buf, 4096); open = hf_energy(buf, 2048);
        bleep_init(&b, 44100.0f); bleep_set(&b, P_M1_IDX, 0.8f); bleep_set(&b, P_CUTOFF, 0.25f); bleep_set(&b, P_FENV, 0); bleep_trigger(&b, 72); run(&b, buf, 4096); shut = hf_energy(buf, 2048);
        CHECK(shut < open * 0.2, "low cutoff darkens (%.5f vs %.5f)", shut, open); }
    /* extremes: every parameter at its lowest and highest, no NaN, bounded */
    {   int combo; unsigned seed = 12345; 
        for (combo = 0; combo < 400; combo++) {
            Bleep b; int k; float peak;
            bleep_init(&b, 44100.0f);
            for (k = 0; k < P_COUNT; k++) {
                seed = seed * 1664525u + 1013904223u;
                float r = (seed >> 8) / 16777216.0f;
                if (combo % 3 == 0) r = r < 0.5f ? 0.0f : 1.0f;
                bleep_set(&b, k, bleep_params[k].lo + r * (bleep_params[k].hi - bleep_params[k].lo));
            }
            bleep_set(&b, P_CLOCK, CLK_INT); bleep_seed(&b, seed); bleep_randomize(&b, RND_ALL); bleep_start(&b);
            run(&b, buf, 44100 * 2);
            CHECK(finite_all(buf, 44100 * 2, &peak) && peak <= 1.0f, "extreme combo %d finite and bounded (peak %f)", combo, peak);
        } }
}

static void test_lfo(void)
{
    int target, shape; 
    for (target = 0; target < NLT; target++)
        for (shape = 0; shape < NLS; shape++) {
            Bleep a, c; float pa, pc; double diff = 0; int i;
            bleep_init(&a, 44100.0f); bleep_init(&c, 44100.0f);
            bleep_set(&a, P_LFO_TARGET, target); bleep_set(&a, P_LFO_SHAPE, shape); bleep_set(&a, P_LFO_RATE, 0.6f); bleep_set(&a, P_LFO_DEPTH, 1.0f);
            bleep_set(&c, P_LFO_TARGET, target); bleep_set(&c, P_LFO_SHAPE, shape); bleep_set(&c, P_LFO_RATE, 0.6f); bleep_set(&c, P_LFO_DEPTH, 0.0f);
            bleep_set(&a, P_RESO, 0.5f); bleep_set(&c, P_RESO, 0.5f);
            bleep_all_trigs(&a, 1); bleep_all_trigs(&c, 1);
            bleep_start(&a); bleep_start(&c);
            run(&a, buf, 44100 * 3); CHECK(finite_all(buf, 44100 * 3, &pa), "lfo target %d shape %d finite", target, shape);
            { static float other[44100 * 3]; run(&c, other, 44100 * 3); CHECK(finite_all(other, 44100 * 3, &pc), "lfo off finite");
              for (i = 0; i < 44100 * 3; i++) diff += fabs(buf[i] - other[i]); }
            CHECK(pa <= 1.0f, "lfo peak bounded %f", pa);
            CHECK(diff > 1.0, "LFO to %s (%s) changes the sound (diff %.2f)", bleep_target_name[target], bleep_shape_name[shape], diff);
        }
    /* depth 0: identical to no LFO regardless of target */
    {   Bleep a, c; int i, same = 1; static float o[44100];
        bleep_init(&a, 44100.0f); bleep_init(&c, 44100.0f); bleep_set(&a, P_LFO_TARGET, LT_CUTOFF); bleep_set(&a, P_LFO_DEPTH, 0);
        bleep_start(&a); bleep_start(&c); run(&a, buf, 44100); run(&c, o, 44100);
        for (i = 0; i < 44100; i++) same &= buf[i] == o[i];
        CHECK(same, "depth 0 = no LFO"); }
}

static void test_determinism(void)
{
    Bleep a, c; static float o[44100 * 2]; int i, same = 1;
    bleep_init(&a, 44100.0f); bleep_init(&c, 44100.0f);
    bleep_seed(&a, 42); bleep_seed(&c, 42); bleep_randomize(&a, RND_ALL); bleep_randomize(&c, RND_ALL);
    bleep_start(&a); bleep_start(&c); run(&a, buf, 44100 * 2); run(&c, o, 44100 * 2);
    for (i = 0; i < 44100 * 2; i++) same &= buf[i] == o[i];
    CHECK(same, "same seed, same audio");
}

static void test_speed(void)
{
    Bleep b; clock_t t0; double sec; int i;
    bleep_init(&b, 44100.0f); bleep_set(&b, P_ADEC, 1.0f); bleep_set(&b, P_MDEC, 1.0f); bleep_set(&b, P_TEMPO, 240); bleep_set(&b, P_DENSITY, 1.0f);
    bleep_randomize(&b, RND_TRIGS); bleep_start(&b);
    t0 = clock(); for (i = 0; i < 8; i++) run(&b, buf, 44100 * 10); sec = (double)(clock() - t0) / CLOCKS_PER_SEC;
    printf("  speed: %.1f s of audio in %.3f s on this machine (worst case: voice always sounding): %.2f ns/sample\n", 80.0, sec, sec * 1e9 / (80.0 * 44100));
}

/* ---- the random scope and the synced LFO ---- */
static int same_except(const float *a, const float *b, const int *ids, int n)
{
    int k, j, bad = 0;
    for (k = 0; k < P_COUNT; k++) {
        int allowed = 0;
        for (j = 0; j < n; j++) allowed |= ids[j] == k;
        if (!allowed && a[k] != b[k]) bad++;
    }
    return bad;
}
/* ---- the effects ---- */
static int16_t T_DL[2][FX_DL_N];
static float T_RV[FX_RV_N];
static float T_IN[48000 * 4], T_L[48000 * 4], T_R[48000 * 4];
static void fx_run(Fx *f, const FxParams *p, uint32_t n)
{
    uint32_t o = 0;
    while (o < n) { uint32_t b = n - o > 128u ? 128u : n - o; fx_process(f, p, T_IN + o, T_L + o, T_R + o, b); o += b; }
}
static FxParams fxp(void)
{
    FxParams p; p.dl_wet = 0; p.dl_fb = 0; p.rv_wet = 0; p.rv_decay = 0.5f; p.rv_tone = 0.6f;
    p.dl_type = DT_MONO; p.dl_time = 0; p.rv_type = RT_HALL; p.step_samples = 1000.0f; return p;
}
static float peak_in(const float *x, uint32_t a, uint32_t b) { float m = 0; uint32_t i; for (i = a; i < b; i++) if (fabsf(x[i]) > m) m = fabsf(x[i]); return m; }
static double fx_rms(const float *x, uint32_t a, uint32_t b) { double e = 0; uint32_t i; for (i = a; i < b; i++) e += x[i] * x[i]; return sqrt(e / (b - a)); }
static void test_fx(void)
{
    Fx f; FxParams p; uint32_t i, k; int ty, rt;
    fx_init(&f, 44100.0f, T_DL[0], T_DL[1], T_RV);
    CHECK(f.soff[2] + 339u <= FX_RV_N, "the reverb's lines fit (%u of %u)", f.soff[2] + 339u, FX_RV_N);
    /* dry: nothing changes */
    p = fxp(); for (i = 0; i < 20000; i++) T_IN[i] = 0.5f * sinf(0.05f * (float)i);
    fx_run(&f, &p, 20000);
    for (i = 0; i < 20000; i++) CHECK(T_L[i] == T_IN[i] && T_R[i] == T_IN[i], "dry is bit-exact (%u)", i);
    /* the delay: an impulse comes back after the time, wet only */
    for (ty = 0; ty < NDT; ty++) {
        fx_init(&f, 44100.0f, T_DL[0], T_DL[1], T_RV); p = fxp(); p.dl_wet = 1.0f; p.dl_type = ty; p.dl_time = 2;   /* 3/16 = 3000 samples */
        for (i = 0; i < 48000; i++) T_IN[i] = 0.0f;
        T_IN[0] = 0.5f; fx_run(&f, &p, 20000);
        if (ty == DT_ECHO) {
            CHECK(peak_in(T_L, 2800, 3200) > 0.3f, "echo: the repeat is near 3000 (%f)", peak_in(T_L, 2800, 3200));
        } else {
            CHECK(fabsf(T_L[3000] - 0.5f) < 0.02f, "delay %d: left repeat at 3000 (%f)", ty, T_L[3000]);
        }
        CHECK(peak_in(T_L, 100, 2700) < 0.001f, "delay %d: nothing before the time", ty);
        if (ty == DT_DUCK) CHECK(peak_in(T_R, 3480, 3492) > 0.4f && peak_in(T_R, 2900, 3100) < 0.001f, "duck: the second tap is 11 ms later (%f)", peak_in(T_R, 3480, 3492));
        if (ty == DT_MONO) CHECK(T_R[3000] == T_L[3000], "mono: both sides alike");
    }
    {   /* duck: the repeats are quieter while the voice sounds */
        double rm, rd;
        for (i = 0; i < 44100; i++) T_IN[i] = 0.4f * sinf(0.07f * (float)i);
        fx_init(&f, 44100.0f, T_DL[0], T_DL[1], T_RV); p = fxp(); p.dl_wet = 1.0f; p.dl_fb = 0.8f; p.dl_time = 2; p.dl_type = DT_MONO; fx_run(&f, &p, 44100); rm = fx_rms(T_L, 20000, 44100);
        fx_init(&f, 44100.0f, T_DL[0], T_DL[1], T_RV); p.dl_type = DT_DUCK; fx_run(&f, &p, 44100); rd = fx_rms(T_L, 20000, 44100);
        CHECK(rd < 0.5 * rm, "duck lowers the repeats under a held sound (%f vs %f)", rd, rm);
    }
    {   /* ping pong: left, then right, then left */
        fx_init(&f, 44100.0f, T_DL[0], T_DL[1], T_RV); p = fxp(); p.dl_wet = 1.0f; p.dl_type = DT_PINGPONG; p.dl_time = 2; p.dl_fb = 0.9f;
        for (i = 0; i < 48000; i++) T_IN[i] = 0.0f;
        T_IN[0] = 0.5f; fx_run(&f, &p, 20000);
        CHECK(T_L[3000] > 0.4f && peak_in(T_R, 2900, 3100) < 0.001f, "ping pong: the first repeat is left");
        CHECK(T_R[6000] > 0.2f && peak_in(T_L, 5900, 6100) < 0.001f, "ping pong: the second is right (%f)", T_R[6000]);
        CHECK(T_L[9000] > 0.1f, "ping pong: the third is left again");
    }
    {   /* feedback up: it stays finite and in range, in every type and time */
        for (ty = 0; ty < NDT; ty++) for (k = 0; k < NDIV; k++) {
            uint32_t seed = 12345u; int bad = 0;
            fx_init(&f, 44100.0f, T_DL[0], T_DL[1], T_RV); p = fxp(); p.dl_wet = 1.0f; p.dl_fb = 1.0f; p.dl_type = ty; p.dl_time = (int)k; p.rv_wet = 0.5f;
            for (i = 0; i < 48000; i++) { seed = seed * 1664525u + 1013904223u; T_IN[i] = (float)(int32_t)seed / 2147483648.0f * 0.6f; }
            for (i = 48000; i < 48000 * 4; i++) T_IN[i] = 0.0f;
            fx_run(&f, &p, 48000 * 4);
            for (i = 0; i < 48000 * 4; i++) if (!(T_L[i] == T_L[i]) || !(T_R[i] == T_R[i]) || fabsf(T_L[i]) > 1.0f || fabsf(T_R[i]) > 1.0f) bad++;
            CHECK(bad == 0, "delay type %d time %u at full feedback: %d bad samples", ty, k, bad);
        }
    }
    {   /* the reverb: a longer decay rings longer; every space and corner is stable; the level is sane */
        double tail[3][2];
        for (rt = 0; rt < NRT; rt++) for (k = 0; k < 2; k++) {
            uint32_t seed = 777u;
            fx_init(&f, 44100.0f, T_DL[0], T_DL[1], T_RV); p = fxp(); p.rv_wet = 1.0f; p.rv_type = rt; p.rv_decay = k ? 1.0f : 0.1f;
            for (i = 0; i < 48000 * 4; i++) T_IN[i] = 0.0f;
            for (i = 0; i < 4410; i++) { seed = seed * 1664525u + 1013904223u; T_IN[i] = (float)(int32_t)seed / 2147483648.0f * 0.5f; }
            fx_run(&f, &p, 48000 * 4);
            tail[rt][k] = fx_rms(T_L, 44100 * 2, 44100 * 3);
            CHECK(fx_rms(T_L, 0, 8000) > 0.002 && fx_rms(T_L, 0, 8000) < 0.5, "reverb %d: level in range (%f)", rt, fx_rms(T_L, 0, 8000));
        }
        for (rt = 0; rt < NRT; rt++) CHECK(tail[rt][1] > 4.0 * tail[rt][0] + 1e-9, "reverb %d: decay 1 rings longer than decay 0.1 (%g vs %g)", rt, tail[rt][1], tail[rt][0]);
        for (rt = 0; rt < NRT; rt++) for (k = 0; k < 4; k++) {
            uint32_t seed = 99u; int bad = 0;
            fx_init(&f, 44100.0f, T_DL[0], T_DL[1], T_RV); p = fxp(); p.rv_wet = 1.0f; p.rv_type = rt; p.rv_decay = (k & 1) ? 1.0f : 0.0f; p.rv_tone = (k & 2) ? 1.0f : 0.0f;
            for (i = 0; i < 48000 * 2; i++) { seed = seed * 1664525u + 1013904223u; T_IN[i] = (float)(int32_t)seed / 2147483648.0f; }
            fx_run(&f, &p, 48000 * 2);
            for (i = 0; i < 48000 * 2; i++) if (!(T_L[i] == T_L[i]) || fabsf(T_L[i]) > 1.0f || fabsf(T_R[i]) > 1.0f) bad++;
            CHECK(bad == 0, "reverb %d corner %u: %d bad samples", rt, k, bad);
        }
        /* a change of space on the fly */
        fx_init(&f, 44100.0f, T_DL[0], T_DL[1], T_RV); p = fxp(); p.rv_wet = 0.6f;
        for (i = 0; i < 48000; i++) T_IN[i] = 0.4f * sinf(0.03f * (float)i);
        for (k = 0; k < 6; k++) { p.rv_type = (int)(k % 3); fx_run(&f, &p, 8000); for (i = 0; i < 8000; i++) CHECK(T_L[i] == T_L[i] && fabsf(T_L[i]) <= 1.0f, "space change is clean"); }
    }
}
static void test_recall_setup(void)
{
    Bleep b; BleepProject p; int i;
    bleep_init(&b, 44100.0f);
    p = b.project; p.p[P_CLOCK] = (float)CLK_INT; p.p[P_MIDICH] = 0.0f; p.p[P_TEMPO] = 90.0f;
    bleep_set(&b, P_CLOCK, (float)CLK_EXT); bleep_set(&b, P_MIDICH, 3.0f);
    bleep_load(&b, &p);
    CHECK((int)b.project.p[P_CLOCK] == CLK_EXT, "a recall keeps the clock source");
    CHECK((int)b.project.p[P_MIDICH] == 3, "a recall keeps the MIDI channel");
    CHECK((int)b.project.p[P_TEMPO] == 90, "a recall still brings the pattern's tempo");
    /* the external clock's tempo: 24 ppq at 133 BPM */
    {
        float len = 44100.0f * 60.0f / (133.0f * 24.0f);
        float acc = 0.0f, out[128];
        uint32_t n = 0;
        b.playing = 1;
        for (i = 0; i < 400; i++) {
            bleep_midi(&b, 0xF8, 0, 0, 0);
            acc += len;
            while (acc >= 128.0f) { bleep_process(&b, out, 128); acc -= 128.0f; n++; }
            if (acc > 0.0f) { bleep_process(&b, out, (uint32_t)acc); acc -= (float)(uint32_t)acc; }
        }
        CHECK(fabsf(bleep_ext_bpm(&b) - 133.0f) < 0.7f, "the external tempo is measured (%f)", bleep_ext_bpm(&b));
        for (i = 0; i < 4; i++) {                    /* and it holds steady for the next windows, with a jittery 64-sample host block */
            int j; float lo = 999.0f, hi = 0.0f;
            for (j = 0; j < 96; j++) {
                float v;
                bleep_midi(&b, 0xF8, 0, 0, 0);
                acc += len + (float)((j * 37) % 11 - 5);
                while (acc >= 64.0f) { bleep_process(&b, out, 64); acc -= 64.0f; }
                v = bleep_ext_bpm(&b);
                if (v < lo) lo = v;
                if (v > hi) hi = v;
            }
            CHECK(hi - lo < 1.0f && fabsf(hi - 133.0f) < 0.8f && fabsf(lo - 133.0f) < 0.8f, "tempo steady %d: %f..%f", i, lo, hi);
        }
    }
}
static void test_timbre(void)
{
    Bleep b; float a[4096], c[4096]; int i; double ea = 0.0, ec = 0.0, ed = 0.0;
    bleep_init(&b, 48000.0f); bleep_set(&b, P_SUB, 0.0f); bleep_trigger(&b, 48);
    for (i = 0; i < 4096; i += 128) bleep_process(&b, a + i, 128);
    bleep_init(&b, 48000.0f); bleep_set(&b, P_SUB, 1.0f); bleep_trigger(&b, 48);
    for (i = 0; i < 4096; i += 128) bleep_process(&b, c + i, 128);
    for (i = 0; i < 4096; i++) { ea += a[i] * a[i]; ec += c[i] * c[i]; ed += (a[i] - c[i]) * (a[i] - c[i]); CHECK(c[i] == c[i] && fabsf(c[i]) < 1.0f, "sub: finite and in range"); }
    CHECK(ed > 0.05 * ea, "sub changes the sound (%f of %f)", ed, ea);
    CHECK(ec > ea, "sub adds energy");
    CHECK(bleep_params[P_DRIVE].def == 0.5f && bleep_params[P_SUB].def == 0.0f, "sub and drive defaults");
    for (i = 0; i <= 10; i++) {                       /* every drive setting, with fold and feedback up: no NaN, no overload */
        int k;
        bleep_init(&b, 48000.0f); bleep_set(&b, P_DRIVE, i / 10.0f); bleep_set(&b, P_FB, 1.0f); bleep_set(&b, P_FOLD, 1.0f); bleep_set(&b, P_SUB, 1.0f); bleep_trigger(&b, 60);
        for (k = 0; k < 4096; k += 128) bleep_process(&b, a + k, 128);
        for (k = 0; k < 4096; k++) CHECK(a[k] == a[k] && fabsf(a[k]) <= 1.5f, "drive %d: sample %d = %f", i, k, a[k]);
    }
}
static void test_scope(void)
{
    static const struct { uint32_t g; int ids[4]; int n; } G[] = {
        {RG_SCALE, {P_ROOT, P_SCALE}, 2}, {RG_OSCR, {P_M1_RATIO, P_M2_RATIO}, 2}, {RG_OSCI, {P_M1_IDX, P_M2_IDX, P_FB, P_FOLD}, 4},
        {RG_DEC, {P_ADEC, P_MDEC}, 2}, {RG_PENV, {P_PENV, P_PDEC}, 2}, {RG_RESO, {P_RESO}, 1}, {RG_FENV, {P_FENV}, 1},
        {RG_LFO, {P_LFO_RATE, P_LFO_SHAPE, P_LFO_TARGET, P_LFO_DEPTH}, 4}};
    Bleep b, c; BleepProject pr; int g, seed, s, k;
    bleep_init(&b, 44100.0f);
    CHECK(b.project.scope == (RG_TRIG | RG_NOTE), "default scope: triggers and notes");
    bleep_save(&b, &pr); pr.scope = 1u << 10; CHECK(!bleep_project_valid(&pr), "scope bit 10 rejected");
    pr.scope = RG_ALL; CHECK(bleep_project_valid(&pr), "scope all valid");
    /* a draw of one group touches only that group's parameters, and stays valid */
    for (g = 0; g < 8; g++) {
        for (seed = 1; seed <= 300; seed++) {
            bleep_init(&b, 44100.0f); bleep_seed(&b, (uint32_t)seed); c = b;
            bleep_randomize_scope(&b, G[g].g);
            CHECK(same_except(c.project.p, b.project.p, G[g].ids, G[g].n) == 0, "draw %x touches only its group", G[g].g);
            for (s = 0; s < BL_STEPS; s++) CHECK(c.project.step[s].trig == b.project.step[s].trig && c.project.step[s].deg == b.project.step[s].deg, "sound draw keeps the sequence");
            bleep_save(&b, &pr); CHECK(bleep_project_valid(&pr), "draw %x leaves a valid project", G[g].g);
            if (G[g].g == RG_OSCR) {
                int r1 = (int)b.project.p[P_M1_RATIO]; CHECK(r1 == 1 || r1 == 3 || r1 == 5 || r1 == 6 || r1 == 9 || r1 == 11, "musical ratio %d", r1);
            }
            /* nudge: the same group only, and a small move */
            c = b; bleep_nudge_scope(&b, G[g].g);
            CHECK(same_except(c.project.p, b.project.p, G[g].ids, G[g].n) == 0, "nudge %x touches only its group", G[g].g);
            for (k = 0; k < P_COUNT; k++) if (k != P_M1_RATIO && k != P_M2_RATIO && k != P_LFO_TARGET && k != P_ROOT && k != P_SCALE)
                CHECK(fabsf(b.project.p[k] - c.project.p[k]) <= 0.101f, "nudge is small (param %d: %f)", k, b.project.p[k] - c.project.p[k]);
            bleep_save(&b, &pr); CHECK(bleep_project_valid(&pr), "nudge %x leaves a valid project", G[g].g);
        }
    }
    /* sequence groups: triggers alone keep the notes, notes alone keep the triggers; none: nothing moves */
    bleep_init(&b, 44100.0f); bleep_seed(&b, 7u); c = b; bleep_randomize_scope(&b, RG_TRIG);
    for (s = 0; s < BL_STEPS; s++) CHECK(b.project.step[s].deg == c.project.step[s].deg, "trig scope keeps notes");
    c = b; bleep_randomize_scope(&b, RG_NOTE);
    for (s = 0; s < BL_STEPS; s++) CHECK(b.project.step[s].trig == c.project.step[s].trig, "note scope keeps triggers");
    c = b; bleep_randomize_scope(&b, 0); bleep_nudge_scope(&b, 0);
    CHECK(memcmp(&b.project, &c.project, sizeof b.project) == 0, "empty scope changes nothing");
    /* every group at once, many times: always valid */
    for (seed = 1; seed <= 2000; seed++) {
        bleep_seed(&b, (uint32_t)seed); bleep_randomize_scope(&b, RG_ALL); bleep_nudge_scope(&b, RG_ALL);
        bleep_save(&b, &pr); CHECK(bleep_project_valid(&pr), "all groups: valid (seed %d)", seed);
    }
}
static int lfo_wraps(Bleep *b, int ext, double seconds, double tick_samples)
{
    int wraps = 0, blocks = (int)(seconds * 44100 / 128), i; double acc = 0; float prev = b->lfo_ph;
    for (i = 0; i < blocks; i++) {
        acc += 128;
        while (ext && acc >= tick_samples) { acc -= tick_samples; bleep_midi(b, 0xF8, 0, 0, 0); }
        bleep_process(b, buf, 128);
        if (b->lfo_ph < prev - 0.5f) wraps++;
        prev = b->lfo_ph;
    }
    return wraps;
}
static void test_lfo_sync(void)
{
    Bleep b; int w;
    /* internal: 128 BPM, a 4-step cycle (rate .35): 128/60*4/4 = 2.133 cycles a second */
    bleep_init(&b, 44100.0f); bleep_set(&b, P_LFO_SYNC, 1); bleep_set(&b, P_LFO_RATE, 0.35f); bleep_set(&b, P_LFO_DEPTH, 0.5f);
    CHECK(bleep_lfo_cycle(0.35f) == 4.0f, "rate .35 is 4 steps (%f)", bleep_lfo_cycle(0.35f));
    bleep_start(&b); w = lfo_wraps(&b, 0, 10.0, 0);
    CHECK(w == 21 || w == 22, "internal 128 BPM, 4 steps: 21-22 cycles in 10 s, got %d", w);
    /* a tempo change moves it */
    bleep_set(&b, P_TEMPO, 64); w = lfo_wraps(&b, 0, 10.0, 0);
    CHECK(w >= 10 && w <= 11, "64 BPM: about half the cycles, got %d", w);
    /* free-running LFO ignores the tempo */
    bleep_set(&b, P_LFO_SYNC, 0); bleep_set(&b, P_TEMPO, 128); w = lfo_wraps(&b, 0, 10.0, 0); { int w2; bleep_set(&b, P_TEMPO, 64); w2 = lfo_wraps(&b, 0, 10.0, 0); CHECK(abs(w - w2) <= 1, "free LFO ignores tempo (%d vs %d)", w, w2); }
    /* external clock, 120 BPM (a tick every 918.75 samples), an 8-step cycle (rate .55): 1 cycle a second */
    bleep_init(&b, 44100.0f); bleep_set(&b, P_CLOCK, CLK_EXT); bleep_set(&b, P_LFO_SYNC, 1); bleep_set(&b, P_LFO_RATE, 0.55f); bleep_set(&b, P_LFO_DEPTH, 0.5f);
    CHECK(bleep_lfo_cycle(0.55f) == 8.0f, "rate .55 is 8 steps (%f)", bleep_lfo_cycle(0.55f));
    bleep_midi(&b, 0xFA, 0, 0, 0); w = lfo_wraps(&b, 1, 12.0, 918.75);
    CHECK(w >= 11 && w <= 12, "external 120 BPM, 8 steps: about 12 cycles in 12 s, got %d", w);
    /* every cycle length exists and is monotonic */
    { int k; float last = 0; for (k = 0; k <= 100; k++) { float c = bleep_lfo_cycle(k / 100.0f); CHECK(c >= last && c <= 64.0f && c >= 0.5f, "cycle table monotonic"); last = c; } }
}

/* ---- the per-step locks ---- */
static float brightness(const float *x, int n) { double a = 0, d = 0; int i; for (i = 1; i < n; i++) { a += x[i] * x[i]; d += (x[i] - x[i-1]) * (x[i] - x[i-1]); } return a > 0 ? (float)sqrt(d / a) : 0.0f; }
static int rich;                                                         /* 1: a bright voice, to hear the filter */
static void one_step(Bleep *b, const BleepStep *st, float *out, int n)     /* one step playing alone, a slow tempo */
{
    bleep_init(b, 44100.0f); bleep_set(b, P_STEPS, 1); bleep_set(b, P_TEMPO, 40); b->project.step[0] = *st; b->project.step[0].trig = 1; b->project.step[0].deg = 0;
    if (rich) { bleep_set(b, P_M1_RATIO, 15); bleep_set(b, P_M1_IDX, 0.8f); bleep_set(b, P_MDEC, 0.8f); bleep_set(b, P_FENV, 0); bleep_set(b, P_CUTOFF, 0.75f); }
    bleep_start(b); run(b, out, (uint32_t)n);
}
static void test_locks(void)
{
    Bleep b, c; BleepStep st; int i, s, last0, last1; float p0 = 0, p1 = 0, br0, br1; BleepProject pr;
    memset(&st, 0, sizeof st);
    /* edits clamp and move in their units */
    bleep_init(&b, 44100.0f);
    for (i = 0; i < 40; i++) bleep_step_edit(&b, 3, SL_DECAY, 1); CHECK(bleep_step_value(&b, 3, SL_DECAY) == 50, "decay clamps at +50");
    for (i = 0; i < 80; i++) bleep_step_edit(&b, 3, SL_DECAY, -1); CHECK(bleep_step_value(&b, 3, SL_DECAY) == -50, "decay clamps at -50");
    for (i = 0; i < 80; i++) bleep_step_edit(&b, 3, SL_CUTOFF, 1); CHECK(bleep_step_value(&b, 3, SL_CUTOFF) == 50, "cutoff clamps");
    CHECK(bleep_step_value(&b, 4, SL_VELOCITY) == 100, "a plain step is full velocity");
    bleep_step_edit(&b, 4, SL_VELOCITY, -1); CHECK(bleep_step_value(&b, 4, SL_VELOCITY) == 95, "one click down: 95");
    for (i = 0; i < 40; i++) bleep_step_edit(&b, 4, SL_VELOCITY, -1); CHECK(bleep_step_value(&b, 4, SL_VELOCITY) == 10, "velocity floor 10");
    for (i = 0; i < 40; i++) bleep_step_edit(&b, 4, SL_VELOCITY, 1); CHECK(bleep_step_value(&b, 4, SL_VELOCITY) == 100, "velocity ceiling 100");
    { int n0 = bleep_step_value(&b, 5, SL_NOTE), total = (int)(((int[]){12,7,7,5,5,7,7,6})[(int)b.project.p[P_SCALE]] * (int)b.project.p[P_RANGE]);
      b.project.step[5].deg = 0; bleep_step_edit(&b, 5, SL_NOTE, -3); CHECK(b.project.step[5].deg == 0, "note clamps at the bottom");
      bleep_step_edit(&b, 5, SL_NOTE, 2); CHECK(b.project.step[5].deg == 2, "note up two degrees");
      for (i = 0; i < 100; i++) bleep_step_edit(&b, 5, SL_NOTE, 1); CHECK(b.project.step[5].deg == total - 1, "note clamps at the top (%d)", b.project.step[5].deg);
      (void)n0; }
    bleep_step_edit(&b, -1, SL_NOTE, 1); bleep_step_edit(&b, BL_STEPS, SL_NOTE, 1);      /* out of range: ignored */
    bleep_save(&b, &pr); CHECK(bleep_project_valid(&pr), "edited steps are a valid project");
    pr.step[0].dec = 51; CHECK(!bleep_project_valid(&pr), "dec 51 rejected"); pr.step[0].dec = 0;
    pr.step[1].soft = 91; CHECK(!bleep_project_valid(&pr), "soft 91 rejected"); pr.step[1].soft = 0;
    pr.step[2].cut = -51; CHECK(!bleep_project_valid(&pr), "cut -51 rejected");
    bleep_clear_locks(&b); for (s = 0; s < BL_STEPS; s++) CHECK(b.project.step[s].dec == 0 && b.project.step[s].cut == 0 && b.project.step[s].soft == 0, "locks cleared");
    /* velocity: a soft step is quieter */
    one_step(&b, &st, buf, 44100); for (i = 0; i < 44100; i++) if (fabsf(buf[i]) > p0) p0 = fabsf(buf[i]);
    st.soft = 80; one_step(&c, &st, buf, 44100); for (i = 0; i < 44100; i++) if (fabsf(buf[i]) > p1) p1 = fabsf(buf[i]);
    CHECK(p1 < p0 * 0.5f && p1 > 0.01f, "velocity 20 is quieter (%f vs %f)", p1, p0);
    /* decay: a longer step rings longer */
    memset(&st, 0, sizeof st); one_step(&b, &st, buf, 44100); for (last0 = 0, i = 44099; i >= 0; i--) if (fabsf(buf[i]) > 1e-3f) { last0 = i; break; }
    st.dec = 40; one_step(&c, &st, buf, 44100); for (last1 = 0, i = 44099; i >= 0; i--) if (fabsf(buf[i]) > 1e-3f) { last1 = i; break; }
    CHECK(last1 > last0 + 2000, "decay +40 rings longer (%d vs %d)", last1, last0);
    st.dec = -40; one_step(&c, &st, buf, 44100); for (last1 = 0, i = 44099; i >= 0; i--) if (fabsf(buf[i]) > 1e-3f) { last1 = i; break; }
    CHECK(last1 < last0, "decay -40 rings shorter (%d vs %d)", last1, last0);
    /* cutoff: a negative offset darkens the step */
    memset(&st, 0, sizeof st); rich = 1; one_step(&b, &st, buf, 4096); br0 = brightness(buf, 4096);
    st.cut = -40; one_step(&c, &st, buf, 4096); br1 = brightness(buf, 4096);
    rich = 0; CHECK(br1 < br0 * 0.8f, "cutoff -40 is darker (%f vs %f)", br1, br0);
    /* a hand-played note after a locked step is plain again */
    bleep_init(&b, 44100.0f); b.project.step[0].soft = 80; b.project.step[0].trig = 1; bleep_set(&b, P_STEPS, 1); bleep_start(&b); run(&b, buf, 4096);
    CHECK(b.lk_lvl < 0.3f, "the locked step set its level"); bleep_trigger(&b, 60); CHECK(b.lk_lvl == 1.0f && b.lk_dec == 0.0f && b.lk_cut == 0.0f, "a played note has no locks");
    /* a random draw and a mutation leave the locks alone */
    bleep_init(&b, 44100.0f); b.project.step[2].dec = 20; b.project.step[2].soft = 30; bleep_randomize_scope(&b, RG_ALL); bleep_nudge_scope(&b, RG_ALL);
    CHECK(b.project.step[2].dec == 20 && b.project.step[2].soft == 30, "draws keep the locks");
}

/* ---- legato: a ringing note jumps to the next step's note when that step has no trigger ---- */
static float freq_in(const float *x, int from, int to)      /* rising zero crossings per second */
{
    int i, n = 0, first = -1, last = -1;
    for (i = from + 1; i < to; i++) if (x[i-1] < 0.0f && x[i] >= 0.0f) { if (first < 0) first = i; last = i; n++; }
    return n > 1 ? (float)(n - 1) * 44100.0f / (float)(last - first) : 0.0f;
}
static float rms_in(const float *x, int from, int to) { double a = 0; int i; for (i = from; i < to; i++) a += x[i] * x[i]; return (float)sqrt(a / (to - from)); }
static void legato_setup(Bleep *b, float adec, int next_trig)
{
    bleep_init(b, 44100.0f); bleep_set(b, P_STEPS, 4); bleep_set(b, P_TEMPO, 120); bleep_set(b, P_SCALE, 1); bleep_set(b, P_RANGE, 2);
    bleep_set(b, P_M1_IDX, 0); bleep_set(b, P_M2_IDX, 0); bleep_set(b, P_CUTOFF, 1); bleep_set(b, P_FENV, 0); bleep_set(b, P_PENV, 0);
    bleep_set(b, P_ADEC, adec); bleep_set(b, P_LEVEL, 0.5f);
    b->project.step[0].trig = 1; b->project.step[0].deg = 0;
    b->project.step[1].trig = (uint8_t)next_trig; b->project.step[1].deg = 7;            /* a major scale, 7 degrees: an octave up */
    b->project.step[2].trig = b->project.step[3].trig = 0; b->project.step[2].deg = 2; b->project.step[3].deg = 4;
    bleep_start(b);
}
static void test_legato(void)
{
    Bleep b; float fa, fb, fc, fd, before, after; int i; float jump = 0, norm = 0;
    /* step = 5512 samples at 120 BPM: C4, then C5 (no trigger), then D4's degree 2 (E4) and degree 4 (G4) */
    legato_setup(&b, 0.9f, 0); run(&b, buf, 22000);
    fa = freq_in(buf, 1000, 5000); fb = freq_in(buf, 6500, 10500); fc = freq_in(buf, 12000, 16000); fd = freq_in(buf, 17500, 21500);
    CHECK(fa > 258.0f && fa < 266.0f, "step 1: C4 (%f Hz)", fa);
    CHECK(fb > 515.0f && fb < 532.0f, "step 2 has no trigger: the ringing note is now C5 (%f Hz)", fb);
    CHECK(fc > 322.0f && fc < 338.0f, "step 3: E4 (%f Hz)", fc);
    CHECK(fd > 385.0f && fd < 400.0f, "step 4: G4 (%f Hz)", fd);
    /* no new attack: the envelope goes on falling across the boundary, and the pitch change makes no click */
    before = rms_in(buf, 4000, 5400); after = rms_in(buf, 5700, 7100);
    CHECK(after < before && after > before * 0.5f, "the envelope carries on (%f then %f)", before, after);
    for (i = 5400; i < 5700; i++) { float d = fabsf(buf[i] - buf[i - 1]); if (d > jump) jump = d; }
    for (i = 3000; i < 3300; i++) { float d = fabsf(buf[i] - buf[i - 1]); if (d > norm) norm = d; }
    CHECK(jump < norm * 3.0f, "no click at the boundary (%f vs %f)", jump, norm);
    /* a short decay: the note is gone before the next step */
    legato_setup(&b, 0.05f, 0); run(&b, buf, 11000); CHECK(!b.active, "short decay: voice ended");
    fb = freq_in(buf, 7000, 11000); CHECK(fb == 0.0f, "short decay: nothing sounding after the boundary");
    /* the longer the decay, the more of the next note is heard */
    { float r1, r2;
      legato_setup(&b, 0.60f, 0); run(&b, buf, 22000); r1 = rms_in(buf, 6500, 10500);
      legato_setup(&b, 0.90f, 0); run(&b, buf, 22000); r2 = rms_in(buf, 6500, 10500);
      CHECK(r2 > r1 * 2.0f, "a longer decay leaves more of the next note to hear (%f vs %f)", r2, r1); }
    /* a triggered next step starts its own note, with a new attack */
    legato_setup(&b, 0.9f, 1); run(&b, buf, 22000); fb = freq_in(buf, 6500, 10500);
    CHECK(fb > 515.0f && fb < 532.0f, "a triggered next step plays its own note (%f)", fb);
    CHECK(rms_in(buf, 5700, 6700) > rms_in(buf, 4400, 5400) * 1.2f, "and its attack is new");
    /* a hand-played note keeps its pitch */
    bleep_init(&b, 44100.0f); bleep_set(&b, P_M1_IDX, 0); bleep_set(&b, P_M2_IDX, 0); bleep_set(&b, P_PENV, 0); bleep_set(&b, P_ADEC, 0.9f); bleep_trigger(&b, 60); run(&b, buf, 22050);
    CHECK(b.note_pos == 60.0f, "played notes stay put");
}
/* the note sequence always covers all 16 steps, whatever the length and the triggers */
static void test_note_coverage(void)
{
    Bleep b; int seed, s, lo = 0; BleepProject pr;
    for (seed = 1; seed <= 300; seed++) {
        bleep_init(&b, 44100.0f); bleep_seed(&b, (uint32_t)seed); bleep_set(&b, P_STEPS, 4); bleep_set(&b, P_DENSITY, 0.0f);
        bleep_randomize(&b, RND_ALL); bleep_randomize_scope(&b, RG_NOTE | RG_TRIG);
        for (s = 4; s < BL_STEPS; s++) lo += b.project.step[s].deg != 0;
        bleep_save(&b, &pr); CHECK(bleep_project_valid(&pr), "valid");
    }
    CHECK(lo > 300 * 12 / 2, "steps beyond the length still get random notes (%d of %d)", lo, 300 * 12);
    for (s = 0; s < BL_STEPS; s++) CHECK(bleep_note(&b, s) >= 0 && bleep_note(&b, s) <= 127, "every step has a note");
}

int main(void)
{
    test_params(); test_random(); test_clock_internal(); test_clock_external(); test_voice(); test_lfo(); test_recall_setup(); test_timbre(); test_fx(); test_scope(); test_lfo_sync(); test_locks(); test_legato(); test_note_coverage(); test_determinism(); test_speed();
    printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
