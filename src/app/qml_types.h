// SPDX-License-Identifier: GPL-2.0-or-later
// Makes the client library's types known to QML.
#pragma once

#include "app/service_launcher.h"
#include "client/mixer_client.h"

#include <QQmlEngine>
#include <QtQml/qqmlregistration.h>

namespace hdsp {

struct StripModelForeign {
    Q_GADGET
    QML_FOREIGN(hdsp::StripModel)
    QML_NAMED_ELEMENT(StripModel)
    QML_UNCREATABLE("Belongs to Mixer.")
};

struct MeterStoreForeign {
    Q_GADGET
    QML_FOREIGN(hdsp::MeterStore)
    QML_ANONYMOUS
};

struct SnapshotModelForeign {
    Q_GADGET
    QML_FOREIGN(hdsp::SnapshotModel)
    QML_ANONYMOUS
};

struct MidiModelForeign {
    Q_GADGET
    QML_FOREIGN(hdsp::MidiModel)
    QML_ANONYMOUS
};

struct NetworkModelForeign {
    Q_GADGET
    QML_FOREIGN(hdsp::NetworkModel)
    QML_NAMED_ELEMENT(NetworkModel)
    QML_UNCREATABLE("Belongs to Mixer.")
};

struct WebModelForeign {
    Q_GADGET
    QML_FOREIGN(hdsp::WebModel)
    QML_NAMED_ELEMENT(WebModel)
    QML_UNCREATABLE("Belongs to Mixer.")
};

struct OscModelForeign {
    Q_GADGET
    QML_FOREIGN(hdsp::OscModel)
    QML_NAMED_ELEMENT(OscModel)
    QML_UNCREATABLE("Belongs to Mixer.")
};

struct CardModelForeign {
    Q_GADGET
    QML_FOREIGN(hdsp::CardModel)
    QML_NAMED_ELEMENT(CardModel)
    QML_UNCREATABLE("Belongs to Mixer.")
};

// The singleton Mixer. Set instance before loading any QML, and keep it for as
// long as the engine lives.
struct MixerForeign {
    Q_GADGET
    QML_FOREIGN(hdsp::MixerClient)
    QML_SINGLETON
    QML_NAMED_ELEMENT(Mixer)
public:
    static inline MixerClient *instance = nullptr;
    static MixerClient *create(QQmlEngine *, QJSEngine *)
    {
        QJSEngine::setObjectOwnership(instance, QJSEngine::CppOwnership);
        return instance;
    }
};

// The singleton Launcher, in the same way.
struct LauncherForeign {
    Q_GADGET
    QML_FOREIGN(hdsp::ServiceLauncher)
    QML_SINGLETON
    QML_NAMED_ELEMENT(Launcher)
public:
    static inline ServiceLauncher *instance = nullptr;
    static ServiceLauncher *create(QQmlEngine *, QJSEngine *)
    {
        QJSEngine::setObjectOwnership(instance, QJSEngine::CppOwnership);
        return instance;
    }
};

} // namespace hdsp
