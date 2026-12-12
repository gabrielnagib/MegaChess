#!/usr/bin/env python3
"""Renders a frame dump written by test/shim/shim.c to a PNG (software model of the VDP:
plane B, plane A, then sprites; 320x224, 4bpp tiles, 9-bit CRAM colours)."""
import sys, struct, zlib, os

SDK = os.environ.get('GDK', os.path.expanduser('~/Workspace/SGDK'))
FONT_INDEX = 1536 - 96

def read_font_png(path):
    d = open(path, 'rb').read(); pos = 8; idat = b''
    while pos < len(d):
        l, t = struct.unpack('>I4s', d[pos:pos + 8]); body = d[pos + 8:pos + 8 + l]
        if t == b'IHDR': w, h = struct.unpack('>II', body[:8])
        if t == b'IDAT': idat += body
        pos += 12 + l
    raw = zlib.decompress(idat); stride = w // 2 + 1
    return w, h, [[(raw[y * stride + 1 + x // 2] >> (4 if x % 2 == 0 else 0)) & 15 for x in range(w)] for y in range(h)]

def png(path, w, h, rgb):
    def chunk(t, b): c = struct.pack('>I', len(b)) + t + b; return c + struct.pack('>I', zlib.crc32(t + b) & 0xffffffff)
    raw = b''.join(b'\0' + bytes(sum(rgb[y * w:(y + 1) * w], ())) for y in range(h))
    open(path, 'wb').write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)) +
                           chunk(b'IDAT', zlib.compress(raw)) + chunk(b'IEND', b''))

def main(src, dst, scale=2):
    d = open(src, 'rb').read(); o = 0
    vram = struct.unpack_from('<%dI' % (2048 * 8), d, o); o += 2048 * 8 * 4
    pa = struct.unpack_from('<2048H', d, o); o += 4096
    pb = struct.unpack_from('<2048H', d, o); o += 4096
    cram = struct.unpack_from('<64H', d, o); o += 128
    nspr, = struct.unpack_from('<H', d, o); o += 2
    sprs = [struct.unpack_from('<hBBHh', d, o + i * 8) for i in range(80)]
    vram = [list(vram[i * 8:(i + 1) * 8]) for i in range(2048)]
    fw, fh, font = read_font_png(os.path.join(SDK, 'res/image/font_default.png'))
    for c in range(96):   # install the default font tiles
        tx, ty = c % 16, c // 16
        vram[FONT_INDEX + c] = [sum(font[ty * 8 + r][tx * 8 + x] << (28 - 4 * x) for x in range(8)) for r in range(8)]
    def col(i):
        v = cram[i]; r, g, b = v & 14, (v >> 4) & 14, (v >> 8) & 14
        return (r * 17 // 2 * 2 if False else r * 18, g * 18, b * 18)
    W, H = 320, 224
    fb = [col(0)] * (W * H)
    def tile_px(idx, r, c, hf, vf):
        if vf: r = 7 - r
        if hf: c = 7 - c
        return (vram[idx][r] >> (28 - 4 * c)) & 15
    def draw_plane(pl, prio_pass):
        for ty in range(28):
            for tx in range(40):
                a = pl[ty * 64 + tx]
                if ((a >> 15) & 1) != prio_pass: continue
                idx, pal, vf, hf = a & 0x7ff, (a >> 13) & 3, (a >> 12) & 1, (a >> 11) & 1
                for r in range(8):
                    for c in range(8):
                        p = tile_px(idx, r, c, hf, vf)
                        if p: fb[(ty * 8 + r) * W + tx * 8 + c] = col(pal * 16 + p)
    for pl in (pb, pa): draw_plane(pl, 0)
    # sprites: follow link list from 0; lower index drawn on top, so paint in reverse
    order = []; i = 0
    while i < 80 and len(order) < 80:
        order.append(i); i = sprs[i][2]
        if i == 0: break
    for i in reversed(order):
        y, size, link, attr, x = sprs[i]; x -= 128; y -= 128
        wt, ht = ((size >> 2) & 3) + 1, (size & 3) + 1
        idx, pal, vf, hf = attr & 0x7ff, (attr >> 13) & 3, (attr >> 12) & 1, (attr >> 11) & 1
        for tx in range(wt):
            for ty in range(ht):
                t = idx + (tx * ht + ty)   # column-major
                for r in range(8):
                    for c in range(8):
                        p = tile_px(t, r, c, 0, 0)
                        px, py = x + tx * 8 + c, y + ty * 8 + r
                        if p and 0 <= px < W and 0 <= py < H: fb[py * W + px] = col(pal * 16 + p)
    for pl in (pb, pa): draw_plane(pl, 1)
    out = []
    for y in range(H):
        row = []
        for x in range(W): row.extend([fb[y * W + x]] * scale)
        out.extend([tuple(p) for p in row] * 1 * 1)
        for _ in range(scale - 1): out.extend(row)
    png(dst, W * scale, H * scale, out)

if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2], int(sys.argv[3]) if len(sys.argv) > 3 else 2)
