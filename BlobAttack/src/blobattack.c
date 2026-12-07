// Blob Attack for the Commodore 64 - TEAM a.r.g.
//
// The game rules (playfield, chains, speed, scores) are the Arduboy code of Blob Attack (playfield.h, game.h, menu.h);
// the screen, the input and the sound are new:
//   * hires bitmap: the pit is drawn with 16 x 16 tiles (the blobs at 3x size, every blob in its own colour),
//     the elf panel, the title and the menus are the Arduboy pictures at 2x size
//   * the falling pair and the SPEED UP / CHAIN words are hardware sprites
//   * the music and effects are the Arduboy's ATMlib songs, played on the SID (atm.c)
//   * joystick in port 2 or the keyboard
//
// Memory: code and data $0880-$BFFF, sprites $C000, colours $CC00, bitmap $E000 (all ROMs off, I/O on)

#include <c64/vic.h>
#include <c64/cia.h>
#include <c64/sid.h>
#include <c64/memmap.h>
#include <string.h>
#include "atm.h"

#pragma stacksize( 1024 )
#pragma heapsize( 0 )
#pragma region( main, 0x0880, 0xc000, , , {code, data, bss, stack} )

#include "assets.h"
#include "sprites.h"
#include "music_data.h"

#define BITMAP ((unsigned char *)0xE000)
#define SCREEN ((unsigned char *)0xCC00)
#define SPRMEM ((unsigned char *)0xC000)

// byte: unsigned char (c64/types.h)
typedef unsigned long ulong;

// ------------------------------------------------------------------------------------------------ the Arduboy states
#define STATE_MENU_INTRO              0
#define STATE_MENU_MAIN               1
#define STATE_MENU_HELP               2
#define STATE_MENU_PLAY               3
#define STATE_MENU_INFO               4
#define STATE_MENU_SOUNDFX            5
#define STATE_MENU_JBOX               6
#define STATE_GAME_PLAYING            7
#define STATE_GAME_PAUSE              8
#define STATE_GAME_OVER               9

#define SPEED_STATE_START             60
#define SPEED_STATE_ONE               55
#define SPEED_STATE_TWO               50
#define SPEED_STATE_THREE             45
#define SPEED_STATE_FOUR              40
#define SPEED_STATE_FIVE              30
#define SPEED_STATE_SIX               20
#define SPEED_STATE_SEVEN             10

// buttons, like the Arduboy's
#define UP_BUTTON    0x01
#define DOWN_BUTTON  0x02
#define LEFT_BUTTON  0x04
#define RIGHT_BUTTON 0x08
#define A_BUTTON     0x10
#define B_BUTTON     0x20

byte gameState = STATE_MENU_INTRO;
byte menuSelection = STATE_MENU_PLAY;
byte globalCounter = 0;
ulong scorePlayer;
byte currentSpeed;
byte previousSpeed;
unsigned int frameCount;
byte buttons, prevButtons;
byte soundOn = 1;
volatile byte frameTick;

static bool justPressed(byte b) { return (buttons & b) && !(prevButtons & b); }
static byte fc5, fc6, fc10, fc20;                         // frameCount modulo 5, 6, 10 and 20, kept up to date (no division)
static void countFrame(void) {
  frameCount++;
  if (++fc5 == 5) fc5 = 0;
  if (++fc6 == 6) fc6 = 0;
  if (++fc10 == 10) fc10 = 0;
  if (++fc20 == 20) fc20 = 0;
}
static bool everyXFrames(byte n) {
  switch (n) {
    case 5: return fc5 == 0;
    case 6: return fc6 == 0;
    case 10: return fc10 == 0;
    case 20: return fc20 == 0;
  }
  return frameCount % n == 0;
}

// ------------------------------------------------------------------------------------------------ random (Arduino random(lo, hi))
static unsigned int rnd = 0xACE1;
static int random2(int lo, int hi) {
  rnd ^= rnd << 7; rnd ^= rnd >> 9; rnd ^= rnd << 8;
  return lo + (int)(rnd % (unsigned)(hi - lo));
}

// ------------------------------------------------------------------------------------------------ sound (music.h of the Arduboy version)
#define MUSIC_OFF            255
#define MUSIC_TITLE          0
#define MUSIC_GAME           1
#define MUSIC_OVER           2
#define JBOX_MUSIC           3
#define JBOX_SFX             8
static const unsigned char *const songs[3] = { blobTitle, blobPlay, blobOver };
static const unsigned char *const sfxList[8] = { sfxLand, sfxRotate, sfxPop1, sfxPop2, sfxSpeed, sfxPause, sfxMove, sfxSelect };
// the intro: one note per letter of COMMODORE (9 letters, 12 frames apart = 5 ticks at the default tempo 25)
static const unsigned char sfxLetters9[] = { 64, 48, 65, 252, 5, 164, 1, 164, 8, 164, 3, 164, 10, 164, 6, 164, 12, 164, 8, 164, 13, 173, 159 };
byte musicId = MUSIC_OFF;

static void sfx(const unsigned char *track, byte channel) {
  if (soundOn) { __asm { sei } atm_playSfx(track, channel); __asm { cli } }
}
static void musicPlay(byte id) {
  musicId = id;
  __asm { sei }
  if (id == MUSIC_OFF) atm_stop(); else atm_play(songs[id]);
  __asm { cli }
}
static void musicUpdate(void) {
  if (gameState == STATE_MENU_JBOX) return;
  byte want = MUSIC_OFF;
  if (soundOn) {
    if (gameState == STATE_GAME_OVER) want = MUSIC_OVER;
    else if (gameState == STATE_MENU_PLAY || gameState >= STATE_GAME_PLAYING) want = MUSIC_GAME;
    else if (gameState != STATE_MENU_INTRO) want = MUSIC_TITLE;
  }
  if (want != musicId) musicPlay(want);
}

// ------------------------------------------------------------------------------------------------ input: joystick port 2 + keyboard
static byte keyCol(byte col) { cia1.pra = (byte)~(1 << col); return (byte)~cia1.prb; }
// read once per PAL frame from the raster interrupt, so a short press is never missed while the main loop draws
static volatile byte heldButtons, pressLatch;
static void scanInput(void) {
  byte b = 0;
  cia1.pra = 0xFF;
  cia1.ddra = 0x00;                                        // port A as input while reading joystick 2
  byte j = (byte)~cia1.pra & 0x1F;                         // bit 0 up, 1 down, 2 left, 3 right, 4 fire
  cia1.ddra = 0xFF;                                        // and back to keyboard column outputs
  if (j & 1) b |= UP_BUTTON;
  if (j & 2) b |= DOWN_BUTTON;
  if (j & 4) b |= LEFT_BUTTON;
  if (j & 8) b |= RIGHT_BUTTON;
  if (j & 16) b |= B_BUTTON;
  byte c0 = keyCol(0), c1 = keyCol(1), c2 = keyCol(2), c4 = keyCol(4), c5 = keyCol(5), c6 = keyCol(6), c7 = keyCol(7);
  bool shift = (c1 & 0x80) || (c6 & 0x10);
  if (c0 & 0x80) b |= shift ? UP_BUTTON : DOWN_BUTTON;     // cursor down / up
  if (c0 & 0x04) b |= shift ? LEFT_BUTTON : RIGHT_BUTTON;  // cursor right / left
  if (c1 & 0x02) b |= UP_BUTTON;                           // W
  if (c1 & 0x04) b |= LEFT_BUTTON;                         // A
  if (c1 & 0x20) b |= DOWN_BUTTON;                         // S
  if (c2 & 0x04) b |= RIGHT_BUTTON;                        // D
  if (c4 & 0x02) b |= UP_BUTTON;                           // I
  if (c4 & 0x04) b |= LEFT_BUTTON;                         // J
  if (c4 & 0x20) b |= DOWN_BUTTON;                         // K
  if (c5 & 0x04) b |= RIGHT_BUTTON;                        // L
  if (c1 & 0x10) b |= A_BUTTON;                            // Z
  if (c4 & 0x10) b |= A_BUTTON;                            // M
  if (c2 & 0x80) b |= B_BUTTON;                            // X
  if (c7 & 0x10) b |= B_BUTTON;                            // SPACE
  if (c0 & 0x02) b |= B_BUTTON;                            // RETURN
  if (c5 & 0x02) b |= UP_BUTTON;                           // P = pause (UP)
  cia1.pra = 0xFF;
  pressLatch |= b & (byte)~heldButtons;
  heldButtons = b;
}
static void pollButtons(void) {
  prevButtons = buttons;
  __asm { sei }
  byte b = heldButtons | pressLatch;
  pressLatch = 0;
  __asm { cli }
  buttons = b;
  if (b) rnd ^= frameCount;                                // players make the randomness
}

// ------------------------------------------------------------------------------------------------ interrupts
__hwinterrupt void irq(void) {
  byte c = cia1.icr;                                       // reading clears the CIA flags
  if (vic.intr_ctrl & 1) { vic.intr_ctrl = 1; frameTick++; scanInput(); }
  if (c & 1) atm_tick();
}
__hwinterrupt void nmi(void) { }                          // RESTORE does nothing

// ------------------------------------------------------------------------------------------------ the bitmap
static const byte dbl[16] = { 0x00, 0x03, 0x0C, 0x0F, 0x30, 0x33, 0x3C, 0x3F, 0xC0, 0xC3, 0xCC, 0xCF, 0xF0, 0xF3, 0xFC, 0xFF };

static void cellColor(byte col, byte row, byte c) { SCREEN[row * 40 + col] = c; }
static void fillColors(byte c) { memset(SCREEN, c, 1000); }
static void clearBitmap(void) { memset(BITMAP, 0, 8000); }

// a 1-bit surface in the Arduboy's coordinates (row-major, bit 7 = left), shown at 2x size on the bitmap
typedef struct {
  byte *buf, *prev;
  byte bw, h;
  unsigned int ox, oy;                                     // position on the C64 screen (ox multiple of 8, oy even)
  byte y0, y1;                                             // dirty rows
} Surf;

static byte fullBuf[1024], fullPrev[1024];
static byte splash[1024];
static byte panelBuf[640], panelPrev[640];
static byte fieldBuf[512], fieldPrev[512];
static Surf sFull  = { fullBuf, fullPrev, 16, 64, 32, 36, 255, 0 };
static Surf sPanel = { panelBuf, panelPrev, 10, 64, 160, 24, 255, 0 };
static Surf sField = { fieldBuf, fieldPrev, 8, 64, 16, 40, 255, 0 };

static void surfDirty(Surf *s, int y0, int y1) {
  if (y0 < 0) y0 = 0;
  if (y1 >= s->h) y1 = s->h - 1;
  if (y0 > y1) return;
  if (y0 < s->y0) s->y0 = y0;
  if (y1 > s->y1) s->y1 = y1;
}
static void surfClear(Surf *s) { memset(s->buf, 0, s->bw * s->h); surfDirty(s, 0, s->h - 1); }
static void surfForget(Surf *s) { memset(s->prev, 0, s->bw * s->h); }   // the bitmap under it was cleared

// write the changed bytes of the dirty rows to the bitmap, 2x. Byte offsets (o, a multiple of 16 below 256) keep the
// inner loop on the 6502's (zp),y addressing.
static void surfFlush(Surf *s) {
  if (s->y0 > s->y1) return;
  byte bw = s->bw, y1 = s->y1;
  unsigned int py = s->oy + 2 * s->y0;
  byte *p = s->buf + s->y0 * bw, *q = s->prev + s->y0 * bw;
  byte *a = BITMAP + (py >> 3) * 320 + s->ox + (py & 7);
  for (byte y = s->y0; y <= y1; y++) {
    byte o = 0;
    for (byte bx = 0; bx < bw; bx++) {
      byte v = p[bx];
      if (v != q[bx]) {
        q[bx] = v;
        byte l = dbl[v >> 4], r = dbl[v & 15];
        a[o] = l; a[o + 1] = l; a[o + 8] = r; a[o + 9] = r;
      }
      o += 16;
    }
    p += bw; q += bw;
    a += 2;                                                // two bitmap rows down
    if (((unsigned int)a & 7) == 0) a += 320 - 8;          // into the next character row
  }
  s->y0 = 255; s->y1 = 0;
}

#define M_SELF 0
#define M_ERASE 1
#define M_PLUS 2
#define M_OVER 3
// Arduboy2 Sprites on a surface: drawSelfMasked / drawErase / drawPlusMask / drawOverwrite
// Clipping is worked out once per call; each row is shifted into rowD / rowM, then one tight loop per mode.
static byte rowD[33], rowM[33], rowTmp[32];
// dst[0..bw] = src[0..bw-1] shifted right by sh bits (1..7). A shift by a variable count is a loop on the 6502,
// so every count gets its own loop with constant shifts.
#define SHIFT_CASE(S) case S: for (byte c = 0; c < bw; c++) { byte v = src[c]; dst[c] = (byte)(p << (8 - S)) | (byte)(v >> S); p = v; } \
                              dst[bw] = (byte)(p << (8 - S)); break;
static void shiftRow(const byte *src, byte *dst, byte bw, byte sh) {
  byte p = 0;
  switch (sh) {
    SHIFT_CASE(1) SHIFT_CASE(2) SHIFT_CASE(3) SHIFT_CASE(4) SHIFT_CASE(5) SHIFT_CASE(6) SHIFT_CASE(7)
  }
}
static void blit(Surf *s, const Img *im, byte fr, int x, int y, byte mode) {
  byte bw = im->bw, h = im->h, sbw = s->bw;
  unsigned int fsz = (unsigned int)bw * h;
  const byte *d = im->data + fr * fsz;
  const byte *m = im->mask ? im->mask + fr * fsz : (const byte *)0;
  // rows
  byte r0 = 0, r1 = h;
  if (y < 0) { if (-y >= h) return; r0 = (byte)-y; }
  if (y + h > s->h) { if (y >= s->h) return; r1 = (byte)(s->h - y); }
  // columns of the output (one more than the picture when it is not on a byte boundary)
  byte sh = x & 7;
  int bx0 = x >> 3;
  byte n = sh ? bw + 1 : bw;
  byte c0 = 0, c1 = n;
  if (bx0 < 0) { if (-bx0 >= n) return; c0 = (byte)-bx0; }
  if (bx0 + n > sbw) { if (bx0 >= sbw) return; c1 = (byte)(sbw - bx0); }
  byte lastMask = (im->w & 7) ? (byte)(0xFF << (8 - (im->w & 7))) : 0xFF;
  bool needM = mode >= M_PLUS;
  surfDirty(s, y + r0, y + r1 - 1);
  d += r0 * bw;
  if (m) m += r0 * bw;
  byte *t = s->buf + (y + r0) * sbw + bx0;
  for (byte r = r0; r < r1; r++) {
    // the row, shifted right by sh
    if (sh == 0) {
      for (byte c = 0; c < bw; c++) rowD[c] = d[c];
      if (needM) {
        if (m) for (byte c = 0; c < bw; c++) rowM[c] = m[c];
        else { for (byte c = 0; c < bw; c++) rowM[c] = 0xFF; rowM[bw - 1] = lastMask; }
      }
    } else {
      shiftRow(d, rowD, bw, sh);
      if (needM) {
        if (m) shiftRow(m, rowM, bw, sh);
        else { for (byte c = 0; c < bw; c++) rowTmp[c] = 0xFF; rowTmp[bw - 1] = lastMask; shiftRow(rowTmp, rowM, bw, sh); }
      }
    }
    switch (mode) {
      case M_SELF: for (byte c = c0; c < c1; c++) t[c] |= rowD[c]; break;
      case M_ERASE: for (byte c = c0; c < c1; c++) t[c] &= (byte)~rowD[c]; break;
      default: for (byte c = c0; c < c1; c++) t[c] = (byte)((t[c] & ~rowM[c]) | (rowD[c] & rowM[c])); break;
    }
    d += bw;
    if (m) m += bw;
    t += sbw;
  }
}
static void fillRectS(Surf *s, int x, int y, byte w, byte h, byte c) {
  surfDirty(s, y, y + h - 1);
  for (int j = y; j < y + h; j++) {
    if (j < 0 || j >= s->h) continue;
    for (int i = x; i < x + w; i++) {
      if (i < 0 || i >= s->bw * 8) continue;
      byte *t = s->buf + j * s->bw + (i >> 3);
      byte bit = 0x80 >> (i & 7);
      if (c) *t |= bit; else *t &= (byte)~bit;
    }
  }
}

// RLE: a header byte with bit 7 = run of (h & 0x7f) copies of the next byte, else (h) literal bytes follow
static void rleDecode(const byte *p, byte *dst, unsigned int n, bool xorIt) {
  unsigned int i = 0;
  while (i < n) {
    byte h = *p++;
    byte k = h & 0x7F;
    if (h & 0x80) { byte v = *p++; if (xorIt) { while (k--) dst[i++] ^= v; } else { while (k--) dst[i++] = v; } }
    else { if (xorIt) { while (k--) dst[i++] ^= *p++; } else { while (k--) dst[i++] = *p++; } }
  }
}

// a 1x picture straight onto the bitmap (row-major, x multiple of 8)
static void bitmap1x(const Img *im, unsigned int x, unsigned int y) {
  for (byte r = 0; r < im->h; r++) {
    unsigned int py = y + r;
    byte *a = BITMAP + (py >> 3) * 320 + x + (py & 7);
    for (byte c = 0; c < im->bw; c++) a[c * 8] = im->data[r * im->bw + c];
  }
}

// ------------------------------------------------------------------------------------------------ colours
#define BLACK 0
#define WHITE 1
#define RED 2
#define CYAN 3
#define PURPLE 4
#define GREEN 5
#define BLUE 6
#define YELLOW 7
#define ORANGE 8
#define BROWN 9
#define LRED 10
#define DGREY 11
#define GREY 12
#define LGREEN 13
#define LBLUE 14
#define LGREY 15
static const byte blobColor[6] = { BLACK, LRED, LGREEN, CYAN, YELLOW, PURPLE };   // BLIB BLAB BLUB BLEB BLOB
#define PANEL_FG LBLUE
#define PANEL_BG BLUE
#define TITLE_FG WHITE
#define TITLE_BG BLUE

// the screen layout
#define LAYOUT_NONE 0
#define LAYOUT_FULL 1
#define LAYOUT_GAME 2
static byte layout = LAYOUT_NONE;
static byte fullColor;

// the title picture is drawn once (when the layout is set up); the menus only redraw rows 40..63
static byte fullTitle;                                     // the splash is in fullBuf
static unsigned int fullKey = 0xFFFF;
static bool fullSame(unsigned int key) { if (key == fullKey) return true; fullKey = key; return false; }
static void titleBase(void) {
  if (!fullTitle) { memcpy(fullBuf, splash, 1024); surfDirty(&sFull, 0, 63); fullTitle = 1; }
}
static void layoutFull(byte color) {
  if (layout == LAYOUT_FULL && color == fullColor) return;
  vic.spr_enable = 0;
  clearBitmap();
  fillColors(color);
  surfForget(&sFull);
  memset(fullBuf, 0, 1024);
  fullTitle = 0; fullKey = 0xFFFF;
  layout = LAYOUT_FULL; fullColor = color;
}

// ------------------------------------------------------------------------------------------------ playfield.h (the game rules)
#define PLAYFIELD_WIDTH          8
#define PLAYFIELD_HEIGHT         10
#define BLOB_FREE                0
#define TILES_IN_BLOBS           3
#define NO_FLAG_ON_FIELD         0
#define FLAG_ON_FIELD            1
#define ELF_NORMAL               0
#define ELF_THUMBSUP             1
#define ELF_STRESSED             2
#define ELF_PAUSED               3
#define ELF_NOD                  4

bool giveExtraScore, canMoveBlobsDown, showCombo, showSpeedUp, showNod, showPop, showChain;
byte elfState;
ulong extraScoreForChain;
signed char field[PLAYFIELD_WIDTH][PLAYFIELD_HEIGHT];
byte fieldFlags[PLAYFIELD_WIDTH][PLAYFIELD_HEIGHT];
signed char randomBlobPit[6];
int blobNumbers;
byte blobFrame;

static const byte thumbsUpSequence[] = {0, 0, 0, 1, 2, 3, 3, 3, 3, 3};
static const byte nodSequence[] = {0, 0, 0, 1, 2, 3};
static const byte popSequence[] = {0, 1, 2, 3};
static const byte speedSequenceY[] = {0, 6, 12, 14, 16, 14, 16, 16};
static const byte upSequenceY[] = {48, 42, 36, 34, 32, 34, 32, 32};
static const byte chainSequenceY[] = {32, 32, 32, 32, 34, 32, 16, 0};

byte elfStressedFrame, elfPausedFrame, elfNormalFrame, thumbsUpFrame, speedUpFrame, nodFrame, popFrame, chain, chainFrame;
signed char currentBlobs[9];
signed char blobsXY[2];

static void initPlayfield(void) { for (byte x = 0; x < PLAYFIELD_WIDTH; x++) for (byte y = 0; y < PLAYFIELD_HEIGHT; y++) field[x][y] = BLOB_FREE; }
static void removeFlag(void) { for (byte x = 0; x < PLAYFIELD_WIDTH; x++) for (byte y = 0; y < PLAYFIELD_HEIGHT; y++) fieldFlags[x][y] = NO_FLAG_ON_FIELD; }
static bool isTileFree(int x, int y) {
  if (x < 0 || x >= PLAYFIELD_WIDTH || y < 0 || y >= PLAYFIELD_HEIGHT) return false;
  return field[x][y] == BLOB_FREE;
}
static bool isOnlyOneBlob(void) {
  byte temp = 0;
  for (byte i = 0; i < 9; i++) if (currentBlobs[i] != 0) temp++;
  return temp < 2;
}
static void storeBlob(int ax, int ay) {
  byte p = 0;
  for (int y = ay; y < ay + TILES_IN_BLOBS; y++)
    for (int x = ax; x < ax + TILES_IN_BLOBS; x++) {
      if (currentBlobs[p] != 0) field[x][y] = currentBlobs[p];
      p++;
    }
}
static void storeOneBlob(int ax, int ay) {
  if (ay < PLAYFIELD_HEIGHT - 2)
    for (byte x = 0; x < TILES_IN_BLOBS; x++)
      if ((!isTileFree(ax + x, ay + 2)) && (!isOnlyOneBlob()) && (currentBlobs[3 + x] != 0)) {
        field[ax + x][ay + 1] = currentBlobs[3 + x];
        currentBlobs[3 + x] = 0;
      }
}
static bool same(int x1, int y1, int x2, int y2) {
  if (x1 < 0 || x1 >= PLAYFIELD_WIDTH || x2 < 0 || x2 >= PLAYFIELD_WIDTH || y1 < 0 || y1 >= PLAYFIELD_HEIGHT || y2 < 0 || y2 >= PLAYFIELD_HEIGHT) return false;
  return field[x1][y1] == field[x2][y2];
}
static bool aboveIsSameBlob(int x, int y) { return (y - 1 > 0) && same(x, y, x, y - 1); }
static bool underIsSameBlob(int x, int y) { return (y + 1 < PLAYFIELD_HEIGHT) && same(x, y, x, y + 1); }
static bool rightIsSameBlob(int x, int y) { return (x + 1 < PLAYFIELD_WIDTH) && same(x, y, x + 1, y); }
static bool leftIsSameBlob(int x, int y) { return (x > 0) && same(x, y, x - 1, y); }

static bool isMovePossible(int ax, int ay) {
  byte p = 0;
  for (int y = ay; y < ay + TILES_IN_BLOBS; y++)
    for (int x = ax; x < ax + TILES_IN_BLOBS; x++) {
      signed char t = currentBlobs[p];
      if (x < 0 || x > PLAYFIELD_WIDTH - 1 || y > PLAYFIELD_HEIGHT - 1) { if (t != 0) return false; }
      else if (t != 0 && !isTileFree(x, y)) return false;
      p++;
    }
  return true;
}
static bool isOneBlobDropPossible(int ax, int ay) {
  if ((currentBlobs[1] == 0) && (currentBlobs[7] == 0)) {
    for (byte t = 3; t < 6; t++) if ((currentBlobs[t] != 0) && (isTileFree(ax, ay) == false)) return true;
  }
  return false;
}
static void moveBlobsDown(void) {
  canMoveBlobsDown = false;
  for (byte column = 0; column < PLAYFIELD_WIDTH; column++)
    for (byte row = PLAYFIELD_HEIGHT - 1; row > 0; row--)
      if (isTileFree(column, row) && !isTileFree(column, row - 1)) {
        field[column][row] = field[column][row - 1];
        field[column][row - 1] = BLOB_FREE;
        canMoveBlobsDown = true;
      }
}
static void waitFrames(byte n);
static void removeGroups(void) {
  if (!showPop) {
    for (byte x = 0; x < PLAYFIELD_WIDTH; x++)
      for (byte y = 0; y < PLAYFIELD_HEIGHT; y++)
        if (fieldFlags[x][y] == FLAG_ON_FIELD) { giveExtraScore = true; field[x][y] = BLOB_FREE; scorePlayer += 50; }
    if (giveExtraScore) {
      scorePlayer += extraScoreForChain;
      extraScoreForChain += 500;
      chain++;
      showNod = true;
      if (chain > 1) { showChain = true; showCombo = true; }
      sfx(chain > 1 ? sfxPop2 : sfxPop1, 1);
      waitFrames(5);                                       // delay(100)
    }
    giveExtraScore = false;
    removeFlag();
  }
}
static void flag(int x, int y) { if (x >= 0 && x < PLAYFIELD_WIDTH && y >= 0 && y < PLAYFIELD_HEIGHT) fieldFlags[x][y] = FLAG_ON_FIELD; }
static void fourInPack(void) {
  for (byte column = 0; column < PLAYFIELD_WIDTH; column++)
    for (byte row = PLAYFIELD_HEIGHT - 1; row > 0; row--) {
      if (isTileFree(column, row)) continue;
      if (aboveIsSameBlob(column, row) && rightIsSameBlob(column, row) && aboveIsSameBlob(column + 1, row)) {
        flag(column, row); flag(column, row - 1); flag(column + 1, row); flag(column + 1, row - 1); showPop = true;
      }
      if (rightIsSameBlob(column, row) && aboveIsSameBlob(column + 1, row) && rightIsSameBlob(column + 1, row - 1)) {
        flag(column, row); flag(column + 1, row); flag(column + 1, row - 1); flag(column + 2, row - 1); showPop = true;
      }
      if (rightIsSameBlob(column, row) && underIsSameBlob(column + 1, row) && rightIsSameBlob(column + 1, row + 1)) {
        flag(column, row); flag(column + 1, row); flag(column + 1, row + 1); flag(column + 2, row + 1); showPop = true;
      }
      if (aboveIsSameBlob(column, row) && rightIsSameBlob(column, row - 1) && aboveIsSameBlob(column + 1, row - 1)) {
        flag(column, row); flag(column, row - 1); flag(column + 1, row - 1); flag(column + 1, row - 2); showPop = true;
      }
      if (aboveIsSameBlob(column, row) && leftIsSameBlob(column, row - 1) && aboveIsSameBlob(column - 1, row - 1)) {
        flag(column, row); flag(column, row - 1); flag(column - 1, row - 1); flag(column - 1, row - 2); showPop = true;
      }
    }
}
static void fourInColumn(void) {
  for (byte column = 0; column < PLAYFIELD_WIDTH; column++)
    for (byte row = PLAYFIELD_HEIGHT - 1; row > 0; row--) {
      if (isTileFree(column, row)) continue;
      if (aboveIsSameBlob(column, row) && aboveIsSameBlob(column, row - 1)) {
        if (aboveIsSameBlob(column, row - 2)) {
          flag(column, row); flag(column, row - 1); flag(column, row - 2); flag(column, row - 3); showPop = true;
        }
        for (byte t = 0; t < 3; t++)
          if (rightIsSameBlob(column, row - t)) {
            flag(column, row); flag(column, row - 1); flag(column, row - 2); flag(column + 1, row - t); showPop = true;
          }
        for (byte t = 0; t < 3; t++)
          if (leftIsSameBlob(column, row - t)) {
            flag(column, row); flag(column, row - 1); flag(column, row - 2); flag(column - 1, row - t); showPop = true;
          }
      }
    }
}
static void fourInRow(void) {
  for (byte column = 0; column < PLAYFIELD_WIDTH; column++)
    for (byte row = PLAYFIELD_HEIGHT - 1; row > 0; row--) {
      if (isTileFree(column, row)) continue;
      if (rightIsSameBlob(column, row) && rightIsSameBlob(column + 1, row)) {
        if (rightIsSameBlob(column + 2, row)) {
          flag(column, row); flag(column + 1, row); flag(column + 2, row); flag(column + 3, row); showPop = true;
        }
        for (byte t = 0; t < 3; t++)
          if (aboveIsSameBlob(column + t, row)) {
            flag(column, row); flag(column + 1, row); flag(column + 2, row); flag(column + t, row - 1); showPop = true;
          }
        for (byte t = 0; t < 3; t++)
          if (underIsSameBlob(column + t, row)) {
            flag(column, row); flag(column + 1, row); flag(column + 2, row); flag(column + t, row + 1); showPop = true;
          }
      }
    }
}
static void moveBlobsRight(void) { if (!isOnlyOneBlob() && isMovePossible(blobsXY[0] + 1, blobsXY[1])) blobsXY[0]++; }
static void moveBlobsLeft(void) { if (!isOnlyOneBlob() && isMovePossible(blobsXY[0] - 1, blobsXY[1])) blobsXY[0]--; }
static void rotR(void) { signed char t = currentBlobs[1]; currentBlobs[1] = currentBlobs[3]; currentBlobs[3] = currentBlobs[7]; currentBlobs[7] = currentBlobs[5]; currentBlobs[5] = t; }
static void rotL(void) { signed char t = currentBlobs[1]; currentBlobs[1] = currentBlobs[5]; currentBlobs[5] = currentBlobs[7]; currentBlobs[7] = currentBlobs[3]; currentBlobs[3] = t; }
static void rotateBlobsRight(void) {
  if (!isOnlyOneBlob()) { rotR(); sfx(sfxRotate, 1); }
  if (!isMovePossible(blobsXY[0], blobsXY[1])) rotL();
}
static void rotateBlobsLeft(void) {
  if (!isOnlyOneBlob()) { rotL(); sfx(sfxRotate, 1); }
  if (!isMovePossible(blobsXY[0], blobsXY[1])) rotR();
}
static void fillBlobPit(void) { for (byte x = 0; x < 6; x++) randomBlobPit[x] = random2(1, 4); }
static void createCurrentBlobs(void) {
  blobsXY[0] = 2; blobsXY[1] = 0;
  for (byte i = 0; i < 9; i++) currentBlobs[i] = 0;
  currentBlobs[1] = randomBlobPit[0];
  currentBlobs[4] = randomBlobPit[1];
  for (byte i = 0; i < 4; i++) randomBlobPit[i] = randomBlobPit[i + 2];
  randomBlobPit[4] = random2(1, 6);
  randomBlobPit[5] = random2(1, 6);
}
static void checkIfBlobsAreGettingToHigh(void) {
  for (byte x = 0; x < 8; x++) {
    if (field[x][4] == BLOB_FREE) {
      if (showCombo) elfState = ELF_THUMBSUP;
      else if (showNod) elfState = ELF_NOD;
      else elfState = ELF_NORMAL;
    } else { elfState = ELF_STRESSED; break; }
  }
}
static void updatePops(void) {
  if (everyXFrames(6)) popFrame++;
  if (popFrame > 3) {
    popFrame = 0;
    showPop = false;
    while (canMoveBlobsDown) { removeGroups(); moveBlobsDown(); fourInPack(); fourInColumn(); fourInRow(); }
    canMoveBlobsDown = true;
  }
}
static void updateSpeedUp(void) { if (everyXFrames(6)) speedUpFrame++; if (speedUpFrame > 7) { speedUpFrame = 0; showSpeedUp = false; } }
static void updateChain(void) { if (everyXFrames(6)) chainFrame++; if (chainFrame > 7) { chainFrame = 0; showChain = false; } }

// updateStage() without the drawing (the C64 draws once per frame, see renderGame)
static void updateStage(void) {
  if (gameState != STATE_GAME_PAUSE) checkIfBlobsAreGettingToHigh();
  if (showNod) elfState = ELF_NOD;
  if (showCombo) elfState = ELF_THUMBSUP;
  if (everyXFrames(20)) blobFrame = (blobFrame + 1) % 4;
  if (everyXFrames(6)) elfPausedFrame = (elfPausedFrame + 1) % 21;
  switch (elfState) {
    case ELF_THUMBSUP:
      if (everyXFrames(10)) thumbsUpFrame++;
      if (thumbsUpFrame > 9) { thumbsUpFrame = 0; showCombo = false; showNod = false; }
      break;
    case ELF_STRESSED:
      if (everyXFrames(6)) elfStressedFrame = (elfStressedFrame + 1) % 3;
      break;
    case ELF_NOD:
      if (everyXFrames(6)) nodFrame++;
      if (nodFrame > 5) { nodFrame = 0; showNod = false; showCombo = false; }
      break;
  }
  if (elfState != ELF_PAUSED && showPop) updatePops();
  if (showSpeedUp) updateSpeedUp();
  if (showChain) updateChain();
}
static void testSpeed(void) {
  if (scorePlayer < 5000) currentSpeed = SPEED_STATE_START;
  else if (scorePlayer < 10000) currentSpeed = SPEED_STATE_ONE;
  else if (scorePlayer < 15000) currentSpeed = SPEED_STATE_TWO;
  else if (scorePlayer < 20000) currentSpeed = SPEED_STATE_THREE;
  else if (scorePlayer < 25000) currentSpeed = SPEED_STATE_FOUR;
  else if (scorePlayer < 50000) currentSpeed = SPEED_STATE_FIVE;
  else if (scorePlayer < 100000) currentSpeed = SPEED_STATE_SIX;
  else currentSpeed = SPEED_STATE_SEVEN;
  if (previousSpeed != currentSpeed) { showSpeedUp = true; previousSpeed = currentSpeed; sfx(sfxSpeed, 1); }
}
static void deletePossibleBlobs(void) {
  while (canMoveBlobsDown) { updateStage(); fourInPack(); fourInColumn(); fourInRow(); removeGroups(); moveBlobsDown(); }
  canMoveBlobsDown = true;
}
static void dropBlobs(void) {
  if (isOneBlobDropPossible(blobsXY[0], blobsXY[1] + 1)) storeOneBlob(blobsXY[0], blobsXY[1]);
  if ((blobsXY[1] == 0) && !isTileFree(blobsXY[0] + 1, 0)) gameState = STATE_GAME_OVER;
  if (isMovePossible(blobsXY[0], blobsXY[1] + 1)) {
    blobsXY[1]++;
    extraScoreForChain = 0;
    chain = 0;
  } else if (gameState != STATE_GAME_OVER) {
    storeBlob(blobsXY[0], blobsXY[1]);
    sfx(sfxLand, 3);
    scorePlayer += 10;
    deletePossibleBlobs();
    createCurrentBlobs();
  }
}

// ------------------------------------------------------------------------------------------------ game.h
static void stateMenuPlay(void) {
  scorePlayer = 0; blobNumbers = 0; blobFrame = 0;
  initPlayfield(); removeFlag(); fillBlobPit(); createCurrentBlobs();
  giveExtraScore = false; canMoveBlobsDown = true; showCombo = false; showSpeedUp = false;
  showNod = false; showPop = false; showChain = false;
  currentSpeed = SPEED_STATE_START; previousSpeed = currentSpeed;
  chain = 0; elfState = ELF_NORMAL;
  elfStressedFrame = 0; elfPausedFrame = 0; thumbsUpFrame = 0; nodFrame = 0;
  gameState = STATE_GAME_PLAYING;
}
static void stateGamePlaying(void) {
  if (everyXFrames(currentSpeed) && (!showSpeedUp)) dropBlobs();
  updateStage();
  testSpeed();
  if (justPressed(RIGHT_BUTTON)) moveBlobsRight();
  else if (justPressed(LEFT_BUTTON)) moveBlobsLeft();
  else if (justPressed(DOWN_BUTTON)) dropBlobs();
  if (justPressed(B_BUTTON)) rotateBlobsRight();
  else if (justPressed(A_BUTTON)) rotateBlobsLeft();
  if (justPressed(UP_BUTTON)) { gameState = STATE_GAME_PAUSE; elfState = ELF_PAUSED; sfx(sfxPause, 1); }
}
static void stateGamePause(void) {
  elfState = ELF_PAUSED;
  updateStage();
  if (justPressed(UP_BUTTON)) { gameState = STATE_GAME_PLAYING; elfState = ELF_NORMAL; sfx(sfxPause, 1); }
}
static void stateGameOver(void) {
  if (justPressed(A_BUTTON | B_BUTTON)) gameState = STATE_MENU_MAIN;
}

// ------------------------------------------------------------------------------------------------ menu.h
byte sequenceFrame;
static const byte frameSequences[] = { 0, 1, 2, 0, 0, 0, 0, 0,   0, 0, 0, 1, 0, 0, 0, 0,   1, 2, 3, 4, 5, 4, 3, 2 };
byte jbRow = 0;
byte jbNr[2];

static void stateMenuIntro(void) {
  globalCounter++;
  if (globalCounter == 20) sfx(sfxLetters9, 1);
  if (globalCounter > 254) { gameState = STATE_MENU_MAIN; globalCounter = 0; }
}
static void stateMenuMain(void) {
  if (everyXFrames(5)) sequenceFrame = (sequenceFrame + 1) % 8;
  if (justPressed(RIGHT_BUTTON) && (menuSelection < 6)) { menuSelection++; sfx(sfxMove, 1); }
  if (justPressed(LEFT_BUTTON) && (menuSelection > 3)) { menuSelection--; sfx(sfxMove, 1); }
  if (justPressed(A_BUTTON | B_BUTTON)) { gameState = menuSelection; sfx(sfxSelect, 1); }
}
static void stateMenuHelp(void) { if (justPressed(A_BUTTON | B_BUTTON)) gameState = STATE_MENU_MAIN; }
static void stateMenuInfo(void) {
  if (everyXFrames(5)) sequenceFrame = (sequenceFrame + 1) % 8;
  if (justPressed(A_BUTTON | B_BUTTON)) gameState = STATE_MENU_MAIN;
}
static void stateMenuSoundfx(void) {
  if (everyXFrames(5)) sequenceFrame = (sequenceFrame + 1) % 8;
  if (justPressed(RIGHT_BUTTON)) soundOn = 1;
  if (justPressed(LEFT_BUTTON)) soundOn = 0;
  if (justPressed(A_BUTTON | B_BUTTON)) { gameState = STATE_MENU_MAIN; sfx(sfxSelect, 1); }
}
static void stateMenuJbox(void) {
  if (everyXFrames(5)) sequenceFrame = (sequenceFrame + 1) % 8;
  byte n = jbRow ? JBOX_SFX : JBOX_MUSIC;
  if (justPressed(UP_BUTTON)) jbRow = 0;
  if (justPressed(DOWN_BUTTON)) jbRow = 1;
  if (justPressed(RIGHT_BUTTON)) jbNr[jbRow] = (jbNr[jbRow] + 1) % n;
  if (justPressed(LEFT_BUTTON)) jbNr[jbRow] = (jbNr[jbRow] + n - 1) % n;
  if (justPressed(B_BUTTON) && soundOn) {
    if (jbRow) sfx(sfxList[jbNr[1]], jbNr[1] ? 1 : 3);
    else musicPlay(jbNr[0]);
  }
  if (justPressed(A_BUTTON)) {
    if (musicId == MUSIC_OFF) gameState = STATE_MENU_MAIN;
    else musicPlay(MUSIC_OFF);
  }
}

// ------------------------------------------------------------------------------------------------ drawing the full-screen states

static void drawTitleScreen(void) {
  titleBase();
  memcpy(fullBuf + 40 * 16, splash + 40 * 16, 24 * 16);
  surfDirty(&sFull, 40, 63);
}
static void renderIntro(void) {
  layoutFull((LGREY << 4) | BLACK);
  if (fullSame(globalCounter < 150 ? globalCounter : 150)) return;
  memset(fullBuf, 0, 1024); surfDirty(&sFull, 0, 63);
  if (globalCounter < 150) {

    for (byte i = 0; i < INTRO_LETTERS; i++) {
      int d = globalCounter - 12 * i;
      if (d < 0) break;
      int x = 28 + 8 * i;
      if (d < 20) x += 6 * (20 - d);
      blit(&sFull, &imLetters, i, x, 28, M_SELF);
    }
  } else blit(&sFull, &imTarg, 0, 49, 20, M_SELF);
  surfFlush(&sFull);
}
volatile byte drawCount;
static void renderMenuMain(void) {
  layoutFull((TITLE_FG << 4) | TITLE_BG);
  if (fullSame(0x1000 | (menuSelection << 4) | sequenceFrame)) return;
  drawCount++;
  drawTitleScreen();
  blit(&sFull, &imSelector1, 0, 22 + (22 * (menuSelection - 3)), 52, M_PLUS);
  blit(&sFull, &imMainMenu, 0, 24, 54, M_ERASE);
  blit(&sFull, &imBall, frameSequences[sequenceFrame], 30 + (22 * (menuSelection - 3)), 44 - frameSequences[sequenceFrame + 8], M_PLUS);
  surfFlush(&sFull);
}
static void renderMenuSoundfx(void) {
  layoutFull((TITLE_FG << 4) | TITLE_BG);
  if (fullSame(0x2000 | (soundOn << 4) | sequenceFrame)) return;
  drawTitleScreen();
  blit(&sFull, &imSelector2, 0, 61 + (19 * soundOn), 52, M_PLUS);
  blit(&sFull, &imSoundMenu, 0, 31, 54, M_ERASE);
  blit(&sFull, &imBall, frameSequences[sequenceFrame], 67 + (19 * soundOn), 44 - frameSequences[sequenceFrame + 8], M_PLUS);
  surfFlush(&sFull);
}
static void renderMenuInfo(void) {
  layoutFull((YELLOW << 4) | BLUE);
  if (fullSame(0x3000 | frameSequences[sequenceFrame + 16])) return;
  memset(fullBuf, 0, 32 * 16); surfDirty(&sFull, 0, 31);
  blit(&sFull, &imMadeBy, 0, 19, 27, M_SELF);
  blit(&sFull, &imGameTitle, 0, 5, frameSequences[sequenceFrame + 16], M_SELF);
  surfFlush(&sFull);
}
static void renderMenuJbox(void) {
  layoutFull((YELLOW << 4) | BLUE);
  if (fullSame(0x4000 | (frameSequences[sequenceFrame + 16] << 8) | (jbRow << 7) | ((frameCount & 16) << 2) | (jbNr[0] << 4) | jbNr[1])) return;
  memset(fullBuf, 0, 1024); surfDirty(&sFull, 0, 63);
  blit(&sFull, &imGameTitle, 0, 5, frameSequences[sequenceFrame + 16], M_SELF);
  for (byte i = 0; i < 2; i++) {
    const Img *w = i ? &imJbSndfx : &imJbMusic;
    byte y = 34 + 12 * i;
    blit(&sFull, &imJbArrow, 0, 73, y + 2, M_SELF);
    blit(&sFull, &imJbArrow, 1, 86, y + 2, M_SELF);
    fillRectS(&sFull, 44, y, w->w, 7, 1);
    blit(&sFull, w, 0, 44, y, M_ERASE);
    if (jbRow != i || (frameCount & 16)) {
      fillRectS(&sFull, 76, y, 9, 7, 1);
      blit(&sFull, &imJbNumbers, (jbNr[i] + 1) / 10, 76, y, M_ERASE);
      blit(&sFull, &imJbNumbers, (jbNr[i] + 1) % 10, 80, y, M_ERASE);
    }
  }
  surfFlush(&sFull);
}

// ------------------------------------------------------------------------------------------------ drawing the game
// the pit: 8 x 10 tiles of 16 x 16 pixels at (16, 24), cells (2 + 2x, 3 + 2y)
#define FIELD_COL 2
#define FIELD_ROW 3
static byte drawnTile[PLAYFIELD_WIDTH][PLAYFIELD_HEIGHT];
static signed char seenField[PLAYFIELD_WIDTH * PLAYFIELD_HEIGHT];
static byte seenBlobFrame = 255;
static bool fieldBehind;                                   // the last pass ran out of budget

static int panelKey = -1;
static ulong panelScore = 0xFFFFFFFF;
static signed char panelPit[4];
static byte panelPure[640];                               // see setPanelFrame()
static byte panelCur = 255;

static void drawTile(byte x, byte y, byte t, byte color) {
  byte col = FIELD_COL + 2 * x, row = FIELD_ROW + 2 * y;
  byte *a = BITMAP + row * 320 + col * 8;
  const byte *s = fieldTiles + (unsigned)t * 32;
  for (byte i = 0; i < 16; i++) a[i] = s[i];
  for (byte i = 0; i < 16; i++) a[320 + i] = s[16 + i];
  byte c = (color << 4) | BLACK;
  byte *sc = SCREEN + row * 40 + col;
  sc[0] = c; sc[1] = c; sc[40] = c; sc[41] = c;
}

static void drawFrameLines(void) {
  // arduboy.drawRect(0, 0, 51, 64): a white frame round the pit
  for (byte c = FIELD_COL - 1; c <= FIELD_COL + 16; c++) {
    BITMAP[(FIELD_ROW - 1) * 320 + c * 8 + 6] = 0xFF;
    BITMAP[(FIELD_ROW + 20) * 320 + c * 8 + 1] = 0xFF;
    cellColor(c, FIELD_ROW - 1, (WHITE << 4) | BLACK);
    cellColor(c, FIELD_ROW + 20, (WHITE << 4) | BLACK);
  }
  for (byte r = FIELD_ROW - 1; r <= FIELD_ROW + 20; r++) {
    for (byte i = 0; i < 8; i++) {
      byte *l = BITMAP + r * 320 + (FIELD_COL - 1) * 8 + i;
      byte *rr = BITMAP + r * 320 + (FIELD_COL + 16) * 8 + i;
      bool inside = !((r == FIELD_ROW - 1 && i < 6) || (r == FIELD_ROW + 20 && i > 1));
      if (inside) { *l |= 0x02; *rr |= 0x40; }
    }
    cellColor(FIELD_COL - 1, r, (WHITE << 4) | BLACK);
    cellColor(FIELD_COL + 16, r, (WHITE << 4) | BLACK);
  }
}

static void layoutGame(void) {
  if (layout == LAYOUT_GAME) return;
  vic.spr_enable = 0;
  clearBitmap();
  fillColors((PANEL_FG << 4) | BLACK);
  // the panel: elf colours
  for (byte r = 3; r < 19; r++) for (byte c = 20; c < 40; c++) cellColor(c, r, (PANEL_FG << 4) | PANEL_BG);
  // the score: white
  for (byte r = 16; r < 19; r++) for (byte c = 20; c < 33; c++) cellColor(c, r, (WHITE << 4) | PANEL_BG);
  drawFrameLines();
  bitmap1x(&imGameTitle, 176, 168);
  for (byte r = 21; r < 24; r++) for (byte c = 22; c < 37; c++) cellColor(c, r, (YELLOW << 4) | BLACK);
  memset(drawnTile, 255, sizeof(drawnTile));
  seenBlobFrame = 255;
  panelKey = -1;
  panelCur = 255;
  for (byte i = 0; i < 4; i++) panelPit[i] = -1;
  surfForget(&sPanel);
  memset(panelBuf, 0, 640);
  layout = LAYOUT_GAME;
}

// the next pair (big) and the one after (small) are drawn into the panel; their cells get the blob colour
static void slotColors(byte c0, byte r0, byte c1, byte r1, byte color) {
  for (byte r = r0; r <= r1; r++) for (byte c = c0; c <= c1; c++) cellColor(c, r, (color << 4) | PANEL_BG);
}


static byte panelFrame(void) {
  switch (elfState) {
    case ELF_THUMBSUP: return panel_thumbs[thumbsUpSequence[thumbsUpFrame]];
    case ELF_STRESSED: return panel_stress[elfStressedFrame];
    case ELF_PAUSED:   return panel_pause[elfPausedFrame];
    case ELF_NOD:      return panel_nod[nodSequence[nodFrame]];
  }
  static const byte eyes[21] = { 0, 1, 2, 3, 4, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
  return panel_normal[eyes[elfPausedFrame]];
}

// panelPure holds the elf frame panelCur, without the next blobs and the score. Most frame changes stay inside one
// key frame's family (the eyes, the nod, the pause dance): XOR out the old frame's delta and XOR in the new one,
// which only touches the bytes that differ, and remember which rows changed.
static byte xr0, xr1;                                      // rows touched by the last update (xr0 > xr1: none)
static void xorMark(unsigned int i0, unsigned int i1) {
  byte a = (byte)(i0 / 10), b = (byte)(i1 / 10);
  if (a < xr0) xr0 = a;
  if (b > xr1) xr1 = b;
}
static void rleXor(const byte *p, byte *dst) {
  unsigned int i = 0;
  while (i < 640) {
    byte h = *p++;
    byte k = h & 0x7F;
    if (h & 0x80) {
      byte v = *p++;
      if (v) { xorMark(i, i + k - 1); while (k--) dst[i++] ^= v; }
      else i += k;                                         // a run of zeroes changes nothing
    } else {
      xorMark(i, i + k - 1);
      while (k--) dst[i++] ^= *p++;
    }
  }
}
static byte panelKeyOf(byte f) { return panelBase[f] == 255 ? f : panelBase[f]; }
static void setPanelFrame(byte f) {
  xr0 = 255; xr1 = 0;
  if (f == panelCur) return;
  if (panelCur != 255 && panelKeyOf(panelCur) == panelKeyOf(f)) {
    if (panelBase[panelCur] != 255) rleXor(panelRle + panelOff[panelCur], panelPure);
    if (panelBase[f] != 255) rleXor(panelRle + panelOff[f], panelPure);
  } else {
    byte k = panelKeyOf(f);
    rleDecode(panelRle + panelOff[k], panelPure, 640, false);
    if (k != f) rleDecode(panelRle + panelOff[f], panelPure, 640, true);
    xr0 = 0; xr1 = 63;
  }
  panelCur = f;
}

// the score as ten digits, worked out again only when it changes
static ulong digitsOf = 0xFFFFFFFF;
static byte digits[10];
static void scoreDigits(Surf *s, int sx, int sy) {
  if (scorePlayer != digitsOf) {
    ulong v = scorePlayer;
    for (signed char i = 9; i >= 0; i--) { digits[i] = (byte)(v % 10); v /= 10; }
    digitsOf = scorePlayer;
  }
  for (byte i = 0; i < 10; i++) blit(s, &imNumbers, digits[i], sx + 4 * i, sy, M_SELF);
}

#define PANEL_BLOBS_Y0 4
#define PANEL_SCORE_Y 54
static void renderPanel(void) {
  byte f = panelFrame();
  bool paused = elfState == ELF_PAUSED;
  setPanelFrame(f);
  byte y0 = xr0, y1 = xr1;
  bool pit = panelPit[0] != randomBlobPit[0] || panelPit[1] != randomBlobPit[1] || panelPit[2] != randomBlobPit[2] || panelPit[3] != randomBlobPit[3];
  int key = paused ? 0x100 : 0;
  if (key != panelKey) { y0 = 0; y1 = 63; }
  if (pit && !paused) {
    byte b1 = 16 + imBlobsBig.h - 1;
    if (PANEL_BLOBS_Y0 < y0) y0 = PANEL_BLOBS_Y0;
    if (b1 > y1 || y1 == 0) y1 = b1 > y1 ? b1 : y1;
  }
  if (scorePlayer != panelScore) {
    if (PANEL_SCORE_Y < y0) y0 = PANEL_SCORE_Y;
    if (PANEL_SCORE_Y + imNumbers.h - 1 > y1) y1 = PANEL_SCORE_Y + imNumbers.h - 1;
  }
  if (y0 > y1) return;                                     // nothing changed
  panelKey = key; panelScore = scorePlayer;
  for (byte i = 0; i < 4; i++) panelPit[i] = randomBlobPit[i];
  // refresh the changed rows from the pure frame, then draw the next blobs and the score over them
  memcpy(panelBuf + y0 * 10, panelPure + y0 * 10, (y1 - y0 + 1) * 10);
  surfDirty(&sPanel, y0, y1);
  if (!paused && y0 < 16 + imBlobsBig.h && y1 >= PANEL_BLOBS_Y0) {
    // drawNextAndWaitingBlobs(): big at (56,4) (56,16), small at (70,10) (70,16) -> panel x - 51
    blit(&sPanel, &imBlobsBig, randomBlobPit[0], 5, 4, M_SELF);
    blit(&sPanel, &imBlobsBig, randomBlobPit[1], 5, 16, M_SELF);
    blit(&sPanel, &imBlobsSmall, randomBlobPit[2], 19, 10, M_SELF);
    blit(&sPanel, &imBlobsSmall, randomBlobPit[3], 19, 16, M_SELF);
    if (pit) {
      slotColors(21, 4, 23, 6, blobColor[randomBlobPit[0]]);
      slotColors(21, 7, 23, 9, blobColor[randomBlobPit[1]]);
      slotColors(24, 5, 26, 6, blobColor[randomBlobPit[2]]);
      slotColors(24, 7, 26, 8, blobColor[randomBlobPit[3]]);
    }
  } else if (paused) {
    slotColors(21, 4, 26, 9, PANEL_FG);
  }
  if (y1 >= PANEL_SCORE_Y) scoreDigits(&sPanel, 57 - 51, PANEL_SCORE_Y);
  // blit marks the rows of everything it draws; only the refreshed rows can have changed
  sPanel.y0 = y0; sPanel.y1 = y1;
  surfFlush(&sPanel);
}

static void renderField(void) {
  // nothing to do while the pit and the blob animation stay the same (pops always redraw)
  if (!showPop && !fieldBehind && blobFrame == seenBlobFrame && !memcmp(seenField, field, sizeof(seenField))) return;
  memcpy(seenField, field, sizeof(seenField));
  seenBlobFrame = blobFrame;
  fieldBehind = true;
  byte budget = 40;                                        // tiles per frame: a blob animation step is spread over frames
  for (byte y = 0; y < PLAYFIELD_HEIGHT; y++)
    for (byte x = 0; x < PLAYFIELD_WIDTH; x++) {
      byte type = field[x][y];
      byte t = type * 4 + blobFrame;
      if (showPop && fieldFlags[x][y] == FLAG_ON_FIELD) t = TILE_POP + type * 4 + popSequence[popFrame];
      if (type == 0 && !(showPop && fieldFlags[x][y])) t = 0;
      if (drawnTile[x][y] != t) {
        if (!budget) return;
        budget--;
        drawTile(x, y, t, blobColor[type]);
        drawnTile[x][y] = t;
      }
    }
  fieldBehind = false;
}

static void sprXY(byte n, int x, int y) {
  x += 24; y += 50;
  vic.spr_pos[n].x = (byte)x;
  vic.spr_pos[n].y = (byte)y;
  if (x & 256) vic.spr_msbx |= (1 << n); else vic.spr_msbx &= (byte)~(1 << n);
}
#define SPRPTR ((byte *)0xCFF8)

static void renderSprites(void) {
  byte en = 0;
  // the falling blobs (drawCurrentBlobs), sprites 0..2
  if (elfState != ELF_PAUSED && gameState != STATE_GAME_OVER) {
    byte n = 0, ix = 0, iy = 0;
    for (byte i = 0; i < 9 && n < 3; i++, ix == 2 ? (ix = 0, iy++) : ix++) {
      signed char t = currentBlobs[i];
      if (t <= 0) continue;
      int gx = blobsXY[0] + ix, gy = blobsXY[1] + iy;
      SPRPTR[n] = SPR_BLOB + t * 4 + blobFrame;
      vic.spr_color[n] = blobColor[t];
      sprXY(n, 16 + gx * 16, 24 + gy * 16);
      en |= 1 << n; n++;
    }
  }
  // SPEED UP and CHAIN (expanded sprites, the Arduboy pictures at 2x)
  if (showSpeedUp) {
    SPRPTR[3] = SPR_SPEED; SPRPTR[4] = SPR_SPEED + 1; SPRPTR[5] = SPR_UP;
    int ys = 24 + (speedSequenceY[speedUpFrame] * 5) / 2 - 8, yu = 24 + (upSequenceY[speedUpFrame] * 5) / 2 - 8;
    sprXY(3, 16, ys); sprXY(4, 64, ys); sprXY(5, 44, yu);
    vic.spr_color[3] = vic.spr_color[4] = vic.spr_color[5] = WHITE;
    en |= 0x38;
  }
  if (showChain) {
    SPRPTR[6] = SPR_CHAIN; SPRPTR[7] = SPR_CHAIN + 1;
    int yc = 24 + (chainSequenceY[chainFrame] * 5) / 2 - 8;
    sprXY(6, 16, yc); sprXY(7, 64, yc);
    vic.spr_color[6] = vic.spr_color[7] = YELLOW;
    en |= 0xC0;
  }
  vic.spr_expand_x = 0xF8; vic.spr_expand_y = 0xF8;
  vic.spr_enable = en;
}

static void renderGame(void) {
  layoutGame();
  if (gameState == STATE_GAME_OVER) {
    vic.spr_enable = 0;
    return;
  }
  renderField();
  renderPanel();
  renderSprites();
}

// game over: the pit is cleared and shows YOU LOSE and the score; the panel shows the stressed elf
static bool overDrawn;
static void renderGameOver(void) {
  layoutGame();
  if (overDrawn) return;
  vic.spr_enable = 0;
  // clear the pit
  for (byte y = 0; y < PLAYFIELD_HEIGHT; y++) for (byte x = 0; x < PLAYFIELD_WIDTH; x++) { drawTile(x, y, 0, WHITE); drawnTile[x][y] = 255; }
  for (byte r = FIELD_ROW; r < FIELD_ROW + 20; r++) for (byte c = FIELD_COL; c < FIELD_COL + 16; c++) cellColor(c, r, (YELLOW << 4) | BLACK);
  surfForget(&sField);
  memset(fieldBuf, 0, 512);
  blit(&sField, &imYouLose, 0, 11, 12, M_SELF);
  fillRectS(&sField, 10, 38, 43, 9, 1);
  blit(&sField, &imScoreBg, 0, 9, 38, M_ERASE);
  scoreDigits(&sField, 12, 40);
  surfDirty(&sField, 0, 63);
  surfFlush(&sField);
  for (byte r = 8; r < 14; r++) for (byte c = FIELD_COL; c < FIELD_COL + 16; c++) cellColor(c, r, (LRED << 4) | BLACK);
  for (byte r = 14; r < 17; r++) for (byte c = FIELD_COL; c < FIELD_COL + 16; c++) cellColor(c, r, (WHITE << 4) | BLACK);
  // the panel: the stressed elf, no next box and no score
  setPanelFrame(panel_over[elfStressedFrame]);
  memcpy(panelBuf, panelPure, 640);
  surfDirty(&sPanel, 0, 63);
  slotColors(20, 3, 39, 18, PANEL_FG);
  surfFlush(&sPanel);
  panelKey = -1;
  for (byte i = 0; i < 4; i++) panelPit[i] = -1;
  overDrawn = true;
}

static void render(void) {
  switch (gameState) {
    case STATE_MENU_INTRO: renderIntro(); break;
    case STATE_MENU_MAIN: renderMenuMain(); break;
    case STATE_MENU_INFO: renderMenuInfo(); break;
    case STATE_MENU_SOUNDFX: renderMenuSoundfx(); break;
    case STATE_MENU_JBOX: renderMenuJbox(); break;
    case STATE_GAME_PLAYING:
    case STATE_GAME_PAUSE: overDrawn = false; renderGame(); break;
    case STATE_GAME_OVER: renderGameOver(); break;
    default: break;
  }
}

// ------------------------------------------------------------------------------------------------ the main loop
typedef void (*FunctionPointer)(void);
static const FunctionPointer mainGameLoop[] = {
  stateMenuIntro, stateMenuMain, stateMenuHelp, stateMenuPlay, stateMenuInfo,
  stateMenuSoundfx, stateMenuJbox, stateGamePlaying, stateGamePause, stateGameOver,
};

static void waitFrames(byte n) {
  byte t = frameTick;
  while ((byte)(frameTick - t) < n) ;
}

volatile byte renderCount;
int main(void) {
  __asm { sei }
  mmap_set(MMAP_NO_ROM);
  cia_init();
  // the VIC: bank 3 ($C000), screen $CC00, bitmap $E000, hires
  cia2.pra = (cia2.pra & 0xFC) | 0x00;                     // bank 3
  vic.memptr = 0x38;                                       // screen $CC00 (3 << 4 = $0C00), bitmap $2000
  vic.ctrl1 = 0x3B;                                        // bitmap mode, display on, 25 rows
  vic.ctrl2 = 0x08;                                        // hires, 40 columns
  vic.color_border = BLACK;
  vic.color_back = BLACK;
  vic.spr_enable = 0;
  vic.spr_priority = 0;
  vic.spr_multi = 0;
  memcpy(SPRMEM, spriteData, sizeof(spriteData));
  clearBitmap();
  fillColors(0);
  rleDecode(splashRle, splash, 1024, false);
  atm_init();
  // interrupts: raster line 250 (frame counter) + CIA 1 timer A (music)
  *(void **)0xfffe = irq;
  *(void **)0xfffa = nmi;
  vic.intr_enable = 1;
  vic.ctrl1 &= 0x7F;
  vic.raster = 250;
  vic.intr_ctrl = 0xFF;
  __asm { cli }

  byte last = frameTick;
  byte acc = 0;
  for (;;) {
    while (frameTick == last) ;                            // wait for the next PAL frame
    byte now = frameTick;
    byte frames = now - last;
    last = now;
    if (frames > 8) frames = 8;
    // the Arduboy runs at 60 frames per second, the PAL C64 at 50: 6 game steps per 5 frames
    acc += frames * 6;
    while (acc >= 5) {
      acc -= 5;
      pollButtons();
      countFrame();
      musicUpdate();
      mainGameLoop[gameState]();
    }
    render();
    renderCount++;
  }
  return 0;
}
