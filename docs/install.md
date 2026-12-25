---
layout: default
title: Install and run
description: Packages, first start, start at login, and building from source
---

# Install and run

## Packages

These links always give the latest version, for x86-64:

| System | Package |
|---|---|
| Debian 13, Ubuntu 26.04 | [hdspmixer-ng_amd64.deb](https://github.com/adamcathersides/hdspmixer-ng/releases/latest/download/hdspmixer-ng_amd64.deb) |
| Fedora 45 | [hdspmixer-ng.x86_64.rpm](https://github.com/adamcathersides/hdspmixer-ng/releases/latest/download/hdspmixer-ng.x86_64.rpm) |
| Arch | [hdspmixer-ng-x86_64.pkg.tar.zst](https://github.com/adamcathersides/hdspmixer-ng/releases/latest/download/hdspmixer-ng-x86_64.pkg.tar.zst) |

Or download and install it in a terminal. On Debian and Ubuntu:

    wget -O hdspmixer-ng_amd64.deb https://github.com/adamcathersides/hdspmixer-ng/releases/latest/download/hdspmixer-ng_amd64.deb
    sudo apt install ./hdspmixer-ng_amd64.deb

On Fedora:

    wget -O hdspmixer-ng.x86_64.rpm https://github.com/adamcathersides/hdspmixer-ng/releases/latest/download/hdspmixer-ng.x86_64.rpm
    sudo dnf install ./hdspmixer-ng.x86_64.rpm

On Arch:

    wget -O hdspmixer-ng-x86_64.pkg.tar.zst https://github.com/adamcathersides/hdspmixer-ng/releases/latest/download/hdspmixer-ng-x86_64.pkg.tar.zst
    sudo pacman -U hdspmixer-ng-x86_64.pkg.tar.zst

Older versions, and what is new, are on the
[releases page](https://github.com/adamcathersides/hdspmixer-ng/releases). Or
[build from source](#build-from-source).

Ubuntu 24.04 is too old: it has Qt 6.4, and 6.6 is needed.

A package starts nothing by itself. See [packaging/README.md](https://github.com/adamcathersides/hdspmixer-ng/blob/main/packaging/README.md).

**After an update, stop the service once** (`hdspmixerd --stop`), then open the window
again.

## Run

Start `hdspmixer-ng` from the menu or a terminal. It starts the service if that does
not run yet, and shows the mixer. The first time, it takes over and saves the levels
that the card has, so nothing changes until you move something. Later, it brings back
your saved mix.

To look around without a card, or without touching yours:

    hdspmixer-ng --sim

## Start at login

**After a reboot the card is silent** until the service runs and brings back your mix.

Where systemd is available, the window asks once whether to start the mixer at login.
You can change that in the settings, or with `systemctl --user enable --now hdspmixerd`.
Before you remove a package, undo it with `disable --now` in place of `enable --now`.

systemd is not needed. Without it the window starts the service, which goes on when the
window closes. To have it at login, add `hdspmixerd` to your desktop's autostart or
another service manager. With autostart, nothing restarts it after a crash; an open
window offers to start it again.

## Together with the old hdspmixer

Close the old `hdspmixer` first, and make sure that nothing starts it at login. It
resets all levels when it starts, and the two programs overwrite each other's levels.

If the service was started while the old mixer was running, or the old mixer has changed
levels since, **restart the service after closing the old one**. That brings your saved
mix back. Do it before you change a level or the sample rate, or the old mixer's levels
can be saved as your mix.

    systemctl --user restart hdspmixerd     # without systemd: hdspmixerd --stop, then open the window

## Build from source

You need Qt 6.6 or newer and a C++20 compiler, for example Debian 13 or Ubuntu 25.04
and later. On Debian and Ubuntu:

    sudo apt install g++ cmake ninja-build libasound2-dev \
        qt6-base-dev qt6-declarative-dev qt6-wayland \
        qml6-module-qtquick qml6-module-qtquick-templates \
        qml6-module-qtquick-layouts qml6-module-qtqml-workerscript \
        qml6-module-qttest

    cmake -B build -G Ninja
    cmake --build build

The last package is only for the tests, which use a simulated card:

    QT_QPA_PLATFORM=offscreen ctest --test-dir build -j8 --output-on-failure

Run `build/hdspmixer-ng`, or install, with a menu entry:

    sudo cmake --install build
    systemctl --user daemon-reload      # with systemd

From the build directory, stop the service with `build/hdspmixerd --stop`.
