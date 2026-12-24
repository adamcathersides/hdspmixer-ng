// SPDX-License-Identifier: GPL-2.0-or-later
// Ends a running service, of whatever version.
#pragma once

#include <QString>

namespace hdsp {

// Asks the service that listens on the socket to end, and waits until it has.
// True if there is none afterwards; the message says what happened.
bool stopService(const QString &socketPath, QString *message);

} // namespace hdsp
