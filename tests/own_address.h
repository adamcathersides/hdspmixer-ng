// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QCoreApplication>
#include <QHostAddress>

namespace hdsp {

// An address of the loopback for this process alone: a port that is free there stays free,
// however many tests run at the same time.
inline QHostAddress ownAddress()
{
    return QHostAddress(0x7f400000u | (quint32(QCoreApplication::applicationPid()) & 0x3fffffu)); // 127.64.0.0/10
}

} // namespace hdsp
