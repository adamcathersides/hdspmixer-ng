// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/meter_item.h"

#include <QQuickWindow>
#include <QSGGeometryNode>
#include <QSGVertexColorMaterial>

#include <algorithm>
#include <array>
#include <cmath>

namespace hdsp {
namespace {

struct Color {
    float r, g, b;
};
constexpr Color rgb(unsigned hex)
{
    return { float(hex >> 16 & 255) / 255, float(hex >> 8 & 255) / 255, float(hex & 255) / 255 };
}
constexpr Color kWell = rgb(0x15171a), kLine = rgb(0xeceae4), kOver = rgb(0xef5b45);

// The bar's colours by height: green, yellow from about -12 dB, red near the top.
struct Stop {
    float at;
    Color color;
};
constexpr std::array kStops{ Stop{ 0.0f, rgb(0x2fa572) }, Stop{ 0.62f, rgb(0x4cc38a) },
                             Stop{ 0.82f, rgb(0xe6c34a) }, Stop{ 0.97f, rgb(0xef5b45) },
                             Stop{ 1.0f, rgb(0xef5b45) } };

constexpr float kOverHeight = 4.0f, kOverGap = 2.0f, kLineHeight = 2.0f;
// Well (3), over light, bar segments, line; 6 vertices each.
constexpr int kVertices = 6 * (3 + 1 + int(kStops.size()) - 1 + 1);

Color mix(Color a, Color b, float t)
{
    return { a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t };
}

// Writes rectangles as triangles.
class Writer {
public:
    explicit Writer(QSGGeometry::ColoredPoint2D *out) : out_(out) {}

    void rect(float x, float top, float width, float bottom, Color above, Color below)
    {
        point(x, top, above);
        point(x + width, top, above);
        point(x, bottom, below);
        point(x, bottom, below);
        point(x + width, top, above);
        point(x + width, bottom, below);
    }
    void rect(float x, float top, float width, float bottom, Color color)
    {
        rect(x, top, width, bottom, color, color);
    }

private:
    void point(float x, float y, Color c)
    {
        const auto byte = [](float v) { return uchar(std::lround(v * 255)); };
        (out_++)->set(x, y, byte(c.r), byte(c.g), byte(c.b), 255);
    }
    QSGGeometry::ColoredPoint2D *out_;
};

} // namespace

// --- MeterItem

MeterItem::MeterItem(QQuickItem *parent) : QQuickItem(parent)
{
    setFlag(ItemHasContents);
}

MeterItem::~MeterItem()
{
    leave();
}

void MeterItem::setIndex(int index)
{
    if (std::exchange(index_, index) == index)
        return;
    restart();
    emit indexChanged();
}

void MeterItem::setSource(MeterStore *source)
{
    if (source == source_)
        return;
    leave();
    source_ = source;
    join();
    restart();
    emit sourceChanged();
}

void MeterItem::setRangeDb(double range)
{
    if (!(range > 0.0) || std::exchange(rangeDb_, range) == range)
        return;
    restart();
    emit rangeDbChanged();
}

void MeterItem::restart()
{
    state_ = {};
    if (ticker_)
        ticker_->wake();
    update();
}

void MeterItem::itemChange(ItemChange change, const ItemChangeData &data)
{
    if (change == ItemSceneChange || change == ItemVisibleHasChanged) {
        leave();
        join();
    } else if (change == ItemDevicePixelRatioHasChanged) {
        update();
    }
    QQuickItem::itemChange(change, data);
}

void MeterItem::geometryChange(const QRectF &now, const QRectF &before)
{
    QQuickItem::geometryChange(now, before);
    update();
}

void MeterItem::join()
{
    if (!window() || !isVisible() || !source_ || ticker_)
        return;
    ticker_ = MeterTicker::of(window());
    ticker_->add(this);
    connect(source_, &MeterStore::updated, ticker_, &MeterTicker::wake, Qt::UniqueConnection);
    ticker_->wake();
}

void MeterItem::leave()
{
    if (ticker_)
        ticker_->remove(this);
    ticker_ = nullptr;
}

bool MeterItem::atRest() const
{
    return !source_
        || (state_.settled(MeterBallistics::fraction(source_->rms(index_), rangeDb_),
                           MeterBallistics::fraction(source_->peak(index_), rangeDb_))
            && drawn_ == toDraw());
}

bool MeterItem::advance(double seconds)
{
    if (!source_)
        return false;
    const double rms = MeterBallistics::fraction(source_->rms(index_), rangeDb_);
    const double peak = MeterBallistics::fraction(source_->peak(index_), rangeDb_);
    state_.advance(rms, peak, seconds, rangeDb_);
    const Drawn now = toDraw();
    if (now != drawn_) {
        drawn_ = now;
        update();
    }
    return !state_.settled(rms, peak);
}

double MeterItem::pixelRatio() const
{
    return window() ? window()->effectiveDevicePixelRatio() : 1.0;
}

MeterItem::Drawn MeterItem::toDraw() const
{
    const double length = std::max(0.0, height() - kOverHeight - kOverGap) * pixelRatio();
    return { int(std::lround(state_.bar * length)), int(std::lround(state_.hold * length)),
             source_ && source_->over(index_) };
}

QSGNode *MeterItem::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
{
    drawn_ = toDraw(); // the size may be new
    ++paintCount_;
    const float w = float(width()), h = float(height());
    if (w <= 0 || h <= kOverHeight + kOverGap) {
        delete old;
        return nullptr;
    }

    auto *node = static_cast<QSGGeometryNode *>(old);
    if (!node) {
        node = new QSGGeometryNode;
        auto *geometry =
            new QSGGeometry(QSGGeometry::defaultAttributes_ColoredPoint2D(), kVertices);
        geometry->setDrawingMode(QSGGeometry::DrawTriangles);
        node->setGeometry(geometry);
        node->setMaterial(new QSGVertexColorMaterial);
        node->setFlags(QSGNode::OwnsGeometry | QSGNode::OwnsMaterial);
    }

    Writer out(node->geometry()->vertexDataAsColoredPoint2D());
    const float ratio = float(pixelRatio());
    const float top = kOverHeight + kOverGap, length = h - top;

    // The well, with its corners taken off.
    out.rect(1, 0, w - 2, 1, kWell);
    out.rect(0, 1, w, h - 1, kWell);
    out.rect(1, h - 1, w - 2, h, kWell);
    // Always there, so that the number of vertices stays the same.
    out.rect(1, 1, w - 2, drawn_.over ? kOverHeight : 1, kOver);

    const float bar = std::min(length, float(drawn_.bar) / ratio) / length;
    for (size_t i = 0; i + 1 < kStops.size(); ++i) {
        const Stop &low = kStops[i], &high = kStops[i + 1];
        const float from = std::min(bar, low.at), to = std::min(bar, high.at);
        const Color above = mix(low.color, high.color, (to - low.at) / (high.at - low.at));
        out.rect(0, h - to * length, w, h - from * length, to > low.at ? above : low.color,
                 low.color);
    }
    const float hold = drawn_.hold > 0 ? std::max(float(drawn_.hold) / ratio, kLineHeight) : 0;
    out.rect(0, h - hold, w, h - std::max(0.0f, hold - kLineHeight), kLine);

    node->markDirty(QSGNode::DirtyGeometry);
    return node;
}

// --- MeterTicker

MeterTicker::MeterTicker(QQuickWindow *window) : QObject(window), window_(window)
{
    // In the user interface's thread, just before the items are drawn.
    connect(window, &QQuickWindow::afterAnimating, this, &MeterTicker::onFrame);
}

MeterTicker *MeterTicker::of(QQuickWindow *window)
{
    auto *ticker = window->findChild<MeterTicker *>(Qt::FindDirectChildrenOnly);
    return ticker ? ticker : new MeterTicker(window);
}

void MeterTicker::add(MeterItem *item)
{
    items_.push_back(item);
}

void MeterTicker::remove(MeterItem *item)
{
    std::erase(items_, item);
}

void MeterTicker::wake()
{
    if (running_
        || std::all_of(items_.begin(), items_.end(),
                       [](const MeterItem *item) { return item->atRest(); }))
        return;
    running_ = true;
    sinceFrame_.start(); // nothing moved while at rest
    window_->update();
}

void MeterTicker::onFrame()
{
    if (!running_)
        return;
    const double seconds = double(sinceFrame_.nsecsElapsed()) * 1e-9;
    sinceFrame_.start();
    bool moving = false;
    for (MeterItem *item : items_)
        moving |= item->advance(seconds);
    running_ = moving;
    if (moving)
        window_->update();
}

} // namespace hdsp
