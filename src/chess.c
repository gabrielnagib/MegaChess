#include "chess.h"

static const cs8 KNIGHT_DF[8] = { 1, 2, 2, 1, -1, -2, -2, -1 };
static const cs8 KNIGHT_DR[8] = { 2, 1, -1, -2, -2, -1, 1, 2 };
static const cs8 KING_DF[8]   = { 1, 1, 1, 0, -1, -1, -1, 0 };
static const cs8 KING_DR[8]   = { 1, 0, -1, -1, -1, 0, 1, 1 };
/* sliding directions: first 4 are rook (orthogonal), last 4 bishop (diagonal) */
static const cs8 DIR_DF[8] = { 1, -1, 0, 0, 1, 1, -1, -1 };
static const cs8 DIR_DR[8] = { 0, 0, 1, -1, 1, -1, 1, -1 };

void chess_init(Position *p)
{
    static const cu8 back[8] = { ROOK, KNIGHT, BISHOP, QUEEN, KING, BISHOP, KNIGHT, ROOK };
    int i;
    for (i = 0; i < 64; i++) p->board[i] = EMPTY;
    for (i = 0; i < 8; i++)
    {
        p->board[SQ(i, 0)] = back[i];
        p->board[SQ(i, 1)] = PAWN;
        p->board[SQ(i, 6)] = PAWN | BLACKBIT;
        p->board[SQ(i, 7)] = back[i] | BLACKBIT;
    }
    p->side = WHITE;
    p->castling = CASTLE_WK | CASTLE_WQ | CASTLE_BK | CASTLE_BQ;
    p->ep = -1;
    p->halfmove = 0;
    p->fullmove = 1;
}

/* is square `sq` attacked by any piece of color `by`? */
static int attacked(const Position *p, int sq, int by)
{
    int f = SQ_FILE(sq), r = SQ_RANK(sq), i, nf, nr;
    cu8 bb = by ? BLACKBIT : 0;

    /* pawns: a white pawn attacks upward, so it sits one rank below the target */
    nr = by == WHITE ? r - 1 : r + 1;
    if (nr >= 0 && nr < 8)
    {
        if (f > 0 && p->board[SQ(f - 1, nr)] == (PAWN | bb)) return 1;
        if (f < 7 && p->board[SQ(f + 1, nr)] == (PAWN | bb)) return 1;
    }
    for (i = 0; i < 8; i++)
    {
        nf = f + KNIGHT_DF[i]; nr = r + KNIGHT_DR[i];
        if (nf >= 0 && nf < 8 && nr >= 0 && nr < 8 && p->board[SQ(nf, nr)] == (KNIGHT | bb)) return 1;
        nf = f + KING_DF[i]; nr = r + KING_DR[i];
        if (nf >= 0 && nf < 8 && nr >= 0 && nr < 8 && p->board[SQ(nf, nr)] == (KING | bb)) return 1;
    }
    for (i = 0; i < 8; i++)
    {
        cu8 a = i < 4 ? ROOK : BISHOP;
        nf = f + DIR_DF[i]; nr = r + DIR_DR[i];
        while (nf >= 0 && nf < 8 && nr >= 0 && nr < 8)
        {
            cu8 pc = p->board[SQ(nf, nr)];
            if (pc)
            {
                if (PIECE_COLOR(pc) == by && (PIECE_TYPE(pc) == a || PIECE_TYPE(pc) == QUEEN)) return 1;
                break;
            }
            nf += DIR_DF[i]; nr += DIR_DR[i];
        }
    }
    return 0;
}

int chess_in_check(const Position *p, int side)
{
    int i;
    cu8 k = KING | (side ? BLACKBIT : 0);
    for (i = 0; i < 64; i++)
        if (p->board[i] == k) return attacked(p, i, side ^ 1);
    return 0;
}

static void add(Move *out, int *n, int from, int to, int promo, int flags)
{
    out[*n].from = from; out[*n].to = to; out[*n].promo = promo; out[*n].flags = flags;
    (*n)++;
}

/* pseudo-legal moves of the piece on `from` (king-safety is not checked here,
   except that castling requires the king not to start in / pass through check) */
static int gen_piece(const Position *p, int from, Move *out)
{
    int n = 0, i, nf, nr;
    cu8 pc = p->board[from], type = PIECE_TYPE(pc);
    int col = PIECE_COLOR(pc);
    int f = SQ_FILE(from), r = SQ_RANK(from);

    if (type == PAWN)
    {
        int dir = col == WHITE ? 1 : -1;
        int start = col == WHITE ? 1 : 6;
        int last = col == WHITE ? 7 : 0;
        int to, df;
        nr = r + dir;
        if (nr < 0 || nr > 7) return 0;
        to = SQ(f, nr);
        if (p->board[to] == EMPTY)
        {
            if (nr == last)
            {
                add(out, &n, from, to, QUEEN, MF_PROMO);
                add(out, &n, from, to, ROOK, MF_PROMO);
                add(out, &n, from, to, BISHOP, MF_PROMO);
                add(out, &n, from, to, KNIGHT, MF_PROMO);
            }
            else
            {
                add(out, &n, from, to, 0, 0);
                if (r == start && p->board[SQ(f, r + 2 * dir)] == EMPTY)
                    add(out, &n, from, SQ(f, r + 2 * dir), 0, MF_DOUBLE);
            }
        }
        for (df = -1; df <= 1; df += 2)
        {
            nf = f + df;
            if (nf < 0 || nf > 7) continue;
            to = SQ(nf, nr);
            if (p->board[to] && PIECE_COLOR(p->board[to]) != col)
            {
                if (nr == last)
                {
                    add(out, &n, from, to, QUEEN, MF_PROMO | MF_CAPTURE);
                    add(out, &n, from, to, ROOK, MF_PROMO | MF_CAPTURE);
                    add(out, &n, from, to, BISHOP, MF_PROMO | MF_CAPTURE);
                    add(out, &n, from, to, KNIGHT, MF_PROMO | MF_CAPTURE);
                }
                else add(out, &n, from, to, 0, MF_CAPTURE);
            }
            else if (to == p->ep)
                add(out, &n, from, to, 0, MF_CAPTURE | MF_EP);
        }
    }
    else if (type == KNIGHT || type == KING)
    {
        const cs8 *dfp = type == KNIGHT ? KNIGHT_DF : KING_DF;
        const cs8 *drp = type == KNIGHT ? KNIGHT_DR : KING_DR;
        for (i = 0; i < 8; i++)
        {
            nf = f + dfp[i]; nr = r + drp[i];
            if (nf < 0 || nf > 7 || nr < 0 || nr > 7) continue;
            if (p->board[SQ(nf, nr)] == EMPTY) add(out, &n, from, SQ(nf, nr), 0, 0);
            else if (PIECE_COLOR(p->board[SQ(nf, nr)]) != col) add(out, &n, from, SQ(nf, nr), 0, MF_CAPTURE);
        }
        if (type == KING)
        {
            int rank = col == WHITE ? 0 : 7;
            int ks = col == WHITE ? CASTLE_WK : CASTLE_BK;
            int qs = col == WHITE ? CASTLE_WQ : CASTLE_BQ;
            cu8 rook = ROOK | (col ? BLACKBIT : 0);
            if (from == SQ(4, rank) && !attacked(p, from, col ^ 1))
            {
                if ((p->castling & ks) && p->board[SQ(7, rank)] == rook &&
                    p->board[SQ(5, rank)] == EMPTY && p->board[SQ(6, rank)] == EMPTY &&
                    !attacked(p, SQ(5, rank), col ^ 1) && !attacked(p, SQ(6, rank), col ^ 1))
                    add(out, &n, from, SQ(6, rank), 0, MF_CASTLE_K);
                if ((p->castling & qs) && p->board[SQ(0, rank)] == rook &&
                    p->board[SQ(1, rank)] == EMPTY && p->board[SQ(2, rank)] == EMPTY &&
                    p->board[SQ(3, rank)] == EMPTY &&
                    !attacked(p, SQ(3, rank), col ^ 1) && !attacked(p, SQ(2, rank), col ^ 1))
                    add(out, &n, from, SQ(2, rank), 0, MF_CASTLE_Q);
            }
        }
    }
    else
    {
        int lo = type == BISHOP ? 4 : 0;
        int hi = type == ROOK ? 4 : 8;
        for (i = lo; i < hi; i++)
        {
            nf = f + DIR_DF[i]; nr = r + DIR_DR[i];
            while (nf >= 0 && nf < 8 && nr >= 0 && nr < 8)
            {
                cu8 t = p->board[SQ(nf, nr)];
                if (t == EMPTY) add(out, &n, from, SQ(nf, nr), 0, 0);
                else
                {
                    if (PIECE_COLOR(t) != col) add(out, &n, from, SQ(nf, nr), 0, MF_CAPTURE);
                    break;
                }
                nf += DIR_DF[i]; nr += DIR_DR[i];
            }
        }
    }
    return n;
}

void chess_make(Position *p, const Move *m)
{
    cu8 pc = p->board[m->from];
    int side = PIECE_COLOR(pc);
    int rank = side == WHITE ? 0 : 7;

    p->halfmove = (PIECE_TYPE(pc) == PAWN || (m->flags & MF_CAPTURE)) ? 0
                  : (p->halfmove < 255 ? p->halfmove + 1 : 255);

    if (m->flags & MF_EP)
        p->board[SQ(SQ_FILE(m->to), SQ_RANK(m->from))] = EMPTY;
    p->board[m->to] = (m->flags & MF_PROMO) ? (m->promo | (side ? BLACKBIT : 0)) : pc;
    p->board[m->from] = EMPTY;
    if (m->flags & MF_CASTLE_K)
    {
        p->board[SQ(5, rank)] = p->board[SQ(7, rank)];
        p->board[SQ(7, rank)] = EMPTY;
    }
    else if (m->flags & MF_CASTLE_Q)
    {
        p->board[SQ(3, rank)] = p->board[SQ(0, rank)];
        p->board[SQ(0, rank)] = EMPTY;
    }

    /* castling rights: lost when king/rook moves, or a rook is captured on its corner */
    if (PIECE_TYPE(pc) == KING) p->castling &= side == WHITE ? ~(CASTLE_WK | CASTLE_WQ) : ~(CASTLE_BK | CASTLE_BQ);
    if (m->from == SQ(0, 0) || m->to == SQ(0, 0)) p->castling &= ~CASTLE_WQ;
    if (m->from == SQ(7, 0) || m->to == SQ(7, 0)) p->castling &= ~CASTLE_WK;
    if (m->from == SQ(0, 7) || m->to == SQ(0, 7)) p->castling &= ~CASTLE_BQ;
    if (m->from == SQ(7, 7) || m->to == SQ(7, 7)) p->castling &= ~CASTLE_BK;

    p->ep = (m->flags & MF_DOUBLE) ? (cs8)((m->from + m->to) / 2) : -1;
    if (side == BLACK) p->fullmove++;
    p->side = side ^ 1;
}

static int gen_legal_piece(const Position *p, int from, Move *out)
{
    Move tmp[32];
    int cnt = gen_piece(p, from, tmp), i, n = 0;
    for (i = 0; i < cnt; i++)
    {
        Position q = *p;
        chess_make(&q, &tmp[i]);
        if (!chess_in_check(&q, p->side)) out[n++] = tmp[i];
    }
    return n;
}

int chess_moves_from(const Position *p, int from, Move *out)
{
    cu8 pc = p->board[from];
    if (pc == EMPTY || PIECE_COLOR(pc) != p->side) return 0;
    return gen_legal_piece(p, from, out);
}

int chess_legal_moves(const Position *p, Move *out)
{
    int sq, n = 0;
    for (sq = 0; sq < 64; sq++)
    {
        cu8 pc = p->board[sq];
        if (pc && PIECE_COLOR(pc) == p->side) n += gen_legal_piece(p, sq, out + n);
    }
    return n;
}

static int insufficient_material(const Position *p)
{
    int minors = 0, sq;
    for (sq = 0; sq < 64; sq++)
    {
        cu8 t = PIECE_TYPE(p->board[sq]);
        if (t == PAWN || t == ROOK || t == QUEEN) return 0;
        if (t == KNIGHT || t == BISHOP) minors++;
    }
    return minors <= 1;   /* K v K, K+minor v K (two minors can still mate) */
}

int chess_status(const Position *p)
{
    Move moves[MAX_MOVES];
    int check = chess_in_check(p, p->side);
    if (chess_legal_moves(p, moves) == 0) return check ? ST_CHECKMATE : ST_STALEMATE;
    if (insufficient_material(p)) return ST_DRAW_MAT;
    if (p->halfmove >= 100) return ST_DRAW_50;
    return check ? ST_CHECK : ST_NORMAL;
}
