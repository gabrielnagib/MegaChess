/*
 * sfx.c - PSG sound effects. Edit the tables below, then `make sfx` to hear them on your computer
 * (SOUND.md has the full guide).
 *
 * An effect is a list of steps, played one after another, ending with END:
 *   TONE(hz, volume, frames)            square wave            hz: 110..8000
 *   SWEEP(hz, hz_per_frame, vol, frames) square wave that slides (negative = downwards)
 *   NOISE(rate, volume, frames)         white noise            rate: HISS, MID or RUMBLE
 *   REST(frames)                        silence
 * volume: 0 (silent) .. 15 (loudest).   frames: 1/60 s each (1/50 on PAL consoles), 1..255.
 */
#include "sfx.h"

#define TONE_CH   0     /* PSG square-wave channel used by the effects */
#define NOISE_CH  3     /* the PSG noise channel */

#define HISS   1        /* noise rates (value + 1 of PSG_NOISE_FREQ_CLOCK2/4/8) */
#define MID    2
#define RUMBLE 3

typedef struct {
    u16 freq;           /* Hz */
    s16 slide;          /* Hz added every frame */
    u8  volume;         /* 0..15 */
    u8  frames;         /* 0 = end of effect */
    u8  noise;          /* 0 = tone, else HISS / MID / RUMBLE */
} Step;

#define TONE(hz, vol, n)          { (hz), 0, (vol), (n), 0 }
#define SWEEP(hz, slide, vol, n)  { (hz), (slide), (vol), (n), 0 }
#define NOISE(rate, vol, n)       { 0, 0, (vol), (n), (rate) }
#define REST(n)                   { 0, 0, 0, (n), 0 }
#define END                       { 0, 0, 0, 0, 0 }

/* note frequencies, so jingles are readable */
#define G4  392
#define C5  523
#define E5  659
#define G5  784
#define A5  880
#define C6  1047
#define E6  1319

/* ------------------------------------------------------------------ the sounds */
static const Step cursor[]  = { TONE(1800, 7, 2), END };
static const Step select_[] = { TONE(E5, 11, 3), TONE(A5, 11, 5), END };
static const Step cancel[]  = { TONE(A5, 10, 3), TONE(E5, 10, 5), END };
static const Step move[]    = { NOISE(MID, 12, 2), TONE(220, 13, 3), TONE(220, 8, 3), END };
static const Step capture[] = { NOISE(HISS, 15, 3), NOISE(RUMBLE, 13, 5), SWEEP(300, -16, 13, 10), END };
static const Step illegal[] = { TONE(130, 13, 6), REST(3), TONE(130, 13, 9), END };
static const Step promote[] = { SWEEP(400, 60, 12, 12), TONE(C6, 12, 4), TONE(E6, 12, 10), END };
static const Step check[]   = { TONE(A5, 14, 6), REST(2), TONE(A5, 14, 6), REST(2), TONE(C6, 14, 12), END };
static const Step mate[]    = { TONE(C5, 14, 8), TONE(E5, 14, 8), TONE(G5, 14, 8), TONE(C6, 14, 14),
                                REST(4), TONE(G5, 14, 7), TONE(C6, 15, 20), TONE(C6, 9, 10),
                                TONE(C6, 5, 10), END };
static const Step draw[]    = { TONE(E5, 12, 12), TONE(C5, 12, 12), TONE(G4, 12, 24), END };
static const Step start[]   = { TONE(C5, 12, 5), TONE(G5, 12, 5), TONE(C6, 12, 10), END };

/* same order as the SFX_* enum in sfx.h */
static const Step *const effects[SFX_COUNT] = {
    cursor, select_, cancel, move, capture, illegal, promote, check, mate, draw, start
};
const char *const sfx_names[SFX_COUNT] = {
    "cursor", "select", "cancel", "move", "capture", "illegal", "promote", "check", "mate", "draw", "start"
};

/* ------------------------------------------------------------------ player */
static const Step *cur;         /* step being played, NULL when idle */
static u16 playing;             /* effect id */
static u16 age;                 /* frames spent in the current step */

static void silence(void)
{
    PSG_setEnvelope(TONE_CH, PSG_ENVELOPE_MIN);
    PSG_setEnvelope(NOISE_CH, PSG_ENVELOPE_MIN);
}

void sfx_play(u16 id)
{
    /* the cursor tick is frequent and unimportant: never let it cut another effect short */
    if (id == SFX_CURSOR && cur && playing != SFX_CURSOR) return;
    silence();
    cur = effects[id];
    playing = id;
    age = 0;
}

bool sfx_busy(void) { return cur != NULL; }

void sfx_update(void)
{
    if (!cur) return;
    if (age >= cur->frames) { cur++; age = 0; }
    if (!cur->frames) { silence(); cur = NULL; return; }

    /* the PSG volume register is an attenuation: 0 = loudest, 15 = off */
    u8 attenuation = PSG_ENVELOPE_MIN - cur->volume;

    if (cur->noise)
    {
        PSG_setEnvelope(TONE_CH, PSG_ENVELOPE_MIN);
        if (age == 0) PSG_setNoise(PSG_NOISE_TYPE_WHITE, cur->noise - 1);
        PSG_setEnvelope(NOISE_CH, attenuation);
    }
    else
    {
        s32 hz = cur->freq + (s32)cur->slide * age;
        if (hz < 110) hz = 110;     /* lowest pitch the 10-bit tone register can hold */
        PSG_setEnvelope(NOISE_CH, PSG_ENVELOPE_MIN);
        if (cur->freq) PSG_setFrequency(TONE_CH, (u16)hz);
        PSG_setEnvelope(TONE_CH, attenuation);
    }
    age++;
}
