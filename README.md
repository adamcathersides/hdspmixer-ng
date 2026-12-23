# hdspmixer-ng

A mixer for RME HDSP sound cards on Linux. It does the job of `hdspmixer` from
alsa-tools with a modern window:

- a mixer view with inputs, playbacks and outputs, where neighbouring channels
  can be linked as a stereo pair,
- a matrix view of every source and every output,
- your own names for channels.

A small service, `hdspmixerd`, looks after the card in the background. The mix
stays, and is saved, whether the window is open or not.

This project is not affiliated with RME.

## State of the project

Early, but usable. It is developed with an HDSP 9652. The other cards that the
Linux drivers know (HDSP 9632, Digiface, Multiface, RPM, and the HDSPe MADI, AES,
RayDAT and AIO) are in the code but nobody has tried them yet.

Still to come: roles for main and phones outputs, snapshots, MIDI and OSC remote
control, packages.

## Build

You need Qt 6.6 or newer and a C++20 compiler, for example Debian 13 or
Ubuntu 25.04 and later. Ubuntu 24.04 has an older Qt.

    sudo apt install g++ cmake ninja-build libasound2-dev \
        qt6-base-dev qt6-declarative-dev qt6-wayland \
        qml6-module-qtquick qml6-module-qtquick-templates \
        qml6-module-qtquick-layouts qml6-module-qtqml-workerscript \
        qml6-module-qttest

    cmake -B build -G Ninja
    cmake --build build

The last package is for the tests only. They use a simulated card and leave a
real one alone:

    QT_QPA_PLATFORM=offscreen ctest --test-dir build --output-on-failure

## Run

    build/hdspmixer-ng

This starts the service if it does not run yet, and shows the mixer. The first
time, it takes over the levels that the card has, so nothing changes until you
move something. Later, it brings back your saved mix.

Close the old `hdspmixer` first. Both change the same levels, and the window
reminds you while both are running. If the old one has changed levels in the
meantime, the window says so; "Read from card" then shows them.

To look around without a card, or without touching yours:

    build/hdspmixer-ng --sim

To install it, with an entry in the menu:

    sudo cmake --install build
    systemctl --user daemon-reload

## The service

The service goes on when the window is closed. The card keeps its levels when the
service stops; you only cannot change them.

| | Installed | From the build directory |
|---|---|---|
| Start | by opening the window, or `systemctl --user start hdspmixerd` | by opening the window |
| Stop | `systemctl --user stop hdspmixerd` | `build/hdspmixerd --stop` |
| Start at every login | `systemctl --user enable hdspmixerd` | |
| Messages | `journalctl --user -u hdspmixerd` | `~/.local/state/hdspmixer-ng/hdspmixerd.log` |

`hdspmixerd --stop` stops the service for the real card, whoever started it. With
`--sim` it stops the one for the simulated card instead.

After an update, stop the service and open the window again.

## Where things are kept

| | |
|---|---|
| `~/.config/hdspmixer-ng/` | the mix and the names, one file per card; `window.ini` for the window |
| `~/.config/hdspmixer-ng-sim/` | the same for `--sim` |

`XDG_CONFIG_HOME` and `XDG_STATE_HOME` are respected.

## Licence

GPL-2.0-or-later, see [COPYING](COPYING).

The font is Barlow Semi Condensed by the Barlow Project Authors, under the SIL Open
Font License 1.1, see [OFL.txt](src/app/fonts/OFL.txt).
