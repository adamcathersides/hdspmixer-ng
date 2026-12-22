# hdspmixer-ng

A new mixer app for RME HDSP sound cards on Linux.

This is in early development: there is no usable program yet. So far the
repository holds the design documents and the first piece of the core library,
the fader gain law.

## Prerequisites

    sudo apt install cmake ninja-build qt6-base-dev qt6-declarative-dev qml6-module-qttest

A C++20 compiler and Qt 6.6 or newer are required.

## Build and test

    cmake -B build -G Ninja
    cmake --build build
    QT_QPA_PLATFORM=offscreen ctest --test-dir build --output-on-failure

## Licence

GPL-2.0-or-later, see [COPYING](COPYING).
