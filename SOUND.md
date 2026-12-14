# Playing with the sound effects

All the sounds live in the tables at the top half of [`src/sfx.c`](src/sfx.c). They use the PSG only:
one square-wave channel and the noise channel.

## The visual editor

```sh
make sfx-edit                 # opens http://localhost:8765 in your browser; Ctrl+C in the terminal to stop
```

Every effect shows as a timeline (pitch, volume and the resulting waveform) plus a table of steps. Drag a
line up or down to change its pitch (it snaps to notes; hold Alt for any Hz), drag a block's right edge to
change its length, drag the volume bars, or type into the table. Space plays, and it sounds the same as
`make sfx`, because the page imitates the same chip and player. There are recipes and a random generator to
start from, a PAL/NTSC switch, a "TV speaker" filter, undo, and WAV export.

**Save to sfx.c** writes the tables back into `src/sfx.c` and the enum into `inc/sfx.h`, so new sounds get
their `SFX_` name, table and list entries in the right order for you. Renaming a sound also renames its
`SFX_` constant wherever the game uses it. The editor won't delete a sound the game still plays: remove the
`sfx_play` call first. The previous files are copied to `out/sfx_backup/` on every save. A new sound
plays in the game once you add `sfx_play(SFX_YOURS)` to `src/main.c`; the editor shows that line for you.

Everything below still applies if you'd rather edit `src/sfx.c` by hand.

## The loop: edit, render, listen

```sh
make sfx                      # renders every effect to out/sfx/*.wav (a couple of seconds)
afplay out/sfx/check.wav      # macOS player

make sfx && afplay out/sfx/capture.wav      # edit sfx.c, then repeat this line
```

When you like it, `make run` (emulator) or `make` (and copy `out/rom.bin` to your flash cart).

The WAVs are an imitation of the chip built from the same tables and player as the game. Pitch and
timing are close. The tone on a real console and TV speaker will sound duller or harsher, so make the
final call there.

## When each sound plays

| Name      | Plays when                                             |
|-----------|--------------------------------------------------------|
| `cursor`  | the cursor moves; cycling the promotion menu           |
| `select`  | picking a piece; opening the promotion or restart menu |
| `cancel`  | deselecting or backing out                             |
| `move`    | a normal move (including castling)                     |
| `capture` | a capture                                              |
| `illegal` | an illegal square, or a piece with no moves            |
| `promote` | a pawn is promoted                                     |
| `check`   | the move gives check                                   |
| `mate`    | checkmate                                              |
| `draw`    | stalemate or another draw                              |
| `start`   | a new game                                             |

A move plays only one sound: mate, draw, check, promote, capture, move, in that order of priority.

## The building blocks

Each effect is a list of steps ending in `END`:

| Step                                   | Meaning                                      |
|----------------------------------------|----------------------------------------------|
| `TONE(hz, volume, frames)`             | a steady beep                                |
| `SWEEP(hz, hz_per_frame, volume, frames)` | a beep that slides up (+) or down (-)     |
| `NOISE(rate, volume, frames)`          | `HISS` (bright), `MID` or `RUMBLE` (low)     |
| `REST(frames)`                         | silence                                      |

* **volume**: 0 to 15, where 15 is loudest. Each step down is about 2 dB.
* **frames**: 60 per second (50 on PAL, so everything is a bit slower there). Maximum 255.
* **hz**: at least 110 (the chip can't go lower). Very high notes get slightly out of tune, because
  the chip can only divide its clock by whole numbers.

Handy notes: C4 262, D4 294, E4 330, F4 349, G4 392, A4 440, B4 494. Double a number to go up an
octave, halve it to go down.

## Recipes to try

Paste one over an existing effect, keeping its name (note that `select` is spelled `select_` in C):

```c
/* coin pickup */
static const Step select_[] = { TONE(988, 13, 4), TONE(1319, 13, 12), END };

/* laser */
static const Step capture[] = { SWEEP(1600, -110, 14, 13), END };

/* explosion: noise that fades out */
static const Step capture[] = { NOISE(MID, 15, 6), NOISE(RUMBLE, 13, 8), NOISE(RUMBLE, 9, 10),
                                NOISE(RUMBLE, 5, 12), END };

/* siren */
static const Step check[]   = { SWEEP(500, 40, 13, 12), SWEEP(980, -40, 13, 12),
                                SWEEP(500, 40, 13, 12), END };
```

Tricks:
* **Softer, less "beepy" endings:** repeat the last note with falling volume (`14`, `9`, `5`). The `mate`
  jingle does this.
* **Percussive hits:** a very short `NOISE` (2 or 3 frames) before a low `TONE`, like `move`.
* **Arpeggio "chords":** alternate notes every 2 frames, e.g. `TONE(C5,..,2), TONE(E5,..,2), TONE(G5,..,2)`.

## Adding a new effect

`make sfx-edit` does steps 1 to 3 for you (**＋ New**, then **Save**). By hand:

1. Add a name to the `enum` in `inc/sfx.h`, before `SFX_COUNT`.
2. Write its `static const Step` table in `src/sfx.c`.
3. Add the table to `effects[]` and a name to `sfx_names[]`, **in the same position** as in the enum.
4. Call `sfx_play(SFX_YOURS)` where it should happen in `src/main.c`.

`make sfx` renders it automatically.

## Limits, and where to go next

* One effect plays at a time, and a new one replaces the old one. The exception is the cursor tick,
  which never interrupts anything.
* The PSG has two more square-wave channels that are unused. Using them would give real chords or
  music under the effects: add a channel field to `Step`, or run a second player.
* For FM instruments or recorded samples you'd move to SGDK's XGM2 driver, which runs on the Z80.
  That is untested with this toolchain.
