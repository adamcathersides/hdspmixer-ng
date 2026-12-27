// SPDX-License-Identifier: GPL-2.0-or-later
// hdspmixerd --test-card: asks, tests the card, and writes a report to send.
#pragma once

#include <QString>
#include <QStringList>

namespace hdsp {

// What the driver says about the card, from its folder in /proc/asound. No serial numbers.
QStringList driverStatus(const QString &dir);

// 0 if all is right. The file descriptor becomes readable when the test has to end.
int runCardTest(bool simulated, bool otherRates, int stopFd, const QString &version);

} // namespace hdsp
