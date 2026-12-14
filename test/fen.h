/* minimal FEN loader shared by the host tests */
#include <string.h>
#include "chess.h"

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
