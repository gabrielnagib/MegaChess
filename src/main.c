/*
 * MEGA CHESS - chess for the Sega Mega Drive (SGDK): two players hot-seat, or against the CPU.
 *
 * Controls (pad 1 or pad 2 - either pad drives whoever's turn it is):
 *   D-PAD   move the cursor
 *   A / C   select a piece / move it to the highlighted square / confirm
 *   B       cancel selection
 *   START   start a game / back to the menu (asks for confirmation mid-game)
 * On the title menu UP/DOWN picks a setting and LEFT/RIGHT changes it.
 *
 * Rendering: board squares are 3x3-tile blocks on plane A, the frame and side panel are on
 * plane B, pieces and the cursor are 24x24 hardware sprites. All rules live in chess.c, the computer
 * opponent in ai.c.
 */
#include <genesis.h>
#include "chess.h"
#include "ai.h"
#include "gfx_data.h"
#include "sfx.h"

/* ---------------------------------------------------------------- layout */
#define BOARD_TX     3      /* tile position of the board's top-left corner */
#define BOARD_TY     1
#define PANEL_TX     28     /* side-panel text column (10 columns visible on a CRT) */
#define PANEL_FILL_X 28

/* palettes */
#define PAL_BOARD    PAL0   /* squares + frame + panel */
#define PAL_CURSOR   PAL1   /* cursor sprite, grey text */
#define PAL_WHITE    PAL2   /* white pieces, white text */
#define PAL_BLACK    PAL3   /* black pieces, yellow text */

/* ---------------------------------------------------------------- state */
enum { GS_TITLE, GS_PLAY, GS_PROMO, GS_CONFIRM, GS_OVER };

static Position pos;
static u8   state;
static u8   status;                 /* ST_* of side to move */
static s16  curF, curR;             /* cursor file / rank */
static s16  selSq;                  /* selected square or -1 */
static Move selMoves[28];           /* legal moves of selected piece */
static u8   selCount;
static s16  lastFrom, lastTo;
static u8   promoIdx;
static s16  promoTo;
static u32  turnStart;              /* vtimer value at the start of the current turn */
static u32  pauseStart;
static u16  shownSecs;
static u16  lastSecs[2];            /* duration of each side's previous turn */
static u16  msgTimer;               /* frames until a transient message is replaced */
static u16  prevJoy;
static u16  holdFrames;
static bool spritesDirty;
static u16  spriteCount;
static u16  tileBoard, tileSprite;

/* title-menu settings */
static u8   optCpu;                 /* 0 = two players, 1 = against the CPU */
static u8   optLevel = 1;           /* index into levels[] */
static u8   optColor;               /* the human's colour against the CPU */
static u8   menuRow;

static s16  cpuSide = -1;           /* colour the CPU plays, -1 = none */
static bool flipped;                /* board drawn with Black at the bottom */
static aiu32 history[100];          /* positions since the last capture / pawn move */
static u16  historyLen;
static u32  thinkStart, thinkTick;

typedef struct { const char *name; u8 depth; u16 jitter; u8 seconds; } Level;
static const Level levels[3] = {
    { "EASY",   1, 150, 3 },    /* one move ahead, often careless */
    { "NORMAL", 3,  15, 6 },
    { "HARD",   8,   6, 15 },   /* as deep as it gets within the time limit */
};

static const u8 promoPieces[4] = { QUEEN, ROOK, BISHOP, KNIGHT };
static const char *const promoNames[4] = { "< QUEEN  >", "< ROOK   >", "< BISHOP >", "< KNIGHT >" };

/* ---------------------------------------------------------------- palettes */
static const u16 palBoard[16] = {
    0x422,  /* 0 backdrop */   0x8CE,  /* 1 light square */  0x248,  /* 2 dark square */
    0x0CE,  /* 3 selected */   0x00E,  /* 4 king in check */ 0x0A4,  /* 5 move marker */
    0x24E,  /* 6 capture */    0x4CC,  /* 7 last move (light) */ 0x284, /* 8 last move (dark) */
    0x642,  /* 9 panel */      0x024,  /* 10 frame */
    0, 0, 0, 0, 0
};
static const u16 palCursor[16] = { 0, 0xEC0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xCCC };
static const u16 palWhite[16]  = { 0, 0x222, 0xEEE, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xEEE };
static const u16 palBlack[16]  = { 0, 0xCCC, 0x222, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x0EE };

/* ---------------------------------------------------------------- helpers */
static inline u16 sqTileX(int file) { return BOARD_TX + (flipped ? 7 - file : file) * 3; }
static inline u16 sqTileY(int rank) { return BOARD_TY + (flipped ? rank : 7 - rank) * 3; }
static inline bool cpuToMove(void) { return cpuSide == pos.side; }

static void put(const char *s, u16 x, u16 y, u16 pal)
{
    VDP_setTextPalette(pal);
    VDP_drawText(s, x, y);
}

static void clearRow(u16 y) { VDP_clearText(PANEL_TX, y, 11); }

static void fmtTime(char *out, u32 secs)
{
    if (secs > 5999) secs = 5999;
    out[0] = '0' + (secs / 60) / 10;
    out[1] = '0' + (secs / 60) % 10;
    out[2] = ':';
    out[3] = '0' + (secs % 60) / 10;
    out[4] = '0' + (secs % 60) % 10;
    out[5] = 0;
}

static u16 turnSeconds(void)
{
    u32 frames = vtimer - turnStart;
    return (u16)(frames / (IS_PAL_SYSTEM ? 50 : 60));
}

/* ---------------------------------------------------------------- board drawing */
static int kingSquare(int side)
{
    int i;
    for (i = 0; i < 64; i++)
        if (pos.board[i] == (KING | (side ? BLACKBIT : 0))) return i;
    return -1;
}

static void drawSquare(int sq)
{
    int f = SQ_FILE(sq), r = SQ_RANK(sq), i;
    bool dark = ((f + r) & 1) == 0;       /* a1 is dark */
    bool isTarget = FALSE, isCapture = FALSE;
    bool lastMove = (sq == lastFrom || sq == lastTo);
    u16 tile = GFXT_SQ1 + (dark ? 1 : 0);

    for (i = 0; i < selCount; i++)
        if (selMoves[i].to == sq)
        {
            isTarget = TRUE;
            if (selMoves[i].flags & MF_CAPTURE) isCapture = TRUE;
        }

    if (lastMove) tile = dark ? GFXT_SQ8 : GFXT_SQ7;
    if (isCapture) tile = GFXT_SQ6;
    if ((status == ST_CHECK || status == ST_CHECKMATE) && sq == kingSquare(pos.side)) tile = GFXT_SQ4;
    if (sq == selSq) tile = GFXT_SQ3;

    VDP_fillTileMapRect(BG_A, TILE_ATTR_FULL(PAL_BOARD, 0, 0, 0, tileBoard + tile),
                        sqTileX(f), sqTileY(r), 3, 3);
    if (isTarget && !isCapture)
    {
        u16 dot = lastMove ? (dark ? GFXT_DOT_LASTD : GFXT_DOT_LASTL) : (dark ? GFXT_DOT_DARK : GFXT_DOT_LIGHT);
        VDP_setTileMapXY(BG_A, TILE_ATTR_FULL(PAL_BOARD, 0, 0, 0, tileBoard + dot), sqTileX(f) + 1, sqTileY(r) + 1);
    }
}

static void drawBoard(void)
{
    int sq;
    for (sq = 0; sq < 64; sq++) drawSquare(sq);
}

static void drawLabels(void)
{
    char c[2] = { 0, 0 };
    int i;
    for (i = 0; i < 8; i++)
    {
        c[0] = 'A' + i;
        put(c, sqTileX(i) + 1, BOARD_TY + 24, PAL_CURSOR);
        c[0] = '1' + i;
        put(c, BOARD_TX - 1, sqTileY(i) + 1, PAL_CURSOR);
    }
}

/* rebuild the hardware sprite list: sprite 0 = cursor (drawn on top), then one per piece */
static void updateSprites(void)
{
    int sq, n = 1;
    bool showCursor = (state == GS_PLAY || state == GS_PROMO) && !cpuToMove();

    VDP_setSprite(0, showCursor ? sqTileX(curF) * 8 : 0, showCursor ? sqTileY(curR) * 8 : 300,
                  SPRITE_SIZE(3, 3), TILE_ATTR_FULL(PAL_CURSOR, 1, 0, 0, tileSprite));
    for (sq = 0; sq < 64; sq++)
    {
        u8 pc = pos.board[sq];
        if (!pc) continue;
        VDP_setSprite(n, sqTileX(SQ_FILE(sq)) * 8, sqTileY(SQ_RANK(sq)) * 8, SPRITE_SIZE(3, 3),
                      TILE_ATTR_FULL(PIECE_COLOR(pc) ? PAL_BLACK : PAL_WHITE, 1, 0, 0,
                                     tileSprite + PIECE_TYPE(pc) * 9));
        n++;
    }
    VDP_linkSprites(0, n);
    VDP_setSpriteLink(n - 1, 0);
    spriteCount = n;
    spritesDirty = TRUE;
}

static void moveCursorSprite(void)
{
    VDP_setSpritePosition(0, sqTileX(curF) * 8, sqTileY(curR) * 8);
    spritesDirty = TRUE;
}

/* ---------------------------------------------------------------- panel */
static void drawTurn(void)
{
    clearRow(4); clearRow(5);
    clearRow(6);
    if (state == GS_TITLE) return;
    put("TURN", PANEL_TX, 4, PAL_CURSOR);
    if (pos.side == WHITE) put("WHITE", PANEL_TX, 5, PAL_WHITE);
    else                   put("BLACK", PANEL_TX, 5, PAL_BLACK);
    if (cpuSide >= 0) put(cpuToMove() ? "(CPU)" : "(YOU)", PANEL_TX, 6, PAL_CURSOR);
}

static void drawTimer(void)
{
    char buf[6];
    fmtTime(buf, shownSecs);
    put("TURN TIME", PANEL_TX, 8, PAL_CURSOR);
    put(buf, PANEL_TX, 9, PAL_WHITE);
}

static void drawLastTimes(void)
{
    char buf[6];
    put("PREV TURNS", PANEL_TX, 12, PAL_CURSOR);
    fmtTime(buf, lastSecs[WHITE]);
    put("W", PANEL_TX, 13, PAL_WHITE);  put(buf, PANEL_TX + 2, 13, PAL_WHITE);
    fmtTime(buf, lastSecs[BLACK]);
    put("B", PANEL_TX, 14, PAL_BLACK);  put(buf, PANEL_TX + 2, 14, PAL_BLACK);
}

static void setMsg(const char *a, const char *b, u16 pal, u16 frames)
{
    clearRow(17); clearRow(18);
    if (a) put(a, PANEL_TX, 17, pal);
    if (b) put(b, PANEL_TX, 18, pal);
    msgTimer = frames;
}

/* message describing the current game status (shown when no transient message is active) */
static void showBaseMsg(void)
{
    /* the side to move is the one that was mated */
    const char *winner = cpuSide >= 0 ? (cpuToMove() ? "YOU WIN" : "CPU WINS")
                                      : (pos.side == WHITE ? "BLACK WINS" : "WHITE WINS");
    switch (state == GS_OVER ? status : (status == ST_CHECK ? ST_CHECK : ST_NORMAL))
    {
        case ST_CHECK:     setMsg("CHECK!", NULL, PAL_BLACK, 0); break;
        case ST_CHECKMATE: setMsg("CHECKMATE!", winner, PAL_BLACK, 0); break;
        case ST_STALEMATE: setMsg("STALEMATE", "DRAW", PAL_BLACK, 0); break;
        case ST_DRAW_50:   setMsg("50 MOVES", "DRAW", PAL_BLACK, 0); break;
        case ST_DRAW_MAT:  setMsg("NO MATING", "DRAW", PAL_BLACK, 0); break;
        default:           setMsg(NULL, NULL, PAL_WHITE, 0); break;
    }
}

static void drawHelp(void)
{
    VDP_clearTextArea(PANEL_TX, 21, 12, 5);
    if (state == GS_TITLE)
    {
        put("UP/DN PICK", PANEL_TX, 23, PAL_CURSOR);
        put("<>  CHANGE", PANEL_TX, 24, PAL_CURSOR);
    }
    else if (state == GS_OVER)
    {
        put("START:", PANEL_TX, 23, PAL_CURSOR);
        put("MENU", PANEL_TX, 24, PAL_CURSOR);
    }
    else
    {
        put("DPAD  MOVE", PANEL_TX, 21, PAL_CURSOR);
        put("A     PICK", PANEL_TX, 22, PAL_CURSOR);
        put("B     BACK", PANEL_TX, 23, PAL_CURSOR);
        put("START MENU", PANEL_TX, 24, PAL_CURSOR);
    }
}

static void drawMenuItem(u8 row, u16 y, const char *title, const char *val)
{
    clearRow(y); clearRow(y + 1);
    if (!title) return;
    put(title, PANEL_TX, y, PAL_CURSOR);
    if (menuRow == row) put(">", PANEL_TX, y + 1, PAL_BLACK);
    put(val, PANEL_TX + 1, y + 1, menuRow == row ? PAL_BLACK : PAL_WHITE);
}

static void drawMenu(void)
{
    drawMenuItem(0, 5, "MODE", optCpu ? "VS CPU" : "2 PLAYERS");
    drawMenuItem(1, 8, optCpu ? "LEVEL" : NULL, levels[optLevel].name);
    drawMenuItem(2, 11, optCpu ? "YOU PLAY" : NULL, optColor == WHITE ? "WHITE" : "BLACK");
}

static void drawPanelStatic(void)
{
    put("MEGA CHESS", PANEL_TX, 2, PAL_BLACK);
    drawTurn();
    drawTimer();
    drawLastTimes();
    drawHelp();
}

/* ---------------------------------------------------------------- game flow */
static void clearSelection(void)
{
    selSq = -1;
    selCount = 0;
}

/* back to the menu, with the starting position on the board */
static void showTitle(void)
{
    state = GS_TITLE;
    cpuSide = -1;
    flipped = optCpu && optColor == BLACK;      /* preview the side the board will face */
    chess_init(&pos);
    clearSelection();
    lastFrom = lastTo = -1;
    status = ST_NORMAL;
    VDP_clearTextArea(PANEL_TX, 4, 11, 17);
    drawBoard();
    drawLabels();
    updateSprites();
    drawMenu();
    drawHelp();
    msgTimer = 0;
}

static void rememberPosition(void)
{
    if (pos.halfmove == 0) historyLen = 0;      /* nothing before a capture or pawn move can recur */
    if (historyLen < 100) history[historyLen++] = ai_hash(&pos);
}

static void newGame(void)
{
    cpuSide = optCpu ? (optColor ^ 1) : -1;
    flipped = optCpu && optColor == BLACK;
    chess_init(&pos);
    historyLen = 0;
    rememberPosition();
    clearSelection();
    lastFrom = lastTo = -1;
    curF = 4; curR = flipped ? 6 : 1;
    status = ST_NORMAL;
    lastSecs[WHITE] = lastSecs[BLACK] = 0;
    shownSecs = 0;
    turnStart = vtimer;
    state = GS_PLAY;
    VDP_clearTextArea(PANEL_TX, 4, 11, 17);
    drawBoard();
    drawLabels();
    updateSprites();
    drawPanelStatic();
    showBaseMsg();
    sfx_play(SFX_START);
}

static void selectSquare(int sq)
{
    int i;
    int old = selSq;
    int oldTargets[28], oldCount = selCount;
    for (i = 0; i < oldCount; i++) oldTargets[i] = selMoves[i].to;

    selSq = sq;
    selCount = chess_moves_from(&pos, sq, selMoves);

    /* redraw only the squares whose highlight changed */
    if (old >= 0) drawSquare(old);
    for (i = 0; i < oldCount; i++) drawSquare(oldTargets[i]);
    if (sq >= 0)
    {
        drawSquare(sq);
        for (i = 0; i < selCount; i++) drawSquare(selMoves[i].to);
    }
}

static void deselect(void)
{
    int i, old = selSq, oldCount = selCount;
    int oldTargets[28];
    for (i = 0; i < oldCount; i++) oldTargets[i] = selMoves[i].to;
    clearSelection();
    if (old >= 0) drawSquare(old);
    for (i = 0; i < oldCount; i++) drawSquare(oldTargets[i]);
}

static void executeMove(const Move *m)
{
    u16 secs = turnSeconds();
    u8 mover = pos.side;
    u8 flags = m->flags;

    deselect();
    {   /* clear last-move tint on the old squares */
        int a = lastFrom, b = lastTo;
        lastFrom = m->from; lastTo = m->to;
        if (a >= 0) drawSquare(a);
        if (b >= 0) drawSquare(b);
    }
    chess_make(&pos, m);
    rememberPosition();
    lastSecs[mover] = secs;
    turnStart = vtimer;
    shownSecs = 0;
    status = chess_status(&pos);
    state = (status == ST_CHECKMATE || status == ST_STALEMATE || status == ST_DRAW_50 || status == ST_DRAW_MAT)
            ? GS_OVER : GS_PLAY;

    drawBoard();
    updateSprites();
    drawTurn();
    drawTimer();
    drawLastTimes();
    drawHelp();
    showBaseMsg();

    /* one sound per move, the most important event wins */
    if (status == ST_CHECKMATE)      sfx_play(SFX_MATE);
    else if (state == GS_OVER)       sfx_play(SFX_DRAW);
    else if (status == ST_CHECK)     sfx_play(SFX_CHECK);
    else if (flags & MF_PROMO)       sfx_play(SFX_PROMOTE);
    else if (flags & MF_CAPTURE)     sfx_play(SFX_CAPTURE);
    else                             sfx_play(SFX_MOVE);
}

static void tryActivate(void)
{
    int sq = SQ(curF, curR), i;
    u8 pc = pos.board[sq];

    if (selSq >= 0)
    {
        /* is this square a legal destination of the selected piece? */
        int hits = 0, first = -1;
        for (i = 0; i < selCount; i++)
            if (selMoves[i].to == sq) { if (!hits) first = i; hits++; }
        if (hits)
        {
            if (selMoves[first].flags & MF_PROMO)
            {
                state = GS_PROMO;
                promoIdx = 0;
                promoTo = sq;
                setMsg("PROMOTE:", promoNames[0], PAL_BLACK, 0);
                sfx_play(SFX_SELECT);
            }
            else executeMove(&selMoves[first]);
            return;
        }
        if (sq == selSq) { deselect(); sfx_play(SFX_CANCEL); return; }
    }
    if (pc && PIECE_COLOR(pc) == pos.side)
    {
        selectSquare(sq);
        sfx_play(selCount ? SFX_SELECT : SFX_ILLEGAL);
        if (selCount == 0) setMsg("NO MOVES", NULL, PAL_BLACK, 90);
        else if (msgTimer) showBaseMsg();
    }
    else if (selSq >= 0)
    {
        setMsg("ILLEGAL", NULL, PAL_BLACK, 90);
        sfx_play(SFX_ILLEGAL);
    }
}

static void handlePromo(u16 pressed)
{
    int i;
    if (pressed & (BUTTON_LEFT | BUTTON_UP))    promoIdx = (promoIdx + 3) & 3;
    if (pressed & (BUTTON_RIGHT | BUTTON_DOWN)) promoIdx = (promoIdx + 1) & 3;
    if (pressed & (BUTTON_LEFT | BUTTON_UP | BUTTON_RIGHT | BUTTON_DOWN))
    {
        setMsg("PROMOTE:", promoNames[promoIdx], PAL_BLACK, 0);
        sfx_play(SFX_CURSOR);
    }
    if (pressed & BUTTON_B)
    {
        state = GS_PLAY;
        showBaseMsg();
        sfx_play(SFX_CANCEL);
    }
    else if (pressed & (BUTTON_A | BUTTON_C))
    {
        for (i = 0; i < selCount; i++)
            if (selMoves[i].to == promoTo && selMoves[i].promo == promoPieces[promoIdx])
            {
                Move m = selMoves[i];
                executeMove(&m);
                return;
            }
    }
}

static void handleMenu(u16 pressed)
{
    u8 rows = optCpu ? 3 : 1;
    int step = 0;

    if (pressed & (BUTTON_START | BUTTON_A | BUTTON_C)) { newGame(); return; }
    if (pressed & BUTTON_UP)    menuRow = (menuRow + rows - 1) % rows;
    if (pressed & BUTTON_DOWN)  menuRow = (menuRow + 1) % rows;
    if (pressed & BUTTON_LEFT)  step = -1;
    if (pressed & BUTTON_RIGHT) step = 1;
    if (step)
    {
        if (menuRow == 0)      optCpu ^= 1;
        else if (menuRow == 1) optLevel = (optLevel + 3 + step) % 3;
        else                   optColor ^= 1;
        showTitle();                        /* the board may need to flip */
    }
    else if (pressed & (BUTTON_UP | BUTTON_DOWN)) drawMenu();
    if (pressed & (BUTTON_UP | BUTTON_DOWN | BUTTON_LEFT | BUTTON_RIGHT)) sfx_play(SFX_CURSOR);
}

static void askRestart(void)
{
    state = GS_CONFIRM;
    pauseStart = vtimer;
    setMsg("TO MENU?", "A:YES B:NO", PAL_BLACK, 0);
    sfx_play(SFX_SELECT);
}

static void handleInput(u16 joy, u16 pressed)
{
    const u16 dirs = BUTTON_UP | BUTTON_DOWN | BUTTON_LEFT | BUTTON_RIGHT;

    switch (state)
    {
    case GS_TITLE:
        handleMenu(pressed);
        break;

    case GS_OVER:
        if (pressed & BUTTON_START) { showTitle(); sfx_play(SFX_SELECT); }
        break;

    case GS_CONFIRM:
        if (pressed & (BUTTON_A | BUTTON_C | BUTTON_START)) { showTitle(); sfx_play(SFX_SELECT); }
        else if (pressed & BUTTON_B)
        {
            turnStart += vtimer - pauseStart;    /* the timer was paused while asking */
            state = GS_PLAY;
            showBaseMsg();
            sfx_play(SFX_CANCEL);
        }
        break;

    case GS_PROMO:
        handlePromo(pressed);
        break;

    case GS_PLAY:
    {
        bool step = FALSE;
        if (pressed & BUTTON_START) { askRestart(); return; }
        if (cpuToMove()) return;
        /* cursor movement with auto-repeat */
        if (pressed & dirs) { step = TRUE; holdFrames = 0; }
        else if (joy & dirs)
        {
            holdFrames++;
            if (holdFrames >= 16 && ((holdFrames - 16) % 5) == 0) step = TRUE;
        }
        else holdFrames = 0;
        if (step)
        {
            s16 oldF = curF, oldR = curR;
            /* directions are screen directions, so they invert on a flipped board */
            s16 dx = ((joy & BUTTON_RIGHT) ? 1 : 0) - ((joy & BUTTON_LEFT) ? 1 : 0);
            s16 dy = ((joy & BUTTON_UP) ? 1 : 0) - ((joy & BUTTON_DOWN) ? 1 : 0);
            if (flipped) { dx = -dx; dy = -dy; }
            curF += dx; curR += dy;
            if (curF < 0) curF = 0; else if (curF > 7) curF = 7;
            if (curR < 0) curR = 0; else if (curR > 7) curR = 7;
            moveCursorSprite();
            if (curF != oldF || curR != oldR) sfx_play(SFX_CURSOR);   /* silent at the board edge */
        }
        if (pressed & (BUTTON_A | BUTTON_C)) tryActivate();
        if ((pressed & BUTTON_B) && selSq >= 0) { deselect(); sfx_play(SFX_CANCEL); }
        break;
    }
    }
}

static void updateTimer(void)
{
    if (state == GS_PLAY || state == GS_PROMO)
    {
        u16 s = turnSeconds();
        if (s != shownSecs) { shownSecs = s; drawTimer(); }
    }
    if (state == GS_TITLE)
    {
        if (vtimer & 32) put("PRESS START", PANEL_TX, 17, PAL_BLACK);
        else clearRow(17);
    }
    if (msgTimer && --msgTimer == 0) showBaseMsg();
}

/* ---------------------------------------------------------------- CPU opponent */
/* called by the search every few positions: keeps sound, clock and pad alive while it thinks */
static int thinkPoll(void)
{
    u32 now = vtimer;
    if (now == thinkTick) return AI_CONTINUE;
    thinkTick = now;

    sfx_update();
    updateTimer();
    JOY_update();
    u16 joy = JOY_readJoypad(JOY_1) | JOY_readJoypad(JOY_2);
    u16 pressed = joy & ~prevJoy;
    prevJoy = joy;
    if (pressed & BUTTON_START) return AI_CANCEL;

    u32 fps = IS_PAL_SYSTEM ? 50 : 60;
    return (now - thinkStart) >= levels[optLevel].seconds * fps ? AI_STOP : AI_CONTINUE;
}

/* one frame of the normal loop's housekeeping, without input handling */
static void idleFrame(void)
{
    updateTimer();
    sfx_update();
    SYS_doVBlankProcess();
}

static void cpuTurn(void)
{
    AiConfig cfg;
    Move m;

    setMsg("THINKING", NULL, PAL_BLACK, 0);
    if (status == ST_CHECK) put("CHECK!", PANEL_TX, 18, PAL_BLACK);
    thinkStart = thinkTick = vtimer;

    cfg.max_depth = levels[optLevel].depth;
    cfg.jitter = levels[optLevel].jitter;
    cfg.node_limit = 0;
    cfg.seed = vtimer * 2654435761u;        /* depends on how long the human has taken */
    cfg.history = history;
    cfg.nhistory = historyLen;
    cfg.poll = thinkPoll;

    if (!ai_search(&pos, &cfg, &m)) { askRestart(); return; }   /* START pressed while thinking */

    /* don't answer instantly: let the human see their own move and hear it */
    while (vtimer - thinkStart < 40) idleFrame();

    executeMove(&m);
}

/* ---------------------------------------------------------------- init */
static void loadGraphics(void)
{
    tileBoard = TILE_USER_INDEX;
    tileSprite = tileBoard + GFX_BOARD_TILE_COUNT;
    VDP_loadTileData((const u32 *)gfx_board_tiles, tileBoard, GFX_BOARD_TILE_COUNT, CPU);
    VDP_loadTileData((const u32 *)gfx_sprite_tiles, tileSprite, GFX_SPRITE_SET_COUNT * 9, CPU);

    PAL_setPalette(PAL0, palBoard, CPU);
    PAL_setPalette(PAL1, palCursor, CPU);
    PAL_setPalette(PAL2, palWhite, CPU);
    PAL_setPalette(PAL3, palBlack, CPU);
}

int main(bool hardReset)
{
    loadGraphics();

    /* frame around the board (plane B) and the side panel */
    VDP_fillTileMapRect(BG_B, TILE_ATTR_FULL(PAL_BOARD, 0, 0, 0, tileBoard + GFXT_SQ10), BOARD_TX - 1, 0, 26, 26);
    VDP_fillTileMapRect(BG_B, TILE_ATTR_FULL(PAL_BOARD, 0, 0, 0, tileBoard + GFXT_SQ9), PANEL_FILL_X, 0, 12, 26);

    VDP_resetSprites();
    put("MEGA CHESS", PANEL_TX, 2, PAL_BLACK);
    showTitle();

    while (TRUE)
    {
        u16 joy = JOY_readJoypad(JOY_1) | JOY_readJoypad(JOY_2);
        u16 pressed = joy & ~prevJoy;
        prevJoy = joy;

        handleInput(joy, pressed);
        updateTimer();
        sfx_update();

        if (spritesDirty)
        {
            VDP_updateSprites(spriteCount, DMA_QUEUE);
            spritesDirty = FALSE;
        }
        SYS_doVBlankProcess();

        /* search only after the frame above has put the human's move on screen */
        if (state == GS_PLAY && cpuToMove()) cpuTurn();
    }
    return 0;
}
