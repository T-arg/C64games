# C64games

Arduboy games by **TEAM a.r.g.**, ported to the **Commodore 64**.
They run the original game code. The graphics are redrawn for the VIC-II, and the music and sound effects play on the SID.

**Website:** https://t-arg.github.io/C64games/

![Blob Attack on the C64](BlobAttack/screenshots/title.png)

## Games

| Game | Download | Original |
|------|----------|----------|
| [Blob Attack](BlobAttack/) – a falling-blob puzzle game with SID music | [blobattack.d64](BlobAttack/blobattack.d64) · [blobattack.prg](BlobAttack/blobattack.prg) | [Arduboy page](https://t-arg.github.io/ID-28-Blob-Attack/) |

More games are on their way.

## How to play

**In an emulator**

1. Install [VICE](https://vice-emu.sourceforge.io/). It's free for macOS, Windows and Linux; on a Mac, take the GTK3 version.
2. Download a game's `.d64` file.
3. Start `x64sc` and drag the `.d64` onto its window. The game loads and starts by itself.

**On a real C64**

Put the `.d64` on an SD2IEC, a 1541 Ultimate or a Kung Fu Flash, or write it to a floppy, then type:

```
LOAD"*",8,1
RUN
```

The games are made for PAL machines.

## Controls

Use a joystick in **port 2**, or the keyboard. Each game's README lists its own keys.

## Building

Each game has a `build.sh` that builds the `.prg` and `.d64` with the [Oscar64](https://github.com/drmortalwombat/oscar64) C compiler.
Each game's README explains how to build it and how its tools convert the Arduboy graphics and music.

## Support

The games are free and open source. If they made you smile, you can buy TEAM a.r.g. a coffee:

[![PayPal](https://img.shields.io/badge/PayPal-donate-0070ba?logo=paypal&logoColor=white)](https://paypal.me/TEAMargJO3RI)
[![Buy me a coffee](https://img.shields.io/badge/Buy%20me%20a%20coffee-☕-ffdd00)](https://buymeacoffee.com/TEAMarg)

Got an OpenWrt router? The same games also run in its terminal: [openWRTgames](https://t-arg.github.io/openWRTgames/).

## License

MIT – see [LICENSE](LICENSE).
