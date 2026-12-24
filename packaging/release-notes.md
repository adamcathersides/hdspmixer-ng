hdspmixer-ng is a mixer for RME HDSP and HDSPe cards: mixer and matrix views, a control room, snapshots, groups, undo, themes, and remote control over MIDI and OSC. Pictures and instructions are in the [documentation](https://adamcathersides.github.io/hdspmixer-ng/).

## New in 0.1.2

- **Help:** press `F1`, or the **?** button, for the keys, some first steps, the version, and links to the documentation.
- **Mute groups:** the group's button in the panel now mutes and unmutes its channels, and each channel's own **M** mutes only that channel. All mute groups are off after the update. A MIDI or OSC control for a mute group now mutes it, too.
- **MIDI:** the kinds of knob are now called absolute and relative.
- **Settings:** many more have a tip that says what they do. Point at one to see it.
- **Faders:** you can switch off in the settings that a double-click sets 0 dB.

To update, install the new package, run `hdspmixerd --stop`, and open the window again.

## Before you start

**This is a test release: please keep your monitors low when you first try it.**

- **Tried on one card only**, an HDSP 9652 at 48 kHz. All others are untested; see the [list of cards](https://adamcathersides.github.io/hdspmixer-ng/cards.html).
- **Not tested on a card yet:** other sample rates, sleep and resume, and most of the control room, snapshots, groups and undo. They are tested with a simulated card.
- **MIDI is experimental.** It has been tried with one controller.
- **OSC is experimental.** It has not been tried with a real app yet. It has no password, so use it only on a network that you trust.
- **Close the old `hdspmixer` first.** The two overwrite each other's levels.
- **After a reboot the card is silent until the service runs.** Opening the window starts it, which has worked after a reboot on an HDSP 9652. The window also asks once whether to start it at login; that has not been tried on a real card yet.

## Install

Packages are for x86-64. Download the one for your system, then:

    sudo apt install ./hdspmixer-ng_*.deb              # Debian 13, Ubuntu 26.04
    sudo dnf install ./hdspmixer-ng-*.rpm              # Fedora 45
    sudo pacman -U hdspmixer-ng-*.pkg.tar.zst          # Arch

Start **HDSPMixer-NG** from the menu, or `hdspmixer-ng --sim` to look around without touching a card.
