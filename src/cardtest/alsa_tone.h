// SPDX-License-Identifier: GPL-2.0-or-later
// The tone on a real card. A thread of its own keeps the card supplied.
#pragma once

#include "cardtest/tone.h"

#include <atomic>
#include <thread>

struct _snd_pcm;

namespace hdsp {

class AlsaTone : public TestTone {
public:
    explicit AlsaTone(int cardIndex) : index_(cardIndex) { }
    ~AlsaTone() override { close(); }

    int open(int rate, QString *error) override;
    void play(int channel, double amplitude) override;
    bool playing() const override { return pcm_ && !failed_; }
    void close() override;

private:
    int setUp(int rate, unsigned &channels, unsigned long &period);
    void run(int rate, unsigned channels, unsigned long period);

    const int index_;
    _snd_pcm *pcm_ = nullptr;
    std::thread thread_;
    std::atomic<bool> stop_ = false, failed_ = false;
    std::atomic<int> channel_ = -1;
    std::atomic<double> amplitude_ = 0.0;
};

} // namespace hdsp
