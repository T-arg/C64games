// atm.h - ATMlib for the Commodore 64: the ATMlib playroutine (T-arg/ATMlib, ATMlibimpl.h) driving the SID
//
// The song format, the commands and the timing are ATMlib's: Blob Attack's songs and sound effects are the same
// bytes as on the Arduboy. Only the output is new: instead of mixing samples for the speaker, every tick the
// four ATMlib channels are written to the SID's three voices:
//
//   ATMlib CH0 pulse (25 %)  -> SID voice 1, pulse $400
//   ATMlib CH1 square        -> SID voice 2, pulse $800    } voice 2 is shared: CH1 is silent most of the time,
//   ATMlib CH3 noise         -> SID voice 2, noise         } so the drums play there; if both sound, the louder wins
//   ATMlib CH2 saw           -> SID voice 3, sawtooth (the bass never drops out)
//
// ATMlib volume becomes the SID envelope's sustain level, scaled to the Arduboy's amplitude (the saw plays at half
// amplitude there); a new note re-gates the voice. Pitch follows the Arduboy's 15686 Hz mixer exactly.
// The playroutine runs in the CIA 1 timer A interrupt, at the song tempo in ticks per second (like the Arduboy).
#ifndef ATM_H
#define ATM_H

void atm_init(void);                                       // SID and timer set-up; call once, interrupts off
void atm_play(const unsigned char *song);
void atm_stop(void);
void atm_playSfx(const unsigned char *track, unsigned char ch);
void atm_tick(void);                                       // the playroutine + SID output: called by the interrupt
extern volatile unsigned char atm_timerRunning;

#pragma compile("atm.c")
#endif
