// atm.c - see atm.h. The playroutine below follows ATMlibimpl.h (T-arg/ATMlib) line by line, compiled with
// Blob Attack's ATMconfig.h: volume, volume slide, arpeggio, transposition, tempo, stop and sound effects are
// on; frequency slide, noise retrigger, tremolo, vibrato, glissando, note cut, cue and goto-advanced are off
// (their commands do nothing and read no parameters, exactly like the Arduboy build).
#include "atm.h"
#include <c64/sid.h>
#include <c64/cia.h>
#include <string.h>

#define ATM_STACK_DEPTH 7                                  // as ATMlib (the title song nests 4 deep)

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
  signed char transConfig;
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

// the oscillators as ATMlib leaves them after a tick: frequency (ATMlib units) and volume 0..63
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

// Blob Attack compiles octaves 6 and 7 out (ATM_OCTAVE_6/7 = 0): notes above 48 are silent, as on the Arduboy
static unsigned int noteFreq(unsigned char n) { return (n >= 1 && n <= 48) ? noteTable[n] : 0; }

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

// Arduboy loudness -> SID sustain level. The Arduboy adds +-vol for pulse, square and noise and +-vol/2 for the saw;
// the SID plays every waveform at full swing, so the level follows the Arduboy's amplitude: 63 -> 15.
static const unsigned char level[64] = {
  0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 6, 6, 6, 6, 7, 7, 7, 7, 7,
  8, 8, 8, 8, 9, 9, 9, 9, 10, 10, 10, 10, 11, 11, 11, 11, 12, 12, 12, 12, 13, 13, 13, 13, 14, 14, 14, 14, 15, 15, 15, 15,
};

static void voiceOut(unsigned char v, unsigned char wave, unsigned int freq, unsigned char amp, unsigned char trig) {
  unsigned char lvl = level[amp & 63];
  // Arduboy: 15686 samples per second (Timer 4, phase-correct PWM, every 2nd overflow), phase += freq per sample,
  // so the tone is freq * 15686 / 65536 Hz. SID (PAL): register = Hz * 16.7772 / 0.9852 -> freq * 4.0766
  unsigned int f = (freq << 2) + (freq >> 4) + (freq >> 7);
  if (wave == 0x80) f = 0x4000;                            // noise: the Arduboy's LFSR runs at 15.7 kHz, so does this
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

// four ATMlib channels on three SID voices:
//   voice 1 = CH0 (pulse 25 %), voice 3 = CH2 (saw), voice 2 = CH1 (square) or, while it sounds, CH3 (noise).
// CH1 is silent most of the time, so the drums nearly always find voice 2 free; when both sound, the louder wins.
static void sidOut(void) {
  voiceOut(0, 0x40, oscFreq[0], oscVol[0], oscTrig[0]);
  unsigned char a1 = oscFreq[1] ? oscVol[1] : 0;
  if (oscVol[3] && oscVol[3] >= a1) voiceOut(1, 0x80, 1, oscVol[3], oscTrig[3]);
  else voiceOut(1, 0x40, oscFreq[1], oscVol[1], oscTrig[1]);
  voiceOut(2, 0x20, oscFreq[2], oscVol[2] >> 1, oscTrig[2]);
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
        ch->freq = noteFreq(arpNote + ch->transConfig);
      }
    }

    if (ch->delay) {
      if (ch->delay != 0xFFFF) ch->delay--;
    } else {
      do {
        unsigned char cmd = *ch->ptr++;
        if (cmd < 64) {                                    // NOTE ON / OFF
          ch->note = cmd;
          if (cmd) ch->note = (unsigned char)(cmd + ch->transConfig);
          ch->freq = noteFreq(ch->note);
          if (!ch->volFreConfig) ch->vol = ch->reCount;
          if (ch->arpTiming & 0x20) ch->arpCount = 0;
          if (cmd) ch->trig = 1;
        } else if (cmd < 160) {
          switch (cmd - 64) {
            case 0: ch->vol = *ch->ptr++; ch->reCount = ch->vol; break;
            case 1: ch->volFreSlide = (signed char)*ch->ptr++; ch->volFreConfig = 0x00; break;
            case 2: ch->volFreSlide = (signed char)*ch->ptr++; ch->volFreConfig = *ch->ptr++; break;
            case 3: ch->volFreSlide = 0; break;
            case 7: ch->arpNotes = *ch->ptr++; ch->arpTiming = *ch->ptr++; break;
            case 8: ch->arpNotes = 0; break;
            case 11: ch->transConfig += (signed char)*ch->ptr++; break;
            case 12: ch->transConfig = (signed char)*ch->ptr++; break;
            case 13: ch->transConfig = 0; break;
            case 92: tickRate += *ch->ptr++; setTimer(); break;
            case 93: tickRate = *ch->ptr++; setTimer(); break;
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
            // stack push (written with plain temporaries: Oscar64 stored a wrong return offset for the
            // one-line form, which sent the bass into the chord track after its first RETURN)
            unsigned char si = ch->stackIndex;
            unsigned int off = (unsigned int)ch->ptr - (unsigned int)trackBase;
            ch->stackCounter[si] = ch->counter;
            ch->stackTrack[si] = ch->track;
            ch->stackPointer[si] = off;
            ch->stackIndex = si + 1;
            ch->track = new_track;
          }
          ch->counter = new_counter;
          ch->ptr = getTrackPointer(ch->track);
        } else if (cmd == 254) {                           // RETURN
          if (ch->counter > 0 || ch->stackIndex == 0) {
            if (ch->counter) ch->counter--;
            ch->ptr = getTrackPointer(ch->track);
          } else {
            unsigned char si = ch->stackIndex - 1;
            ch->stackIndex = si;
            ch->ptr = trackBase + ch->stackPointer[si];
            ch->counter = ch->stackCounter[si];
            ch->track = ch->stackTrack[si];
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
        sidOut();
        return;                                            // the Arduboy reads on from flash address 0 here (silently);
      }                                                    // on the C64 that would be the zero page, so stop now
    }
  }
  sidOut();
}
