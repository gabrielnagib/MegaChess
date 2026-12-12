/* Renders every effect in src/sfx.c to out/sfx/<name>.wav by imitating the SN76489 PSG.
   It compiles the real sfx.c, so what you hear is driven by the same tables and player as the ROM. */
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <sys/stat.h>
#include "sfx.h"

#define RATE   44100
#define CLOCK  3579545.0        /* NTSC PSG clock */

static int period[3], att[4] = { 15, 15, 15, 15 }, noiseRate;
static unsigned lfsr = 0x8000;

void PSG_setEnvelope(u8 ch, u8 v) { att[ch] = v; }
void PSG_setFrequency(u8 ch, u16 hz) { period[ch] = hz ? (int)(CLOCK / (hz * 32)) : 0; }
void PSG_setNoise(u8 type, u8 f) { noiseRate = f; lfsr = 0x8000; }

static double level(int a) { return a >= 15 ? 0 : 0.35 * pow(10, -2.0 * a / 20); }   /* 2 dB per step */

static void render(const char *path, u16 id)
{
    static short pcm[RATE * 10];
    double tonePhase = 0, noisePhase = 0;
    int n = 0;

    sfx_play(id);
    for (;;)
    {
        sfx_update();
        if (!sfx_busy() || n + RATE / 60 > RATE * 10) break;
        for (int i = 0; i < RATE / 60; i++)
        {
            double v = 0;
            if (period[0] > 0)
            {
                tonePhase = fmod(tonePhase + CLOCK / (32.0 * period[0]) / RATE, 1.0);
                v += tonePhase < 0.5 ? level(att[0]) : -level(att[0]);
            }
            noisePhase += CLOCK / (512 << noiseRate) / RATE;
            while (noisePhase >= 1)
            {
                lfsr = (lfsr >> 1) | (((lfsr ^ (lfsr >> 3)) & 1) << 15);
                noisePhase -= 1;
            }
            v += (lfsr & 1) ? level(att[3]) : -level(att[3]);
            pcm[n++] = (short)(v * 30000);
        }
    }

    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); exit(1); }
    unsigned data = n * 2, riff = 36 + data, fmtLen = 16, rate = RATE, bytes = RATE * 2;
    unsigned short pcmTag = 1, chans = 1, align = 2, bits = 16;
    fwrite("RIFF", 1, 4, f); fwrite(&riff, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); fwrite(&fmtLen, 4, 1, f);
    fwrite(&pcmTag, 2, 1, f); fwrite(&chans, 2, 1, f); fwrite(&rate, 4, 1, f); fwrite(&bytes, 4, 1, f);
    fwrite(&align, 2, 1, f); fwrite(&bits, 2, 1, f); fwrite("data", 1, 4, f); fwrite(&data, 4, 1, f);
    fwrite(pcm, 2, n, f);
    fclose(f);
    printf("%-28s %4.2f s\n", path, (double)n / RATE);
}

int main(void)
{
    mkdir("out", 0755);
    mkdir("out/sfx", 0755);
    for (u16 id = 0; id < SFX_COUNT; id++)
    {
        char path[128];
        snprintf(path, sizeof path, "out/sfx/%s.wav", sfx_names[id]);
        render(path, id);
    }
    return 0;
}
