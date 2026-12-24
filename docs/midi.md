---
layout: default
title: MIDI
description: Learn knobs, faders and buttons
---

# MIDI

Right-click a control, choose **Learn MIDI**, and move a knob, fader or button. Turn an
endless knob both ways, so that the mixer can tell which kind it is. The settings list
what was learned; there you can change or remove it.

- **Takeover** is what happens when a controller is not where the control is. With
  **Pickup**, nothing changes until the two match, so the level does not jump. With
  **Jump**, the control follows at once; that may be loud.
- **Controller type** is absolute or relative. An absolute one sends its position: faders
  and potentiometers. A relative one sends the direction and amount of movement: endless
  encoders. For those, **Increment / decrement** sets the values that it sends for a step
  up and down.
- **Buttons** toggle at each press, or are momentary: on while held. Talk is always on only while held.
- **Send feedback** is for lights, rings and motor faders that show what the mixer does.
  Some devices return what they are sent. With those, a move to the value that was just
  sent can be ignored for half a second. If that is a nuisance, switch this off.

`hdspmixerd --midi off` starts the service without MIDI.
