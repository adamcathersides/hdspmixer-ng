hdspmixer-ng is a mixer for RME HDSP and HDSPe sound cards on Linux. It replaces `hdspmixer`, and `hdspconf` for HDSP cards. Pictures and instructions are in the [documentation](https://adamcathersides.github.io/hdspmixer-ng/).

- **Mixing:** mixer, matrix and meter views, a separate mix for each output, linked channels, groups, 8 snapshots, undo and redo.
- **Control room:** Main and Speaker B, dim, mono, talkback, and up to four headphone mixes.
- **Card settings:** clock source, sync, SPDIF and analog levels of HDSP cards.
- **Remote control:** MIDI controllers, OSC, a browser, and the window on another computer through a socket over SSH.
- **Themes**, a mini window and a system tray icon. A small service keeps the mix while the window is closed.

## New in 1.2.0

The [web interface](https://adamcathersides.github.io/hdspmixer-ng/remote-control/web-interface/) now does what the window does:

- **Strip menu:** rename, hide and link channels, assign groups, set Main, Speaker B, phones and the talkback mic.
- **Groups, dim and talk level, post-fader meters and per-strip outputs.**
- **MIDI Learn** for every control, and all MIDI settings.
- **Settings for the card, OSC and the web interface,** with the same warnings as in the window.
- **Themes, sizes and all meter options,** for each browser. The theme of the window stays the default.
- **The keys, the mouse wheel and typed levels** of the window.

**Security:** a browser that you have allowed can now change all settings, and allow other browsers. Under Settings, Web interface, remove those that should not.

Mixes, snapshots, settings and allowed browsers of 1.1.0 are kept. What was new in each older version is in the [list of releases](https://github.com/adamcathersides/hdspmixer-ng/releases).

**To update,** install the new package, run `hdspmixerd --stop`, and open the window again. The window and the service must be the same version, also on another computer. For the AppImage, see [Install](https://adamcathersides.github.io/hdspmixer-ng/getting-started/install/). If you come from 0.1.1 or older, all mute groups are off after the update.

## Before you start

**Please keep your monitors low when you first try it.**

- **Tried on two cards only:** an HDSP 9652 at 48 kHz, and an HDSP 9632, which a user reports to work. All other cards are untested; see the [list of cards](https://adamcathersides.github.io/hdspmixer-ng/getting-started/supported-cards/).
- **Tested with a simulated card only:** the web interface, the meters over OSC, sample rates other than 48 kHz, sleep and resume, the analog levels of cards, and most of the control room, snapshots, groups and undo.
- **MIDI and OSC are experimental.** MIDI has been tried with one controller, and OSC with Open Stage Control.
- **OSC and the web interface are not encrypted.** Use them only on a network that you trust.
- **System tray:** tested with a stand-in for the desktop's tray only. GNOME needs an extension for tray icons.
- **AppImage:** it has no **Start at login** switch; see [how to keep the service running](https://adamcathersides.github.io/hdspmixer-ng/reference/service/#keep-it-running).
- **Close the old `hdspmixer` first.** The two overwrite each other's levels.
- **After a reboot the card is silent until the service runs.** Opening the window starts it, and the window asks once whether to start it at login.

**Testers wanted.** `hdspmixerd --test-card` checks a card by itself, without cables. **Turn off your speakers and amplifiers first.** It writes a report that you can [send on GitHub](https://github.com/adamcathersides/hdspmixer-ng/issues/new?template=card-test.yml), also if all is right. See [Test your card](https://adamcathersides.github.io/hdspmixer-ng/getting-started/test-your-card/).

## Install

Packages are for x86-64. Download the one for your system, then:

    sudo apt install ./hdspmixer-ng_amd64.deb          # Debian 13, Ubuntu 26.04
    sudo dnf install ./hdspmixer-ng.x86_64.rpm         # Fedora 45
    sudo pacman -U hdspmixer-ng-x86_64.pkg.tar.zst     # Arch
    chmod +x hdspmixer-ng-x86_64.AppImage              # Ubuntu 24.04, Linux Mint 22, Debian 12; then open it

Start **HDSPMixer-NG** from the menu, or `hdspmixer-ng --sim` to look around without touching a card.
