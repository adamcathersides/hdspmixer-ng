---
layout: default
title: Service and files
description: What runs in the background, where things are kept, and known limits
---

# Service and files

## The service

The service goes on when the window is closed. The card keeps its levels when the
service stops; you only cannot change them.

`hdspmixerd --stop` stops it, whoever started it; with `--sim`, the one for the
simulated card. Messages are in `journalctl --user -u hdspmixerd`; if the window
started the service without systemd, in `~/.local/state/hdspmixer-ng/hdspmixerd.log`.

## Where things are kept

The mix, snapshots, groups, roles and names are in `~/.config/hdspmixer-ng/`, one file
per card, with the MIDI mappings in another beside it. OSC settings are in `osc.json` and
the window's settings in `window.ini` there. `--sim` uses
`~/.config/hdspmixer-ng-sim/`. `XDG_CONFIG_HOME` and `XDG_STATE_HOME` are respected.
Removing a package leaves these files.

## Known limits

- Meters and the matrix need a graphics driver with OpenGL or Vulkan.
- After sleep, the driver may report levels that the card has lost. Then the window
  would show a mix that you do not hear. Whether this happens is not known yet.
- The window holds at most +6 dB for left and right together. If another program has
  set more, that stays until you change it or the service has to set it again, for
  example after a reboot; then it is up to 6 dB quieter.
- HDSPe cards with the driver `snd-hdspe`: levels can jump to 0 dB for a moment when a
  program starts to play. See [Cards](cards.md#hdspe-cards-with-snd-hdspe).
- HDSPe cards with an outside clock: if its rate changes while nothing plays, the card
  and the mixer may keep the old rate until a program sets the new one.
