/* Host-side driver: runs main.c's game loop against a software VDP model, feeds it a scripted
   sequence of button presses and dumps frames ("shot") for test/render.py.
   Script lines:  press <BTN> [count] | hold <BTN> <frames> | wait <frames> | shot <file>
   BTN = UP DOWN LEFT RIGHT A B C START */
#include <stdio.h>
#include <stdlib.h>
#include "genesis.h"

vu32 vtimer;
static u32 vram[2048][8];
static u16 planeA[64 * 32], planeB[64 * 32];
static u16 cram[64];
static VDPSprite spr[80];
static u16 sprCount;
static u16 textBase;
static u16 joyState;

void VDP_loadTileData(const u32 *d, u16 index, u16 num, TransferMethod tm) { memcpy(vram[index], d, num * 32); }
void PAL_setPalette(u16 n, const u16 *p, TransferMethod tm) { memcpy(&cram[n * 16], p, 32); }
static u16 *plane(VDPPlane p) { return p == BG_A ? planeA : planeB; }
void VDP_setTileMapXY(VDPPlane p, u16 t, u16 x, u16 y) { plane(p)[y * 64 + x] = t; }
void VDP_fillTileMapRect(VDPPlane p, u16 t, u16 x, u16 y, u16 w, u16 h)
{ for (u16 j = 0; j < h; j++) for (u16 i = 0; i < w; i++) plane(p)[(y + j) * 64 + x + i] = t; }
void VDP_setTextPalette(u16 pal) { textBase = (textBase & ~(3 << 13)) | ((pal & 3) << 13); }
void VDP_drawText(const char *s, u16 x, u16 y)
{ for (; *s; s++, x++) planeA[y * 64 + x] = textBase + TILE_FONT_INDEX + (*s - 32); }
void VDP_clearText(u16 x, u16 y, u16 w) { for (u16 i = 0; i < w; i++) planeA[y * 64 + x + i] = textBase + TILE_FONT_INDEX; }
void VDP_clearTextArea(u16 x, u16 y, u16 w, u16 h) { for (u16 j = 0; j < h; j++) VDP_clearText(x, y + j, w); }
void VDP_resetSprites(void) { memset(spr, 0, sizeof spr); sprCount = 0; }
void VDP_setSprite(u16 i, s16 x, s16 y, u8 size, u16 a)
{ spr[i].y = y + 0x80; spr[i].size = size; spr[i].attribut = a; spr[i].x = x + 0x80; }
void VDP_setSpritePosition(u16 i, s16 x, s16 y) { spr[i].y = y + 0x80; spr[i].x = x + 0x80; }
void VDP_setSpriteLink(u16 i, u8 l) { spr[i].link = l; }
VDPSprite *VDP_linkSprites(u16 index, u16 num)
{ VDPSprite *s = &spr[index]; u8 ind = index; while (num--) { ind++; s->link = ind; s++; } return s; }
void VDP_updateSprites(u16 num, TransferMethod tm) { sprCount = num; }
u16 JOY_readJoypad(u16 joy) { return joy == JOY_1 ? joyState : 0; }
void JOY_update(void) {}

/* sound is not emulated here; see tools/sfx_preview.c */
void PSG_setEnvelope(u8 ch, u8 v) {}
void PSG_setFrequency(u8 ch, u16 hz) {}
void PSG_setNoise(u8 type, u8 f) {}

static void dump(const char *path)
{
    FILE *f = fopen(path, "wb");
    fwrite(vram, sizeof vram, 1, f);
    fwrite(planeA, sizeof planeA, 1, f);
    fwrite(planeB, sizeof planeB, 1, f);
    fwrite(cram, sizeof cram, 1, f);
    fwrite(&sprCount, 2, 1, f);
    fwrite(spr, sizeof spr, 1, f);
    fclose(f);
}

/* ---- script ---- */
typedef struct { char op; u16 btn; int n; char file[256]; } Step;
static Step steps[4096]; static int nsteps, cur, remaining, phase;

static u16 btn(const char *s)
{
    static const struct { const char *n; u16 v; } t[] = { {"UP",1},{"DOWN",2},{"LEFT",4},{"RIGHT",8},
        {"B",0x10},{"C",0x20},{"A",0x40},{"START",0x80},{0,0} };
    for (int i = 0; t[i].n; i++) if (!strcmp(t[i].n, s)) return t[i].v;
    fprintf(stderr, "bad button %s\n", s); exit(2);
}

static void load(const char *path)
{
    char line[512], a[64], b[64], c[256];
    FILE *f = fopen(path, "r");
    if (!f) { perror(path); exit(2); }
    while (fgets(line, sizeof line, f))
    {
        int n = sscanf(line, "%63s %63s %255s", a, b, c);
        Step *s = &steps[nsteps];
        if (n < 1 || a[0] == '#') continue;
        if (!strcmp(a, "press")) { s->op = 'p'; s->btn = btn(b); s->n = n > 2 ? atoi(c) : 1; }
        else if (!strcmp(a, "hold")) { s->op = 'h'; s->btn = btn(b); s->n = atoi(c); }
        else if (!strcmp(a, "wait")) { s->op = 'w'; s->n = atoi(b); }
        else if (!strcmp(a, "shot")) { s->op = 's'; strcpy(s->file, b); }
        else { fprintf(stderr, "bad line: %s", line); exit(2); }
        nsteps++;
    }
    fclose(f);
}

/* one call per emulated frame */
bool SYS_doVBlankProcess(void)
{
    vtimer++;
    for (;;)
    {
        if (cur >= nsteps) exit(0);
        Step *s = &steps[cur];
        switch (s->op)
        {
        case 's': dump(s->file); cur++; continue;
        case 'w': if (!remaining) remaining = s->n; joyState = 0;
                  if (--remaining == 0) cur++; return TRUE;
        case 'h': if (!remaining) remaining = s->n; joyState = s->btn;
                  if (--remaining == 0) { cur++; } return TRUE;
        case 'p': /* press: 2 frames down, 2 frames up, repeated n times */
                  if (!remaining) { remaining = s->n * 4; }
                  joyState = ((remaining - 1) % 4 >= 2) ? s->btn : 0;
                  if (--remaining == 0) { cur++; joyState = 0; } return TRUE;
        }
    }
}

int game_main(bool);
int main(int argc, char **argv)
{
    if (argc < 2) { fprintf(stderr, "usage: shim script.txt\n"); return 2; }
    load(argv[1]);
    return game_main(TRUE);
}
