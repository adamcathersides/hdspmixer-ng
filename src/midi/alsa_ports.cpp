// SPDX-License-Identifier: GPL-2.0-or-later
#include "midi/alsa_ports.h"

#include <utility>

namespace hdsp {

AlsaPorts::AlsaPorts(QString clientName, std::function<bool(const QString &)> seen, int retryMs)
    : clientName_(std::move(clientName)), seen_(std::move(seen)), retryMs_(retryMs)
{
}

AlsaPorts::~AlsaPorts() = default;

void AlsaPorts::start() { }

void AlsaPorts::setWanted(const QStringList &, bool) { }

void AlsaPorts::send(const QString &, const std::vector<MidiMessage> &) { }

} // namespace hdsp
