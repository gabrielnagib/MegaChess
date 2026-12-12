/* sfx.h - tiny non-blocking sound-effect player for the PSG (SN76489). See SOUND.md. */
#ifndef SFX_H
#define SFX_H

#include <genesis.h>

enum {
    SFX_CURSOR, SFX_SELECT, SFX_CANCEL, SFX_MOVE, SFX_CAPTURE, SFX_ILLEGAL,
    SFX_PROMOTE, SFX_CHECK, SFX_MATE, SFX_DRAW, SFX_START,
    SFX_COUNT
};

extern const char *const sfx_names[SFX_COUNT];

void sfx_play(u16 id);      /* starts an effect (replaces the one playing) */
void sfx_update(void);      /* call exactly once per frame */
bool sfx_busy(void);

#endif
