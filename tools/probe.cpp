// SPDX-License-Identifier: GPL-2.0-or-later
// Prints what the first RME card is and does. Opens it read-only and never
// changes anything, so it is safe while the card is in use.
#include "card/alsa_card.h"

#include <QCoreApplication>
#include <QElapsedTimer>

#include <cstdio>

using namespace hdsp;

int main(int argc, char **argv)
{
    const QCoreApplication app(argc, argv);

    QString error;
    const auto card = AlsaCard::openFirst(&error, AlsaCard::Access::ReadOnly);
    if (!card) {
        std::fprintf(stderr, "%s\n", qPrintable(error));
        return 1;
    }

    static constexpr const char *kSpeeds[] = { "Single", "Double", "Quad" };
    std::printf("Card:     %s\n", qPrintable(card->displayName()));
    std::printf("Identity: %s\n", qPrintable(card->identity()));
    std::printf("Driver:   %s\n", card->driver() == CardDriver::SndHdspe ? "snd-hdspe" : "stock");
    std::printf("Speed:    %s\n", kSpeeds[int(card->speed())]);

    std::printf("\nSettings and states:\n");
    for (const CardControl &control : card->controls())
        std::printf("  %-28s %d  %s%s\n", qPrintable(control.name), control.index,
                    qPrintable(control.items.isEmpty() ? QString::number(control.value) : control.items[control.value]),
                    control.writable ? "" : "  (state)");

    const auto layout = layoutFor(card->type(), card->speed(), card->expansion(), card->driver());
    if (!layout) {
        std::fprintf(stderr, "The card has no such speed.\n");
        return 1;
    }

    int errors = 0, shown = 0;
    QElapsedTimer timer;
    timer.start();
    std::printf("\nGains above 0 (32768 = 0 dB):\n");
    const auto printGains = [&](const char *row, const std::vector<Channel> &sources, int offset) {
        for (const Channel &source : sources) {
            for (const Channel &output : layout->outputs) {
                const auto gain = card->readGain(source.hw + offset, output.hw);
                if (!gain)
                    ++errors;
                if (gain.value_or(0) == 0)
                    continue;
                ++shown;
                std::printf("  %-8s %-10s -> %-10s %5d\n", row, source.name.c_str(),
                            output.name.c_str(), *gain);
            }
        }
    };
    printGains("input", layout->inputs, 0);
    printGains("playback", layout->playbacks, layout->playbackOffset);
    std::printf("  %d gains, %d read errors, %.1f ms\n", shown, errors,
                double(timer.nsecsElapsed()) / 1e6);

    Meters meters;
    timer.start();
    if (!card->readMeters(*layout, meters)) {
        std::fprintf(stderr, "Cannot read the meters.\n");
        return 1;
    }
    std::printf("\nMeters above 0 (linear, read in %.1f ms):\n", double(timer.nsecsElapsed()) / 1e6);
    size_t at = 0;
    const auto printMeters = [&](const char *row, const std::vector<Channel> &channels) {
        for (const Channel &channel : channels) {
            if (meters.peak[at] > 0.0f || meters.rms[at] > 0.0f)
                std::printf("  %-8s %-10s peak %.6f  rms %.6f  over %d\n", row,
                            channel.name.c_str(), double(meters.peak[at]), double(meters.rms[at]),
                            meters.over[at]);
            ++at;
        }
    };
    printMeters("input", layout->inputs);
    printMeters("playback", layout->playbacks);
    printMeters("output", layout->outputs);
    return errors ? 1 : 0;
}
