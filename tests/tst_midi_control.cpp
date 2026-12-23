// SPDX-License-Identifier: GPL-2.0-or-later
#include "fake_ports.h"
#include "service/midi_control.h"

#include <QtTest>

using namespace hdsp;

class TestMidiControl : public QObject {
    Q_OBJECT
};

QTEST_GUILESS_MAIN(TestMidiControl)
#include "tst_midi_control.moc"
