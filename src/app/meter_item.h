// SPDX-License-Identifier: GPL-2.0-or-later
// A level meter: an RMS bar, a line that holds the peak, and an over light.
#pragma once

#include "app/meter_ballistics.h"
#include "client/meter_store.h"

#include <QElapsedTimer>
#include <QPointer>
#include <QQuickItem>
#include <QtQml/qqmlregistration.h>

#include <vector>

namespace hdsp {

class MeterTicker;

class MeterItem : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(int index READ index WRITE setIndex NOTIFY indexChanged)
    Q_PROPERTY(hdsp::MeterStore *source READ source WRITE setSource NOTIFY sourceChanged)
    Q_PROPERTY(double rangeDb READ rangeDb WRITE setRangeDb NOTIFY rangeDbChanged)
public:
    explicit MeterItem(QQuickItem *parent = nullptr);
    ~MeterItem() override;

    int index() const { return index_; }
    void setIndex(int);
    MeterStore *source() const { return source_; }
    void setSource(MeterStore *);
    double rangeDb() const { return rangeDb_; }
    void setRangeDb(double);

    // For tests: what is drawn, in device pixels, and how often it was.
    struct Drawn {
        int bar = 0, hold = 0;
        bool over = false;
        bool operator==(const Drawn &) const = default;
    };
    Drawn drawn() const { return drawn_; }
    int paintCount() const { return paintCount_; }

signals:
    void indexChanged();
    void sourceChanged();
    void rangeDbChanged();

protected:
    QSGNode *updatePaintNode(QSGNode *, UpdatePaintNodeData *) override;
    void itemChange(ItemChange, const ItemChangeData &) override;
    void geometryChange(const QRectF &now, const QRectF &before) override;

private:
    friend class MeterTicker;

    // Moves on by some time. False if it is at rest until new values come.
    bool advance(double seconds);
    bool atRest() const;
    void restart(); // shows another channel, without a fall from the old one
    void join();
    void leave();
    Drawn toDraw() const;
    double pixelRatio() const;

    int index_ = -1;
    QPointer<MeterStore> source_;
    double rangeDb_ = 60.0;
    MeterBallistics state_;
    Drawn drawn_;
    int paintCount_ = 0;
    QPointer<MeterTicker> ticker_;
};

// The one clock of all meters in a window. It runs only while one of them moves.
class MeterTicker : public QObject {
    Q_OBJECT
public:
    static MeterTicker *of(QQuickWindow *);

    void add(MeterItem *);
    void remove(MeterItem *);
    void wake();

private:
    explicit MeterTicker(QQuickWindow *);
    void onFrame();

    QQuickWindow *const window_;
    std::vector<MeterItem *> items_;
    QElapsedTimer sinceFrame_;
    bool running_ = false;
};

} // namespace hdsp
