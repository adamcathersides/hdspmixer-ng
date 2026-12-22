# hdspmixer-ng: design

Status: approved in conversation, 2026-12-22. Items marked **(call)** are the
builder's choices, not things the user asked for; they are open to correction.

## Intent

Replace alsa-tools' `hdspmixer` with a modern mixer for RME HDSP/HDSPe cards on
Linux. It keeps everything the original does and adds MIDI learn, OSC, a routing
matrix, channel names and assignable main/headphone outputs.

Presumed reason (stated to the user, not contradicted): run studio monitoring
from hardware controllers or a tablet instead of the mouse.

## Goals

1. **Looks really slick.** (user's words)
2. **Feels really responsive.** (user's words)
3. Control keeps working when the window is closed. (user's words: "ideally")
4. Everything the original does, plus the five requested features.

## Non-goals

- EQ, compressor, reverb, delay: the HDSP 9652 has no effects DSP.
- Processing audio on the CPU. This app only controls the card's own mixer.
- Mackie Control in the first release. Keep the MIDI layer open to it.
- Windows or macOS.

## Anti-goals

- State living in widgets, or two threads writing mixer state. That is the flaw
  in the earlier fork.
- A level jump the user did not ask for, from MIDI, OSC, startup or reconnect.
- A UI that stutters or waits for the service before a fader moves.

## Constraints

- Test hardware: one RME HDSP 9652 (PCI), Ubuntu 26.04, KDE on Wayland.
  26 inputs, 26 playbacks, 26 outputs at 32-48 kHz; 14 of each at 64-96 kHz.
- This card exposes no "Output Loopback" control. Show loopback only on cards
  that do.
- Gains are written through the ALSA `Mixer` hwdep control as
  (source, destination, value): 0 = off, 32768 = 0 dB, 65535 = about +6 dB.
  Playback sources are offset by 26 (9652, Digiface, Multiface, RPM),
  16 (9632) or 64 (HDSPe).
- The card has no separate output fader. Output level is folded into every
  crosspoint feeding that output, as the original does.
- Meters come from the hwdep `GET_PEAK_RMS` ioctls (HDSP and HDSPM variants).
- Channel maps, gain laws and the preset format are ported from GPL-2.0-or-later
  code, so this project is GPL-2.0-or-later.

## Approaches

| Approach | Trade-off |
|---|---|
| **C++20 + Qt 6 Quick, service + app (chosen)** | Native on KDE, GPU-drawn, direct ALSA access, packaged in Ubuntu. Two processes to keep in sync. |
| Same stack, single app | Simpler, but MIDI/OSC stop when it closes. |
| Rust service + Rust GUI | Stronger thread-safety guarantees, but less mature GUI options. |
| Extend the FLTK fork | Least new code, but state is tied to widgets and the look is fixed bitmaps. |

The user approved the first, including the background service.

## Architecture

```
MIDI (ALSA seq) --\
OSC (UDP) ---------> hdspmixerd (service) --> ALSA ctl --> card
GUI (unix socket) -/   owns ALL mixer state <-- meters, clock, lock status
```

- **`core` library:** no Qt GUI, no ALSA. Mixer model, gain maths, mute/solo/
  group/dim rules, snapshots, undo, parameter addressing. Pure and unit-tested.
- **`card` library:** `CardBackend` interface with an ALSA implementation and a
  simulated card. The simulator lets the UI and tests run without touching the
  user's real monitoring.
- **`hdspmixerd`:** a systemd user service. One event-loop thread owns state;
  MIDI, OSC and GUI input all arrive as the same "set parameter" commands.
- **`hdspmixer-ng`:** the Qt Quick app. It starts the service if it isn't
  running. Closing it changes nothing in the mix.

**One address per parameter.** Every control has a stable path, for example
`/input/3/send/main/level`. MIDI learn, OSC, undo and the GUI all use it, so
anything on screen is learnable and OSC-addressable by construction.

**Startup.** The service restores the last saved state. On the very first run it
reads the card's current gains and adopts them, rather than overwriting them
**(call)**. If gains can't be read back, it asks before writing.

## Features

### Mixer view
Three rows: inputs, playbacks, outputs. Per strip: name, fader, dB readout, pan,
mute, solo, stereo link, meter with peak hold and over indicator. Clicking an
output selects its submix; a free mode shows a per-strip destination instead.
Double-click resets, Shift is fine adjustment, wheel works, dB can be typed.
Rows can be shown and hidden.

### Matrix view
Sources down, outputs across, sticky headers, crosshair highlight. Click toggles
0 dB/off, drag or wheel adjusts, typing sets dB. Mute, solo and dim are shown as
overlays; editing changes the underlying send.

### Channel names
Names belong to the physical channel, not the snapshot, so they survive sample
rate changes. The original name shows as secondary text.

### Main and phones
Any output pair can be Main, Speaker B or Phones 1-4. Main has dim (default
-20 dB), mono and A/B switching. Talkback uses an input the user picks, feeds
the phones, and dims Main while held.

### MIDI
- Right-click any control, choose Learn, move a knob or press a button.
- CC (7-bit and 14-bit pairs), notes for toggles, pitch bend for faders.
- One source can drive several targets; a target can have several sources.
- Soft takeover by default; each mapping can be set to jump, or to relative
  encoder modes.
- Values echo to the controller's output port, suppressed while it is being moved.
- Mapping list to view, edit and delete. Learn can be cancelled with Escape.
- Devices are remembered by name and reconnected when plugged in.

### OSC
- Every parameter readable and writable, with subscriptions and feedback.
  Values as 0-1 fader position or as dB.
- Off by default, because OSC has no authentication. Turning it on asks which
  network interface to listen on. **(call)**
- Parameter reference generated from the same table the code uses.

### From TotalMix
8 named snapshots, 4 each of fader/mute/solo groups, undo/redo, hidden channels
that stay routed, layout presets.

### Carried over from the original
Up to 3 cards; sample-rate-dependent layouts; peak/RMS readout, RMS +3 dB,
-40/-60 dB meter range, release rate, over threshold; mute and solo masters;
loopback where supported; the default presets; file save/load. Also clock source
and lock status, which the original left to `hdspconf`, read-only at first **(call)**.

Old preset files import in all three on-disk layouts: header `HDSPMixer v1`, the
headerless 64-channel file (1163808 bytes), and the headerless 26-channel file.

Cards other than the 9652 are ported from the original tables and covered by
simulator tests, but marked untested on hardware.

## Look and feel

Dark, flat, dense and calm: near-black neutral surfaces, one accent colour, and
colour otherwise reserved for meaning (meters, mute, solo, over). Tabular
numerals so readouts don't jitter. Short motion on state changes only, never on
fader position. **(call)**

The first visible milestone is the real UI running on the simulated card, for
the user to react to before the other features are layered on. **(call)**

Responsiveness targets, measured by tests or a benchmark:

| Path | Target |
|---|---|
| MIDI/OSC in to ALSA write | under 5 ms, 99th percentile |
| Fader drag on screen | follows the pointer in the same frame; never waits for the service |
| Meters | display refresh rate, drawn on the GPU |
| Full matrix recompute (solo, snapshot) | writes only changed crosspoints |

Fast controller moves are coalesced to the latest value; the final value is
never dropped.

## Storage

JSON under `$XDG_CONFIG_HOME/hdspmixer-ng/`, written atomically, with a version
field. State is keyed by card identity, not card number. Local control uses a
Unix socket in `$XDG_RUNTIME_DIR` with user-only permissions.

## Errors

- Card missing or removed: the service stays up, the UI says so, and it recovers.
- No access to `/dev/snd`: explain the `audio` group.
- Service crash: systemd restarts it. The card keeps passing audio with its last gains.
- Unreadable config: keep the bad file as a backup and tell the user.

## Testing

Unit tests for `core`, including golden values from the original's gain and pan
maths. Integration tests run the service against the simulated card with real
ALSA sequencer and OSC clients. Tests never write to the real card; hardware
checks are a separate, explicitly run script agreed with the user first.

## Left to the builder

Wire format on the socket, exact parameter paths, file layout, visual details.
