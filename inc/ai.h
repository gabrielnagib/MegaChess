/*
 * ai.h - the computer opponent. Plain C (no SGDK dependency) so it can be tested on the host.
 *
 * It keeps its own compact board with make/unmake, because chess.c (which copies the whole position
 * for every candidate move) is too slow to search with on a 7.6 MHz 68000. test/ai_test.c checks that
 * both generate exactly the same moves.
 */
#ifndef AI_H
#define AI_H

#include "chess.h"

typedef unsigned long aiu32;

/* return values of the poll callback */
#define AI_CONTINUE 0
#define AI_STOP     1   /* time is up: play the best move found so far */
#define AI_CANCEL   2   /* throw the search away */

typedef struct {
    cu8   max_depth;        /* full-width search depth in plies (captures are searched beyond it) */
    cu16  jitter;           /* random score noise in centipawns: variety, and weaker play when large */
    aiu32 node_limit;       /* stop after this many positions (0 = no limit) */
    aiu32 seed;             /* random seed */
    const aiu32 *history;   /* ai_hash() of earlier positions, to avoid repeating them */
    cu16  nhistory;
    int (*poll)(void);      /* called every few positions; may be NULL */
} AiConfig;

/* finds a move for p->side. Returns 1 and fills `out`, or 0 if cancelled / there is no legal move. */
int ai_search(const Position *p, const AiConfig *cfg, Move *out);

/* position fingerprint for repetition avoidance */
aiu32 ai_hash(const Position *p);

/* for tests */
aiu32 ai_perft(const Position *p, int depth);
extern aiu32 ai_nodes;      /* positions visited by the last search */
extern int   ai_depth;      /* last fully searched depth */
extern int   ai_score;      /* score of the chosen move, centipawns, side to move's view */

#endif
