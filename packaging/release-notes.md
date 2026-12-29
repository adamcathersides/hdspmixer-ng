hdspmixer-ng is a mixer for RME HDSP and HDSPe cards: mixer, matrix and meter views, a control room, snapshots, groups, undo, themes, and remote control over MIDI and OSC. Pictures and instructions are in the [documentation](https://adamcathersides.github.io/hdspmixer-ng/).

## New in 0.5.0

- **Card settings:** the **Card** page sets the clock source, SPDIF and analog levels of HDSP cards, and shows the sync of each input. **`hdspconf` is no longer needed.** HDSPe cards are not supported there yet. See [Card settings](https://adamcathersides.github.io/hdspmixer-ng/reference/card/).
- **Size of the window:** scale the mixer to the window (`Z`), zoom (`Ctrl` `+` and `-`), and fullscreen (`F11`). The fixed size stays the default.
- **Hide channels** that you do not use: right-click a strip and click **Hide**. They still play.
- **Meters:** a view with large meters and names only (`V`).
- **Mini window:** only the control room, the level of Main and the snapshots (`N`).

How to use the last four: [The window](https://adamcathersides.github.io/hdspmixer-ng/mixing/window/) and [Meters](https://adamcathersides.github.io/hdspmixer-ng/mixing/meters/#large-meters).

New in 0.4.0: [the card test](https://github.com/adamcathersides/hdspmixer-ng/releases/tag/v0.4.0). `hdspmixerd --test-card` checks a real card by itself, without cables. **Turn off your speakers and amplifiers first.** See [Test your card](https://adamcathersides.github.io/hdspmixer-ng/getting-started/test-your-card/).

**Testers wanted:** most cards have not been tried yet. The test writes a report that you can [send on GitHub](https://github.com/adamcathersides/hdspmixer-ng/issues/new?template=card-test.yml), also if all is right. Reports from normal use are just as welcome.

New in 0.3.1: [clearer mutes and solos, and easier keyboard use](https://github.com/adamcathersides/hdspmixer-ng/releases/tag/v0.3.1).

New in 0.3.0: [meters before or after the fader, and the AppImage](https://github.com/adamcathersides/hdspmixer-ng/releases/tag/v0.3.0).

New in 0.2.1: [fixes](https://github.com/adamcathersides/hdspmixer-ng/releases/tag/v0.2.1). **If you use Speaker B and have an older version, please update:** in two cases an output could suddenly get much louder.

New in 0.2.0: [per-strip outputs and view buttons](https://github.com/adamcathersides/hdspmixer-ng/releases/tag/v0.2.0).

If you come from 0.1.1 or older: the buttons of the mute groups now mute their channels, and all mute groups are off after the update.

To update, install the new package, run `hdspmixerd --stop`, and open the window again. For the AppImage, see [Install](https://adamcathersides.github.io/hdspmixer-ng/getting-started/install/).

## Before you start

**This is a test release: please keep your monitors low when you first try it.**

- **Tried on two cards only:** an HDSP 9652 at 48 kHz, and an HDSP 9632, which a user reports to work. The card test has passed on the HDSP 9652 at 48 kHz, and has not been tried at other sample rates. All other cards are untested; see the [list of cards](https://adamcathersides.github.io/hdspmixer-ng/getting-started/supported-cards/).
- **Card settings:** tried on an HDSP 9652 only: clock source, clock at 44.1 and 48 kHz, and SPDIF input. The analog levels of other cards have not been tried on a card yet.
- **Not tested on a card yet:** the new views and window sizes, other sample rates, sleep and resume, and most of the control room, snapshots, groups and undo. They are tested with a simulated card.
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
