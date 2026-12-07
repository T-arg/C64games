# ab.py - a small Arduboy screen in Python: parses bitmaps.h and draws like Arduboy2 Sprites, for prerendering
import re

def parse_bitmaps(path):
    s = open(path).read()
    out = {}
    for m in re.finditer(r'(?:const\s+)?(?:unsigned\s+char|uint8_t|uint16_t)\s+(?:PROGMEM\s+)?(?:const\s+)?(\w+)\s*\[\s*\]\s*(?:PROGMEM\s*)?=\s*\{(.*?)\};', s, re.S):
        name = m.group(1)
        body = re.sub(r'//[^\n]*', '', m.group(2))
        body = re.sub(r'/\*.*?\*/', '', body, flags=re.S)
        vals = [int(x, 0) for x in re.findall(r'0x[0-9a-fA-F]+|\b\d+\b', body)]
        out[name] = vals
    return out

class Screen:
    def __init__(self, w=128, h=64):
        self.w, self.h = w, h
        self.px = [[0] * w for _ in range(h)]
    def clear(self):
        for r in self.px:
            for i in range(self.w): r[i] = 0
    def set(self, x, y, c):
        if 0 <= x < self.w and 0 <= y < self.h: self.px[y][x] = c
    def get(self, x, y):
        return self.px[y][x] if 0 <= x < self.w and 0 <= y < self.h else 0
    def fill_rect(self, x, y, w, h, c=1):
        for j in range(y, y + h):
            for i in range(x, x + w): self.set(i, j, c)
    def draw_rect(self, x, y, w, h, c=1):
        for i in range(x, x + w): self.set(i, y, c); self.set(i, y + h - 1, c)
        for j in range(y, y + h): self.set(x, j, c); self.set(x + w - 1, j, c)
    def _img(self, data, frame, plus):
        w, h = data[0], data[1]
        pages = (h + 7) // 8
        b = data[2:]
        per = w * pages * (2 if plus else 1)
        base = frame * per
        def pix(x, y):
            p, bit = y // 8, y % 8
            if plus:
                i = base + (p * w + x) * 2
                return (b[i] >> bit) & 1, (b[i + 1] >> bit) & 1
            i = base + p * w + x
            return (b[i] >> bit) & 1, 1
        return w, h, pages, pix
    def draw(self, x, y, data, frame, mode):
        plus = mode == 'plus'
        w, h, pages, pix = self._img(data, frame, plus)
        for j in range(pages * 8):
            for i in range(w):
                d, m = pix(i, j)
                X, Y = x + i, y + j
                if mode == 'self':
                    if d: self.set(X, Y, 1)
                elif mode == 'erase':
                    if d: self.set(X, Y, 0)
                elif mode == 'plus':
                    if m: self.set(X, Y, d)
                elif mode == 'overwrite':
                    self.set(X, Y, d)
    def draw_rle(self, data, start, x0, w):
        # drawRle() of globals.h: 64 pixels high, OR-ed into the page buffer
        p = start
        col = 0; page = 0
        left = w * 8
        while left > 0:
            hb = data[p]; p += 1
            n = hb & 0x7F
            v = 0
            if hb & 0x80: v = data[p]; p += 1
            left -= n
            for _ in range(n):
                if not (hb & 0x80): v = data[p]; p += 1
                for bit in range(8):
                    if (v >> bit) & 1: self.set(x0 + col, page * 8 + bit, 1)
                col += 1
                if col == w: col = 0; page += 1
    def rowmajor(self, x0, y0, w, h):
        """bytes, (w+7)//8 per row, bit 7 = leftmost pixel"""
        bw = (w + 7) // 8
        out = []
        for y in range(y0, y0 + h):
            for bx in range(bw):
                v = 0
                for k in range(8):
                    xx = bx * 8 + k
                    if xx < w and self.get(x0 + xx, y): v |= 0x80 >> k
                out.append(v)
        return out

def image_rowmajor(data, frame, plus=False):
    """an image frame as row-major (data, mask) byte lists, (w+7)//8 bytes per row"""
    w, h = data[0], data[1]
    s = Screen(w, h); m = Screen(w, h)
    pages = (h + 7) // 8
    b = data[2:]
    per = w * pages * (2 if plus else 1)
    for y in range(h):
        for x in range(w):
            p, bit = y // 8, y % 8
            if plus:
                i = frame * per + (p * w + x) * 2
                s.px[y][x] = (b[i] >> bit) & 1; m.px[y][x] = (b[i + 1] >> bit) & 1
            else:
                i = frame * per + p * w + x
                s.px[y][x] = (b[i] >> bit) & 1; m.px[y][x] = 1
    return w, h, s.rowmajor(0, 0, w, h), m.rowmajor(0, 0, w, h)

def rle(bytes_):
    """compress: header byte with bit 7 = run of (h & 0x7f) copies of next byte, else h literal bytes follow"""
    out = []; i = 0; n = len(bytes_)
    lit = []
    def flush():
        while lit:
            k = min(127, len(lit)); out.append(k); out.extend(lit[:k]); del lit[:k]
    while i < n:
        j = i
        while j < n and bytes_[j] == bytes_[i] and j - i < 127: j += 1
        if j - i >= 3:
            flush(); out.append(0x80 | (j - i)); out.append(bytes_[i]); i = j
        else:
            lit.append(bytes_[i]); i += 1
    flush()
    return out
