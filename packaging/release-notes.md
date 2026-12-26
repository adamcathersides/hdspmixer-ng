hdspmixer-ng is a mixer for RME HDSP and HDSPe cards: mixer and matrix views, a control room, snapshots, groups, undo, themes, and remote control over MIDI and OSC. Pictures and instructions are in the [documentation](https://adamcathersides.github.io/hdspmixer-ng/).

## New in 0.1.4

- **Channels that play to another output:** when a fader is off in the mix that you are looking at, but its channel plays to another output, the strip now says so, for example **→ ADAT 1+2**. Click that to show the mix it plays in. On a narrow strip there is only the arrow; point at it for the names.
- **Coming from the old `hdspmixer`?** The faders show what goes to the output that is selected at the bottom, so select the output first. The [documentation](https://adamcathersides.github.io/hdspmixer-ng/mixer.html#mixes) now explains this.
- **Icon:** on KDE with the Papirus icons, the app had the icon of the old `hdspmixer`. It now has its own.
- **Downloads:** each package is also there without the version in its name, for links that always give the latest.

If you come from 0.1.1 or older: the buttons of the mute groups now mute their channels, and all mute groups are off after the update.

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
