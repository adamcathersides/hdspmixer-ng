// SPDX-License-Identifier: GPL-2.0-or-later
#include "ipc/frame.h"

#include <QtEndian>

namespace hdsp {

QByteArray encodeFrame(FrameType type, QByteArrayView payload)
{
    Q_ASSERT(payload.size() <= kMaxPayload);
    QByteArray frame(kFrameHeaderSize, Qt::Uninitialized);
    frame[0] = char(type);
    qToLittleEndian(quint32(payload.size()), frame.data() + 1);
    return frame.append(payload);
}

void FrameReader::append(QByteArrayView data)
{
    if (failed_)
        return;
    // Moves the rest of the buffer at most once per frame.
    if (read_ > 0) {
        buffer_.remove(0, read_);
        read_ = 0;
    }
    buffer_.append(data);
}

std::optional<Frame> FrameReader::next()
{
    const qsizetype available = buffer_.size() - read_;
    if (failed_ || available < kFrameHeaderSize)
        return std::nullopt;
    const char *header = buffer_.constData() + read_;
    const qsizetype length = qFromLittleEndian<quint32>(header + 1);
    if (length > kMaxPayload) {
        failed_ = true;
        buffer_.clear();
        read_ = 0;
        return std::nullopt;
    }
    if (available < kFrameHeaderSize + length)
        return std::nullopt;
    read_ += kFrameHeaderSize + length;
    return Frame{ quint8(header[0]), QByteArray(header + kFrameHeaderSize, length) };
}

} // namespace hdsp
