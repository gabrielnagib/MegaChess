/* Minimal host-side stand-in for SGDK's <genesis.h>: just the VDP/joypad calls main.c uses, backed
   by a software model of VRAM / planes / CRAM / sprite table so test/render.py can draw frames. */
#ifndef SHIM_GENESIS_H
#define SHIM_GENESIS_H
#include <stdint.h>
#include <stddef.h>
#include <string.h>

typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32;
typedef int8_t s8; typedef int16_t s16; typedef int32_t s32;
typedef volatile uint32_t vu32;
typedef int bool;
#define TRUE 1
#define FALSE 0

#define TILE_ATTR_FULL(pal, prio, flipV, flipH, index) \
    (((flipH) << 11) + ((flipV) << 12) + ((pal) << 13) + ((prio) << 15) + (index))
#define SPRITE_SIZE(w, h) ((((w) - 1) << 2) | ((h) - 1))
#define PAL0 0
#define PAL1 1
#define PAL2 2
#define PAL3 3
typedef enum { BG_B = 0, BG_A = 1 } VDPPlane;
typedef enum { CPU, DMA, DMA_QUEUE } TransferMethod;
#define TILE_MAX_NUM 1536
#define FONT_LENGTH 96
#define TILE_FONT_INDEX (TILE_MAX_NUM - FONT_LENGTH)
#define TILE_USER_INDEX (16 + FONT_LENGTH)
#define IS_PAL_SYSTEM 0

#define BUTTON_UP 0x0001
#define BUTTON_DOWN 0x0002
#define BUTTON_LEFT 0x0004
#define BUTTON_RIGHT 0x0008
#define BUTTON_B 0x0010
#define BUTTON_C 0x0020
#define BUTTON_A 0x0040
#define BUTTON_START 0x0080
#define JOY_1 0
#define JOY_2 1

extern vu32 vtimer;

void VDP_loadTileData(const u32 *data, u16 index, u16 num, TransferMethod tm);
void PAL_setPalette(u16 numPal, const u16 *pal, TransferMethod tm);
void VDP_fillTileMapRect(VDPPlane plane, u16 tile, u16 x, u16 y, u16 w, u16 h);
void VDP_setTileMapXY(VDPPlane plane, u16 tile, u16 x, u16 y);
void VDP_setTextPalette(u16 pal);
void VDP_drawText(const char *str, u16 x, u16 y);
void VDP_clearText(u16 x, u16 y, u16 w);
void VDP_clearTextArea(u16 x, u16 y, u16 w, u16 h);
void VDP_resetSprites(void);
void VDP_setSprite(u16 index, s16 x, s16 y, u8 size, u16 attribut);
void VDP_setSpritePosition(u16 index, s16 x, s16 y);
void VDP_setSpriteLink(u16 index, u8 link);
typedef struct { s16 y; u8 size; u8 link; u16 attribut; s16 x; } VDPSprite;
VDPSprite *VDP_linkSprites(u16 index, u16 num);
void VDP_updateSprites(u16 num, TransferMethod tm);
u16 JOY_readJoypad(u16 joy);
void JOY_update(void);
#define PSG_ENVELOPE_MIN 15
#define PSG_ENVELOPE_MAX 0
#define PSG_NOISE_TYPE_WHITE 1
void PSG_setEnvelope(u8 channel, u8 value);
void PSG_setFrequency(u8 channel, u16 value);
void PSG_setNoise(u8 type, u8 frequency);
bool SYS_doVBlankProcess(void);
#endif
