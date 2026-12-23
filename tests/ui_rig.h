// SPDX-License-Identifier: GPL-2.0-or-later
// The real service on a simulated card, in this process, with a client on it.
#pragma once

#include "app/login_start.h"
#include "app/qml_types.h"
#include "app/service_launcher.h"
#include "app/window_memory.h"
#include "card/sim_card.h"
#include "client/mixer_client.h"
#include "fake_mappings.h"
#include "fake_systemctl.h"
#include "madi_card.h"
#include "service/engine.h"
#include "service/server.h"
#include "service/store.h"

#include <QCoreApplication>
#include <QFile>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLocalServer>
#include <QLocalSocket>
#include <QObject>
#include <QPointingDevice>
#include <QStyleHints>
#include <QTemporaryDir>
#include <QTouchEvent>
#include <QWindow>

#include <memory>

namespace hdsp {

class UiRig : public QObject {
    Q_OBJECT
public:
    UiRig()
        : client_(dir_.filePath(QStringLiteral("ui.sock"))),
          launcher_(client_,
                    { .unit = {}, // no systemd
                      .programs = { dir_.filePath(QStringLiteral("service")) },
                      .arguments = { QStringLiteral("--card"), QStringLiteral("sim") },
                      .logFile = dir_.filePath(QStringLiteral("service.log")),
                      .stopCommand = QStringLiteral("hdspmixerd --stop") },
                    { .graceMs = 50, .answerMs = 700 })
    {
        MixerForeign::instance = &client_;
        LauncherForeign::instance = &launcher_;
        LoginStart::instance = &loginStart_;
        // Tests wait for the end of one, so it is shorter than usual. But a busy
        // machine must manage two clicks in this time.
        QGuiApplication::styleHints()->setMouseDoubleClickInterval(200);
    }

    MixerClient &client() { return client_; }

    // With a new card and nothing saved. The client connects at once.
    Q_INVOKABLE void start()
    {
        auto sim = std::make_unique<SimCard>();
        SimCard *const card = sim.get();
        startWith(std::move(sim));
        sim_ = card;
    }
    Q_INVOKABLE void startMadi() { startWith(std::make_unique<MadiCard>()); }
    // Without a card.
    Q_INVOKABLE void startWithout(const QString &reason)
    {
        stop();
        server_ = std::make_unique<Server>();
        server_->setNoCardReason(reason);
        listen();
    }
    // Takes no client of this version.
    Q_INVOKABLE void startOldService()
    {
        stop();
        oldServer_ = std::make_unique<QLocalServer>();
        connect(oldServer_.get(), &QLocalServer::newConnection, this, [this] {
            QLocalSocket *const socket = oldServer_->nextPendingConnection();
            socket->write(encodeFrame(FrameType::Json, buildEvent(Error{ QStringLiteral("Old."), 0 })));
            socket->disconnectFromServer();
        });
        if (!oldServer_->listen(dir_.filePath(QStringLiteral("ui.sock"))))
            qFatal("%s", qPrintable(oldServer_->errorString()));
    }
    // What Launcher starts: a shell script, or nothing if it is empty.
    Q_INVOKABLE void putProgram(const QString &script)
    {
        const QString path = dir_.filePath(QStringLiteral("service"));
        QFile::remove(path);
        if (script.isEmpty())
            return;
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly))
            qFatal("%s", qPrintable(file.errorString()));
        file.write("#!/bin/sh\n" + script.toUtf8() + '\n');
        file.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    }
    // A systemd of ours that knows the unit; see FakeSystemctl.
    Q_INVOKABLE void putSystemd(const QString &state, const QString &script = {}) { systemctl_.put(state, script); }
    Q_INVOKABLE void setUnitState(const QString &state) { systemctl_.setState(state); }
    Q_INVOKABLE QStringList systemdCalls() const { return systemctl_.calls(); }
    Q_INVOKABLE QStringList systemdChanges() const { return systemctl_.changes(); }
    // As at first: there is none, and the user was never asked.
    Q_INVOKABLE void clearSystemd()
    {
        systemctl_.clear();
        loginStart_.refresh();
    }
    Q_INVOKABLE void setOtherMixer(bool running) { otherMixer_ = running; }
    // As the old mixer would.
    Q_INVOKABLE void poke(int src, int dst, int value) { card_->writeGain(src, dst, value); }
    // How often a gain at the card was set.
    Q_INVOKABLE int cardWrites() const { return sim_->writeCount(); }
    // As a program that starts now would find it.
    Q_INVOKABLE hdsp::WindowMemory *newMemory()
    {
        memory_.reset(); // saves
        memory_ = std::make_unique<WindowMemory>(dir_.filePath(QStringLiteral("window.ini")));
        QJSEngine::setObjectOwnership(memory_.get(), QJSEngine::CppOwnership);
        return memory_.get();
    }
    Q_INVOKABLE void stop()
    {
        oldServer_.reset();
        server_.reset();
        midi_.reset();
        engine_.reset();
        store_.reset();
        sim_ = nullptr;
        card_.reset();
    }

    // What the service has, or -1.
    Q_INVOKABLE double value(const QString &path) const
    {
        const auto id = fromPath(path.toStdString());
        return id && engine_ ? engine_->mixer().get(*id).value_or(-1) : -1;
    }
    // What the client shows, or -1.
    Q_INVOKABLE double shown(const QString &path) const
    {
        const auto id = fromPath(path.toStdString());
        return id ? client_.mixer().get(*id).value_or(-1) : -1;
    }
    // A key that is held down, for the second time and so on.
    Q_INVOKABLE void repeatKey(int key, const QString &text)
    {
        QKeyEvent event(QEvent::KeyPress, key, Qt::NoModifier, text, true);
        QCoreApplication::sendEvent(QGuiApplication::focusWindow(), &event);
    }
    // As the system does when it takes a touch for itself. For the tests' touch screen.
    Q_INVOKABLE void cancelTouch()
    {
        for (const QInputDevice *device : QInputDevice::devices()) {
            if (device->type() != QInputDevice::DeviceType::TouchScreen)
                continue;
            QTouchEvent event(QEvent::TouchCancel, static_cast<const QPointingDevice *>(device));
            QCoreApplication::sendEvent(QGuiApplication::focusWindow(), &event);
        }
    }
    // What one meter gets, and all others silence, instead of what the card sends.
    Q_INVOKABLE void meter(int index, double peak, bool over = false)
    {
        client_.setMetersWanted(false);
        const size_t count = size_t(client_.inputs()->rowCount() + client_.playbacks()->rowCount()
                                    + client_.outputs()->rowCount());
        std::vector<float> peaks(count);
        std::vector<uint8_t> overs(count);
        peaks.at(size_t(index)) = float(peak);
        overs.at(size_t(index)) = over;
        client_.meters()->acceptFrame(encodeMeters(peaks, peaks, overs));
    }
    // As another program would.
    Q_INVOKABLE void set(const QString &path, double value)
    {
        if (const auto id = fromPath(path.toStdString()))
            engine_->set(*id, value, 0);
    }
    // --- MIDI, without any

    // What the service is to learn something for, or empty
    Q_INVOKABLE QString learning() const
    {
        return midi_ && midi_->learning ? QString::fromStdString(toPath(midi_->learning->first)) : QString();
    }
    // Somebody moves a knob or presses a button, with these MappingOptions.
    Q_INVOKABLE int move(int number, const QString &type = QStringLiteral("cc"), const QVariantMap &options = {},
                         const QString &device = QStringLiteral("Knob box: MIDI 1"))
    {
        QJsonObject json = QJsonObject::fromVariantMap(options);
        json["device"] = device;
        json["type"] = type;
        json["channel"] = 1;
        json["number"] = number;
        json["target"] = QStringLiteral("/undo");
        const Mapping mapping = mappingFromJson(json).value();
        return midi_->move(mapping.source, mapping.options);
    }
    Q_INVOKABLE void learnTimesOut() { midi_->end(LearnResult::TimedOut); }
    // As another window would
    Q_INVOKABLE void learnElsewhere() { midi_->learn(Action{ Action::Undo }, 1'000'000); }
    Q_INVOKABLE void waits(const QString &path, double position)
    {
        emit midi_->waiting(fromPath(path.toStdString()).value(), position);
    }
    Q_INVOKABLE void setMidiDevices(const QStringList &names, const QString &problem = {})
    {
        midi_->connected.clear();
        for (const QString &name : names)
            midi_->connected.push_back({ int(midi_->connected.size()) + 1, name, true, true });
        midi_->trouble = problem;
        emit midi_->changed();
    }
    // What the service has, as in the file
    Q_INVOKABLE QVariantList mappings() const
    {
        QVariantList all;
        for (const Mapping &mapping : midi_->now.mappings)
            all.append(toJson(mapping).toVariantMap());
        return all;
    }

    Q_INVOKABLE void setDoubleSpeed(bool on) { sim_->setSpeed(on ? Speed::Double : Speed::Single); }
    Q_INVOKABLE void setPresent(bool present) { sim_->setPresent(present); }

private:
    void startWith(std::unique_ptr<CardBackend> card)
    {
        stop();
        const QString config = dir_.filePath(QStringLiteral("config%1").arg(++starts_));
        card_ = std::move(card);
        store_ = std::make_unique<Store>(config);
        engine_ = std::make_unique<Engine>(*card_, *store_, [this] { return otherMixer_; });
        engine_->start();
        server_ = std::make_unique<Server>();
        server_->setEngine(*engine_, *card_);
        midi_ = std::make_unique<FakeMappings>(*engine_);
        midi_->connected = { { 1, QStringLiteral("Knob box: MIDI 1"), true, true } };
        server_->setMidi(*midi_);
        listen();
    }
    void listen()
    {
        QString error;
        if (!server_->listen(dir_.filePath(QStringLiteral("ui.sock")), &error))
            qFatal("%s", qPrintable(error));
        client_.tryNow(); // instead of at its next attempt
    }

    QTemporaryDir dir_;
    int starts_ = 0;
    std::unique_ptr<CardBackend> card_;
    SimCard *sim_ = nullptr; // the card, if it is that kind
    std::unique_ptr<Store> store_;
    std::unique_ptr<Engine> engine_;
    std::unique_ptr<FakeMappings> midi_;
    std::unique_ptr<Server> server_;
    std::unique_ptr<QLocalServer> oldServer_;
    std::unique_ptr<WindowMemory> memory_;
    bool otherMixer_ = false;
    MixerClient client_;
    ServiceLauncher launcher_;
    FakeSystemctl systemctl_;
    LoginStart loginStart_{ systemctl_.program(), systemctl_.settingsFile() };
};

} // namespace hdsp
