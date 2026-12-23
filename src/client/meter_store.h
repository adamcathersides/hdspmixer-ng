// SPDX-License-Identifier: GPL-2.0-or-later
// The newest meter values, as they came from the service.
#pragma once

#include <QByteArrayView>
#include <QObject>

#include <cstdint>
#include <vector>

namespace hdsp {

// Indexed like StripModel's meterIndex. An index without a channel reads as 0.
class MeterStore : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool anyOver READ anyOver NOTIFY anyOverChanged)
public:
    using QObject::QObject;

    // Linear, 0..1.
    float peak(int index) const;
    float rms(int index) const;
    bool over(int index) const; // stays on until clearOvers
    bool anyOver() const { return anyOver_; }

    Q_INVOKABLE void clearOvers();

    // For how many channels frames are accepted. A new count clears everything.
    void setCount(int);
    void acceptFrame(QByteArrayView payload);
    void clear();

signals:
    void updated(); // once per frame, and when something was cleared
    void anyOverChanged();

private:
    void notify();
    bool contains(int index) const { return index >= 0 && size_t(index) < peak_.size(); }

    std::vector<float> peak_, rms_; // equally long, as is over_
    std::vector<uint8_t> over_;
    std::vector<uint8_t> frameOver_; // only to avoid allocating per frame
    bool anyOver_ = false;
};

} // namespace hdsp
