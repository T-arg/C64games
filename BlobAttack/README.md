# Blob Attack for the Commodore 64

A Commodore 64 port of **Blob Attack** by TEAM a.r.g., first made for the Arduboy.
The game rules are the original code. The graphics, input and sound are rewritten for the C64, and the sound uses the SID chip.

![title](screenshots/title.png) ![play](screenshots/play.png)
![pause](screenshots/pause.png) ![game over](screenshots/gameover.png)

## Play it

| File | What it is |
|------|------------|
| `blobattack.d64` | A disk image: `LOAD "*",8,1` and then `RUN` |
| `blobattack.prg` | The program on its own: drag it onto an emulator, or `LOAD "BLOBATTACK",8,1` and `RUN` |

It runs in VICE (x64sc), in other C64 emulators, and on a real PAL C64 with an SD2IEC, a 1541 Ultimate or a Kung Fu Flash.

## Controls

| | Joystick in port 2 | Keyboard |
|---|---|---|
| Move | left / right | A D, J L or the cursor keys |
| Drop faster | down | S, K or cursor down |
| Turn (A) | | Z or M |
| Turn the other way (B) / choose | fire | X, SPACE or RETURN |
| Pause | up | P (or W, I, shift + cursor up) |

The menus work the same as on the Arduboy: PLAY, INFO, CONF (music and sound effects on or off) and JBOX, the jukebox.

## What changed from the Arduboy

- The intro letters spell **COMMODORE**, with their own 9-note sound.
- The pit uses big 16 × 16 blocks, each blob in its own colour. The falling blobs and the SPEED UP and CHAIN texts are hardware sprites.
- The elf panel, the menus and the title screen are the original pictures at double size.
- The game runs at the Arduboy's 60 steps per second on the 50 Hz PAL C64 (6 game steps every 5 frames).
- The music and sound effects are the original ATMlib songs. A port of the ATMlib player runs them on the SID and gives the same notes, volumes and timing as the Arduboy, tick for tick:
  - voice 1 plays the pulse channel (the lead)
  - voice 2 plays the square channel (the chords), or the noise channel (the drums) while it sounds
  - voice 3 plays the saw channel (the bass)
  - the levels follow the Arduboy's mix, and the pitch follows its 15686 Hz sound routine

## Build it yourself

You need [Oscar64](https://github.com/drmortalwombat/oscar64). Then:

```
./build.sh
```

Or run the compiler yourself from `src/`:

```
oscar64 -n -O2 -o=blobattack.prg -d64=blobattack.d64 blobattack.c
```

`src/assets.h`, `src/sprites.h` and `src/music_data.h` are generated from the Arduboy source, so you only need the tools in `tools/` if you change the graphics or the music:

- `gen_assets.py` (with `ab.py`) turns the Arduboy `bitmaps.h` into the C64 pictures, sprites and the packed elf panel frames: `python3 gen_assets.py path/to/bitmaps.h ../src`
- `dump.cpp` (with `musicdata.h`) writes the ATMlib songs and sound effects to `music_data.h`. Build it with a normal C++ compiler and the ATMlib `src` folder on the include path.

## Memory map

| Address | Use |
|---|---|
| `$0801` | BASIC start line (`SYS`) |
| `$0880 - $BFFF` | code, data and stack (the ROMs are switched off) |
| `$C000` | sprites |
| `$CC00` | screen colours |
| `$E000` | hires bitmap |

## Credits

Blob Attack: TEAM a.r.g. – [the original game page](https://t-arg.github.io/ID-28-Blob-Attack/).
The C64 port uses the same game code, pictures and ATMlib music.
