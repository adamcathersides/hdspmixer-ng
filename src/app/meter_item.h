// SPDX-License-Identifier: GPL-2.0-or-later
// A level meter: a bar, a line that holds the peak, and an over light. Look says
// what they show and how.
#pragma once

#include "app/look.h"
#include "app/meter_ballistics.h"
#include "app/theme_colors.h"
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
    Q_PROPERTY(hdsp::Look *look READ look WRITE setLook NOTIFY lookChanged)
    Q_PROPERTY(hdsp::MeterColors *colors READ colors WRITE setColors NOTIFY colorsChanged)
    // Whether there is one above the bar, or else a longer bar
    Q_PROPERTY(bool overLight READ overLight WRITE setOverLight NOTIFY overLightChanged)
    // How much larger than its size it is drawn: see Theme.zoom
    Q_PROPERTY(double zoom READ zoom WRITE setZoom NOTIFY zoomChanged)
public:
    explicit MeterItem(QQuickItem *parent = nullptr);
    ~MeterItem() override;

    int index() const { return index_; }
    void setIndex(int);
    MeterStore *source() const { return source_; }
    void setSource(MeterStore *);
    Look *look() const { return look_; }
    void setLook(Look *); // the default style without one

    MeterColors *colors() const { return colors_; }
    void setColors(MeterColors *); // draws nothing without them

    bool overLight() const { return overLight_; }
    void setOverLight(bool);

    double zoom() const { return zoom_; }
    void setZoom(double);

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
    void lookChanged();
    void colorsChanged();
    void overLightChanged();
    void zoomChanged();

protected:
    QSGNode *updatePaintNode(QSGNode *, UpdatePaintNodeData *) override;
    void itemChange(ItemChange, const ItemChangeData &) override;
    void geometryChange(const QRectF &now, const QRectF &before) override;

private:
    friend class MeterTicker;

    // Moves on by some time. False if it is at rest until new values come.
    bool advance(double seconds);
    bool atRest() const;
    void restyle();
    // The parts of the length that the channel's level now asks for.
    struct Wanted {
        double bar = 0.0, hold = 0.0;
    };
    Wanted wanted() const;
    MeterSegments segments() const;
    void restart(); // shows another channel, without a fall from the old one
    void join();
    void leave();
    Drawn toDraw() const;
    double pixelRatio() const;
    int frame() const { return colors_ ? colors_->frame : 0; }
    double head() const; // the room above the bar
    double barLength() const; // at full scale

    int index_ = -1;
    QPointer<MeterStore> source_;
    QPointer<Look> look_;
    QPointer<MeterColors> colors_;
    bool overLight_ = true;
    double zoom_ = 1.0;
    MeterStyle style_;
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
