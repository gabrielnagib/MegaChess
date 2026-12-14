/* Host-side tests for the computer opponent: its move generator against known perft counts,
   tactics, and complete games checked move by move against the rules engine in chess.c. */
#include <stdio.h>
#include <stdlib.h>
#include "chess.h"
#include "ai.h"
#include "fen.h"

static int fails = 0;
static void expect(const char *name, int ok)
{
    printf("%-44s %s\n", name, ok ? "ok" : "FAIL");
    if (!ok) fails++;
}

static const char *uci(const Move *m)
{
    static char s[8];
    sprintf(s, "%c%d%c%d", 'a' + SQ_FILE(m->from), 1 + SQ_RANK(m->from), 'a' + SQ_FILE(m->to), 1 + SQ_RANK(m->to));
    return s;
}

static void best(const char *name, const char *fen, int depth, const char *want)
{
    Position p;
    Move m;
    AiConfig c = { 0 };
    char label[96];
    c.max_depth = depth;
    load_fen(&p, fen);
    int ok = ai_search(&p, &c, &m) && strstr(want, uci(&m)) != NULL;
    snprintf(label, sizeof label, "%s: %s (%lu nodes)", name, uci(&m), ai_nodes);
    expect(label, ok);
}

static int is_legal(const Position *p, const Move *m)
{
    Move mv[MAX_MOVES];
    int n = chess_legal_moves(p, mv), i;
    for (i = 0; i < n; i++)
        if (mv[i].from == m->from && mv[i].to == m->to && mv[i].promo == m->promo && mv[i].flags == m->flags) return 1;
    return 0;
}

static void perft_check(const char *fen, int depth, unsigned long want)
{
    Position p;
    char label[64];
    load_fen(&p, fen);
    unsigned long got = ai_perft(&p, depth);
    snprintf(label, sizeof label, "perft d%d = %lu", depth, got);
    expect(label, got == want);
}

int main(void)
{
    perft_check("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", 5, 4865609);
    perft_check("r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1", 4, 4085603);
    perft_check("8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1", 5, 674624);
    perft_check("r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1", 4, 422333);
    perft_check("rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8", 4, 2103487);

    best("mate in 1", "6k1/5ppp/8/8/8/8/8/R5K1 w - - 0 1", 1, "a1a8");
    best("mate in 1 (black)", "r5k1/8/8/8/8/8/5PPP/6K1 b - - 0 1", 3, "a8a1");
    best("mate in 2", "7k/8/8/8/8/8/R7/1R4K1 w - - 0 1", 4, "a2a7 b1b7");     /* two solutions */
    best("takes the free queen", "4k3/8/8/3q4/8/8/3R4/4K3 w - - 0 1", 3, "d2d5");
    best("promotes", "8/P6k/8/8/8/8/6K1/8 w - - 0 1", 3, "a7a8");

    /* whole games: every move must be legal according to chess.c */
    int illegal = 0, mates = 0, games, plies = 0;
    for (games = 0; games < 40; games++)
    {
        Position p;
        static aiu32 hist[400];
        int ply, st = ST_NORMAL;
        chess_init(&p);
        for (ply = 0; ply < 300; ply++)
        {
            Move m;
            AiConfig c = { 0 };
            st = chess_status(&p);
            if (st != ST_NORMAL && st != ST_CHECK) break;
            c.max_depth = 1 + (games + p.side) % 3;
            c.jitter = 30;
            c.seed = games * 1000 + ply + 1;
            c.history = hist;
            c.nhistory = ply;
            hist[ply] = ai_hash(&p);
            if (!ai_search(&p, &c, &m) || !is_legal(&p, &m)) { illegal++; break; }
            chess_make(&p, &m);
        }
        plies += ply;
        if (st == ST_CHECKMATE) mates++;
    }
    printf("self-play: %d games, %d plies, %d ended in mate\n", games, plies, mates);
    expect("every self-play move was legal", illegal == 0);

    printf(fails ? "\n%d FAILURES\n" : "\nALL PASSED\n", fails);
    return fails != 0;
}
