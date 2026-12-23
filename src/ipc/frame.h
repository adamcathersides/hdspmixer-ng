// SPDX-License-Identifier: GPL-2.0-or-later
// Cuts the socket's byte stream into frames: a type byte, the payload's length
// as 32 bits little-endian, and the payload.
#pragma once

#include <QByteArray>
#include <QByteArrayView>

#include <optional>

namespace hdsp {

inline constexpr qsizetype kFrameHeaderSize = 5;
inline constexpr qsizetype kMaxPayload = 1024 * 1024;

enum class FrameType : quint8 { Json = 1, Meters = 2 };

struct Frame {
    quint8 type; // as received, so perhaps not a FrameType
    QByteArray payload;
};

// The payload must not be longer than kMaxPayload.
QByteArray encodeFrame(FrameType, QByteArrayView payload);

class FrameReader {
public:
    void append(QByteArrayView);
    // The next complete frame, if there is one.
    std::optional<Frame> next();
    // A frame was too long. Nothing after it can be read.
    bool failed() const { return failed_; }

private:
    QByteArray buffer_;
    qsizetype read_ = 0; // how much of the buffer is done
    bool failed_ = false;
};

} // namespace hdsp
