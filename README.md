# hdspmixer-ng

A mixer for RME HDSP and HDSPe sound cards on Linux. It does the job of `hdspmixer`
from alsa-tools with a modern window: mixer and matrix views, your own channel names,
a control room, undo, snapshots, groups, themes, adjustable meters, and remote control
over MIDI and OSC.

![The mixer: inputs, playbacks and outputs, with the control room at the right](docs/images/mixer.png)

A small service, `hdspmixerd`, looks after the card in the background. The mix stays,
and is saved, with the window closed. This project is not affiliated with RME.

## Cards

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

## Pictures

All are of the simulated card (`hdspmixer-ng --sim` shows one like it).

The matrix, with every source and every output:

![The matrix view](docs/images/matrix.png)

The settings, with some MIDI mappings:

![The settings page beside the mixer](docs/images/midi-settings.png)

The light theme, one of six:

![The mixer in the light theme](docs/images/light.png)

## Install

From version 0.1.0 on, packages for x86-64 are on the
[releases page](https://github.com/adamcathersides/hdspmixer-ng/releases): `.deb` for
Debian 13 and Ubuntu 26.04, `.rpm` for Fedora, and one for Arch. Or
[build from source](#build-from-source).

Ubuntu 24.04 is too old: it has Qt 6.4, and 6.6 is needed.

A package starts nothing by itself. See [packaging/README.md](packaging/README.md).

**After an update, stop the service once** (`hdspmixerd --stop`), then open the window
again.

## Run

Start `hdspmixer-ng` from the menu or a terminal. It starts the service if that does
not run yet, and shows the mixer. The first time, it takes over and saves the levels
that the card has, so nothing changes until you move something. Later, it brings back
your saved mix.

To look around without a card, or without touching yours:

    hdspmixer-ng --sim

### Start at login

**After a reboot the card is silent** until the service runs and brings back your mix.

Where systemd is available, the window asks once whether to start the mixer at login.
You can change that in the settings, or with `systemctl --user enable --now hdspmixerd`.
Before you remove a package, undo it with `disable --now` in place of `enable --now`.

systemd is not needed. Without it the window starts the service, which goes on when the
window closes. To have it at login, add `hdspmixerd` to your desktop's autostart or
another service manager. With autostart, nothing restarts it after a crash; an open
window offers to start it again.

### Together with the old hdspmixer

Close the old `hdspmixer` first, and make sure that nothing starts it at login. It
resets all levels when it starts, and the two programs overwrite each other's levels.

If the service was started while the old mixer was running, or the old mixer has changed
levels since, **restart the service after closing the old one**. That brings your saved
mix back. Do it before you change a level or the sample rate, or the old mixer's levels
can be saved as your mix.

    systemctl --user restart hdspmixerd     # without systemd: hdspmixerd --stop, then open the window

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
moving one up also makes the others louder. The
panel switches each group on and off.

## MIDI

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

## OSC

For apps on a phone or tablet, such as TouchOSC and Open Stage Control. OSC is off until
you switch it on in the settings and choose a network. The service listens on that network
only, at port 8000 unless you change it.

**OSC has no password.** Only devices that you allow can change something, but another
device can pretend to be one of them. Use it on a network that you trust.

Move something in the app, and its device asks for access in the settings. Enter the port
that the app receives on, often 9000, and its faders follow the mixer.

| Address | Value |
|---|---|
| `/input/<n>/send/<pair>/level`, `/playback/...` | 0 to 1; 0.785 is 0 dB, 1 is +6 dB |
| `/input/<n>/send/<pair>/pan`, `/playback/...` | 0 left, 0.5 centre, 1 right |
| `/input/<n>/mute`, `solo` or `link`, `/playback/...` | 0 or 1 |
| `/output/<n>/level` | 0 to 1; 1 is 0 dB |
| `/output/<n>/link` | 0 or 1 |
| `/master/mute`, `solo`, `dim`, `mono` or `speakerB` | 0 or 1 |
| `/master/dimLevel`, `/talkback/level` | 0 to 1; 1 is 0 dB |
| `/talkback/on` | 0 or 1 |
| `/group/fader/<n>`, `/group/mute/<n>`, `/group/solo/<n>` | 0 or 1 |

Add `/db` to a level's address to give it in dB; -144 is off. For `<pair>`, `main` and
`phones1` to `phones4` work as well as the number. An address without a value asks for the
present one. `/subscribe`, with an address or `/` for all, sends changes to the app until
it is silent for 30 seconds; `/ping` keeps it alive.

Talkback over OSC ends if the app sends nothing for 5 seconds.

## Meters and themes

`Ctrl+,` or the button at the top opens the settings.

- Themes: dark, light, high contrast, classic (after the original `hdspmixer`),
  Solarized dark and Solarized light.
- Meters: RMS, peak or both, range, how fast they fall, how long peaks and over lights
  stay, how many full-scale samples make an over, segments, and RMS +3 dB.

Click any meter to clear held peaks and over lights. The Digiface, Multiface and RPM
do not measure RMS at the outputs; their output meters show the peak in its place,
and RMS +3 dB leaves them as they are.

## Keys

| Key | Does |
|---|---|
| `X` | Switch between mixer and matrix |
| `M` | Mixer view |
| `1` `2` `3` | Fold a row, in the mixer view |
| `C` | Fold the control room panel |
| `D` `O` `B` | Dim, mono, Speaker B |
| `T`, held | Talk |
| `Ctrl+1` to `Ctrl+8` | Recall a snapshot |
| `Ctrl+Z`, `Ctrl+Shift+Z` | Undo, redo |
| `Ctrl+,` | Settings; `Esc` closes them |

Hold `Shift` for fine moves. Double-click a fader for 0 dB, or a name to rename it.

## Sample rates

Each range (up to 48 kHz, up to 96 kHz, above) has its own mix. The first time at a
range, the card stays as it is. When the rate changes to a range that has a mix, the
service brings that back, and levels that the window has no controls for there are off
until you go back.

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
- HDSPe cards with an outside clock: if its rate changes while nothing plays, the card
  and the mixer may keep the old rate until a program sets the new one.

## Build from source

You need Qt 6.6 or newer and a C++20 compiler, for example Debian 13 or Ubuntu 25.04
and later. On Debian and Ubuntu:

    sudo apt install g++ cmake ninja-build libasound2-dev \
        qt6-base-dev qt6-declarative-dev qt6-wayland \
        qml6-module-qtquick qml6-module-qtquick-templates \
        qml6-module-qtquick-layouts qml6-module-qtqml-workerscript \
        qml6-module-qttest

    cmake -B build -G Ninja
    cmake --build build

The last package is only for the tests, which use a simulated card:

    QT_QPA_PLATFORM=offscreen ctest --test-dir build -j8 --output-on-failure

Run `build/hdspmixer-ng`, or install, with a menu entry:

    sudo cmake --install build
    systemctl --user daemon-reload      # with systemd

From the build directory, stop the service with `build/hdspmixerd --stop`.

## Licence

GPL-2.0-or-later, see [COPYING](COPYING).

The font is Barlow Semi Condensed by the Barlow Project Authors, under the SIL Open
Font License 1.1, see [OFL.txt](src/app/fonts/OFL.txt). The Classic theme uses Liberation
Sans by Red Hat, under the same license, see [OFL-Liberation.txt](src/app/fonts/OFL-Liberation.txt).
