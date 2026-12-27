// SPDX-License-Identifier: GPL-2.0-or-later
#include "cardtest/alsa_tone.h"

#include <alsa/asoundlib.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

namespace hdsp {

int AlsaTone::open(int rate, QString *error)
{
    close();
    const QByteArray device = QByteArray("hw:") + QByteArray::number(index_) + ",0";
    int err = snd_pcm_open(&pcm_, device, SND_PCM_STREAM_PLAYBACK, SND_PCM_NONBLOCK);
    unsigned channels = 0;
    unsigned long period = 0;
    if (err >= 0)
        err = snd_pcm_nonblock(pcm_, 0);
    if (err >= 0)
        err = setUp(rate, channels, period);
    if (err < 0) {
        if (pcm_)
            snd_pcm_close(pcm_);
        pcm_ = nullptr;
        if (error)
            *error = err == -EBUSY ? QStringLiteral("Another program is using the card.")
                                   : QString::fromLocal8Bit(snd_strerror(err));
        return 0;
    }
    stop_ = failed_ = false;
    channel_ = -1;
    thread_ = std::thread(&AlsaTone::run, this, rate, channels, period);
    return int(channels);
}

int AlsaTone::setUp(int rate, unsigned &channels, unsigned long &period)
{
    snd_pcm_hw_params_t *hw;
    snd_pcm_hw_params_alloca(&hw);
    int err = snd_pcm_hw_params_any(pcm_, hw);
    // The only way in which these cards take samples
    if (err >= 0)
        err = snd_pcm_hw_params_set_access(pcm_, hw, SND_PCM_ACCESS_RW_NONINTERLEAVED);
    if (err >= 0)
        err = snd_pcm_hw_params_set_format(pcm_, hw, SND_PCM_FORMAT_S32);
    // Exactly this rate: it fails if the clock comes from outside with another one.
    if (err >= 0)
        err = snd_pcm_hw_params_set_rate(pcm_, hw, unsigned(rate), 0);
    if (err >= 0)
        err = snd_pcm_hw_params_get_channels_max(hw, &channels);
    if (err >= 0)
        err = snd_pcm_hw_params_set_channels(pcm_, hw, channels);
    period = 1024;
    if (err >= 0)
        err = snd_pcm_hw_params_set_period_size_near(pcm_, hw, &period, nullptr);
    if (err >= 0)
        err = snd_pcm_hw_params(pcm_, hw);
    return err;
}

void AlsaTone::run(int rate, unsigned channels, unsigned long period)
{
    const std::vector<int32_t> silence(period, 0);
    std::vector<int32_t> tone(period);
    std::vector<void *> rows(channels);
    const double step = 2.0 * std::numbers::pi * kToneHz / rate;
    double phase = 0.0;
    while (!stop_) {
        const int channel = channel_;
        const double top = std::clamp(amplitude_.load(), 0.0, 1.0) * 2147483392.0;
        for (int32_t &sample : tone) {
            sample = int32_t(std::lround(std::sin(phase) * top));
            phase = std::fmod(phase + step, 2.0 * std::numbers::pi);
        }
        for (unsigned c = 0; c < channels; ++c)
            rows[c] = const_cast<int32_t *>(int(c) == channel ? tone.data() : silence.data());
        const snd_pcm_sframes_t written = snd_pcm_writen(pcm_, rows.data(), period);
        // After a gap it goes on; anything else is the end.
        if (written < 0 && snd_pcm_recover(pcm_, int(written), 1) < 0) {
            failed_ = true;
            return;
        }
    }
}

void AlsaTone::play(int channel, double amplitude)
{
    amplitude_ = amplitude;
    channel_ = channel;
}

void AlsaTone::close()
{
    if (!pcm_)
        return;
    stop_ = true;
    thread_.join();
    snd_pcm_drop(pcm_);
    snd_pcm_close(pcm_);
    pcm_ = nullptr;
}

} // namespace hdsp
