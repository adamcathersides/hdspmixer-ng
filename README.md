<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="site/src/assets/logo-dark.svg">
    <img src="site/src/assets/logo-light.svg" height="72" alt="hdspmixer-ng">
  </picture>
</p>

<p align="center">
  A modern mixer for RME HDSP and HDSPe sound cards on Linux
</p>

<p align="center">
  <a href="https://github.com/adamcathersides/hdspmixer-ng/releases/latest"><img src="https://img.shields.io/github/v/release/adamcathersides/hdspmixer-ng?label=release" alt="Latest release"></a>
  <a href="https://github.com/adamcathersides/hdspmixer-ng/actions/workflows/packages.yml"><img src="https://github.com/adamcathersides/hdspmixer-ng/actions/workflows/packages.yml/badge.svg?branch=main" alt="Build status"></a>
  <a href="COPYING"><img src="https://img.shields.io/badge/licence-GPL--2.0--or--later-blue" alt="Licence: GPL-2.0-or-later"></a>
</p>

<p align="center">
  <a href="https://adamcathersides.github.io/hdspmixer-ng/"><b>Documentation</b></a> ·
  <a href="https://adamcathersides.github.io/hdspmixer-ng/getting-started/install/"><b>Install</b></a> ·
  <a href="https://adamcathersides.github.io/hdspmixer-ng/getting-started/supported-cards/"><b>Supported cards</b></a> ·
  <a href="https://github.com/adamcathersides/hdspmixer-ng/releases"><b>Releases</b></a>
</p>

<p align="center">
  <img src="site/src/assets/pictures/theme-dark-full.png" width="660" alt="The mixer: rows of inputs, playbacks and outputs, with the control room at the right">
</p>
<p align="center">
  <a href="https://adamcathersides.github.io/hdspmixer-ng/mixing/matrix/"><img src="site/src/assets/pictures/matrix.png" height="150" alt="The routing matrix, with the level of each connection"></a>
  <a href="https://adamcathersides.github.io/hdspmixer-ng/mixing/meters/"><img src="site/src/assets/pictures/meters-view.png" height="150" alt="The meters of all inputs, playbacks and outputs"></a>
  <a href="https://adamcathersides.github.io/hdspmixer-ng/remote-control/web-interface/"><img src="site/src/assets/pictures/web-interface.png" height="150" alt="The web interface on a tablet"></a>
</p>
<p align="center">
  <sub>Mixer, and below it the routing matrix, the meters and the web interface</sub>
</p>

hdspmixer-ng controls the hardware mixer of the card: which inputs and playback channels go to which outputs, and how
loud. It replaces `hdspmixer` and, for HDSP cards, `hdspconf` from alsa-tools.

> [!IMPORTANT]
> Two cards have been tried so far, see [Supported cards](#supported-cards). Keep your monitors low when you first use
> the mixer.

## Contents

- [Features](#features)
- [Install](#install)
- [Remote control](#remote-control)
- [Supported cards](#supported-cards)
- [Replacing the alsa-tools programs](#replacing-the-alsa-tools-programs)
- [Building from source](#building-from-source)
- [Testing and reporting issues](#testing-and-reporting-issues)
- [Licence](#licence)

## Features

- **Mixing:** a separate mix for every output, with stereo links, mute, solo and groups, in a
  [mixer](https://adamcathersides.github.io/hdspmixer-ng/mixing/output-mixes/),
  [matrix](https://adamcathersides.github.io/hdspmixer-ng/mixing/matrix/) or
  [meters](https://adamcathersides.github.io/hdspmixer-ng/mixing/meters/) view.
- **Control room:** [dim, mono](https://adamcathersides.github.io/hdspmixer-ng/control-room/dim-mono/), a
  [second pair of speakers](https://adamcathersides.github.io/hdspmixer-ng/control-room/monitors/) and
  [talkback](https://adamcathersides.github.io/hdspmixer-ng/control-room/talkback/).
- **Sessions:** eight [snapshots](https://adamcathersides.github.io/hdspmixer-ng/sessions/snapshots/), and
  [undo and redo](https://adamcathersides.github.io/hdspmixer-ng/sessions/undo/).
- **Card settings:** [clock source, sync, SPDIF and analog levels](https://adamcathersides.github.io/hdspmixer-ng/reference/card/)
  of HDSP cards.
- **Remote control:** [MIDI, OSC, a web browser](#remote-control), or the window on another computer.
- **Appearance:** six [themes](https://adamcathersides.github.io/hdspmixer-ng/themes/), a mini window and a tray icon.

A small [service](https://adamcathersides.github.io/hdspmixer-ng/reference/service/) keeps the mix while the window is
closed.

## Install

Packages are for x86-64. Download the one for your system, and run the command in the folder with the download.

| System | Download | Command |
|---|---|---|
| Debian 13, Ubuntu 26.04 | [.deb](https://github.com/adamcathersides/hdspmixer-ng/releases/latest/download/hdspmixer-ng_amd64.deb) | `sudo apt install ./hdspmixer-ng_amd64.deb` |
| Fedora 45 | [.rpm](https://github.com/adamcathersides/hdspmixer-ng/releases/latest/download/hdspmixer-ng.x86_64.rpm) | `sudo dnf install ./hdspmixer-ng.x86_64.rpm` |
| Arch | [.pkg.tar.zst](https://github.com/adamcathersides/hdspmixer-ng/releases/latest/download/hdspmixer-ng-x86_64.pkg.tar.zst) | `sudo pacman -U ./hdspmixer-ng-x86_64.pkg.tar.zst` |
| Ubuntu 24.04, Linux Mint 22, Debian 12 | [AppImage](https://github.com/adamcathersides/hdspmixer-ng/releases/latest/download/hdspmixer-ng-x86_64.AppImage) | `chmod +x hdspmixer-ng-x86_64.AppImage`, then open it |

Close the old `hdspmixer` before you start, because the two overwrite each other's levels. The
[install guide](https://adamcathersides.github.io/hdspmixer-ng/getting-started/install/) has more, and
[First setup](https://adamcathersides.github.io/hdspmixer-ng/getting-started/first-setup/) comes next.

> [!TIP]
> `hdspmixer-ng --sim` opens the mixer with a simulated card, to look around without RME hardware.

## Remote control

| With | What it does |
|---|---|
| [MIDI](https://adamcathersides.github.io/hdspmixer-ng/remote-control/midi/) | Assigns the knobs, faders and buttons of a controller to controls of the mixer |
| [OSC](https://adamcathersides.github.io/hdspmixer-ng/remote-control/osc/) | Works with apps such as TouchOSC and [Open Stage Control](https://adamcathersides.github.io/hdspmixer-ng/remote-control/open-stage-control/), and sends them the meters |
| [Web interface](https://adamcathersides.github.io/hdspmixer-ng/remote-control/web-interface/) | Shows the mixer in the browser of a phone, a tablet or a computer, with nothing to install |
| [Socket over SSH](https://adamcathersides.github.io/hdspmixer-ng/remote-control/socket-over-ssh/) | Opens the complete window on another Linux computer, over an encrypted connection |

All of them can be used at the same time.

> [!WARNING]
> OSC and the web interface are not encrypted. They are off until you enable them, and ask before they let a device in.
> Use them only on a network that you trust.

## Supported cards

| Card | Tested on a real card |
|---|---|
| HDSP 9652 | ✅ Yes, at 48 kHz |
| HDSP 9632 | ✅ Yes, [reported by a user](https://github.com/adamcathersides/hdspmixer-ng/issues/10) |
| HDSP Digiface, Multiface, RPM | Not yet |
| HDSPe MADI, MADIface | Not yet |
| HDSPe AES, AES32 | Not yet |
| HDSPe RayDAT | Not yet |
| HDSPe AIO | Not yet |
| HDSPe AIO Pro | Not yet. Needs the extra driver [`snd-hdspe`](https://github.com/Schroedingers-Cat/snd-hdspe) |

The cards marked "Not yet" have been tested in simulation only. HDSPe cards work with the driver that is part of Linux,
`snd-hdspm`, or with `snd-hdspe`, which has not been tried on a real card either.
[Supported cards](https://adamcathersides.github.io/hdspmixer-ng/getting-started/supported-cards/) and
[HDSPe drivers](https://adamcathersides.github.io/hdspmixer-ng/reference/hdspe-drivers/) have the details.

## Replacing the alsa-tools programs

| Program | With hdspmixer-ng |
|---|---|
| `hdspmixer` | Not needed. Do not run both |
| `hdspconf` | Not needed. Its settings are on the [**Card** page](https://adamcathersides.github.io/hdspmixer-ng/reference/card/), which like `hdspconf` supports HDSP cards only |
| `hdsploader` | Still needed for a Digiface, Multiface or RPM |

## Building from source

This needs Qt 6.6 or newer, a C++20 compiler, CMake, Ninja and the ALSA development files.

```sh
git clone https://github.com/adamcathersides/hdspmixer-ng.git
cd hdspmixer-ng
cmake -B build -G Ninja
cmake --build build
build/hdspmixer-ng --sim
```

[Build from source](https://adamcathersides.github.io/hdspmixer-ng/reference/build/) lists the packages to install, and
explains the tests and how to build a package.

## Testing and reporting issues

Reports from all cards are welcome, and most of all from those marked "Not yet".

- **Test your card:** the [built-in test](https://adamcathersides.github.io/hdspmixer-ng/getting-started/test-your-card/)
  checks the playback channels, outputs and levels in a few minutes, and writes a report to
  [send](https://github.com/adamcathersides/hdspmixer-ng/issues/new?template=card-test.yml).
- **Report how it works:** [open an issue](https://github.com/adamcathersides/hdspmixer-ng/issues/new) with your card and
  sample rate. What works is worth reporting, too.

## Licence

hdspmixer-ng is free software under the GPL-2.0-or-later, see [COPYING](COPYING). It is not affiliated with RME.

The fonts are Barlow Semi Condensed by the Barlow Project Authors, and Liberation Sans by Red Hat in the Classic theme.
Both are under the SIL Open Font License 1.1, see [OFL.txt](src/app/fonts/OFL.txt) and
[OFL-Liberation.txt](src/app/fonts/OFL-Liberation.txt).
