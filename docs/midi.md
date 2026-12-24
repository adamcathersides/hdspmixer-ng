---
layout: default
title: MIDI
description: Learn knobs, faders and buttons
---

# MIDI

Right-click a control, choose **Learn MIDI**, and move a knob, fader or button. Turn an
endless knob both ways, so that the mixer can tell which kind it is. The settings list
what was learned; there you can change or remove it.

- **A knob that is not where the control is** does nothing until it gets there, so the
  level does not jump. You can choose **Jump** for a knob instead; that may be loud.
- **Buttons** switch at each press, or are on while held. Talk is always on only while held.
- **Send values back** is for lights, rings and motor faders that show what the mixer does.
  Some devices return what they are sent. With those, a move to the value that was just
  sent can be ignored for half a second. If that is a nuisance, switch this off.

`hdspmixerd --midi off` starts the service without MIDI.
