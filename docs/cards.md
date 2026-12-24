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
| HDSPe AIO | Not tried on hardware. ADAT routing above 48 kHz is doubtful |

"Not tried" means: checked against the source code of the original, and tested on a
stand-in for the driver. The mixer handles one card at a time, and has no loopback yet.

The HDSP 9652 is the only card used so far, at 48 kHz. With an early version, the
service started without writing to the card, a changed level was right at the card, and
a restart with the saved mix wrote nothing. Not tested on a real card yet: how it
sounds, other sample rates, the meters with a signal, sleep and resume, the control
room, snapshots, groups, undo, start at login and OSC. MIDI has been tried with one
controller.

Still to come: layout presets, hidden channels, saving and loading files, several cards,
loopback and clock status.
