hdspmixer-ng is a mixer for RME HDSP and HDSPe cards: mixer and matrix views, a control room, snapshots, groups, undo, themes, and remote control over MIDI and OSC. Pictures and instructions are in the [documentation](https://adamcathersides.github.io/hdspmixer-ng/).

## New in 0.2.1

Fixes only. **If you use Speaker B, please update:** in two cases an output could suddenly get much louder.

- **Recalling a snapshot** could set the outputs of Speaker B to an old, higher level, which was heard at the next switch to Speaker B. A recall now leaves the level of Speaker B alone.
- **Moving or removing Main while Speaker B was on** made the previous Main output play at once, at its full level. It now stays silent, with its fader at off, until you raise it.

Also fixed:

- **Matrix:** a level that was being typed went to both channels if they were linked meanwhile.
- **Keyboard:** holding `Enter` clicked a button again and again, and a hidden output button still reacted to keys.
- **Mouse wheel:** one turn of the wheel could go on to another channel or another mix.
- **Per-strip outputs:** a strip could start on Speaker B, where it is not heard, and the ticks in the menu did not follow changes.
- **Two windows:** closing one could undo settings that were changed in the other.
- **OSC:** commands were ignored for a while if an app sent each one from a new port, "talkback off" was ignored from another port, and the mixer could stop listening after a network adapter was reconnected.
- **Damaged files:** a second damaged file no longer replaces the copy of the first.

The [documentation](https://adamcathersides.github.io/hdspmixer-ng/) is new, with shorter pages, more pictures and short clips.

New in 0.2.0: [per-strip outputs and view buttons](https://github.com/adamcathersides/hdspmixer-ng/releases/tag/v0.2.0).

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
