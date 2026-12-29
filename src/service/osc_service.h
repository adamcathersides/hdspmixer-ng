// SPDX-License-Identifier: GPL-2.0-or-later
// Remote control over OSC as a whole: keeps its settings, and joins the socket with the
// rules. Off until the user has chosen a network.
#pragma once

#include "ipc/messages.h"
#include "service/json_file.h"
#include "service/osc_remote.h"
#include "service/osc_socket.h"

#include <QObject>
#include <QString>
#include <QTimer>

#include <functional>
#include <memory>
#include <vector>

namespace hdsp {

class OscService : public QObject {
    Q_OBJECT
public:
    // Reads osc.json. choices is there for tests.
    explicit OscService(const QString &configDir,
                        std::function<std::vector<NetworkChoice>()> choices = networkChoices);
    ~OscService() override; // nobody holds talkback over OSC then

    // Once, with an engine that was started and outlives this. Listens only from then on.
    void setEngine(Engine &);

    const OscSettings &settings() const { return settings_; }
    // False with a reason, and nothing has changed, if it is to be on in a network that is
    // not here, unless that was chosen before.
    bool set(const OscSettings &, QString *error);
    OscEvent event() const;

    bool wantsMeters() const { return remote_ && remote_->wantsMeters(); }
    void showMeters(const Meters &meters) { remote_->showMeters(meters); }

signals:
    void changed(); // the event, but for its choices
    void metersWanted();

private:
    void onSocketChanged();
    void forgetPeers();
    void onReceived(const QByteArray &, const QHostAddress &from, quint16 port);

    const std::function<std::vector<NetworkChoice>()> choices_;
    JsonFile file_;
    QString fileProblem_;
    OscSettings settings_;
    // The remote uses the socket, and tells the engine when it goes.
    OscSocket socket_;
    std::unique_ptr<OscRemote> remote_;
    bool heard_ = false;
    QTimer tickTimer_;
    QTimer strangersTimer_; // senders can be forged, so there can be many
};

} // namespace hdsp
