#include "ai.h"

#define INF     30000
#define MATE    29000
#define MAXPLY  24
#define MAXGEN  1024        /* shared move stack for all plies */

/* 0x88 board: square = rank * 16 + file; (sq & 0x88) != 0 means off the board */
#define OFF(s)  ((s) & 0x88)
#define S88(s)  (((s) >> 3) * 16 + ((s) & 7))
#define S64(s)  ((((s) >> 4) << 3) | ((s) & 7))

typedef struct { cu8 from, to, flags, promo; } AMove;
typedef struct { cu8 captured, capsq, capslot, castling; short ep, score; } Undo;

static cu8   bd[128];
static int   side, castling, ep;       /* ep = 0x88 target square or -1 */
static int   king[2];
#define DEAD 0x88                       /* list entry of a captured piece */
static cu8   plist[2][16];             /* squares of each side's pieces */
static cu8   slot[128];                /* square -> index in plist */

/* attack lookup, indexed by (target - attacker + 119): which pieces can reach, and along which step */
static cu8   reach[240];
static signed char stepTo[240];
/* bit of a piece code in reach[]: pawns differ by colour, the rest only by type */
static const cu8 pieceBit[16] = { 0, 1, 4, 8, 16, 32, 64, 0, 0, 2, 4, 8, 16, 32, 64, 0 };
static short score;                    /* material + piece-square, from White's point of view */
static int   endgame;

static AMove moves[MAXGEN];
static short order[MAXGEN];
static AMove killer[MAXPLY][2];

static const AiConfig *cfg;
static int   abortCode;
static aiu32 rng;

aiu32 ai_nodes;
int   ai_depth, ai_score;

static const int knightDir[8] = { 33, 31, 18, 14, -14, -18, -31, -33 };
static const int kingDir[8]   = { 1, -1, 16, -16, 17, 15, -15, -17 };   /* first 4 orthogonal */

/* ------------------------------------------------------------------ evaluation tables */
static const short value[7] = { 0, 100, 320, 330, 500, 900, 0 };

/* piece-square tables as seen by White, printed with rank 8 on top */
static const signed char pst[7][64] = {
    { 0 },
    {   0,  0,  0,  0,  0,  0,  0,  0,  50, 50, 50, 50, 50, 50, 50, 50,  10, 10, 20, 30, 30, 20, 10, 10,
        5,  5, 10, 25, 25, 10,  5,  5,   0,  0,  0, 20, 20,  0,  0,  0,   5, -5,-10,  0,  0,-10, -5,  5,
        5, 10, 10,-20,-20, 10, 10,  5,   0,  0,  0,  0,  0,  0,  0,  0 },
    { -50,-40,-30,-30,-30,-30,-40,-50, -40,-20,  0,  0,  0,  0,-20,-40, -30,  0, 10, 15, 15, 10,  0,-30,
      -30,  5, 15, 20, 20, 15,  5,-30, -30,  0, 15, 20, 20, 15,  0,-30, -30,  5, 10, 15, 15, 10,  5,-30,
      -40,-20,  0,  5,  5,  0,-20,-40, -50,-40,-30,-30,-30,-30,-40,-50 },
    { -20,-10,-10,-10,-10,-10,-10,-20, -10,  0,  0,  0,  0,  0,  0,-10, -10,  0,  5, 10, 10,  5,  0,-10,
      -10,  5,  5, 10, 10,  5,  5,-10, -10,  0, 10, 10, 10, 10,  0,-10, -10, 10, 10, 10, 10, 10, 10,-10,
      -10,  5,  0,  0,  0,  0,  5,-10, -20,-10,-10,-10,-10,-10,-10,-20 },
    {   0,  0,  0,  0,  0,  0,  0,  0,   5, 10, 10, 10, 10, 10, 10,  5,  -5,  0,  0,  0,  0,  0,  0, -5,
       -5,  0,  0,  0,  0,  0,  0, -5,  -5,  0,  0,  0,  0,  0,  0, -5,  -5,  0,  0,  0,  0,  0,  0, -5,
       -5,  0,  0,  0,  0,  0,  0, -5,   0,  0,  0,  5,  5,  0,  0,  0 },
    { -20,-10,-10, -5, -5,-10,-10,-20, -10,  0,  0,  0,  0,  0,  0,-10, -10,  0,  5,  5,  5,  5,  0,-10,
       -5,  0,  5,  5,  5,  5,  0, -5,   0,  0,  5,  5,  5,  5,  0, -5, -10,  5,  5,  5,  5,  5,  0,-10,
      -10,  0,  5,  0,  0,  0,  0,-10, -20,-10,-10, -5, -5,-10,-10,-20 },
    { -30,-40,-40,-50,-50,-40,-40,-30, -30,-40,-40,-50,-50,-40,-40,-30, -30,-40,-40,-50,-50,-40,-40,-30,
      -30,-40,-40,-50,-50,-40,-40,-30, -20,-30,-30,-40,-40,-30,-30,-20, -10,-20,-20,-20,-20,-20,-20,-10,
       20, 20,  0,  0,  0,  0, 20, 20,  20, 30, 10,  0,  0, 10, 30, 20 }
};
static const signed char kingEnd[64] = {
    -50,-40,-30,-20,-20,-30,-40,-50, -30,-20,-10,  0,  0,-10,-20,-30, -30,-10, 20, 30, 30, 20,-10,-30,
    -30,-10, 30, 40, 40, 30,-10,-30, -30,-10, 30, 40, 40, 30,-10,-30, -30,-10, 20, 30, 30, 20,-10,-30,
    -30,-30,  0,  0,  0,  0,-30,-30, -50,-30,-30,-30,-30,-30,-30,-50
};

/* value of piece `pc` on 0x88 square `sq`, positive for White */
static short worth(int pc, int sq)
{
    int type = PIECE_TYPE(pc);
    int i = S64(sq);
    const signed char *t = (type == KING && endgame) ? kingEnd : pst[type];
    if (PIECE_COLOR(pc) == WHITE) return value[type] + t[i ^ 56];
    return -(value[type] + t[i]);
}

/* ------------------------------------------------------------------ board */
static void buildTables(void)
{
    int i, n, d;
    if (reach[119 + 17]) return;
    reach[119 + 15] |= 1; reach[119 + 17] |= 1;         /* white pawns capture upwards */
    reach[119 - 15] |= 2; reach[119 - 17] |= 2;         /* black pawns downwards */
    for (i = 0; i < 8; i++)
    {
        reach[119 + knightDir[i]] |= 4;
        reach[119 + kingDir[i]] |= 64;
        for (n = 1, d = kingDir[i]; n < 8; n++, d += kingDir[i])
        {
            reach[119 + d] |= (i < 4 ? 16 : 8) | 32;    /* rook or bishop, and queen */
            stepTo[119 + d] = kingDir[i];
        }
    }
}

static void setup(const Position *p)
{
    int i, pieces = 0, count[2] = { 0, 0 };
    buildTables();
    for (i = 0; i < 16; i++) plist[0][i] = plist[1][i] = DEAD;
    for (i = 0; i < 128; i++) bd[i] = EMPTY;
    for (i = 0; i < 64; i++)
    {
        int pc = p->board[i], t = PIECE_TYPE(pc);
        bd[S88(i)] = pc;
        if (pc && count[PIECE_COLOR(pc)] < 16)
        {
            slot[S88(i)] = count[PIECE_COLOR(pc)];
            plist[PIECE_COLOR(pc)][count[PIECE_COLOR(pc)]++] = S88(i);
        }
        if (t == KING) king[PIECE_COLOR(pc)] = S88(i);
        else if (t > PAWN) pieces += value[t];
    }
    side = p->side;
    castling = p->castling;
    ep = p->ep < 0 ? -1 : S88(p->ep);
    endgame = pieces <= 2600;           /* roughly: a queen and a rook each, or less */
    score = 0;
    for (i = 0; i < 64; i++)
        if (bd[S88(i)]) score += worth(bd[S88(i)], S88(i));
}

static int attacked(int sq, int by)
{
    const cu8 *list = plist[by];
    int i;
    for (i = 0; i < 16; i++)
    {
        int from = list[i], d, step, t;
        if (from == DEAD) continue;
        d = sq - from + 119;
        if (!(reach[d] & pieceBit[bd[from]])) continue;
        t = PIECE_TYPE(bd[from]);
        if (t != BISHOP && t != ROOK && t != QUEEN) return 1;
        step = stepTo[d];
        for (t = from + step; t != sq && !bd[t]; t += step) {}
        if (t == sq) return 1;
    }
    return 0;
}

static int inCheck(void) { return attacked(king[side], side ^ 1); }

/* ------------------------------------------------------------------ move generation */
static int genN;    /* next free slot of the move stack */

#define ADD(t, f, pr) do { out->from = from; out->to = (t); out->flags = (f); out->promo = (pr); out++; } while (0)

static AMove *addPawn(AMove *out, int from, int to, int flags)
{
    if (to >= 0x70 || to <= 0x07)
    {
        ADD(to, flags | MF_PROMO, QUEEN);
        ADD(to, flags | MF_PROMO, KNIGHT);
        ADD(to, flags | MF_PROMO, ROOK);
        ADD(to, flags | MF_PROMO, BISHOP);
    }
    else ADD(to, flags, 0);
    return out;
}

/* pseudo-legal moves; with capsOnly just captures and promotions */
static void generate(int capsOnly)
{
    AMove *out = &moves[genN];
    const cu8 *list = plist[side];
    int n, i;

    if (genN > MAXGEN - 224) return;        /* no position has more moves than this */
    for (n = 0; n < 16; n++)
    {
        int from = list[n], type, t;
        if (from == DEAD) continue;
        type = PIECE_TYPE(bd[from]);

        if (type == PAWN)
        {
            int fwd = side == WHITE ? 16 : -16;
            t = from + fwd;
            if (!bd[t])
            {
                if (!capsOnly || t >= 0x70 || t <= 0x07)
                {
                    out = addPawn(out, from, t, 0);
                    if (!capsOnly && (from >> 4) == (side == WHITE ? 1 : 6) && !bd[t + fwd])
                        ADD(t + fwd, MF_DOUBLE, 0);
                }
            }
            for (i = -1; i <= 1; i += 2)
            {
                t = from + fwd + i;
                if (OFF(t)) continue;
                if (bd[t] && PIECE_COLOR(bd[t]) != side) out = addPawn(out, from, t, MF_CAPTURE);
                else if (t == ep) ADD(t, MF_CAPTURE | MF_EP, 0);
            }
        }
        else if (type == KNIGHT || type == KING)
        {
            const int *dir = type == KNIGHT ? knightDir : kingDir;
            for (i = 0; i < 8; i++)
            {
                int pc;
                t = from + dir[i];
                if (OFF(t)) continue;
                pc = bd[t];
                if (!pc) { if (!capsOnly) ADD(t, 0, 0); }
                else if (PIECE_COLOR(pc) != side) ADD(t, MF_CAPTURE, 0);
            }
            if (type == KING && !capsOnly)
            {
                int home = side == WHITE ? 0x04 : 0x74;
                int ks = side == WHITE ? CASTLE_WK : CASTLE_BK;
                int qs = side == WHITE ? CASTLE_WQ : CASTLE_BQ;
                int rook = ROOK | (side ? BLACKBIT : 0), them = side ^ 1;
                if (from == home && (castling & (ks | qs)))
                {
                    /* cheap tests (empty squares) before the expensive ones (attacked squares) */
                    if ((castling & ks) && bd[home + 3] == rook && !bd[home + 1] && !bd[home + 2] &&
                        !attacked(home, them) && !attacked(home + 1, them) && !attacked(home + 2, them))
                        ADD(home + 2, MF_CASTLE_K, 0);
                    if ((castling & qs) && bd[home - 4] == rook && !bd[home - 1] && !bd[home - 2] && !bd[home - 3] &&
                        !attacked(home, them) && !attacked(home - 1, them) && !attacked(home - 2, them))
                        ADD(home - 2, MF_CASTLE_Q, 0);
                }
            }
        }
        else
        {
            int lo = type == BISHOP ? 4 : 0;
            int hi = type == ROOK ? 4 : 8;
            for (i = lo; i < hi; i++)
            {
                int d = kingDir[i];
                for (t = from + d; !OFF(t); t += d)
                {
                    int pc = bd[t];
                    if (!pc) { if (!capsOnly) ADD(t, 0, 0); continue; }
                    if (PIECE_COLOR(pc) != side) ADD(t, MF_CAPTURE, 0);
                    break;
                }
            }
        }
    }
    genN = out - moves;
}

/* ------------------------------------------------------------------ make / unmake */
static int rightsKept(int sq)
{
    switch (sq)
    {
    case 0x00: return ~CASTLE_WQ;
    case 0x07: return ~CASTLE_WK;
    case 0x04: return ~(CASTLE_WK | CASTLE_WQ);
    case 0x70: return ~CASTLE_BQ;
    case 0x77: return ~CASTLE_BK;
    case 0x74: return ~(CASTLE_BK | CASTLE_BQ);
    default:   return ~0;
    }
}

static void shift(int from, int to)     /* moves a piece onto an empty square */
{
    int pc = bd[from];
    score += worth(pc, to) - worth(pc, from);
    bd[to] = pc;
    bd[from] = EMPTY;
    plist[PIECE_COLOR(pc)][slot[from]] = to;
    slot[to] = slot[from];
}

/* Can moving a piece off `sq` uncover an attack on the king at `k`? Only along a rank, file or diagonal. */
static int aligned(int sq, int k)
{
    int dr = (sq >> 4) - (k >> 4), df = (sq & 7) - (k & 7);
    return !dr || !df || dr == df || dr == -df;
}

/* returns 0 (with the move still made) if it left the mover's king in check.
   `checked` says whether the mover is in check now; if not, most moves cannot be illegal,
   and skipping the attack scan for them is by far the biggest speed-up in the search. */
static int make(const AMove *m, Undo *u, int checked)
{
    int pc = bd[m->from];
    int risky = checked || PIECE_TYPE(pc) == KING || (m->flags & MF_EP) || aligned(m->from, king[side]);
    u->castling = castling; u->ep = ep; u->score = score;
    u->capsq = m->to;
    if (m->flags & MF_EP) u->capsq = side == WHITE ? m->to - 16 : m->to + 16;
    u->captured = bd[u->capsq];
    if (u->captured)
    {
        score -= worth(u->captured, u->capsq);
        bd[u->capsq] = EMPTY;
        u->capslot = slot[u->capsq];
        plist[side ^ 1][u->capslot] = DEAD;
    }

    shift(m->from, m->to);
    if (m->flags & MF_PROMO)
    {
        int np = m->promo | (side ? BLACKBIT : 0);
        score += worth(np, m->to) - worth(pc, m->to);
        bd[m->to] = np;
    }
    if (m->flags & MF_CASTLE_K) shift(m->to + 1, m->to - 1);
    if (m->flags & MF_CASTLE_Q) shift(m->to - 2, m->to + 1);
    if (PIECE_TYPE(pc) == KING) king[side] = m->to;

    castling &= rightsKept(m->from) & rightsKept(m->to);
    ep = (m->flags & MF_DOUBLE) ? (m->from + m->to) >> 1 : -1;
    side ^= 1;
    return !risky || !attacked(king[side ^ 1], side);
}

static void unmake(const AMove *m, const Undo *u)
{
    int pc;
    side ^= 1;
    pc = bd[m->to];
    if (m->flags & MF_PROMO) pc = PAWN | (side ? BLACKBIT : 0);
    bd[m->to] = pc;
    shift(m->to, m->from);          /* also moves the piece's list entry back; score is restored below */
    if (u->captured)
    {
        bd[u->capsq] = u->captured;
        slot[u->capsq] = u->capslot;
        plist[side ^ 1][u->capslot] = u->capsq;
    }
    if (m->flags & MF_CASTLE_K) shift(m->to - 1, m->to + 1);
    if (m->flags & MF_CASTLE_Q) shift(m->to + 1, m->to - 2);
    if (PIECE_TYPE(pc) == KING) king[side] = m->from;
    castling = u->castling; ep = u->ep; score = u->score;
}

/* ------------------------------------------------------------------ hashing */
static aiu32 hashStep(aiu32 h, int v)
{
    return (((h << 5) | ((h & 0xFFFFFFFFul) >> 27)) ^ v) & 0xFFFFFFFFul;
}

static aiu32 hashBoard(void)
{
    aiu32 h = 2166136261ul;
    int i;
    for (i = 0; i < 64; i++)
        if (bd[S88(i)]) h = hashStep(hashStep(h, i), bd[S88(i)]);
    return hashStep(hashStep(h, side), castling);
}

aiu32 ai_hash(const Position *p)
{
    setup(p);
    return hashBoard();
}

/* ------------------------------------------------------------------ search */
static int evaluate(void)
{
    int s = score;
    /* in the endgame, help the stronger side mate: push the lone king to the edge, bring ours closer */
    if (endgame && (s > 300 || s < -300))
    {
        int win = s > 0 ? WHITE : BLACK;
        int lk = king[win ^ 1], wk = king[win];
        int lf = lk & 7, lr = lk >> 4;
        int centre = (lf < 4 ? 3 - lf : lf - 4) + (lr < 4 ? 3 - lr : lr - 4);
        int df = (wk & 7) - lf, dr = (wk >> 4) - lr;
        int bonus = (centre << 3) + ((14 - (df < 0 ? -df : df) - (dr < 0 ? -dr : dr)) << 2);
        s += win == WHITE ? bonus : -bonus;
    }
    return side == WHITE ? s : -s;
}

static int stopped(void)
{
    ai_nodes++;
    if (!abortCode)
    {
        if (cfg->node_limit && ai_nodes >= cfg->node_limit) abortCode = AI_STOP;
        else if (cfg->poll && !(ai_nodes & 31)) abortCode = cfg->poll();
    }
    /* a time-out is only honoured once there is a complete depth-1 result */
    return abortCode == AI_CANCEL || (abortCode == AI_STOP && ai_depth > 0);
}

/* ordering: captures (best victim, cheapest attacker), promotions, killer moves */
static void scoreMoves(int first, int ply)
{
    static const short rank[7] = { 0, 1, 2, 3, 4, 5, 6 };
    int i;
    for (i = first; i < genN; i++)
    {
        const AMove *m = &moves[i];
        short s = 0;
        if (m->flags & MF_CAPTURE)
        {
            int victim = (m->flags & MF_EP) ? PAWN : PIECE_TYPE(bd[m->to]);
            s = 1000 + (rank[victim] << 4) - rank[PIECE_TYPE(bd[m->from])];
        }
        if (m->flags & MF_PROMO) s += m->promo == QUEEN ? 900 : -500;
        if (!s && ply >= 0)
        {
            if (m->from == killer[ply][0].from && m->to == killer[ply][0].to) s = 800;
            else if (m->from == killer[ply][1].from && m->to == killer[ply][1].to) s = 799;
        }
        order[i] = s;
    }
}

/* brings the best remaining move to position i */
static void pick(int i, int end)
{
    int j, best = i;
    for (j = i + 1; j < end; j++)
        if (order[j] > order[best]) best = j;
    if (best != i)
    {
        AMove m = moves[i]; short s = order[i];
        moves[i] = moves[best]; order[i] = order[best];
        moves[best] = m; order[best] = s;
    }
}

/* captures only, so the evaluation is not taken in the middle of an exchange */
static int quiesce(int alpha, int beta, int ply)
{
    int best, stand, first, end, i, checked;
    if (stopped()) return 0;
    best = evaluate();
    if (best >= beta || ply >= MAXPLY - 1) return best;
    if (best > alpha) alpha = best;
    stand = best;
    checked = -1;               /* only worked out if there is a capture to try */

    first = genN;
    generate(1);
    scoreMoves(first, -1);
    end = genN;
    for (i = first; i < end; i++)
    {
        Undo u; AMove m;
        pick(i, end);
        m = moves[i];
        /* even winning this piece would not get near alpha: don't bother */
        if (!(m.flags & (MF_PROMO | MF_EP)) && stand + value[PIECE_TYPE(bd[m.to])] + 200 <= alpha) continue;
        if (checked < 0) checked = inCheck();
        if (make(&m, &u, checked))
        {
            int s = -quiesce(-beta, -alpha, ply + 1);
            if (s > best)
            {
                best = s;
                if (s > alpha) alpha = s;
            }
        }
        unmake(&m, &u);
        if (alpha >= beta) break;
    }
    genN = first;
    return best;
}

static int search(int depth, int alpha, int beta, int ply)
{
    int check, first, end, i, legal = 0, best = -INF;

    check = inCheck();
    if (check && ply < MAXPLY - 8) depth++;         /* look further when in check */
    if (depth <= 0 || ply >= MAXPLY - 1) return quiesce(alpha, beta, ply);
    if (stopped()) return 0;

    first = genN;
    generate(0);
    scoreMoves(first, ply);
    end = genN;
    for (i = first; i < end; i++)
    {
        Undo u; AMove m;
        pick(i, end);
        m = moves[i];
        if (make(&m, &u, check))
        {
            int s = -search(depth - 1, -beta, -alpha, ply + 1);
            legal++;
            if (s > best)
            {
                best = s;
                if (s > alpha) alpha = s;
            }
        }
        unmake(&m, &u);
        if (alpha >= beta)
        {
            if (!(m.flags & MF_CAPTURE))
            {
                killer[ply][1] = killer[ply][0];
                killer[ply][0] = m;
            }
            break;
        }
        if (abortCode && (abortCode == AI_CANCEL || ai_depth > 0)) break;
    }
    genN = first;
    if (!legal) return check ? -MATE + ply : 0;     /* checkmate or stalemate */
    return best;
}

static int noise(void)
{
    rng ^= (rng << 13) & 0xFFFFFFFFul;
    rng ^= rng >> 17;
    rng ^= (rng << 5) & 0xFFFFFFFFul;
    if (!cfg->jitter) return 0;
    return (int)((unsigned short)(rng >> 8) % cfg->jitter);
}

static int repeated(aiu32 h)
{
    int i;
    for (i = 0; i < cfg->nhistory; i++)
        if (cfg->history[i] == h) return 1;
    return 0;
}

int ai_search(const Position *p, const AiConfig *config, Move *out)
{
    static short bonus[256];
    AMove best = { 0, 0, 0, 0 };
    int i, j, n, depth, checked;

    cfg = config;
    abortCode = AI_CONTINUE;
    ai_nodes = 0; ai_depth = 0; ai_score = 0;
    rng = cfg->seed | 1;
    setup(p);
    for (i = 0; i < MAXPLY; i++) killer[i][0].from = killer[i][0].to = killer[i][1].from = killer[i][1].to = 0;

    /* root moves: keep the legal ones, at the bottom of the move stack */
    genN = 0;
    checked = inCheck();
    generate(0);
    scoreMoves(0, -1);
    for (i = 0, n = 0; i < genN; i++)
    {
        Undo u; AMove m = moves[i];
        if (make(&m, &u, checked)) { moves[n] = m; order[n] = order[i]; n++; }
        unmake(&m, &u);
    }
    if (!n) return 0;
    for (i = 0; i < n; i++) pick(i, n);
    for (i = 0; i < n; i++) bonus[i] = noise();     /* fixed per move, so deeper passes agree */
    best = moves[0];

    for (depth = 1; depth <= cfg->max_depth; depth++)
    {
        int alpha = -INF, bestAt = -1;
        for (i = 0; i < n; i++)
        {
            Undo u; AMove m = moves[i];
            int s;
            genN = n;
            make(&m, &u, checked);
            if (repeated(hashBoard())) s = 0;       /* going back to an old position is worth a draw */
            else
            {
                /* search with a window lowered by this move's noise, so the noisy total stays exact */
                int floor = alpha == -INF ? -INF : alpha - bonus[i];
                s = -search(depth - 1, -INF, -floor, 1);
            }
            unmake(&m, &u);
            if (abortCode == AI_CANCEL) return 0;
            if (abortCode == AI_STOP && ai_depth > 0) break;
            s += bonus[i];
            if (s > alpha) { alpha = s; bestAt = i; }
        }
        if (bestAt >= 0)
        {
            /* best move first for the next pass (its predecessor was searched first, so a partial pass is safe) */
            AMove m = moves[bestAt]; short b = bonus[bestAt];
            for (j = bestAt; j > 0; j--) { moves[j] = moves[j - 1]; bonus[j] = bonus[j - 1]; }
            moves[0] = m; bonus[0] = b;
            best = m;
            ai_score = alpha;
        }
        if (abortCode == AI_STOP) break;
        ai_depth = depth;
        if (ai_score > MATE - 100 || n == 1) break; /* mate found, or nothing to choose */
    }

    out->from = S64(best.from);
    out->to = S64(best.to);
    out->flags = best.flags;
    out->promo = best.promo;
    return 1;
}

/* ------------------------------------------------------------------ test support */
static aiu32 perft(int depth)
{
    int first = genN, end, i, checked = inCheck();
    aiu32 total = 0;
    generate(0);
    end = genN;
    for (i = first; i < end; i++)
    {
        Undo u; AMove m = moves[i];
        if (make(&m, &u, checked)) total += depth <= 1 ? 1 : perft(depth - 1);
        unmake(&m, &u);
    }
    genN = first;
    return total;
}

aiu32 ai_perft(const Position *p, int depth)
{
    setup(p);
    genN = 0;
    return perft(depth);
}
