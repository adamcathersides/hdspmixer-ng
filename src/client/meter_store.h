// SPDX-License-Identifier: GPL-2.0-or-later
// The newest meter values, as they came from the service.
#pragma once

#include <QByteArrayView>
#include <QElapsedTimer>
#include <QObject>
#include <QTimer>

#include <cstdint>
#include <limits>
#include <span>
#include <vector>

namespace hdsp {

// Indexed like StripModel's meterIndex. An index without a channel reads as 0.
class MeterStore : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool anyOver READ anyOver NOTIFY anyOverChanged)
    // How many full-scale samples in a row, as the card counts them, are an over.
    Q_PROPERTY(int overSamples READ overSamples WRITE setOverSamples NOTIFY optionsChanged)
    // How long an over light stays on after the last one. 0: until cleared.
    Q_PROPERTY(int overHoldMs READ overHoldMs WRITE setOverHoldMs NOTIFY optionsChanged)
    // Whether heldPeak is the highest until cleared.
    Q_PROPERTY(bool holdPeaks READ holdPeaks WRITE setHoldPeaks NOTIFY optionsChanged)
public:
    explicit MeterStore(QObject *parent = nullptr);

    // Linear, 0..1.
    float peak(int index) const;
    float rms(int index) const;
    // False if rms is only the peak, for want of a measurement.
    bool hasRms(int index) const { return index < rmsCount_; }
    // The indices from this one on have none.
    void setRmsCount(int);
    float heldPeak(int index) const; // with holdPeaks, else the same as peak
    float loudest(int index) const; // the highest peak until cleared, whatever holdPeaks says
    bool over(int index) const;
    bool anyOver() const { return anyOver_; }

    int overSamples() const { return overSamples_; }
    void setOverSamples(int);
    int overHoldMs() const { return overHoldMs_; }
    void setOverHoldMs(int);
    bool holdPeaks() const { return holdPeaks_; }
    void setHoldPeaks(bool);

    Q_INVOKABLE void clearOvers();
    Q_INVOKABLE void clearHeld(); // peaks and overs

    // For how many channels frames are accepted. A new count clears everything.
    void setCount(int);
    // The levels are multiplied by gains, by index: 1 for those that it does not have. An
    // over is one of the channel itself, whatever its gain.
    void acceptFrame(QByteArrayView payload, std::span<const float> gains = {});
    // From here on, these are measured elsewhere: nothing of before stays, but for overs.
    void restart(const std::vector<int> &indices);
    void clear();

signals:
    void updated(); // once per frame, and when something was cleared
    void anyOverChanged();
    void heldCleared(); // before updated
    void optionsChanged();

private:
    void expireOvers();
    void notify();
    bool contains(int index) const { return index >= 0 && size_t(index) < peak_.size(); }

    std::vector<float> peak_, rms_, highest_, loudest_; // all equally long, up to overAt_
    std::vector<uint8_t> over_;               // the highest count of an over, or 0
    std::vector<qint64> overAt_;              // when the last one came
    std::vector<uint8_t> frameOver_; // only to avoid allocating per frame
    bool anyOver_ = false;
    int rmsCount_ = std::numeric_limits<int>::max();
    int overSamples_ = 1, overHoldMs_ = 0;
    bool holdPeaks_ = false;
    QElapsedTimer clock_;
    QTimer overTimer_; // until the next light goes out
};

} // namespace hdsp
