// SPDX-License-Identifier: GPL-2.0-or-later
#include "midi/alsa_ports.h"

#include <QtTest>

using namespace hdsp;

class TestAlsaPorts : public QObject {
    Q_OBJECT
};

QTEST_GUILESS_MAIN(TestAlsaPorts)
#include "tst_alsa_ports.moc"
