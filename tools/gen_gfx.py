#!/usr/bin/env python3
"""Generates src/gfx_data.c: 4bpp VDP tile data for the board and the chess pieces.

Pieces are drawn as union-of-shapes silhouettes on a 24x24 grid (supersampled),
then outlined automatically. Pixel indices: 0 = transparent, 1 = outline, 2 = fill.
Sprite tiles are emitted column-major, as the VDP expects for multi-tile sprites.
"""
import math, os

W = H = 24
SS = 4  # supersampling per axis

# ---------- shape primitives: each returns a predicate f(x, y) -> bool ----------
def rect(x0, y0, x1, y1):
    return lambda x, y: x0 <= x <= x1 and y0 <= y <= y1

def circle(cx, cy, r):
    return lambda x, y: (x - cx) ** 2 + (y - cy) ** 2 <= r * r

def ellipse(cx, cy, rx, ry):
    return lambda x, y: ((x - cx) / rx) ** 2 + ((y - cy) / ry) ** 2 <= 1

def poly(pts):
    def f(x, y):
        inside = False
        j = len(pts) - 1
        for i in range(len(pts)):
            xi, yi = pts[i]; xj, yj = pts[j]
            if (yi > y) != (yj > y) and x < (xj - xi) * (y - yi) / (yj - yi) + xi:
                inside = not inside
            j = i
        return inside
    return f

def mirror(pts):
    """left half polygon points (x <= 12) -> full symmetric polygon."""
    return pts + [(24 - x, y) for (x, y) in reversed(pts)]

BASE = [rect(5, 19.5, 19, 22.5), rect(7, 18, 17, 20)]

PIECES = {}
# --- pawn
PIECES['P'] = dict(
    shapes=BASE + [circle(12, 8, 3.6), rect(9, 11.2, 15, 13), poly(mirror([(10.5, 12.5), (8, 19)]))],
    details=[])
# --- rook
PIECES['R'] = dict(
    shapes=BASE + [rect(6, 3, 8.2, 7.5), rect(10.9, 3, 13.1, 7.5), rect(15.8, 3, 18, 7.5),
                   rect(6, 6, 18, 8.5), poly(mirror([(9.5, 8), (8, 19)]))],
    details=[])
# --- bishop
PIECES['B'] = dict(
    shapes=BASE + [circle(12, 3.6, 1.9), ellipse(12, 9.5, 4.2, 6), rect(8.5, 14, 15.5, 15.5),
                   poly(mirror([(10.5, 14), (8, 19)]))],
    details=[(12, 7), (13, 8), (11, 9), (12, 10), (10, 11)])  # slit
# --- knight (faces left)
PIECES['N'] = dict(
    shapes=BASE + [poly([(6, 19), (8, 15), (10.5, 12.5), (7, 12.5), (4.2, 11.5), (4.2, 9.5), (9, 6), (10, 2.5),
                         (12.5, 4.5), (16, 6.5), (19, 12), (19, 19)])],
    details=[(9, 8), (5, 10)])  # eye, nostril  # eye, nostril
# --- queen
PIECES['Q'] = dict(
    shapes=BASE + [poly([(4.5, 6), (7.5, 14), (16.5, 14), (19.5, 6), (16.5, 9.5), (15.7, 5), (13.2, 9), (12, 3.5),
                         (10.8, 9), (8.3, 5), (7.5, 9.5)]),
                   circle(4.5, 5, 1.6), circle(8.3, 3.8, 1.6), circle(12, 2.6, 1.6), circle(15.7, 3.8, 1.6),
                   circle(19.5, 5, 1.6), rect(7, 13, 17, 15.5), poly(mirror([(9.5, 15), (8, 19)]))],
    details=[])
# --- king
PIECES['K'] = dict(
    shapes=BASE + [rect(10.7, 0.8, 13.3, 8.5), rect(8.5, 2.6, 15.5, 5), ellipse(12, 11, 6, 3.6),
                   rect(7, 12, 17, 15), poly(mirror([(9.5, 14), (8, 19)]))],
    details=[])

def render(spec):
    mask = [[0] * W for _ in range(H)]
    for y in range(H):
        for x in range(W):
            cov = 0
            for sy in range(SS):
                for sx in range(SS):
                    px = x + (sx + .5) / SS; py = y + (sy + .5) / SS
                    if any(s(px, py) for s in spec['shapes']):
                        cov += 1
            mask[y][x] = 1 if cov * 2 >= SS * SS else 0
    out = [[0] * W for _ in range(H)]
    for y in range(H):
        for x in range(W):
            if not mask[y][x]:
                continue
            edge = False
            for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                nx, ny = x + dx, y + dy
                if not (0 <= nx < W and 0 <= ny < H) or not mask[ny][nx]:
                    edge = True
            out[y][x] = 1 if edge else 2
    for (dx, dy) in spec['details']:
        out[dy][dx] = 1
    return out

def tile_words(px, tx, ty):
    """8x8 pixel block -> 8 u32 (4bpp, 8 pixels per row, leftmost pixel in the high nibble)."""
    words = []
    for r in range(8):
        w = 0
        for c in range(8):
            w = (w << 4) | px[ty * 8 + r][tx * 8 + c]
        words.append(w)
    return words

def sprite_tiles(px):
    """3x3 tiles, column-major."""
    t = []
    for tx in range(3):
        for ty in range(3):
            t.append(tile_words(px, tx, ty))
    return t

def solid(idx):
    return [[idx] * 8 for _ in range(8)]

def dot_tile(bg, fg):
    g = [[bg] * 8 for _ in range(8)]
    for y in range(8):
        for x in range(8):
            if (x - 3.5) ** 2 + (y - 3.5) ** 2 <= 2.9 ** 2:
                g[y][x] = fg
    return g

def to_words(grid):
    words = []
    for r in range(8):
        w = 0
        for c in range(8):
            w = (w << 4) | grid[r][c]
        words.append(w)
    return words

# ---------- palette-0 colour indices for board squares ----------
# 1 light  2 dark  3 selected  4 check  5 target dot  6 capture  7 last-move light  8 last-move dark
# 9 panel  10 cursor-dot bg etc.  15 text
tiles = []   # list of (name, words)
def add(name, grid): tiles.append((name, to_words(grid)))

for i in range(1, 11):
    add('sq%d' % i, solid(i))
add('dot_light', dot_tile(1, 5))
add('dot_dark', dot_tile(2, 5))
add('dot_lastl', dot_tile(7, 5))
add('dot_lastd', dot_tile(8, 5))

# cursor: 3x3 sprite, corner brackets, colour index 1 (yellow) / 3 (black shadow)
cur = [[0] * 24 for _ in range(24)]
for i in range(24):
    for t in range(2):
        for (a, b) in ((i, t), (i, 23 - t), (t, i), (23 - t, i)):
            if i < 7 or i > 16:
                cur[b][a] = 1
sprites = []  # list of (name, 9 tiles)
sprites.append(('cursor', sprite_tiles(cur)))
rendered = {}
for name in 'PNBRQK':
    px = render(PIECES[name])
    rendered[name] = px
    sprites.append(('piece_' + name, sprite_tiles(px)))

# ---------- emit C ----------
here = os.path.dirname(os.path.abspath(__file__))
out = os.path.join(here, '..', 'src', 'gfx_data.c')
with open(out, 'w') as f:
    f.write('/* GENERATED by tools/gen_gfx.py - do not edit by hand */\n#include <genesis.h>\n#include "gfx_data.h"\n\n')
    f.write('const u32 gfx_board_tiles[GFX_BOARD_TILE_COUNT][8] = {\n')
    for name, w in tiles:
        f.write('    /* %s */ { %s },\n' % (name, ', '.join('0x%08X' % x for x in w)))
    f.write('};\n\n')
    f.write('/* sprite tile sets: cursor, then P N B R Q K; 9 tiles each (column-major) */\n')
    f.write('const u32 gfx_sprite_tiles[GFX_SPRITE_SET_COUNT][9][8] = {\n')
    for name, ts in sprites:
        f.write('    /* %s */ {\n' % name)
        for w in ts:
            f.write('        { %s },\n' % ', '.join('0x%08X' % x for x in w))
        f.write('    },\n')
    f.write('};\n')

with open(os.path.join(here, '..', 'inc', 'gfx_data.h'), 'w') as f:
    f.write('/* GENERATED by tools/gen_gfx.py - do not edit by hand */\n#ifndef GFX_DATA_H\n#define GFX_DATA_H\n\n')
    f.write('#define GFX_BOARD_TILE_COUNT %d\n#define GFX_SPRITE_SET_COUNT %d\n\n' % (len(tiles), len(sprites)))
    for i, (name, _) in enumerate(tiles):
        f.write('#define GFXT_%s %d\n' % (name.upper(), i))
    f.write('\nextern const u32 gfx_board_tiles[GFX_BOARD_TILE_COUNT][8];\n')
    f.write('extern const u32 gfx_sprite_tiles[GFX_SPRITE_SET_COUNT][9][8];\n\n#endif\n')

# ASCII preview for sanity checking
if os.environ.get('PREVIEW'):
    for name in 'PNBRQK':
        print(name)
        for row in rendered[name]:
            print(''.join(' #.'[v] if v else ' ' for v in row).replace('#', '#').replace('.', '+'))
