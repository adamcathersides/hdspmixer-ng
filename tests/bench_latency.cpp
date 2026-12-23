// SPDX-License-Identifier: GPL-2.0-or-later
// Measures the time from a client's write to its socket until the card gets the
// gain: 10,000 changes at 1 kHz, with meters on. Fails if the 99th percentile
// is not under 5 ms. The fader that moves is in two groups with every other strip.
#include "card/sim_card.h"
#include "core/gain.h"
#include "ipc/frame.h"
#include "ipc/messages.h"
#include "service/engine.h"
#include "service/server.h"
#include "service/store.h"

#include <QCoreApplication>
#include <QFile>
#include <QTemporaryDir>

#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <thread>
#include <vector>

using namespace hdsp;
using Clock = std::chrono::steady_clock;

namespace {

constexpr int kSets = 10'000;
constexpr double kLimitMs = 5.0;

// Set number n asks for the hardware gain n + 1, so each write tells which set
// it belongs to.
struct TimedCard : SimCard {
    std::vector<std::atomic<Clock::rep>> sentAt = std::vector<std::atomic<Clock::rep>>(kSets);
    std::vector<double> latencies; // in ms

    bool writeGain(int src, int dst, int value) override
    {
        const Clock::rep now = Clock::now().time_since_epoch().count();
        // A write also answers the sets before it that it replaced.
        if (src == 0 && dst == 0)
            while (int(latencies.size()) < std::min(value, kSets))
                latencies.push_back(std::chrono::duration<double, std::milli>(
                                        Clock::duration(now - sentAt[latencies.size()]))
                                        .count());
        return SimCard::writeGain(src, dst, value);
    }
};

bool writeAll(int fd, const QByteArray &data)
{
    return ::send(fd, data.constData(), size_t(data.size()), MSG_NOSIGNAL) == data.size();
}

// Runs in its own thread. Returns how many meter frames came, or -1.
int runClient(const QByteArray &path, TimedCard &card)
{
    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    qstrncpy(address.sun_path, path.constData(), sizeof address.sun_path);
    if (::connect(fd, reinterpret_cast<sockaddr *>(&address), sizeof address) != 0)
        return -1;

    FrameReader reader;
    int meters = 0;
    qint64 g = -1; // the layout's number
    const auto drain = [&] {
        char data[65536];
        for (ssize_t n; (n = ::recv(fd, data, sizeof data, MSG_DONTWAIT)) > 0;)
            reader.append(QByteArrayView(data, n));
        while (const auto frame = reader.next())
            if (frame->type == quint8(FrameType::Meters))
                ++meters;
            else if (const auto event = parseEvent(frame->payload);
                     event && std::holds_alternative<State>(*event))
                g = std::get<State>(*event).g;
    };

    bool ok = writeAll(fd, encodeFrame(FrameType::Json, buildRequest(Hello{}))
                               + encodeFrame(FrameType::Json, buildRequest(SubscribeMeters{ true })));
    for (int i = 0; ok && g < 0 && i < 1000; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        drain();
    }
    Clock::time_point next = Clock::now() + std::chrono::milliseconds(200);
    for (int n = 0; ok && n < kSets; ++n) {
        const SetParam set{ { Kind::SendLevel, Row::Input, 0, 0 }, (n + 1) / double(kHwUnity) };
        const QByteArray frame = encodeFrame(FrameType::Json, buildRequest(set, { .g = g }));
        std::this_thread::sleep_until(next);
        next += std::chrono::milliseconds(1);
        card.sentAt[size_t(n)] = Clock::now().time_since_epoch().count();
        ok = writeAll(fd, frame);
        drain();
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    ::close(fd);
    return ok ? meters : -1;
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QTemporaryDir dir;
    const QString path = dir.filePath("bench.sock");
    TimedCard card;
    Store store(dir.path());
    Engine engine(card, store, [] { return false; });
    Server server;
    QString error;
    if (!server.listen(path, &error)) {
        std::fprintf(stderr, "%s\n", qPrintable(error));
        return 1;
    }
    engine.start();
    server.setEngine(engine, card);
    const Layout &layout = engine.mixer().layout();
    for (Row row : { Row::Input, Row::Playback, Row::Output }) {
        const auto &strips = row == Row::Input ? layout.inputs
            : row == Row::Playback             ? layout.playbacks
                                               : layout.outputs;
        for (int ch = 0; ch < int(strips.size()); ++ch) {
            // Strips that are off would stay there.
            if (row != Row::Output && !(row == Row::Input && ch == 0))
                engine.set({ Kind::SendLevel, row, ch, 0 }, 0.1, 0);
            for (int group : { 0, 1 })
                engine.setGroupMember(GroupKind::Fader, group, row, ch, true);
        }
    }

    int meters = -1;
    std::thread client([&, file = QFile::encodeName(path)] {
        meters = runClient(file, card);
        QMetaObject::invokeMethod(&app, &QCoreApplication::quit, Qt::QueuedConnection);
    });
    app.exec();
    client.join();

    std::vector<double> &sorted = card.latencies;
    if (meters <= 0 || int(sorted.size()) != kSets) {
        std::fprintf(stderr, "Only %zu of %d changes reached the card, with %d meter frames.\n",
                     sorted.size(), kSets, meters);
        return 1;
    }
    std::sort(sorted.begin(), sorted.end());
    const double p99 = sorted[kSets * 99 / 100];
    std::printf("%d changes, %d meter frames: p50 %.3f ms, p99 %.3f ms, max %.3f ms\n", kSets,
                meters, sorted[kSets / 2], p99, sorted.back());
    return p99 < kLimitMs ? 0 : 1;
}
