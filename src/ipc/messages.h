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

inline constexpr int kProtocolVersion = 2;
// Up to here every integer is exact in JSON.
inline constexpr qint64 kMaxNumber = (qint64(1) << 53) - 1;

// $XDG_RUNTIME_DIR/hdspmixer-ng.sock, or hdspmixer-ng-sim.sock
QString defaultSocketPath(bool simulated = false);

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

// In characters, not UTF-16 units.
inline constexpr int kMaxNameLength = 64;
// The name as the service stores it: on one line, trimmed, and not too long.
QString cleanName(QString, int maxLength = kMaxNameLength);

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
// Takes an edit back: the send gets the level and pan it had, and so does that of
// a linked partner, in one step and with nothing mirrored. partnerPan is there if
// the strips were linked then; if that has changed the service leaves both alone.
// It answers with the values of all strips that this is about.
// {"t":"restore","row":"input","ch":5,"pair":1,"level":1,"pan":0.2,"partnerPan":0.2,"n":8,"g":1}
struct RestoreSend {
    Row row;
    int ch, pair;
    SendState state;
};
struct SubscribeMeters {
    bool on;
};
struct ReadCard { };

using Request = std::variant<Hello, SetParam, SetCell, RestoreSend, ChannelName, SubscribeMeters,
                             ReadCard>;

// A client may number the requests that change something (set, cell,
// restore, name, readCard), counting up from 1. The service's changed, name and
// state messages carry an "ack": the highest number it has processed from that
// client, or 0. So a value for a control that the client has set in a request with
// a higher number is out of date, and to be ignored.
//
// They must also carry the "g" of the state that they are based on. It counts the
// layouts: at another sample rate the same path is another channel. A request with
// another g than the service's present one is acknowledged and otherwise ignored;
// the state with the new layout is on its way then.
struct Numbers {
    qint64 n = 0; // 0 for none
    qint64 g = 0;
};

// Values must be finite. g is left out of requests that change nothing.
QByteArray buildRequest(const Request &, Numbers = {});
// Sets n even if the rest of the message is wrong, to 0 if it has none.
std::optional<Request> parseRequest(const QByteArray &json, Numbers *, QString *error);

// --- From the service

struct CardInfo {
    std::optional<CardType> type; // none until a card was found
    Speed speed; // the layout's; this and the expansion need a type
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
    qint64 g = 0; // differs from the last state's if the layout does; see Numbers
};
struct Changed {
    std::vector<Change> changes;
};
struct Status {
    bool cardPresent;
    std::optional<Speed> speed; // may arrive just before the state with that speed's layout
    QStringList warnings;
};
struct Error {
    QString text;
    // Of the protocol that the service speaks, if it refuses the client's.
    std::optional<int> version = {};
};

using Event = std::variant<State, Changed, ChannelName, Status, Error>;

QByteArray buildEvent(const Event &, qint64 ack = 0);
// Fails also for a state whose channels are not those of our own layout.
// ack is set to 0 for events that carry none.
std::optional<Event> parseEvent(const QByteArray &json, qint64 *ack = nullptr);

// --- Meters, one entry per channel: inputs, playbacks, outputs

// The spans must be equally long.
QByteArray encodeMeters(std::span<const float> peak, std::span<const float> rms,
                        std::span<const uint8_t> over);
// Resizes the vectors. False if the payload's length is impossible.
bool decodeMeters(QByteArrayView payload, std::vector<float> &peak, std::vector<float> &rms,
                  std::vector<uint8_t> &over);

} // namespace hdsp
