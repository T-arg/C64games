// atm.c - see atm.h. The playroutine below follows ATMlibimpl.h (T-arg/ATMlib) line by line, with the features
// Blob Attack's songs use (volume, volume slide, arpeggio, tempo, calls/repeats, stop, sound effects).
#include "atm.h"
#include <c64/sid.h>
#include <c64/cia.h>
#include <string.h>

#define ATM_STACK_DEPTH 3

typedef struct {
  const unsigned char *ptr;
  unsigned char note;
  unsigned int stackPointer[ATM_STACK_DEPTH];
  unsigned char stackCounter[ATM_STACK_DEPTH];
  unsigned char stackTrack[ATM_STACK_DEPTH];
  unsigned char stackIndex;
  unsigned char repeatPoint;
  unsigned int delay;
  unsigned char counter;
  unsigned char track;
  unsigned int freq;
  unsigned char vol;
  signed char volFreSlide;
  unsigned char volFreConfig;
  unsigned char volFreCount;
  unsigned char arpNotes;
  unsigned char arpTiming;
  unsigned char arpCount;
  unsigned char reCount;
  unsigned char trig;                                      // C64: a note started this tick (re-gate the SID voice)
} ch_t;

static ch_t channel[4];
static ch_t sfxV;
static unsigned char sfxOsc = 0xFF;
static unsigned char atmSfxMask;
static unsigned char atmScorePaused;
static unsigned char ChannelActiveMute = 0xF0;
static unsigned char trackCount;
static unsigned char tickRate;
static const unsigned char *trackList;
static const unsigned char *trackBase;
volatile unsigned char atm_timerRunning;

// the oscillators as ATMlib leaves them after a tick: frequency (Hz * 4) and volume 0..63
static unsigned int oscFreq[4];
static unsigned char oscVol[4];
static unsigned char oscTrig[4];

static const unsigned int noteTable[64] = {
  0,
  262, 277, 294, 311, 330, 349, 370, 392, 415, 440, 466, 494,
  523, 554, 587, 622, 659, 698, 740, 784, 831, 880, 932, 988,
  1047, 1109, 1175, 1245, 1319, 1397, 1480, 1568, 1661, 1760, 1865, 1976,
  2093, 2217, 2349, 2489, 2637, 2794, 2960, 3136, 3322, 3520, 3729, 3951,
  4186, 4435, 4699, 4978, 5274, 5588, 5920, 6272, 6645, 7040, 7459, 7902,
  8372, 8870, 9397,
};

static unsigned int noteFreq(unsigned char n) { return n < 64 ? noteTable[n] : 0; }

static unsigned int read_vle(const unsigned char **pp) {
  unsigned int q = 0; unsigned char d;
  do { q <<= 7; d = *(*pp)++; q |= (d & 0x7F); } while (d & 0x80);
  return q;
}

static const unsigned char *getTrackPointer(unsigned char track) {
  return trackBase + (trackList[track * 2] | (trackList[track * 2 + 1] << 8));
}

// ---------------------------------------------------------------- timer: CIA 1 timer A at tickRate per second (PAL)
static void setTimer(void) {
  unsigned char t = tickRate ? tickRate : 25;
  unsigned int latch = (unsigned int)(985248UL / t);
  cia1.icr = 0x7f;                                         // timer interrupts off while changing
  cia1.ta = latch;
  cia1.cra = 0x11;                                         // load + start, continuous
  cia1.icr = 0x81;                                         // timer A interrupt on
  atm_timerRunning = 1;
}
static void stopTimer(void) {
  cia1.icr = 0x01;                                         // timer A interrupt off
  atm_timerRunning = 0;
}

// ---------------------------------------------------------------- SID output
static unsigned char vGate[3], vLevel[3], vWave[3];

void atm_init(void) {
  memset(&sid, 0, 0x18);
  sid.fmodevol = 0x0F;                                     // master volume 15, no filter
  sid.voices[0].pwm = 0x400;                               // ATMlib CH0 pulse: 25 %
  sid.voices[1].pwm = 0x800;                               // ATMlib CH1 square: 50 %
  sid.voices[2].pwm = 0x800;
  for (char v = 0; v < 3; v++) { sid.voices[v].attdec = 0x00; sid.voices[v].susrel = 0x00; vGate[v] = 0; vLevel[v] = 0; vWave[v] = 0; }
  stopTimer();
  memset(channel, 0, sizeof(channel));
}

static void voiceOut(unsigned char v, unsigned char wave, unsigned int freq, unsigned char vol, unsigned char trig) {
  unsigned char lvl = (vol + 2) >> 2;                      // ATMlib 0..63 -> SID sustain 0..15
  if (lvl > 15) lvl = 15;
  // SID frequency = Hz * 17.028 (PAL); ATMlib freq = Hz * 4, so * 4.257 = * 4 + / 4 + / 128
  unsigned int f = (freq << 2) + (freq >> 2) + (freq >> 7);
  if (wave == 0x80) f = 0x4800;                            // noise: a bright hiss, like the Arduboy's LFSR
  sid.voices[v].freq = f;
  if (lvl == 0 || freq == 0) {
    if (vGate[v]) { sid.voices[v].ctrl = wave; vGate[v] = 0; }
    vLevel[v] = 0;
  } else if (trig || !vGate[v] || lvl > vLevel[v] || wave != vWave[v]) {
    sid.voices[v].susrel = lvl << 4;
    sid.voices[v].ctrl = wave;                             // gate off ...
    sid.voices[v].ctrl = wave | 1;                         // ... and on again: a new attack
    vGate[v] = 1; vLevel[v] = lvl;
  } else if (lvl < vLevel[v]) {
    sid.voices[v].susrel = lvl << 4;                       // the envelope decays to the lower level
    vLevel[v] = lvl;
  }
  vWave[v] = wave;
}

static void sidOut(void) {
  voiceOut(0, 0x40, oscFreq[0], oscVol[0], oscTrig[0]);
  voiceOut(1, 0x40, oscFreq[1], oscVol[1], oscTrig[1]);
  if (oscVol[3]) voiceOut(2, 0x80, 1, oscVol[3], oscTrig[3]);
  else voiceOut(2, 0x20, oscFreq[2], oscVol[2], oscTrig[2] | oscTrig[3]);
  oscTrig[0] = oscTrig[1] = oscTrig[2] = oscTrig[3] = 0;
}

// ---------------------------------------------------------------- the ATMlib API
void atm_play(const unsigned char *song) {
  memset(channel, 0, sizeof(channel));
  ChannelActiveMute = 0xF0;
  atmScorePaused = 0;
  atmSfxMask = 0;
  sfxOsc = 0xFF;
  tickRate = 25;
  trackCount = *song++;
  trackList = song;
  trackBase = (song += (trackCount << 1)) + 4;
  for (unsigned char n = 0; n < 4; n++) channel[n].ptr = getTrackPointer(*song++);
  setTimer();
}

void atm_stop(void) {
  stopTimer();
  memset(channel, 0, sizeof(channel));
  ChannelActiveMute = 0xF0;
  atmScorePaused = 0;
  atmSfxMask = 0;
  sfxOsc = 0xFF;
  for (unsigned char n = 0; n < 4; n++) { oscVol[n] = 0; oscFreq[n] = 0; }
  sidOut();
}

void atm_playSfx(const unsigned char *track, unsigned char ch) {
  if (ch > 3) return;
  if (!atm_timerRunning) {
    tickRate = tickRate ? tickRate : 25;
    atmScorePaused = 1;                                    // no score loaded
    ChannelActiveMute = 0xF0;
    setTimer();
  }
  if (sfxOsc < 4 && sfxOsc != ch) atmSfxMask &= (unsigned char)(~(1 << sfxOsc));
  memset(&sfxV, 0, sizeof(sfxV));
  sfxV.ptr = track;
  sfxOsc = ch;
  atmSfxMask = (unsigned char)(1 << ch);
}

// ---------------------------------------------------------------- the playroutine (ATMlibimpl.h ATM_playroutine)
void atm_tick(void) {
  ch_t *ch;
  for (unsigned char pass = 0; pass < 2; pass++)
  for (unsigned char n = 0; n < 4; n++) {
    unsigned char out = 1;
    if (pass == 0) {
      ch = &channel[n];
      if (atmScorePaused) {
        if (!(atmSfxMask & (1 << n))) oscVol[n] = 0;
        continue;
      }
      out = !(atmSfxMask & (1 << n));
    } else {
      if (sfxOsc != n) continue;
      ch = &sfxV;
    }

    // volume / frequency slides
    if (ch->volFreSlide) {
      if (!ch->volFreCount) {
        int vf = ((ch->volFreConfig & 0x40) ? (int)ch->freq : (int)ch->vol);
        vf += ch->volFreSlide;
        if (!(ch->volFreConfig & 0x80)) {
          if (vf < 0) vf = 0;
          else if (ch->volFreConfig & 0x40) { if (vf > 9397) vf = 9397; }
          else if (vf > 63) vf = 63;
        }
        if (ch->volFreConfig & 0x40) ch->freq = vf; else ch->vol = vf;
      }
      if (ch->volFreCount++ >= (ch->volFreConfig & 0x3F)) ch->volFreCount = 0;
    }

    // arpeggio / note cut
    if (ch->arpNotes && ch->note) {
      if ((ch->arpCount & 0x1F) < (ch->arpTiming & 0x1F)) ch->arpCount++;
      else {
        if ((ch->arpCount & 0xE0) == 0x00) ch->arpCount = 0x20;
        else if ((ch->arpCount & 0xE0) == 0x20 && !(ch->arpTiming & 0x40) && (ch->arpNotes != 0xFF)) ch->arpCount = 0x40;
        else ch->arpCount = 0x00;
        unsigned char arpNote = ch->note;
        if ((ch->arpCount & 0xE0) != 0x00) {
          if (ch->arpNotes == 0xFF) arpNote = 0;
          else arpNote += (ch->arpNotes >> 4);
        }
        if ((ch->arpCount & 0xE0) == 0x40) arpNote += (ch->arpNotes & 0x0F);
        ch->freq = noteFreq(arpNote);
      }
    }

    if (ch->delay) {
      if (ch->delay != 0xFFFF) ch->delay--;
    } else {
      do {
        unsigned char cmd = *ch->ptr++;
        if (cmd < 64) {                                    // NOTE ON / OFF
          ch->note = cmd;
          ch->freq = noteFreq(ch->note);
          if (!ch->volFreConfig) ch->vol = ch->reCount;
          if (ch->arpTiming & 0x20) ch->arpCount = 0;
          if (cmd) ch->trig = 1;
        } else if (cmd < 160) {
          switch (cmd - 64) {
            case 0: ch->vol = *ch->ptr++; ch->reCount = ch->vol; break;
            case 1: case 4: ch->volFreSlide = (signed char)*ch->ptr++; ch->volFreConfig = (cmd - 64) == 1 ? 0x00 : 0x40; break;
            case 2: case 5: ch->volFreSlide = (signed char)*ch->ptr++; ch->volFreConfig = *ch->ptr++; if ((cmd - 64) == 5) ch->volFreConfig |= 0x40; break;
            case 3: case 6: ch->volFreSlide = 0; break;
            case 7: ch->arpNotes = *ch->ptr++; ch->arpTiming = *ch->ptr++; break;
            case 8: ch->arpNotes = 0; break;
            case 9: ch->ptr++; break;                      // noise retrigger: not used by Blob Attack
            case 10: break;
            case 11: case 12: ch->ptr++; break;            // transposition: not used
            case 13: break;
            case 14: case 16: ch->ptr += 2; break;         // tremolo / vibrato: not used
            case 15: case 17: break;
            case 18: ch->ptr++; break;                     // glissando: not used
            case 19: break;
            case 20: ch->arpNotes = 0xFF; ch->arpTiming = *ch->ptr++; break;
            case 21: ch->arpNotes = 0; break;
            case 23: ch->ptr++; break;                     // cue
            case 92: tickRate += *ch->ptr++; setTimer(); break;
            case 93: tickRate = *ch->ptr++; setTimer(); break;
            case 94: for (unsigned char i = 0; i < 4; i++) channel[i].repeatPoint = *ch->ptr++; break;
            case 95:                                       // stop channel
              if (pass) {
                ch->vol = 0; ch->delay = 0xFFFF;
                sfxOsc = 0xFF;
                atmSfxMask &= (unsigned char)(~(1 << n));
              } else {
                ChannelActiveMute ^= (unsigned char)(1 << (n + 4));
                ch->vol = 0; ch->delay = 0xFFFF;
              }
              break;
          }
        } else if (cmd < 224) {
          ch->delay = cmd - 159;
        } else if (cmd == 224) {
          ch->delay = read_vle(&ch->ptr) + 65;
        } else if (cmd < 252) {
        } else if (cmd == 252 || cmd == 253) {             // CALL (REPEATEDLY)
          unsigned char new_counter = cmd == 252 ? 0 : *ch->ptr++;
          unsigned char new_track = *ch->ptr++;
          if (new_track != ch->track) {
            ch->stackCounter[ch->stackIndex] = ch->counter;
            ch->stackTrack[ch->stackIndex] = ch->track;
            ch->stackPointer[ch->stackIndex] = ch->ptr - trackBase;
            ch->stackIndex++;
            ch->track = new_track;
          }
          ch->counter = new_counter;
          ch->ptr = getTrackPointer(ch->track);
        } else if (cmd == 254) {                           // RETURN
          if (ch->counter > 0 || ch->stackIndex == 0) {
            if (ch->counter) ch->counter--;
            ch->ptr = getTrackPointer(ch->track);
          } else {
            ch->stackIndex--;
            ch->ptr = ch->stackPointer[ch->stackIndex] + trackBase;
            ch->counter = ch->stackCounter[ch->stackIndex];
            ch->track = ch->stackTrack[ch->stackIndex];
          }
        }
      } while (ch->delay == 0);
      if (ch->delay != 0xFFFF) ch->delay--;
    }

    if (out && !(ChannelActiveMute & (1 << n))) {
      oscFreq[n] = ch->freq;
      oscVol[n] = n == 3 ? ch->vol >> 1 : ch->vol;          // ATMlib plays the noise channel at half volume
      oscTrig[n] |= ch->trig;
    }
    ch->trig = 0;

    // all channels stopped: repeat or stop
    if (pass == 0 && !(ChannelActiveMute & 0xF0)) {
      unsigned char repeatSong = 0;
      for (unsigned char j = 0; j < 4; j++) repeatSong += channel[j].repeatPoint;
      if (repeatSong) {
        for (unsigned char k = 0; k < 4; k++) { channel[k].ptr = getTrackPointer(channel[k].repeatPoint); channel[k].delay = 0; }
        ChannelActiveMute = 0xF0;
      } else if (sfxOsc >= 4) {
        memset(channel, 0, sizeof(channel));
        for (unsigned char k = 0; k < 4; k++) oscVol[k] = 0;
        stopTimer();
      }
    }
  }
  sidOut();
}
