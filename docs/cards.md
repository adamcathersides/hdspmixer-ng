---
layout: default
title: Cards
description: Which cards are supported, and what has been tested
---

# Cards

All the cards that the original `hdspmixer` supports. How sure we are differs:

| Card | State |
|---|---|
| HDSP 9652 | Tried on real hardware |
| HDSP 9632, Digiface, Multiface, RPM | Not tried on hardware |
| HDSPe MADI, MADIface, AES, AES32, RayDAT | Not tried on hardware |
| HDSPe AIO | Not tried on hardware. ADAT routing above 48 kHz is doubtful with `snd-hdspm` |
| HDSPe AIO Pro | Not tried on hardware. Needs [`snd-hdspe`](#hdspe-cards-with-snd-hdspe) |

"Not tried" means: checked against the source code of the original, and tested on a
stand-in for the driver. The mixer handles one card at a time, and has no loopback yet.

The HDSP 9652 is the only card used so far, at 48 kHz. With an early version, the
service started without writing to the card, a changed level was right at the card, and
a restart with the saved mix wrote nothing. Not tested on a real card yet: how it
sounds, other sample rates, the meters with a signal, sleep and resume, the control
room, snapshots, groups, undo, start at login and OSC. MIDI has been tried with one
controller.

## HDSPe cards with snd-hdspe

HDSPe cards work with two drivers. The kernel has `snd-hdspm`, and that is the one to
use unless you need the other.
[`snd-hdspe`](https://github.com/Schroedingers-Cat/snd-hdspe) is installed separately;
it adds the AIO Pro. The service finds out by itself which one drives the card, so there
is nothing to set. To see it:

    readlink /sys/class/sound/card*/device/driver

With `snd-hdspe`, the service does three things differently. With `snd-hdspm`, and for
all HDSP cards, nothing changes.

- **ADAT on the AIO and AIO Pro above 48 kHz** uses that driver's channel numbers.
- **Levels are put back after a reset.** The driver's `main` branch sets every playback
  to 0 dB on its own output each time that a program sets up a stream. The service looks
  for this 50 times a second and restores your mix.
- **Silence is written once at the start.** The `develop` branch can say that a level is
  off although it does not know. So every level that it reports as off is switched off.

**Keep your monitors low with the `main` branch:** until the service has put the levels
back, for about 20 milliseconds, playback can be heard at 0 dB. While the service does not
run, it stays there. The first time at a new range of sample rates there is no mix to put
back, so that starts at 0 dB, too. The `develop` branch has no such reset.

If another program sets a playback to exactly 0 dB on its own output, for example the
`Chn` controls in `alsamixer`, the service takes that for a reset and undoes it.

A card's serial number is written differently by the two drivers, so each has its own
saved mix, snapshots and MIDI mappings: after a change of driver you start afresh, and
the old ones are back when you change back. Only the MADIface has no serial number, and
keeps the same ones.

All of this was made from the source code of the driver (September 2026) and tested on a
stand-in, not yet with the driver itself or a card.

Still to come: layout presets, hidden channels, saving and loading files, several cards,
loopback and clock status.
