/* renders a few bars of every engine to a WAV: ./demo out_dir */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "bleep.h"
static void wav(const char *path, const float *x, int n)
{
    FILE *f = fopen(path, "wb"); uint32_t sr = 44100, br = sr * 2, ds = (uint32_t)n * 2, rs = 36 + ds; uint16_t one = 1, bits = 16, ba = 2; uint32_t fmt = 16; int i;
    fwrite("RIFF", 1, 4, f); fwrite(&rs, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); fwrite(&fmt, 4, 1, f); fwrite(&one, 2, 1, f); fwrite(&one, 2, 1, f);
    fwrite(&sr, 4, 1, f); fwrite(&br, 4, 1, f); fwrite(&ba, 2, 1, f); fwrite(&bits, 2, 1, f); fwrite("data", 1, 4, f); fwrite(&ds, 4, 1, f);
    for (i = 0; i < n; i++) { float v = x[i] * 0.9f; int16_t s = (int16_t)(v > 1 ? 32767 : v < -1 ? -32767 : v * 32767); fwrite(&s, 2, 1, f); }
    fclose(f);
}
int main(int argc, char **argv)
{
    static Bleep b; static float all[44100 * 80], blk[128];
    int e, total = 0;
    const char *dir = argc > 1 ? argv[1] : ".";
    for (e = 0; e < PE_COUNT; e++) {
        int n = 44100 * 9, i, off = total; char path[256];
        bleep_init(&b, 44100.0f); bleep_preset(&b, e);
        bleep_set(&b, P_TEMPO, 126); bleep_set(&b, P_SCALE, 3); bleep_set(&b, P_OCT, e == PE_KICK ? 0 : 0);
        bleep_seed(&b, 42u + (uint32_t)e); bleep_randomize(&b, RND_ALL);
        if (e == PE_KICK) { int s; for (s = 0; s < 16; s++) { b.project.step[s].trig = (s % 4) == 0; b.project.step[s].deg = 0; } }
        if (e == PE_HAT) { int s; for (s = 0; s < 16; s++) { b.project.step[s].trig = (s % 2) == 1; b.project.step[s].deg = 0; } }
        bleep_start(&b);
        for (i = 0; i < n; i += 128) { int j; bleep_process(&b, blk, 128); for (j = 0; j < 128; j++) all[off + i + j] = blk[j]; }
        snprintf(path, sizeof path, "%s/plaits-%d-%s.wav", dir, e + 1, e == 0 ? "analog" : e == 1 ? "waveshaper" : e == 2 ? "modal" : e == 3 ? "string" : e == 4 ? "kick" : e == 5 ? "wavetable" : "hihat");
        wav(path, all + off, n);
        total += n;
    }
    return 0;
}
