# MEGA CHESS

Chess for the Sega Mega Drive / Genesis, for two players or against the CPU, written in C with [SGDK](https://github.com/Stephane-D/SGDK) 2.11.

## Play

| Button       | Action                                                            |
|--------------|-------------------------------------------------------------------|
| D-Pad        | Move the cursor                                                   |
| A or C       | Select a piece / move it to a highlighted square / confirm        |
| B            | Cancel selection (or back out of a menu)                          |
| START        | Start a game. Mid-game it asks "TO MENU?" (A = yes, B = no)       |

Either controller works for either side (pass the pad, or use two).

### Title menu

Up/down picks a setting, left/right changes it, START (or A) begins.

| Setting  | Choices                                                        |
|----------|----------------------------------------------------------------|
| MODE     | 2 PLAYERS, VS CPU                                              |
| LEVEL    | EASY, NORMAL, HARD (CPU games only)                            |
| YOU PLAY | WHITE, BLACK (CPU games only; Black plays from the bottom)     |

| Level  | How it plays                                               | Thinking time   |
|--------|------------------------------------------------------------|-----------------|
| EASY   | Looks one move ahead (plus captures), often picks loosely  | about a second  |
| NORMAL | Looks three moves ahead                                    | up to 6 seconds |
| HARD   | Searches as deep as it can, usually 3-4 moves in openings  | up to 15 seconds |

A "move ahead" here means one side's move, and checks are looked at one move further. Pressing START while the CPU is
thinking interrupts it.

* Selecting a piece highlights it and marks every **legal** destination: a green dot for a quiet move, a red square for a capture.
* Illegal moves can't be made - pieces pinned to the king, moves that leave you in check, castling through check, etc. are simply not offered, and clicking elsewhere shows `ILLEGAL`.
* Full rules: castling, en passant, promotion (choose Q/R/B/N from a menu), check, **checkmate**, stalemate, fifty-move rule and dead-position draws.
* The side panel shows whose turn it is, a **turn timer** (counts up from 00:00, resets after every move, paused while the restart prompt is open) and how long each side took on its previous turn.
* The king's square turns red when in check; the last move is tinted.

## Build

```sh
brew install m68k-elf-gcc blastem   # cross compiler + emulator (macOS)
make          # -> out/rom.bin
make run      # build + launch in BlastEm
make test     # rules and CPU opponent tests (host)
make sim      # run the game logic against a mock VDP (see test/)
make sfx      # render the sound effects to WAV (see SOUND.md)
make gfx      # regenerate piece graphics (tools/gen_gfx.py)
```

SGDK is expected at `~/Workspace/SGDK` (override with `make GDK=/path/to/SGDK`). SGDK is never modified: the first
build compiles the SGDK library with your local toolchain into `out/sgdk/` and builds the two helper tools it needs
(`sjasm`, `bintos`) into `.tools/`, because SGDK only ships Windows binaries and a prebuilt library from a different GCC.
See the comment at the top of the `Makefile` for the compiler-flag caveats (LTO and `-O2/-O3` on the SGDK library
break boot with GCC 16).

## Layout

| Path                  | What                                                                              |
|-----------------------|-----------------------------------------------------------------------------------|
| `src/chess.c`, `inc/chess.h` | Rules engine. No SGDK dependency; verified with perft (`make test`).        |
| `src/ai.c`, `inc/ai.h` | CPU opponent: alpha-beta search on its own fast board. No SGDK dependency.        |
| `src/main.c`          | UI, input, turn timer, game flow, rendering (plane A squares, sprites for pieces). |
| `src/sfx.c`           | PSG sound effects and their tiny player. Guide: [SOUND.md](SOUND.md).              |
| `tools/gen_gfx.py`    | Draws the six piece silhouettes + board tiles and emits `src/gfx_data.c`.          |
| `test/`               | `perft.c` rules tests, `ai_test.c` CPU tests; `shim/` + `render.py` = headless mock-VDP harness that plays scripted games and renders PNGs. |
