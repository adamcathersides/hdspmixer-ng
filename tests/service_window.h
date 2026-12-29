// SPDX-License-Identifier: GPL-2.0-or-later
// A window's side of the protocol, for the tests of the whole service.
#pragma once

#include "ipc/frame.h"
#include "ipc/messages.h"

#include <QLocalSocket>
#include <QtTest>

#include <optional>

namespace hdsp {

struct ServiceWindow {
    QLocalSocket socket;
    FrameReader reader;
    std::optional<OscEvent> osc;
    std::optional<WebEvent> web;
    std::optional<CardSettingsEvent> settings;
    std::optional<State> state;
    QStringList errors;

    explicit ServiceWindow(const QString &path)
    {
        QObject::connect(&socket, &QLocalSocket::readyRead, &socket, [this] { read(); });
        socket.connectToServer(path);
        send(Hello{});
    }
    void read()
    {
        reader.append(socket.readAll());
        while (const auto frame = reader.next()) {
            const auto event = parseEvent(frame->payload);
            QVERIFY(event);
            if (const auto *message = std::get_if<OscEvent>(&*event))
                osc = *message;
            if (const auto *message = std::get_if<WebEvent>(&*event))
                web = *message;
            if (const auto *message = std::get_if<CardSettingsEvent>(&*event))
                settings = *message;
            if (const auto *message = std::get_if<State>(&*event)) {
                state = *message;
                osc = message->osc;
                web = message->web;
                settings = message->cardSettings;
            }
            if (const auto *message = std::get_if<Error>(&*event))
                errors.append(message->text);
        }
    }
    void send(const Request &request)
    {
        const Numbers numbers{ .g = state ? state->g : 0 };
        socket.write(encodeFrame(FrameType::Json, buildRequest(request, numbers)));
    }
};

} // namespace hdsp
