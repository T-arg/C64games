#!/usr/bin/env python3
# gen_assets.py - converts Blob Attack's Arduboy pictures (bitmaps.h) into C64 data: assets.h + sprites.h
#   python3 gen_assets.py path/to/bitmaps.h outdir
import sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ab import parse_bitmaps, Screen, image_rowmajor, rle

B = parse_bitmaps(sys.argv[1])
OUT = sys.argv[2]
L = []                      # lines of assets.h
def arr(name, data, typ='unsigned char'):
    L.append(f'static const {typ} {name}[{len(data)}] = {{')
    for i in range(0, len(data), 24):
        L.append('  ' + ', '.join(str(v) for v in data[i:i + 24]) + ',')
    L.append('};')

# ---------------------------------------------------------------- field tiles: 3x scale, 16x16, C64 cell order TL TR BL BR
def tile3x(rows5):
    """rows5: 5x5 (or more) pixel list of lists -> 32 bytes, pixel (x,y) of the 5x5 grows to 3x3 at (3x, 3y)"""
    px = [[0] * 16 for _ in range(16)]
    for y in range(len(rows5)):
        for x in range(len(rows5[0])):
            if rows5[y][x]:
                for dy in range(3):
                    for dx in range(3):
                        if 3 * y + dy < 16 and 3 * x + dx < 16: px[3 * y + dy][3 * x + dx] = 1
    out = []
    for cy in (0, 8):
        for cx in (0, 8):
            for r in range(8):
                v = 0
                for k in range(8):
                    if px[cy + r][cx + k]: v |= 0x80 >> k
                out.append(v)
    return out, px

def frame_px(name, frame, plus=False):
    w, h, d, m = image_rowmajor(B[name], frame, plus)
    bw = (w + 7) // 8
    get = lambda buf, x, y: (buf[y * bw + x // 8] >> (7 - x % 8)) & 1
    return [[get(d, x, y) for x in range(w)] for y in range(h)], [[get(m, x, y) for x in range(w)] for y in range(h)]

tiles = []
blobpx = {}
for f in range(24):
    p, _ = frame_px('animatedBlobs', f)
    t, px = tile3x([r[:5] for r in p[:5]])
    tiles += t; blobpx[f] = [r[:5] for r in p[:5]]
# pop tiles: type t (anim frame 0) with blobPop frame k on top (drawPlusMask)
for t in range(6):
    for k in range(4):
        d, m = frame_px('blobPop_plus_mask', k, True)
        base = [r[:] for r in blobpx[t * 4]]
        for y in range(5):
            for x in range(5):
                if m[y][x]: base[y][x] = d[y][x]
        tiles += tile3x(base)[0]
arr('fieldTiles', tiles)
L.append('#define TILE_POP 24     // + type * 4 + pop frame')

# ---------------------------------------------------------------- sprites ($C000): 64 bytes each
sprites = []
def sprite_from_px(px):
    """px: rows of 0/1, up to 24 wide, 21 high"""
    out = []
    for y in range(21):
        for bx in range(3):
            v = 0
            for k in range(8):
                x = bx * 8 + k
                if y < len(px) and x < len(px[y]) and px[y][x]: v |= 0x80 >> k
            out.append(v)
    out.append(0)
    return out
# 0..23: field blob types 0..5 x anim 0..3 at 3x (same picture as the tiles)
for f in range(24):
    _, px = tile3x(blobpx[f])
    sprites += sprite_from_px(px)
def word_sprites(name):
    p, m = frame_px(name, 0, True)
    w = len(p[0]); res = []
    for x0 in range(0, w, 24):
        res.append(sprite_from_px([r[x0:x0 + 24] for r in p]))
        # mask (outline) sprite: mask pixels
    return res
SPR = {}
for nm in ('speed_plus_mask', 'up_plus_mask', 'chain_plus_mask'):
    SPR[nm] = len(sprites) // 64
    for s in word_sprites(nm): sprites += s
L.append(f'#define SPR_BLOB 0')
L.append(f'#define SPR_SPEED {SPR["speed_plus_mask"]}')
L.append(f'#define SPR_UP {SPR["up_plus_mask"]}')
L.append(f'#define SPR_CHAIN {SPR["chain_plus_mask"]}')
L.append(f'#define SPR_COUNT {len(sprites) // 64}')

# ---------------------------------------------------------------- the elf panel: 77 x 64 at x = 51, prerendered, row-major 80 px wide, RLE
def dither(S):
    for y in range(8):
        for x in range(0, 77, 2): S.draw(51 + x, 8 * y, B['elfBackground'], 0, 'self')
def box(S): S.draw(54, 2, B['nextBlobs_plus_mask'], 0, 'plus')
def scorebg(S):
    S.fill_rect(53, 52, 47, 9)
    S.draw(54, 52, B['scoreBackground'], 0, 'erase')
EYES = [0, 1, 2, 3, 4, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0]
TH = [0, 0, 0, 1, 2, 3, 3, 3, 3, 3]
NODS = [0, 0, 0, 1, 2, 3]
stressBodyY = [34, 32, 33]; stressHeadY = [0, 4, 2]; stressWandX = [51, 51, 50]; stressWandY = [26, 24, 26]
pBodyY = [38, 37, 37, 37, 37, 37, 37, 38, 40, 41, 42, 42, 42, 42, 42, 42, 42, 42, 41, 40, 39]
pHeadX = [50, 50, 50, 50, 50, 50, 50, 50, 51, 51, 52, 52, 52, 52, 52, 52, 52, 51, 51, 50, 50]
pHeadY = [4, 4, 4, 4, 4, 4, 4, 4, 3, 1, 0, 0, 0, 0, 0, 0, 0, 1, 2, 3, 4]
pWandX = [100, 100, 100, 100, 100, 100, 100, 101, 100, 99, 98, 97, 97, 97, 97, 97, 97, 97, 97, 98, 99, 100]
pWandY = [4, 4, 4, 4, 4, 4, 4, 4, 3, 3, 2, 1, 1, 1, 1, 1, 1, 0, 1, 2, 3]
pMouth = [0, 0, 0, 0, 0, 0, 0, 1, 2, 3, 3, 3, 3, 3, 3, 3, 4, 3, 2, 2, 5]

def stressed(S, k):
    S.draw(58, stressBodyY[k], B['elfStressBody_plus_mask'], 0, 'plus')
    S.draw(61, -stressHeadY[k], B['elfStressHead_plus_mask'], 0, 'plus')
    S.draw(stressWandX[k], stressWandY[k], B['elfStressWand_plus_mask'], 0, 'plus')
def paused(S, f):
    S.draw(51, pBodyY[f], B['elfPauseBody_plus_mask'], 0, 'plus')
    S.draw(pHeadX[f], -pHeadY[f], B['elfPauseHead_plus_mask'], 0, 'plus')
    S.draw(pWandX[f], pWandY[f], B['elfPauseWand_plus_mask'], 0, 'plus')
    S.draw(pHeadX[f] + 31, -pHeadY[f] + 43, B['elfPauseMouth'], pMouth[f], 'erase')

frames, index = [], {}
def add(key, S):
    rm = S.rowmajor(51, 0, 80, 64)
    t = tuple(rm)
    if t not in index:
        index[t] = len(frames); frames.append(rm)
    return index[t]
groups = {}
def newS(): return Screen()
groups['normal'] = []
for e in range(5):
    S = newS(); S.draw_rle(B['elfNormal'], 0, 51, 77); S.draw(79, 24, B['elfNormalEyes'], e, 'self'); box(S); scorebg(S)
    groups['normal'].append(add(('n', e), S))
for g, rl, off in (('thumbs', 'elfThumbsUp', 'elfThumbsUpOff'), ('nod', 'elfNod', 'elfNodOff')):
    groups[g] = []
    for k in range(4):
        S = newS(); S.draw_rle(B[rl], B[off][k], 51, 77); box(S); scorebg(S)
        groups[g].append(add((g, k), S))
groups['stress'] = []
for k in range(3):
    S = newS(); dither(S); stressed(S, k); box(S); scorebg(S)
    groups['stress'].append(add(('s', k), S))
groups['pause'] = []
for f in range(21):
    S = newS(); dither(S); paused(S, f); box(S)
    S.fill_rect(56, 4, 10, 22); S.fill_rect(70, 10, 5, 11); S.draw(56, 13, B['pause'], 0, 'erase')
    scorebg(S)
    groups['pause'].append(add(('p', f), S))
groups['over'] = []
for k in range(3):
    S = newS(); dither(S); stressed(S, k)
    groups['over'].append(add(('o', k), S))
# each frame is either a key frame (RLE) or the XOR difference with a key frame (RLE): decode the key, then XOR the delta
blob = []; offs = []; bases = []
keys = []
for i, fr in enumerate(frames):
    best = (len(rle(fr)), -1)
    for k in keys:
        d = [a ^ b for a, b in zip(fr, frames[k])]
        best = min(best, (len(rle(d)), k))
    offs.append(len(blob))
    if best[1] < 0:
        keys.append(i); bases.append(255); blob += rle(fr)
    else:
        bases.append(best[1]); blob += rle([a ^ b for a, b in zip(fr, frames[best[1]])])
arr('panelRle', blob)
arr('panelOff', offs, 'unsigned int')
arr('panelBase', bases)
for g, lst in groups.items():
    arr('panel_' + g, lst)
L.append(f'#define PANEL_FRAMES {len(frames)}')

# ---------------------------------------------------------------- splash (128x64), row-major, RLE
S = newS(); S.draw_rle(B['splashScreen'], 0, 0, 128)
arr('splashRle', rle(S.rowmajor(0, 0, 128, 64)))

# ---------------------------------------------------------------- small row-major images for the runtime blitter
L.append('typedef struct { unsigned char w, h, bw, frames; const unsigned char *data; const unsigned char *mask; } Img;')
def img(name, src, plus=False, frames=None):
    data = B[src] if isinstance(src, str) else src
    w, h = data[0], data[1]
    pages = (h + 7) // 8
    n = frames or (len(data) - 2) // (w * pages * (2 if plus else 1))
    D, M = [], []
    for f in range(n):
        _, _, d, m = image_rowmajor(data, f, plus)
        D += d; M += m
    arr(name + '_d', D)
    if plus: arr(name + '_m', M)
    L.append(f'static const Img {name} = {{ {w}, {h}, {(w + 7) // 8}, {n}, {name}_d, {name + "_m" if plus else "0"} }};')
img('imBlobsBig', 'blobsBig'); img('imBlobsSmall', 'blobsSmall'); img('imNumbers', 'numbersSmall')
img('imSelector1', 'selectorOne_plus_mask', True); img('imSelector2', 'selectorTwo_plus_mask', True)
img('imMainMenu', 'mainMenu'); img('imSoundMenu', 'soundMenu'); img('imBall', 'bouncingBall_plus_mask', True)
img('imTarg', 'T_arg'); img('imMadeBy', 'madeBy'); img('imGameTitle', 'gameTitle'); img('imYouLose', 'youLose')
img('imScoreBg', 'scoreBackground'); img('imJbMusic', 'jboxMusic'); img('imJbSndfx', 'jboxSndfx'); img('imJbNumbers', 'jboxNumbers')
img('imJbArrow', [2, 8, 0x02, 0x07, 0x07, 0x02])

# intro letters: C O M D R E in the chunky 7x7 style of the Arduboy letters (column bytes, bit 0 = top)
GL = {
 'C': [0x3e, 0x7f, 0x7f, 0x63, 0x63, 0x63, 0x22, 0x00],
 'O': [0x3e, 0x7f, 0x7f, 0x63, 0x63, 0x7f, 0x3e, 0x00],
 'M': [0x7f, 0x7f, 0x0e, 0x1c, 0x0e, 0x7f, 0x7f, 0x00],
 'D': [0x7f, 0x7f, 0x7f, 0x63, 0x63, 0x7f, 0x3e, 0x00],
 'R': [0x7f, 0x7f, 0x7f, 0x0d, 0x0d, 0x7f, 0x76, 0x00],
 'E': [0x7f, 0x7f, 0x7f, 0x6b, 0x6b, 0x6b, 0x63, 0x00],
}
word = 'COMMODORE'
letters = [8, 8]
for ch in word: letters += GL[ch]
img('imLetters', letters)
L.append(f'#define INTRO_LETTERS {len(word)}')

open(os.path.join(OUT, 'assets.h'), 'w').write('// generated by gen/gen_assets.py from the Arduboy bitmaps.h - do not edit\n' + '\n'.join(L) + '\n')
# sprites go to their own file: placed at $C000 by the program
SL = ['// generated by gen/gen_assets.py - sprite data for $C000', f'static const unsigned char spriteData[{len(sprites)}] = {{']
for i in range(0, len(sprites), 32): SL.append('  ' + ', '.join(str(v) for v in sprites[i:i + 32]) + ',')
SL.append('};')
open(os.path.join(OUT, 'sprites.h'), 'w').write('\n'.join(SL) + '\n')
print('tiles', len(tiles), 'sprites', len(sprites) // 64, 'panel frames', len(frames), 'panel rle bytes', len(blob),
      {g: v for g, v in groups.items()})
