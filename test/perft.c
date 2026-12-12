/* Host-side rules test: perft node counts from the standard start position and
   a few well-known positions, plus mate / stalemate / castling / en passant checks. */
#include <stdio.h>
#include <string.h>
#include "chess.h"

static unsigned long perft(const Position *p, int depth)
{
    Move mv[MAX_MOVES];
    int n = chess_legal_moves(p, mv), i;
    unsigned long total = 0;
    if (depth == 1) return n;
    for (i = 0; i < n; i++) { Position q = *p; chess_make(&q, &mv[i]); total += perft(&q, depth - 1); }
    return total;
}

static int load_fen(Position *p, const char *fen)
{
    int f = 0, r = 7; const char *c = fen;
    memset(p, 0, sizeof *p); p->ep = -1;
    for (; *c && *c != ' '; c++)
    {
        if (*c == '/') { r--; f = 0; }
        else if (*c >= '1' && *c <= '8') f += *c - '0';
        else {
            const char *s = "pnbrqk"; const char *q; int col = (*c >= 'a'), t;
            char lc = *c | 32; q = strchr(s, lc); t = q - s + 1;
            p->board[SQ(f, r)] = t | (col ? BLACKBIT : 0); f++;
        }
    }
    c++; p->side = (*c == 'w') ? WHITE : BLACK; c += 2;
    while (*c && *c != ' ') { if (*c == 'K') p->castling |= CASTLE_WK; if (*c == 'Q') p->castling |= CASTLE_WQ;
        if (*c == 'k') p->castling |= CASTLE_BK; if (*c == 'q') p->castling |= CASTLE_BQ; c++; }
    c++;
    if (*c != '-') { p->ep = SQ(c[0] - 'a', c[1] - '1'); }
    return 0;
}

static int fails = 0;
static void check(const char *name, unsigned long got, unsigned long want)
{
    printf("%-28s got %10lu want %10lu %s\n", name, got, want, got == want ? "ok" : "FAIL");
    if (got != want) fails++;
}

int main(void)
{
    Position p;
    chess_init(&p);
    check("startpos d1", perft(&p, 1), 20);
    check("startpos d2", perft(&p, 2), 400);
    check("startpos d3", perft(&p, 3), 8902);
    check("startpos d4", perft(&p, 4), 197281);
    check("startpos d5", perft(&p, 5), 4865609);
    load_fen(&p, "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1");
    check("kiwipete d1", perft(&p, 1), 48);
    check("kiwipete d2", perft(&p, 2), 2039);
    check("kiwipete d3", perft(&p, 3), 97862);
    check("kiwipete d4", perft(&p, 4), 4085603);
    load_fen(&p, "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1");
    check("pos3 d4", perft(&p, 4), 43238);
    check("pos3 d5", perft(&p, 5), 674624);
    load_fen(&p, "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1");
    check("pos4 d3", perft(&p, 3), 9467);
    check("pos4 d4", perft(&p, 4), 422333);
    load_fen(&p, "rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8");
    check("pos5 d3", perft(&p, 3), 62379);
    check("pos5 d4", perft(&p, 4), 2103487);

    /* status checks */
    load_fen(&p, "rnb1kbnr/pppp1ppp/8/4p3/6Pq/5P2/PPPPP2P/RNBQKBNR w KQkq - 1 3");
    check("fool's mate = CHECKMATE", chess_status(&p), ST_CHECKMATE);
    load_fen(&p, "7k/5Q2/6K1/8/8/8/8/8 b - - 0 1");
    check("stalemate", chess_status(&p), ST_STALEMATE);
    load_fen(&p, "4k3/8/8/8/8/8/8/4K3 w - - 0 1");
    check("K v K = draw", chess_status(&p), ST_DRAW_MAT);
    load_fen(&p, "4k3/8/8/8/8/8/4q3/4K3 w - - 0 1");
    check("check status", chess_status(&p), ST_CHECK);
    printf(fails ? "\n%d FAILURES\n" : "\nALL PASSED\n", fails);
    return fails != 0;
}
