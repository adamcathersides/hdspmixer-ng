hdspmixer-ng is a mixer for RME HDSP and HDSPe cards: mixer and matrix views, a control room, snapshots, groups, undo, themes, and remote control over MIDI and OSC. Pictures and instructions are in the [documentation](https://adamcathersides.github.io/hdspmixer-ng/).

## New in 0.3.1

- **Bypassed mutes and solos look bypassed:** the switches at the top are now called **Mutes** and **Solos**. When they are off they say **Mutes bypassed** and **Solos bypassed**, and the lit **M** and **S** buttons of the strips lose most of their colour. The Classic theme keeps its names and colours. See [Mute, solo and link](https://adamcathersides.github.io/hdspmixer-ng/mixing/mute-solo-link/).
- **Easier to read:** a faint dB scale beside the faders, a line in the colour of the output on the arrow markers, and darker titles in the control room of the light themes.
- **Keyboard:** Tab goes through the controls of one strip and then on to the next row. The left and right arrows go to the other strips. See [Shortcuts](https://adamcathersides.github.io/hdspmixer-ng/reference/shortcuts/).
- **MIDI:** the line that shows where a waiting knob is moves as smoothly as a fader.
- **Downloads:** each package is there once, without a version in its name.

New in 0.3.0: [meters before or after the fader, and the AppImage](https://github.com/adamcathersides/hdspmixer-ng/releases/tag/v0.3.0).

New in 0.2.1: [fixes](https://github.com/adamcathersides/hdspmixer-ng/releases/tag/v0.2.1). **If you use Speaker B and have an older version, please update:** in two cases an output could suddenly get much louder.

New in 0.2.0: [per-strip outputs and view buttons](https://github.com/adamcathersides/hdspmixer-ng/releases/tag/v0.2.0).

If you come from 0.1.1 or older: the buttons of the mute groups now mute their channels, and all mute groups are off after the update.

To update, install the new package, run `hdspmixerd --stop`, and open the window again. For the AppImage, see [Install](https://adamcathersides.github.io/hdspmixer-ng/getting-started/install/).

## Before you start

**This is a test release: please keep your monitors low when you first try it.**

- **Tried on two cards only:** an HDSP 9652 at 48 kHz, and an HDSP 9632, which a user reports to work. All others are untested; see the [list of cards](https://adamcathersides.github.io/hdspmixer-ng/getting-started/supported-cards/).
- **Not tested on a card yet:** other sample rates, sleep and resume, and most of the control room, snapshots, groups and undo. They are tested with a simulated card.
- **The AppImage is new.** It has been tried in containers with a simulated card, but not on a real card or on Linux Mint itself. It has no **Start at login** switch; see [how to keep the service running](https://adamcathersides.github.io/hdspmixer-ng/reference/service/#keep-it-running).
- **MIDI is experimental.** It has been tried with one controller.
- **OSC is experimental.** It has not been tried with a real app yet. It has no password, so use it only on a network that you trust.
- **Close the old `hdspmixer` first.** The two overwrite each other's levels.
- **After a reboot the card is silent until the service runs.** Opening the window starts it, which has worked after a reboot on an HDSP 9652. The window also asks once whether to start it at login; that has not been tried on a real card yet.

## Install

Packages are for x86-64. Download the one for your system, then:

    sudo apt install ./hdspmixer-ng_amd64.deb          # Debian 13, Ubuntu 26.04
    sudo dnf install ./hdspmixer-ng.x86_64.rpm         # Fedora 45
    sudo pacman -U hdspmixer-ng-x86_64.pkg.tar.zst     # Arch
    chmod +x hdspmixer-ng-x86_64.AppImage              # Ubuntu 24.04, Linux Mint 22, Debian 12; then open it

Start **HDSPMixer-NG** from the menu, or `hdspmixer-ng --sim` to look around without touching a card.
