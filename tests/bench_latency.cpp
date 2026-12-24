// SPDX-License-Identifier: GPL-2.0-or-later
// Measures the time until the card gets a gain, from a client's write to its socket and
// then from a MIDI message in a thread of its own, as the sequencer has it: 10,000 changes
// each at 1 kHz, with meters on. Fails if a 99th percentile is not under 5 ms. The fader
// that moves is in two groups with every other strip. The sequencer is not part of it.
#include "card/sim_card.h"
#include "core/control_value.h"
#include "core/gain.h"
#include "ipc/frame.h"
#include "ipc/messages.h"
#include "fake_ports.h"
#include "service/control_key.h"
#include "service/engine.h"
#include "service/midi_control.h"
#include "service/server.h"
#include "service/store.h"

#include <QCoreApplication>
#include <QFile>
#include <QTemporaryDir>
#include <QThread>

#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <functional>
#include <thread>
#include <vector>

using namespace hdsp;
using Clock = std::chrono::steady_clock;

namespace {

constexpr int kSets = 10'000;
constexpr double kLimitMs = 5.0;

constexpr int kFirstBend = 5000; // of the knob; it goes up by 1

// Each change asks for a higher gain than the one before, or the same, so a write tells
// which changes it answers.
struct TimedCard : SimCard {
    std::vector<std::atomic<Clock::rep>> sentAt = std::vector<std::atomic<Clock::rep>>(kSets);
    std::vector<int> wanted = std::vector<int>(kSets); // the gain of each
    std::vector<double> latencies; // in ms
    int answered = 0;

    bool writeGain(int src, int dst, int value) override
    {
        const Clock::rep now = Clock::now().time_since_epoch().count();
        // A write also answers the sets before it that it replaced.
        if (src == 0 && dst == 0)
            for (; answered < kSets && wanted[size_t(answered)] <= value; ++answered) {
                // One that changes nothing at the card is not written.
                if (answered > 0 && wanted[size_t(answered)] == wanted[size_t(answered - 1)])
                    continue;
                latencies.push_back(std::chrono::duration<double, std::milli>(
                                        Clock::duration(now - sentAt[size_t(answered)]))
                                        .count());
            }
        return SimCard::writeGain(src, dst, value);
    }
};

bool writeAll(int fd, const QByteArray &data)
{
    return ::send(fd, data.constData(), size_t(data.size()), MSG_NOSIGNAL) == data.size();
}

// Runs in its own thread. With play, that makes the changes and not the socket. Returns
// how many meter frames came, or -1.
int runClient(const QByteArray &path, TimedCard &card, const std::function<void(int)> &play)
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
        if (play)
            play(n);
        else
            ok = writeAll(fd, frame);
        drain();
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    ::close(fd);
    return ok ? meters : -1;
}

bool measure(QCoreApplication &app, bool byMidi)
{
    QTemporaryDir dir;
    const QString path = dir.filePath("bench.sock");
    TimedCard card;
    Store store(dir.path());
    Engine engine(card, store, [] { return false; });
    Server server;
    QString error;
    if (!server.listen(path, &error)) {
        std::fprintf(stderr, "%s\n", qPrintable(error));
        return false;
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

    const ParamId fader{ Kind::SendLevel, Row::Input, 0, 0 };
    const auto levelOf = [&](int n) {
        return byMidi ? valueAt(fader, midiPosition(fader, kFirstBend + n, 16383)) : (n + 1) / double(kHwUnity);
    };
    Mixer mixer = engine.mixer();
    for (int n = 0; n < kSets; ++n) {
        mixer.set(fader, levelOf(n));
        for (const GainWrite &g : mixer.gains())
            if (g.src == 0 && g.dst == 0)
                card.wanted[size_t(n)] = g.value;
    }

    const QString device = QStringLiteral("Knob box: MIDI 1");
    FakePorts ports;
    MidiControl midi(engine, ports,
                     { { { 1, { device, SourceType::PitchBend, 0, 0 }, controlKey(layout, fader) } } },
                     [](const MidiSetup &) { return true; });
    std::function<void(int)> play;
    if (byMidi) {
        engine.set(fader, valueAt(fader, (kFirstBend - 1) / 16383.0), 0);
        server.setMidi(midi);
        midi.start();
        const int port = ports.plug(device);
        QThread::msleep(600); // until it has settled
        play = [&ports, port, device](int n) {
            const auto send = [&](const MidiMessage &message) {
                const std::vector<MidiInput> inputs{ { port, device, message, steadyMs() } };
                QMetaObject::invokeMethod(&ports, [&ports, inputs] { emit ports.received(inputs); },
                                          Qt::QueuedConnection);
            };
            send({ MidiMessage::ControlChange, 0, 99, uint16_t(n & 127) }); // is for nothing
            send({ MidiMessage::PitchBend, 0, 0, uint16_t(kFirstBend + n) });
        };
    }
    QCoreApplication::processEvents(); // what this has written is no answer
    card.latencies.clear();
    card.answered = 0;

    int meters = -1;
    std::thread client([&, file = QFile::encodeName(path)] {
        meters = runClient(file, card, play);
        QMetaObject::invokeMethod(&app, &QCoreApplication::quit, Qt::QueuedConnection);
    });
    app.exec();
    client.join();

    std::vector<double> &sorted = card.latencies;
    if (meters <= 0 || card.answered != kSets) {
        std::fprintf(stderr, "Only %d of %d changes reached the card, with %d meter frames.\n",
                     card.answered, kSets, meters);
        return false;
    }
    std::sort(sorted.begin(), sorted.end());
    const double p99 = sorted[sorted.size() * 99 / 100];
    std::printf("%s: %zu changes, %d meter frames: p50 %.3f ms, p99 %.3f ms, max %.3f ms\n",
                byMidi ? "MIDI" : "Socket", sorted.size(), meters, sorted[sorted.size() / 2], p99,
                sorted.back());
    return p99 < kLimitMs;
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    const bool socket = measure(app, false);
    const bool midi = measure(app, true);
    return socket && midi ? 0 : 1;
}
