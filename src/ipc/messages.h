// SPDX-License-Identifier: GPL-2.0-or-later
// What the service and its clients say to each other, as JSON and back. Unknown
// members of a message are ignored.
#pragma once

#include "core/layout.h"
#include "core/mixer.h"
#include "core/param.h"

#include <QByteArray>
#include <QByteArrayView>
#include <QString>
#include <QStringList>
#include <QStringView>

#include <cstdint>
#include <optional>
#include <span>
#include <variant>
#include <vector>

namespace hdsp {

inline constexpr int kProtocolVersion = 1;

QString defaultSocketPath(); // $XDG_RUNTIME_DIR/hdspmixer-ng.sock

QString cardTypeName(CardType);
QString speedName(Speed);
std::optional<CardType> cardTypeFromName(QStringView);
std::optional<Speed> speedFromName(QStringView);

// Channels are 0-based here and 1-based in the JSON.

// In both directions. From a client, an empty name restores the original; from
// the service, it is the name to show, never empty.
struct ChannelName {
    Row row;
    int ch;
    QString name;
};

// --- From a client

struct Hello {
    int version = kProtocolVersion;
};
struct SetParam {
    ParamId id;
    double value;
};
struct SetCell {
    Row row;
    int ch, outCh;
    double gain;
};
struct SubscribeMeters {
    bool on;
};
struct ReadCard { };

using Request = std::variant<Hello, SetParam, SetCell, ChannelName, SubscribeMeters, ReadCard>;

QByteArray buildRequest(const Request &); // values must be finite
std::optional<Request> parseRequest(const QByteArray &json, QString *error);

// --- From the service

struct CardInfo {
    CardType type;
    Speed speed; // the layout's
    Expansion expansion;
    QString name;
    bool present;
};
struct State {
    CardInfo card;
    Layout layout; // empty if the card has none at this speed
    std::vector<ChannelName> names; // only of renamed channels
    // Every control. Parsed ones are sorted by path; to restore a mixer from
    // them, set the links last.
    std::vector<Change> values;
    QStringList warnings;
};
struct Changed {
    std::vector<Change> changes;
};
struct Status {
    bool cardPresent;
    Speed speed; // may arrive just before the state with that speed's layout
    QStringList warnings;
};
struct Error {
    QString text;
};

using Event = std::variant<State, Changed, ChannelName, Status, Error>;

QByteArray buildEvent(const Event &);
// Fails also for a state whose channels are not those of our own layout.
std::optional<Event> parseEvent(const QByteArray &json);

// --- Meters, one entry per channel: inputs, playbacks, outputs

// The spans must be equally long.
QByteArray encodeMeters(std::span<const float> peak, std::span<const float> rms,
                        std::span<const uint8_t> over);
// Resizes the vectors. False if the payload's length is impossible.
bool decodeMeters(QByteArrayView payload, std::vector<float> &peak, std::vector<float> &rms,
                  std::vector<uint8_t> &over);

} // namespace hdsp
