// SPDX-License-Identifier: GPL-2.0-or-later
// The highest peak of a channel until it is cleared, in words, and whether there was
// an over. It says so only when the words change.
#pragma once

#include "client/meter_store.h"

#include <QObject>
#include <QPointer>
#include <QtQml/qqmlregistration.h>

namespace hdsp {

class PeakLevel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(int index READ index WRITE setIndex NOTIFY indexChanged)
    Q_PROPERTY(hdsp::MeterStore *source READ source WRITE setSource NOTIFY sourceChanged)
    Q_PROPERTY(QString text READ text NOTIFY changed) // in dB; empty without a signal
    Q_PROPERTY(bool over READ over NOTIFY changed)
public:
    using QObject::QObject;

    int index() const { return index_; }
    void setIndex(int);
    MeterStore *source() const { return source_; }
    void setSource(MeterStore *);
    QString text() const;
    bool over() const { return over_; }

signals:
    void indexChanged();
    void sourceChanged();
    void changed();

private:
    void read();

    static constexpr int kNone = -100000;
    int index_ = -1;
    QPointer<MeterStore> source_;
    float level_ = 0.0f; // what tenths_ is made from
    int tenths_ = kNone; // of a dB
    bool over_ = false;
};

} // namespace hdsp
