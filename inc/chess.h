/*
 * chess.h - self-contained chess rules engine (no SGDK dependency, so it can be
 * unit-tested on the host with test/perft.c).
 *
 * Squares are 0..63, sq = rank * 8 + file. Rank 0 is White's back rank (rank "1"),
 * file 0 is the a-file. Pieces are bytes: 0 = empty, 1..6 = P N B R Q K, +8 = Black.
 */
#ifndef CHESS_H
#define CHESS_H

typedef unsigned char  cu8;
typedef signed char    cs8;
typedef unsigned short cu16;

#define EMPTY   0
#define PAWN    1
#define KNIGHT  2
#define BISHOP  3
#define ROOK    4
#define QUEEN   5
#define KING    6
#define BLACKBIT 8

#define WHITE   0
#define BLACK   1

#define PIECE_TYPE(p)   ((p) & 7)
#define PIECE_COLOR(p)  (((p) >> 3) & 1)
#define SQ(file, rank)  ((rank) * 8 + (file))
#define SQ_FILE(s)      ((s) & 7)
#define SQ_RANK(s)      ((s) >> 3)

/* castling right bits */
#define CASTLE_WK 1
#define CASTLE_WQ 2
#define CASTLE_BK 4
#define CASTLE_BQ 8

/* move flags */
#define MF_CAPTURE   1
#define MF_EP        2   /* en-passant capture */
#define MF_DOUBLE    4   /* pawn double push */
#define MF_CASTLE_K  8
#define MF_CASTLE_Q  16
#define MF_PROMO     32

typedef struct {
    cu8 from;
    cu8 to;
    cu8 promo;   /* promotion piece type (KNIGHT..QUEEN) or 0 */
    cu8 flags;
} Move;

typedef struct {
    cu8 board[64];
    cu8 side;        /* side to move: WHITE / BLACK */
    cu8 castling;    /* CASTLE_* bits */
    cs8 ep;          /* en-passant target square or -1 */
    cu8 halfmove;    /* plies since last pawn move / capture (saturates at 255) */
    cu16 fullmove;
} Position;

/* game status for the side to move */
#define ST_NORMAL    0
#define ST_CHECK     1
#define ST_CHECKMATE 2
#define ST_STALEMATE 3
#define ST_DRAW_50   4   /* fifty-move rule (100 plies) */
#define ST_DRAW_MAT  5   /* insufficient material */

#define MAX_MOVES 256

void chess_init(Position *p);
/* true if `side` king is attacked */
int  chess_in_check(const Position *p, int side);
/* all legal moves for side to move; returns count */
int  chess_legal_moves(const Position *p, Move *out);
/* legal moves for the piece on `from` only (one entry per promotion piece) */
int  chess_moves_from(const Position *p, int from, Move *out);
/* applies a move (assumed legal) */
void chess_make(Position *p, const Move *m);
/* status of side to move */
int  chess_status(const Position *p);

#endif
