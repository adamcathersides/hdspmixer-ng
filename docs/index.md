---
layout: default
title: hdspmixer-ng
description: A mixer for RME HDSP and HDSPe sound cards on Linux
---

# hdspmixer-ng

A mixer for RME HDSP and HDSPe sound cards on Linux. It does the job of `hdspmixer`
from alsa-tools with a modern window: mixer and matrix views, your own channel names,
a control room, undo, snapshots, groups, themes, adjustable meters, and remote control
over MIDI and OSC.

![The mixer: inputs, playbacks and outputs, with the control room at the right](images/mixer.png)

A small service, `hdspmixerd`, looks after the card in the background. The mix stays,
and is saved, with the window closed. This project is not affiliated with RME.

[Download and install the latest version](install.md), or see [which cards are supported](cards.md).

**This is a test release: keep your monitors low when you first try it.**

## Guide

- [Install and run](install.md): packages, first start, start at login, the old `hdspmixer`, building from source
- [The mixer](mixer.md): control room, snapshots, undo, groups, settings and keys
- [MIDI](midi.md): learn knobs, faders and buttons
- [OSC](osc.md): remote control from a phone or tablet
- [Service and files](service.md): what runs in the background, where things are kept, known limits
- [Cards](cards.md): what is supported, and what has been tested

## Pictures

All are of the simulated card (`hdspmixer-ng --sim` shows one like it).

The matrix, with every source and every output:

![The matrix view](images/matrix.png)

The settings, with some MIDI mappings:

![The settings page beside the mixer](images/midi-settings.png)

The light theme, one of six:

![The mixer in the light theme](images/light.png)
