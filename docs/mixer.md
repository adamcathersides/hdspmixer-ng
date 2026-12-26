---
layout: default
title: The mixer
description: Control room, snapshots, undo, groups, settings and keys
---

# The mixer

## Mixes

Each output pair has a mix of its own. Click an output: the faders of the inputs and
playbacks then show, and set, what goes to that output. The title says which one it is.

So a fader can be off in this mix while its channel plays to another output. The strip
then says where to, for example **→ ADAT 1+2**, or **→ 3 outputs**; on a narrow strip
there is only the arrow. Point at it for all the names, or click it to show the mix to
the first of them.

To see and set the levels to all outputs at once, use the matrix (`X`).

If a fader seems to do nothing, select the output that you want to change first.

### Per-strip outputs

The original `hdspmixer` can also give each strip its own choice of output: that is how it
works without its "Submix". For the same here, press `S` or switch on **Per-strip
outputs** in the settings.

- Below each input and playback is the output that its fader and pan are for. Click it to
  select another. A tick means that the strip plays to that output.
- At first a strip shows its own output, the first input the first output and so on, or if
  it does not play there, the first one that it does play to.
- A linked pair has one output for both.
- A click on an output at the bottom lights up the strips that show it.

This changes only what the faders show, never what you hear. The choices are kept on this
computer, not in snapshots.

**With fader groups:** a fader moves the others of its group on *its own* output, also those
that show another one, where you do not see it.

## The control room

The panel at the right holds the monitor controls, snapshots and groups. `C` or its
header folds it. In a narrow window it starts folded.

First say what is what: right-click an output, choose **Use as**, and pick Main (your
monitors), Speaker B (a second pair) or Phones 1 to 4. For talkback, right-click an input
and choose **Use as talkback mic**. Small badges show the roles.

- **Dim** turns Main down, by 20 dB unless you set another amount.
- **Mono** plays both sides of Main in mono.
- **Speaker B** moves the Main mix to the second pair and silences Main.
- **Talk** is on only while you hold it. It puts the talk mic on the phones, even if
  the mic is muted there, and dims Main. It ends when you let go or leave the window.
  You set its level in the panel. With no output chosen as phones, it only dims Main.

**Speaker B takes over its outputs:** they play the Main mix while it is switched on,
and are otherwise silent. Their own mix is not heard. When you choose the pair, its
output level is set to Main's; after that you set it separately. (If you choose
Speaker B before Main, a level lower than Main's stays.) Dim and mono act on whichever
of the two pairs is playing.

Dim, mono and Speaker B come back after a restart; Talk never does. Without a Main
output, these controls do nothing.

## Snapshots, undo and groups

**Snapshots** keep eight mixes: levels, pans, mutes, solos, links and output levels,
but not names, roles, groups, dim, mono or Speaker B. Click an empty slot to store, a filled one to
recall. Right-click to store, recall, rename or clear. Storing over a snapshot, or
clearing it, asks first. The one in use says "edited" once you change the mix.

A snapshot belongs to a **sample rate range**: up to 48 kHz, up to 96 kHz, or above. A
slot that you filled at 48 kHz is empty at 96 kHz until you store there, too. Clearing
a slot empties it for all ranges.

**Undo** and **Redo** step through changes to the mix, recalled snapshots included.
The history is gone after a restart of the service or a change of range, and when a
change of roles changes output levels.

**Mind your ears:** recalling a snapshot, undo and redo set output levels too, at once
and without asking. Monitors and phones can get much louder.

**Groups:** four each for faders, mutes and solos. Right-click a strip to put it in one;
outputs can be in fader groups only. Faders in a group move by the same distance, so
moving one up also makes the others louder. In a solo group, soloing one solos all. The
panel switches these groups on and off.

**Mute groups** are different: the group's button in the panel mutes all its channels at
once, and unmutes them again. Each channel keeps its own **M**, which mutes only that
channel, or its linked pair. So a channel is silent while its own M or one of its groups
is on, and one that you muted by hand stays muted when the group goes off. A red frame
around an M says that a group mutes the channel. As with M, a solo is heard all the same.

## Sample rates

Each range (up to 48 kHz, up to 96 kHz, above) has its own mix. The first time at a
range, the card stays as it is. When the rate changes to a range that has a mix, the
service brings that back, and levels that the window has no controls for there are off
until you go back.

## Settings

`Ctrl+,` or the button at the top opens the settings.

- Themes: dark, light, high contrast, classic (after the original `hdspmixer`),
  Solarized dark and Solarized light.
- Meters: RMS, peak or both, range, release, peak hold, over hold,
  the number of full-scale samples that make an over, segments, and RMS +3 dB.
- Faders: whether a double-click sets 0 dB (the `Home` key always does), and
  [per-strip outputs](#per-strip-outputs).
- View buttons: a **View** section at the bottom of the control room, with buttons that
  show or hide the inputs, playbacks and outputs, and **Submix**, as in the original
  `hdspmixer`. With Submix off, each strip has its own output. Off by default.

Click any meter to clear held peaks and over lights. The Digiface, Multiface and RPM
do not measure RMS at the outputs; their output meters show the peak in its place,
and RMS +3 dB leaves them as they are.

## Keyboard shortcuts

| Key | Does |
|---|---|
| `X` | Switch between mixer and matrix |
| `M` | Mixer view |
| `1` `2` `3` | Show or hide a row, in the mixer view |
| `S` | Per-strip outputs on or off, in the mixer view |
| `C` | Show or hide the control room |
| `D` `O` `B` | Dim, mono, Speaker B |
| `T`, held | Talk |
| `Ctrl+1` to `Ctrl+8` | Recall a snapshot |
| `Ctrl+Z`, `Ctrl+Shift+Z` | Undo, redo |
| `Home`, on a fader | 0 dB |
| `Ctrl+,` | Settings |
| `F1` | Help, with the version and links |
| `Esc` | Close the settings or the help |

Hold `Shift` for fine moves. Double-click a fader for 0 dB, or a name to rename it. In the
settings you can switch off the double-click on faders.
