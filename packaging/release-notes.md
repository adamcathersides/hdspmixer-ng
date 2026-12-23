A test release: please keep your monitors low when you first try it.

- **Tried on one card only**, an HDSP 9652. All others are untested; see the table in the README.
- **MIDI is experimental.** It has been tried with one controller.
- **OSC is experimental.** It has not been tried with a real app yet. It has no password, so use it only on a network that you trust.
- **Not tested on a card yet:** sleep and resume, and other sample rates than 48 kHz.
- **Close the old `hdspmixer` first.** The two overwrite each other's levels.
- After a reboot the card is silent until the service runs. The window asks once whether to start it at login.

Packages are for x86-64: `.deb` for Debian 13 and Ubuntu 26.04, `.rpm` for Fedora, and one for Arch.
