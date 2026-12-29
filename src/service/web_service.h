// SPDX-License-Identifier: GPL-2.0-or-later
// Remote control from browsers as a whole: keeps the settings and the browsers that are
// allowed. For the Server each of those is one more window. What browsers must not do or
// see is stopped here.
#pragma once

#include "ipc/messages.h"
#include "service/json_file.h"
#include "service/web_server.h"

#include <QObject>
#include <QString>
#include <QTimer>

#include <memory>
#include <vector>

namespace hdsp {

// How long a connection may take to ask for something, and how often a browser has to answer
struct WebTimes {
    int askMs = 10'000, pingMs = 2000;
};

class WebService : public QObject {
    Q_OBJECT
public:
    // Reads web.json.
    explicit WebService(const QString &configDir, NetworkChoices = networkChoices, WebTimes = {});
    ~WebService() override;

    // Once, when the Server listens at this path.
    void start(const QString &socketPath);

    const WebSettings &settings() const { return settings_; }
    // False with a reason, and nothing has changed, if NetworkSocket::canUse says so.
    bool set(const WebSettings &, QString *error);
    // The ids are those of the event. False with a reason if it has gone, or there are too many.
    bool allow(int id, QString *error);
    void remove(int id);
    // Of the page. All browsers are told.
    void setColors(const WebColors &);
    const WebColors &colors() const { return colors_; }
    WebEvent event() const;

signals:
    void changed(); // the event, but for its choices

private:
    struct Allowed {
        int id;
        QString hash; // of its key
        QString name;
    };
    struct Browser;

    void onConnected(QWebSocket *, const QByteArray &key);
    void join(Browser &); // to the Server
    void fromServer(Browser &);
    void fromBrowser(Browser &, const QString &message);
    void drop(Browser &); // at once, and tells nobody
    void ping();
    void save();
    void sendColors(QWebSocket &) const;
    bool isAllowed(const QString &hash) const;

    JsonFile file_;
    QString fileProblem_;
    QString socketPath_;
    WebSettings settings_;
    WebColors colors_; // none until a window has told them
    std::vector<Allowed> allowed_;
    int lastId_ = 0;
    WebServer server_;
    std::vector<std::unique_ptr<Browser>> browsers_; // that are connected, one for each tab
    QTimer pingTimer_;
};

} // namespace hdsp
