// SPDX-License-Identifier: GPL-2.0-or-later
// SAFETY: the tests of PortWorker need no sequencer. The one of AlsaPorts makes its
// own clients and connects only those, but others see them come and go, so it only
// runs with HDSP_NEED_SEQ=1. In place of the system's announcements it has its own.
#include "midi/alsa_ports.h"
#include "midi/port_worker.h"

#include <QtTest>

#include <alsa/asoundlib.h>

#include <array>
#include <deque>
#include <map>
#include <set>

using namespace hdsp;

namespace {

constexpr SeqAddress kSelf{ 128, 0 };

MidiMessage cc(int number, int value)
{
    return { MidiMessage::ControlChange, 0, uint8_t(number), uint16_t(value) };
}

struct FakeSequencer : Sequencer {
    QString problem;
    bool lost = false, broken = false, full = false, refuses = false;
    std::map<SeqAddress, SeqPort> there;
    std::set<std::pair<SeqAddress, SeqAddress>> connections;
    std::deque<SeqEvent> events;
    std::vector<std::pair<SeqAddress, MidiMessage>> sent;
    int scans = 0;

    QString open() override { return problem; }
    void close() override { broken = false; }
    int fd() const override { return -1; }
    SeqAddress self() const override { return kSelf; }
    std::vector<SeqPort> ports() override
    {
        ++scans;
        std::vector<SeqPort> result;
        for (const auto &[address, port] : there)
            result.push_back(port);
        return result;
    }
    Read read(SeqEvent &event) override
    {
        if (broken)
            return Read::Failed;
        if (std::exchange(lost, false))
            return Read::Lost;
        if (events.empty())
            return Read::Empty;
        event = events.front();
        events.pop_front();
        return Read::Got;
    }
    bool connect(SeqAddress from, SeqAddress to) override
    {
        if (refuses)
            return false;
        if (connections.insert({ from, to }).second)
            events.push_back({ SeqEvent::Subscribed, from, to });
        return true;
    }
    void disconnect(SeqAddress from, SeqAddress to) override
    {
        if (connections.erase({ from, to }))
            events.push_back({ SeqEvent::Unsubscribed, from, to });
    }
    bool isConnected(SeqAddress from, SeqAddress to) override
    {
        return connections.contains({ from, to });
    }
    Sent send(SeqAddress to, const MidiMessage &message) override
    {
        if (full)
            return Sent::Full;
        sent.push_back({ to, message });
        return Sent::Ok;
    }

    // What others do
    void plug(SeqAddress address, const QString &client, const QString &port = "MIDI 1",
              bool input = true, bool output = true)
    {
        there[address] = { address, client, port, input, output };
        events.push_back({ SeqEvent::PortsChanged });
    }
    void unplug(SeqAddress address)
    {
        there.erase(address);
        std::erase_if(connections,
                      [&](const auto &c) { return c.first == address || c.second == address; });
        events.push_back({ SeqEvent::PortExit, address });
        events.push_back({ SeqEvent::ClientExit, address });
    }
    void play(SeqAddress from, const MidiMessage &message)
    {
        events.push_back({ SeqEvent::Message, from, kSelf, message });
    }
};

struct Rig {
    FakeSequencer *seq = new FakeSequencer;
    PortWorker worker;
    std::vector<MidiDevice> devices;
    std::vector<MidiInput> inputs;
    QStringList log; // "7=100", "gone 1", "lost"
    QStringList problems;
    int batches = 0;
    bool takes = true;

    Rig()
        : worker(std::unique_ptr<Sequencer>(seq), "me",
                 [](const QString &client) { return client != "Hidden"; }, 20)
    {
        QObject::connect(&worker, &PortWorker::devicesChanged,
                         [this](const auto &list) { devices = list; });
        QObject::connect(&worker, &PortWorker::received, [this](const auto &list) {
            ++batches;
            for (const MidiInput &input : list) {
                inputs.push_back(input);
                log << QString("%1=%2").arg(input.message.number).arg(input.message.value);
            }
            if (takes)
                worker.taken();
        });
        QObject::connect(&worker, &PortWorker::gone,
                         [this](int port) { log << QString("gone %1").arg(port); });
        QObject::connect(&worker, &PortWorker::lostMessages, [this] { log << "lost"; });
        QObject::connect(&worker, &PortWorker::problemChanged,
                         [this](const QString &problem) { problems << problem; });
    }
    void read()
    {
        do
            worker.read();
        while (!seq->events.empty());
    }
    bool hears(SeqAddress address) const { return seq->connections.contains({ address, kSelf }); }
    std::map<int, int> latest() const // of each knob
    {
        std::map<int, int> result;
        for (const MidiInput &input : inputs)
            result[input.message.number] = input.message.value;
        return result;
    }
    QStringList takeLog() { return std::exchange(log, {}); }
};

} // namespace

class TestAlsaPorts : public QObject {
    Q_OBJECT
private slots:
    void names()
    {
        QCOMPARE(deviceName("Knob box", "MIDI 1"), QString("Knob box: MIDI 1"));
        QCOMPARE(deviceName("Knob box", "Knob box MIDI 1"), QString("Knob box MIDI 1"));
    }

    void onlyWantedDevices()
    {
        Rig rig;
        rig.seq->plug({ 0, 1 }, "System", "Announce");
        rig.seq->plug({ 14, 0 }, "Midi Through", "Midi Through Port-0");
        rig.seq->plug(kSelf, "me", "control");
        rig.seq->plug({ 129, 0 }, "me", "control"); // another one of us
        rig.seq->plug({ 130, 0 }, "Hidden");
        rig.seq->plug({ 20, 0 }, "A");
        rig.seq->plug({ 21, 0 }, "B");
        rig.seq->plug({ 22, 0 }, "Lights", "in", false, true);
        rig.seq->plug({ 23, 0 }, "Private", "p", false, false);
        rig.worker.setWanted({ "A: MIDI 1" }, false);
        rig.worker.start();
        rig.read();
        QCOMPARE(rig.devices, (std::vector<MidiDevice>{ { 1, "A: MIDI 1", true, true },
                                                        { 2, "B: MIDI 1", true, true },
                                                        { 3, "Lights: in", false, true } }));
        const std::pair a(SeqAddress{ 20, 0 }, kSelf), b(SeqAddress{ 21, 0 }, kSelf);
        QCOMPARE(rig.seq->connections, (std::set{ a }));
        rig.worker.setWanted({ "A: MIDI 1" }, true);
        rig.read();
        QCOMPARE(rig.seq->connections, (std::set{ a, b }));
        QCOMPARE(rig.takeLog(), QStringList());

        // What it sent before that is not heard after gone.
        rig.seq->play({ 21, 0 }, cc(1, 1));
        rig.worker.setWanted({ "A: MIDI 1" }, false);
        rig.read();
        QCOMPARE(rig.seq->connections, (std::set{ a }));
        QCOMPARE(rig.takeLog(), QStringList{ "gone 2" });
    }

    void comesBackUnderAnotherNumber()
    {
        Rig rig;
        rig.worker.setWanted({ "A: MIDI 1" }, false);
        rig.worker.start();
        rig.seq->plug({ 20, 0 }, "A");
        rig.read();
        rig.seq->play({ 20, 0 }, cc(7, 100));
        rig.seq->unplug({ 20, 0 });
        rig.read();
        QCOMPARE(rig.takeLog(), (QStringList{ "7=100", "gone 1" }));
        QVERIFY(rig.devices.empty());
        rig.seq->plug({ 31, 2 }, "A");
        rig.read();
        QVERIFY(rig.hears({ 31, 2 }));
        rig.seq->play({ 31, 2 }, cc(7, 101));
        rig.read();
        QCOMPARE(rig.inputs.back().device, QString("A: MIDI 1"));
        QCOMPARE(rig.inputs.back().port, 2);
    }

    // Before we have read that the first one went.
    void anotherOneHasItsNumberAlready()
    {
        Rig rig;
        rig.worker.setWanted({ "A: MIDI 1" }, false);
        rig.seq->plug({ 20, 0 }, "A");
        rig.worker.start();
        rig.read();
        rig.seq->unplug({ 20, 0 });
        rig.seq->plug({ 20, 0 }, "B");
        rig.seq->unplug({ 20, 0 });
        rig.seq->plug({ 20, 0 }, "A");
        rig.read();
        QCOMPARE(rig.takeLog().first(), QString("gone 1"));
        QCOMPARE(rig.devices.size(), size_t(1));
        QVERIFY(rig.devices[0].port != 1);
        QVERIFY(rig.hears({ 20, 0 }));

        rig.seq->there[{ 20, 0 }].portName = "renamed";
        rig.seq->events.push_back({ SeqEvent::PortsChanged });
        const int before = rig.devices[0].port;
        rig.read();
        QVERIFY(rig.takeLog().contains(QString("gone %1").arg(before)));
        QCOMPARE(rig.devices[0].name, QString("A: renamed"));
        QVERIFY(!rig.hears({ 20, 0 }));
    }

    void twoOfOneName()
    {
        Rig rig;
        rig.worker.setWanted({ "A: MIDI 1" }, false);
        rig.seq->plug({ 20, 0 }, "A");
        rig.seq->plug({ 21, 0 }, "A");
        rig.worker.start();
        rig.read();
        QCOMPARE(rig.devices.size(), size_t(2));
        rig.seq->play({ 20, 0 }, cc(7, 1));
        rig.seq->play({ 21, 0 }, cc(7, 2));
        rig.read();
        QCOMPARE(rig.inputs.size(), size_t(2));
        QCOMPARE(rig.inputs[0].device, rig.inputs[1].device);
        QVERIFY(rig.inputs[0].port != rig.inputs[1].port);
        rig.worker.send("A: MIDI 1", { cc(7, 3) });
        QCOMPARE(rig.seq->sent.size(), size_t(2));
        rig.takeLog();
        rig.seq->unplug({ 20, 0 }); // only that one
        rig.read();
        QCOMPARE(rig.takeLog(), QStringList{ "gone 1" });
        QVERIFY(rig.hears({ 21, 0 }));
    }

    void removedConnectionStaysRemoved()
    {
        Rig rig;
        rig.worker.setWanted({ "A: MIDI 1" }, false);
        rig.seq->plug({ 20, 0 }, "A");
        rig.worker.start();
        rig.worker.send("A: MIDI 1", { cc(1, 1) });
        rig.read();
        rig.seq->disconnect({ 20, 0 }, kSelf);
        rig.seq->disconnect(kSelf, { 20, 0 });
        rig.read();
        QCOMPARE(rig.takeLog(), QStringList{ "gone 1" });
        rig.seq->plug({ 21, 0 }, "B"); // makes it look again
        rig.worker.setWanted({ "A: MIDI 1" }, true);
        rig.worker.send("A: MIDI 1", { cc(1, 2) });
        rig.read();
        QVERIFY(!rig.hears({ 20, 0 }));
        QCOMPARE(rig.seq->sent.size(), size_t(1));

        // The other program makes it again: that is not ours to end.
        rig.seq->connect({ 20, 0 }, kSelf);
        rig.read();
        rig.worker.setWanted({}, false);
        rig.read();
        QVERIFY(rig.hears({ 20, 0 }));
        QCOMPARE(rig.takeLog(), QStringList{ "gone 2" });

        rig.seq->unplug({ 20, 0 });
        rig.worker.setWanted({ "A: MIDI 1" }, false);
        rig.seq->plug({ 20, 0 }, "A");
        rig.read();
        QVERIFY(rig.hears({ 20, 0 }));
    }

    void programThatConnectsItselfHasItsOwnName()
    {
        Rig rig;
        rig.worker.start();
        rig.seq->there[{ 140, 0 }] = { { 140, 0 }, "Player", "out", false, false };
        rig.seq->play({ 140, 0 }, cc(5, 6));
        rig.seq->play({ 150, 0 }, cc(5, 7)); // nobody
        rig.read();
        QCOMPARE(rig.devices, (std::vector<MidiDevice>{ { 1, "Player: out", true, false } }));
        QCOMPARE(rig.inputs.size(), size_t(1));
        QCOMPARE(rig.inputs[0].device, QString("Player: out"));
    }

    void refusedConnectionIsTriedAgain()
    {
        Rig rig;
        rig.seq->plug({ 20, 0 }, "A");
        rig.seq->refuses = true;
        rig.worker.setWanted({ "A: MIDI 1" }, false);
        rig.worker.start();
        rig.read();
        rig.seq->refuses = false;
        QTRY_VERIFY(rig.hears({ 20, 0 }));
    }

    void flood()
    {
        Rig rig;
        rig.seq->plug({ 20, 0 }, "A");
        rig.seq->plug({ 21, 0 }, "B");
        rig.worker.setWanted({}, true);
        rig.worker.start();
        rig.read();
        rig.takes = false; // the mixer is busy
        for (int i = 0; i < 100'000; ++i) {
            rig.seq->play({ 20, 0 }, cc(i % 2, i % 128));
            if (i == 50'000)
                rig.seq->play({ 21, 0 }, cc(9, 99));
        }
        rig.seq->play({ 20, 0 }, cc(0, 77));
        rig.worker.read();
        QVERIFY(rig.inputs.size() <= 256); // not all in one go
        rig.read();
        QVERIFY(rig.batches <= PortWorker::kMaxOnTheWay);
        while (rig.batches-- > 0)
            rig.worker.taken();
        // By itself, in the next windows. Some may have got through before, on a slow computer.
        const std::map<int, int> last{ { 0, 77 }, { 1, 31 }, { 9, 99 } };
        QTRY_VERIFY(rig.latest() == last);

        // Everything from an unknown one must not make us look each time.
        const int before = rig.seq->scans;
        for (int i = 0; i < 256; ++i)
            rig.seq->play({ 150, 0 }, cc(1, 1));
        rig.worker.read();
        QCOMPARE(rig.seq->scans, before + 1);
    }

    // Also if the mixer could keep up: it would do nothing else.
    void floodIsThinnedOut()
    {
        Rig rig;
        rig.seq->plug({ 20, 0 }, "A");
        rig.worker.setWanted({}, true);
        rig.worker.start();
        rig.read();
        QElapsedTimer timer;
        timer.start();
        for (int i = 0; i < 100'000; ++i)
            rig.seq->play({ 20, 0 }, cc(1, i % 100));
        rig.read();
        QTRY_COMPARE(rig.inputs.back().message.value, 99);
        const size_t windows = size_t(timer.elapsed()) / PortWorker::kWindowMs + 2;
        QVERIFY(rig.inputs.size() <= windows * 2 * PortWorker::kMaxInWindow);
    }

    void goneIsLastEvenIfTheMixerIsBusy()
    {
        Rig rig;
        rig.seq->plug({ 20, 0 }, "A");
        rig.worker.setWanted({}, true);
        rig.worker.start();
        rig.read();
        rig.takes = false;
        for (int i = 0; i <= PortWorker::kMaxOnTheWay; ++i) {
            rig.seq->play({ 20, 0 }, cc(1, i));
            rig.read();
        }
        rig.takeLog();
        rig.seq->unplug({ 20, 0 });
        rig.read();
        QCOMPARE(rig.takeLog(),
                 (QStringList{ QString("1=%1").arg(PortWorker::kMaxOnTheWay), "gone 1" }));
    }

    // Also those that said what had come and gone
    void lostEvents()
    {
        Rig rig;
        rig.seq->plug({ 20, 0 }, "A");
        rig.seq->plug({ 21, 0 }, "B");
        rig.worker.setWanted({}, true);
        rig.worker.start();
        rig.read();
        rig.seq->unplug({ 20, 0 });
        rig.seq->disconnect({ 21, 0 }, kSelf);
        rig.seq->plug({ 22, 0 }, "C");
        rig.seq->events.clear();
        rig.seq->lost = true;
        rig.read();
        const QStringList log = rig.takeLog();
        QCOMPARE(log.count("lost"), 1);
        QCOMPARE(log.count("gone 1"), 1);
        QCOMPARE(log.count("gone 2"), 1);
        QVERIFY(!rig.hears({ 21, 0 }));
        QVERIFY(rig.hears({ 22, 0 }));
    }

    void noSequencer()
    {
        Rig rig;
        rig.seq->problem = "There is none.";
        rig.seq->plug({ 20, 0 }, "A");
        rig.worker.setWanted({ "A: MIDI 1" }, false);
        rig.worker.start();
        rig.worker.send("A: MIDI 1", { cc(1, 1) });
        QTest::qWait(70);
        QCOMPARE(rig.problems, QStringList{ "There is none." }); // once
        rig.seq->problem.clear();
        QTRY_VERIFY(rig.hears({ 20, 0 }));
        QCOMPARE(rig.problems.last(), QString());

        rig.seq->broken = true;
        rig.worker.read();
        QCOMPARE(rig.takeLog(), QStringList{ "gone 1" });
        QVERIFY(!rig.problems.last().isEmpty());
        QTRY_COMPARE(rig.problems.last(), QString());
        QCOMPARE(rig.devices.size(), size_t(1));
    }

    void sendingKeepsTheLatest()
    {
        Rig rig;
        rig.seq->plug({ 20, 0 }, "A");
        rig.worker.start();
        rig.read();
        rig.seq->full = true;
        for (int i = 0; i < 100; ++i)
            rig.worker.send("A: MIDI 1", { cc(1, i), cc(2, 5) });
        QTest::qWait(50);
        rig.seq->full = false;
        QTRY_COMPARE(rig.seq->sent.size(), size_t(2));
        QCOMPARE(rig.seq->sent[0].second, cc(1, 99));
        QTest::qWait(50);
        QCOMPARE(rig.seq->sent.size(), size_t(2));
        QVERIFY(rig.seq->isConnected(kSelf, { 20, 0 })); // a real output is closed without
    }

    void realSequencer();
};

namespace {

// Another program: nobody but itself and AlsaPorts can connect its port.
struct VirtualClient {
    snd_seq_t *seq = nullptr;
    int client = -1, port = -1;

    explicit VirtualClient(const QString &name, const char *portName = "MIDI 1")
    {
        if (snd_seq_open(&seq, "default", SND_SEQ_OPEN_DUPLEX, SND_SEQ_NONBLOCK) < 0)
            qFatal("no sequencer");
        snd_seq_set_client_name(seq, name.toUtf8().constData());
        client = snd_seq_client_id(seq);
        port = snd_seq_create_simple_port(
            seq, portName,
            SND_SEQ_PORT_CAP_READ | SND_SEQ_PORT_CAP_SUBS_READ | SND_SEQ_PORT_CAP_WRITE
                | SND_SEQ_PORT_CAP_SUBS_WRITE | SND_SEQ_PORT_CAP_NO_EXPORT,
            SND_SEQ_PORT_TYPE_APPLICATION);
    }
    ~VirtualClient() { snd_seq_close(seq); }
    VirtualClient(const VirtualClient &) = delete;

    // To those that are connected to it, and nobody else
    void emitEvent(snd_seq_event_t event)
    {
        snd_seq_ev_set_source(&event, static_cast<unsigned char>(port));
        snd_seq_ev_set_subs(&event);
        snd_seq_ev_set_direct(&event);
        snd_seq_event_output_direct(seq, &event);
    }
    void control(int number, int value)
    {
        snd_seq_event_t event;
        snd_seq_ev_clear(&event);
        snd_seq_ev_set_controller(&event, 0, number, value);
        emitEvent(event);
    }
    void announce(int type, const VirtualClient &about)
    {
        snd_seq_event_t event;
        snd_seq_ev_clear(&event);
        event.type = static_cast<snd_seq_event_type_t>(type);
        event.data.addr.client = static_cast<unsigned char>(about.client);
        event.data.addr.port = static_cast<unsigned char>(about.port);
        emitEvent(event);
    }
    std::vector<std::array<int, 4>> takeInput() // type, channel, number, value
    {
        std::vector<std::array<int, 4>> result;
        snd_seq_event_t *event = nullptr;
        while (snd_seq_event_input(seq, &event) >= 0 && event) {
            const auto &c = event->data.control;
            const auto &n = event->data.note;
            if (event->type == SND_SEQ_EVENT_NOTEON || event->type == SND_SEQ_EVENT_NOTEOFF)
                result.push_back({ event->type, n.channel, n.note, n.velocity });
            else if (event->type == SND_SEQ_EVENT_CONTROLLER
                     || event->type == SND_SEQ_EVENT_PITCHBEND)
                result.push_back({ event->type, c.channel, int(c.param), c.value });
        }
        return result;
    }
};

} // namespace

void TestAlsaPorts::realSequencer()
{
    if (qEnvironmentVariable("HDSP_NEED_SEQ") != "1")
        QSKIP("Only with HDSP_NEED_SEQ=1.");
    const QString prefix = QString("hdsp-test-%1-").arg(QCoreApplication::applicationPid());
    const QString name = prefix + "knobs: MIDI 1";
    VirtualClient announcer(prefix + "announcer", "announce");
    auto ports = std::make_unique<AlsaPorts>(
        prefix + "mixer",
        [prefix](const QString &client) {
            return client.startsWith(prefix) && !client.endsWith("announcer");
        },
        100, SeqAddress{ announcer.client, announcer.port });
    std::vector<MidiInput> inputs;
    std::vector<MidiDevice> devices;
    QList<int> gone;
    QStringList problems;
    connect(ports.get(), &MidiPorts::received, this, [&](const auto &list) {
        inputs.insert(inputs.end(), list.begin(), list.end());
    });
    connect(ports.get(), &MidiPorts::devicesChanged, this, [&](const auto &l) { devices = l; });
    connect(ports.get(), &MidiPorts::gone, this, [&](int port) { gone << port; });
    connect(ports.get(), &MidiPorts::problemChanged, this, [&](const auto &p) { problems << p; });

    auto knobs = std::make_unique<VirtualClient>(prefix + "knobs");
    ports->setWanted({ name }, false);
    ports->start();
    QTRY_COMPARE(devices.size(), size_t(1));
    QCOMPARE(devices[0].name, name);
    QCOMPARE(problems, QStringList());

    // Each type, in and out
    const auto played = [&](auto set) {
        snd_seq_event_t event;
        snd_seq_ev_clear(&event);
        set(event);
        inputs.clear();
        knobs->emitEvent(event);
        (void)QTest::qWaitFor([&] { return !inputs.empty(); }, 500);
        return inputs.size() == 1 ? inputs[0].message : MidiMessage{};
    };
    QTRY_COMPARE(played([](auto &e) { snd_seq_ev_set_controller(&e, 2, 7, 100); }),
                 (MidiMessage{ MidiMessage::ControlChange, 2, 7, 100 }));
    QCOMPARE(played([](auto &e) { snd_seq_ev_set_noteon(&e, 15, 60, 90); }),
             (MidiMessage{ MidiMessage::NoteOn, 15, 60, 90 }));
    QCOMPARE(played([](auto &e) { snd_seq_ev_set_noteon(&e, 15, 60, 0); }),
             (MidiMessage{ MidiMessage::NoteOff, 15, 60, 0 }));
    QCOMPARE(played([](auto &e) { snd_seq_ev_set_pitchbend(&e, 1, -8192); }),
             (MidiMessage{ MidiMessage::PitchBend, 1, 0, 0 }));
    QCOMPARE(played([](auto &e) { snd_seq_ev_set_pitchbend(&e, 1, 8191); }),
             (MidiMessage{ MidiMessage::PitchBend, 1, 0, 16383 }));
    knobs->takeInput();
    ports->send(name, { { MidiMessage::ControlChange, 3, 9, 11 }, { MidiMessage::NoteOn, 0, 5, 127 },
                        { MidiMessage::PitchBend, 0, 0, 8192 } });
    std::vector<std::array<int, 4>> got;
    const auto take = [&] {
        for (const auto &event : knobs->takeInput())
            got.push_back(event);
        return got.size();
    };
    QTRY_VERIFY(take() >= 3);
    QCOMPARE(got, (std::vector<std::array<int, 4>>{ { SND_SEQ_EVENT_CONTROLLER, 3, 9, 11 },
                                                    { SND_SEQ_EVENT_NOTEON, 0, 5, 127 },
                                                    { SND_SEQ_EVENT_PITCHBEND, 0, 0, 0 } }));

    // Gone, and back under another number
    const int before = devices[0].port, numberBefore = knobs->client;
    {
        const std::unique_ptr<VirtualClient> old = std::move(knobs);
        snd_seq_delete_simple_port(old->seq, old->port);
        announcer.announce(SND_SEQ_EVENT_PORT_EXIT, *old);
        QTRY_COMPARE(gone, QList<int>{ before });
        knobs = std::make_unique<VirtualClient>(prefix + "knobs"); // while the old one has its own
    }
    QVERIFY(knobs->client != numberBefore);
    announcer.announce(SND_SEQ_EVENT_PORT_START, *knobs);
    QTRY_COMPARE(devices.size(), size_t(1));
    QTRY_COMPARE(played([](auto &e) { snd_seq_ev_set_controller(&e, 2, 7, 101); }),
                 (MidiMessage{ MidiMessage::ControlChange, 2, 7, 101 }));

    // Many at once, from a thread, while the mixer goes on; then the last value arrives.
    inputs.clear();
    std::unique_ptr<QThread> flood(QThread::create([&] {
        for (int i = 0; i < 100'000; ++i)
            knobs->control(1, i % 127);
        QThread::msleep(300); // until there is room again
        knobs->control(1, 127);
    }));
    flood->start();
    QTRY_VERIFY(!inputs.empty() && inputs.back().message.value == 127);
    QVERIFY(flood->wait());

    // Destroyed in the middle of messages
    flood.reset(QThread::create([&] {
        for (int i = 0; i < 20'000; ++i)
            knobs->control(1, i % 127);
    }));
    flood->start();
    QTest::qWait(5);
    ports.reset();
    QVERIFY(flood->wait());
}

QTEST_GUILESS_MAIN(TestAlsaPorts)
#include "tst_alsa_ports.moc"
