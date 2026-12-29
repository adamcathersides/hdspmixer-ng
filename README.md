# hdspmixer-ng

A mixer for RME HDSP and HDSPe sound cards on Linux. It has mixer, matrix and meter views, a control
room, snapshots, groups, undo and themes.

**[Documentation](https://adamcathersides.github.io/hdspmixer-ng/)** ·
**[Install](https://adamcathersides.github.io/hdspmixer-ng/getting-started/install/)** ·
**[Supported cards](https://adamcathersides.github.io/hdspmixer-ng/getting-started/supported-cards/)** ·
[All releases](https://github.com/adamcathersides/hdspmixer-ng/releases)

## Control it from anywhere in the studio

| With | How |
|---|---|
| A **MIDI controller** | Assign MIDI CC to multiple parameters to control them in realtime. [MIDI](https://adamcathersides.github.io/hdspmixer-ng/remote-control/midi/) |
| **OSC** (Open Sound Control) | Any app that sends/receives OSC, such as TouchOSC or Open Stage Control. There is an Open Stage Control example in this repo: [open-stage-control.json](data/open-stage-control.json). [OSC](https://adamcathersides.github.io/hdspmixer-ng/remote-control/osc/) |
| **Web interface** | The mixer in any browser, with nothing to install: mixer, matrix and meter views, snapshots, monitor controls and talkback, in the theme of the window. [Web interface](https://adamcathersides.github.io/hdspmixer-ng/remote-control/web-interface/) |
| **Socket over SSH** | The complete mixer window on another Linux computer, such as a laptop, encrypted. [Socket over SSH](https://adamcathersides.github.io/hdspmixer-ng/remote-control/socket-over-ssh/) |

They can all be used at the same time. OSC and the web interface are off until you
enable them, and ask before they let a device in.

<img src="site/src/assets/pictures/open-stage-control.png" width="760" alt="The example page in Open Stage Control: inputs with faders and meters">

## One program for the mix and the card

From version 0.5.0, the card is set up here as well: clock source, sync, SPDIF and analog levels.

| Program from alsa-tools | With hdspmixer-ng |
|---|---|
| `hdspmixer` | Not needed. Do not run both |
| `hdspconf` | Not needed for HDSP cards. Its settings are on the [**Card** page](https://adamcathersides.github.io/hdspmixer-ng/reference/card/) |
| `hdsploader` | Still needed for a Digiface, Multiface or RPM |

The **Card** page does not support HDSPe cards yet. `hdspconf` does not either.

## Download the latest version

[![Latest release](https://img.shields.io/github/v/release/adamcathersides/hdspmixer-ng?label=latest)](https://github.com/adamcathersides/hdspmixer-ng/releases/latest)

| System | Package (x86-64) |
|---|---|
| Debian 13, Ubuntu 26.04 | [hdspmixer-ng_amd64.deb](https://github.com/adamcathersides/hdspmixer-ng/releases/latest/download/hdspmixer-ng_amd64.deb) |
| Fedora 45 | [hdspmixer-ng.x86_64.rpm](https://github.com/adamcathersides/hdspmixer-ng/releases/latest/download/hdspmixer-ng.x86_64.rpm) |
| Arch | [hdspmixer-ng-x86_64.pkg.tar.zst](https://github.com/adamcathersides/hdspmixer-ng/releases/latest/download/hdspmixer-ng-x86_64.pkg.tar.zst) |
| Ubuntu 24.04, Linux Mint 22, Debian 12 | [hdspmixer-ng-x86_64.AppImage](https://github.com/adamcathersides/hdspmixer-ng/releases/latest/download/hdspmixer-ng-x86_64.AppImage), with its own Qt |

Then follow the [install instructions](https://adamcathersides.github.io/hdspmixer-ng/getting-started/install/).

![The mixer: inputs, playbacks and outputs, with the control room at the right](site/src/assets/pictures/theme-dark-full.png)

<img src="site/src/assets/pictures/matrix.png" width="760" alt="The routing matrix">

<img src="site/src/assets/pictures/midi-settings.png" width="320" alt="The MIDI settings, with some assignments">

<img src="site/src/assets/pictures/theme-light.png" width="640" alt="The mixer in the light theme">

## Tested cards

| Card | Tested on a real card |
|---|---|
| HDSP 9652 | ✅ Yes, at 48 kHz |
| HDSP 9632 | ✅ Yes, [reported by a user](https://github.com/adamcathersides/hdspmixer-ng/issues/10) |
| HDSP Digiface | ❌ Not yet |
| HDSP Multiface | ❌ Not yet |
| HDSP RPM | ❌ Not yet |
| HDSPe MADI, MADIface | ❌ Not yet |
| HDSPe AES, AES32 | ❌ Not yet |
| HDSPe RayDAT | ❌ Not yet |
| HDSPe AIO | ❌ Not yet |
| HDSPe AIO Pro | ❌ Not yet. Supported with the [extra driver `snd-hdspe`](https://adamcathersides.github.io/hdspmixer-ng/reference/hdspe-drivers/) |

The mixer is made for all of these, but the cards marked "Not yet" have only been tested in simulation.

**HDSPe drivers:** the mixer supports both the driver that is part of Linux, `snd-hdspm`, and the extra driver
[`snd-hdspe`](https://github.com/Schroedingers-Cat/snd-hdspe), which the AIO Pro needs. It detects which one is in use.
Support for `snd-hdspe` has not been tried on a real card yet either. The documentation has more about [both drivers](https://adamcathersides.github.io/hdspmixer-ng/reference/hdspe-drivers/).

[Supported cards](https://adamcathersides.github.io/hdspmixer-ng/getting-started/supported-cards/) has the details.

It has been tried on two cards so far. Keep your monitors low when you first try it. The project is not affiliated with RME.

## Testers wanted

Do you have a card marked "Not yet"? Then your help is especially useful, but reports from all cards are welcome:

- **Test your card:** from version 0.4.0, a built-in test checks the playback channels, outputs and levels, and writes a
  report to send. It takes a few minutes at most. See [Test your card](https://adamcathersides.github.io/hdspmixer-ng/getting-started/test-your-card/).
- **Use it for real:** recording, mixing, headphone mixes, long sessions, MIDI controllers, OSC, or whatever
  you normally do. [Tell us how it went](https://github.com/adamcathersides/hdspmixer-ng/issues/new), with your card and
  sample rate. It helps to hear what works, too.

## Licence

GPL-2.0-or-later, see [COPYING](COPYING).

The font is Barlow Semi Condensed by the Barlow Project Authors, under the SIL Open
Font License 1.1, see [OFL.txt](src/app/fonts/OFL.txt). The Classic theme uses Liberation
Sans by Red Hat, under the same license, see [OFL-Liberation.txt](src/app/fonts/OFL-Liberation.txt).
