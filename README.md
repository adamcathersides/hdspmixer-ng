# hdspmixer-ng

A modern mixer for RME HDSP and HDSPe sound cards on Linux, in place of `hdspmixer` from
alsa-tools. It has mixer and matrix views, a control room, snapshots, groups, undo,
themes, and remote control over MIDI and OSC.

**[Documentation](https://adamcathersides.github.io/hdspmixer-ng/)** ·
**[Install](https://adamcathersides.github.io/hdspmixer-ng/install.html)** ·
**[Supported cards](https://adamcathersides.github.io/hdspmixer-ng/cards.html)** ·
[All releases](https://github.com/adamcathersides/hdspmixer-ng/releases)

## Download the latest version

[![Latest release](https://img.shields.io/github/v/release/adamcathersides/hdspmixer-ng?label=latest)](https://github.com/adamcathersides/hdspmixer-ng/releases/latest)

| System | Package (x86-64) |
|---|---|
| Debian 13, Ubuntu 26.04 | [hdspmixer-ng_amd64.deb](https://github.com/adamcathersides/hdspmixer-ng/releases/latest/download/hdspmixer-ng_amd64.deb) |
| Fedora 45 | [hdspmixer-ng.x86_64.rpm](https://github.com/adamcathersides/hdspmixer-ng/releases/latest/download/hdspmixer-ng.x86_64.rpm) |
| Arch | [hdspmixer-ng-x86_64.pkg.tar.zst](https://github.com/adamcathersides/hdspmixer-ng/releases/latest/download/hdspmixer-ng-x86_64.pkg.tar.zst) |
| Ubuntu 24.04, Linux Mint 22, Debian 12 | [hdspmixer-ng-x86_64.AppImage](https://github.com/adamcathersides/hdspmixer-ng/releases/latest/download/hdspmixer-ng-x86_64.AppImage), with its own Qt |

Then follow the [install instructions](https://adamcathersides.github.io/hdspmixer-ng/install.html).

![The mixer: inputs, playbacks and outputs, with the control room at the right](docs/images/mixer.png)

![The routing matrix](docs/images/matrix.png)

![The settings page beside the mixer, with some MIDI mappings](docs/images/midi-settings.png)

![The mixer in the light theme](docs/images/light.png)

This is an early test release, tried on two cards so far, an HDSP 9652 and an HDSP 9632.
Keep your monitors low when you first try it. The project is not affiliated with RME.

## Licence

GPL-2.0-or-later, see [COPYING](COPYING).

The font is Barlow Semi Condensed by the Barlow Project Authors, under the SIL Open
Font License 1.1, see [OFL.txt](src/app/fonts/OFL.txt). The Classic theme uses Liberation
Sans by Red Hat, under the same license, see [OFL-Liberation.txt](src/app/fonts/OFL-Liberation.txt).
