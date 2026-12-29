// SPDX-License-Identifier: GPL-2.0-or-later
// Lets clients see and change the engine's state through a Unix socket. Until
// there is an engine they are told why.
#pragma once

#include "card/backend.h"
#include "ipc/messages.h"
#include "service/engine.h"

#include <QByteArray>
#include <QFile>
#include <QLocalServer>
#include <QObject>
#include <QString>
#include <QTimer>

#include <map>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace hdsp {

class MidiClients;
class MidiMappings;
class CardSettings;
class OscService;
class WebService;

// The right to be the only service on a socket path, for as long as this
// exists. Take it before touching the card.
class SocketClaim {
public:
    enum Result { Ok, InUse, Failed };
    // Removes the socket file of a service that is gone.
    Result claim(const QString &path, QString *error);

private:
    QFile lock_; // "<path>.lock"; the lock ends when it is closed
};

class Server : public QObject {
    Q_OBJECT
public:
    Server();
    ~Server() override;

    // Why there is no engine yet.
    void setNoCardReason(const QString &);
    // Once, with an engine that was started. Both must outlive the server.
    void setEngine(Engine &, CardBackend &);

    // Once, after setEngine. Without it clients are told that MIDI is off. It must
    // outlive the server.
    void setMidi(MidiMappings &);

    // Once each. They work without an engine, and must outlive the server.
    void setOsc(OscService &);
    void setWeb(WebService &);
    // Before the engine, whose state has them.
    void setCardSettings(CardSettings &);

    // Only this user can connect. The path must be free; see SocketClaim.
    bool listen(const QString &path, QString *error);

private:
    struct Client;

    void onConnection();
    void onChanged(const std::vector<Change> &, int origin);
    void onNameChanged(Row, int ch, const QString &name, int origin);
    void onStatusChanged();
    void sendMeters();

    void process(int id);
    bool processNext(Client &); // false if there is no complete frame
    void handle(Client &, const Request &, Numbers);
    void set(Client &, const SetParam &, qint64 edit);
    void hold(Client &, const Hold &, qint64 edit);
    void setCell(Client &, const SetCell &, Numbers);
    void restoreSend(Client &, const RestoreSend &, qint64 edit);
    void setName(Client &, const ChannelName &);
    void setRole(Client &, const SetRole &);
    void setTalkInput(Client &, const SetTalkInput &);
    void setGroupMember(Client &, const SetGroupMember &);
    void act(Client &, const SnapshotAction &);

    void startTalking(Client &, const SetParam &);
    void letGoOfTalkback(Client &); // and tells it if somebody else holds it
    bool holdsTalkback(const Client &) const;

    void send(Client &, const Event &);
    void sendFrame(Client &, const QByteArray &);
    void broadcast(const Event &, int except = 0);
    // And disconnects. The version is ours, if the client's is the reason.
    void refuse(Client &, const QString &reason, std::optional<int> version = {});
    void updateMeterTimer();
    void updateWatch(); // of the card's settings
    State state() const;
    SnapshotsEvent snapshots() const;
    HistoryEvent history() const;
    MidiEvent midi() const;

    Engine *engine_ = nullptr; // both are null until there is a card
    CardBackend *card_ = nullptr;
    std::unique_ptr<MidiClients> midi_;
    OscService *osc_ = nullptr;
    WebService *web_ = nullptr;
    CardSettings *cardSettings_ = nullptr;
    QString noCardReason_;
    QLocalServer server_;
    std::map<int, std::unique_ptr<Client>> clients_; // by origin id
    int lastId_ = 0; // 0 is the engine itself
    // Counts the layouts that the clients were told; see Numbers.
    qint64 g_ = 0;
    std::optional<std::pair<Speed, Expansion>> layout_; // what the last is for
    std::vector<Change> ownChanges_; // what the request being handled changed
    QTimer meterTimer_;
    Meters meters_;
};

} // namespace hdsp
