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
Color rgb(const QColor &c)
{
    return { c.redF(), c.greenF(), c.blueF() };
}

// Where the bar's colours are: yellow from about -12 dB, red near the top.
constexpr std::array kStops{ 0.0f, 0.62f, 0.82f, 0.97f, 1.0f };

constexpr float kOverHeight = 4.0f, kOverGap = 2.0f, kLineHeight = 2.0f;
// Well (3), over light, bar between the stops, line; 6 vertices each. Segments
// need one more for the unlit ones, and one for each gap.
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
    if (source_)
        source_->disconnect(this);
    source_ = source;
    if (source_)
        connect(source_, &MeterStore::heldCleared, this, [this] {
            state_.hold = std::min(state_.hold, wanted().hold);
        });
    join();
    restart();
    emit sourceChanged();
}

void MeterItem::setLook(Look *look)
{
    if (look == look_)
        return;
    if (look_)
        look_->disconnect(this);
    look_ = look;
    if (look_)
        connect(look_, &Look::changed, this, &MeterItem::restyle);
    restyle();
    emit lookChanged();
}

void MeterItem::setColors(MeterColors *colors)
{
    if (colors == colors_)
        return;
    colors_ = colors;
    update();
    emit colorsChanged();
}

void MeterItem::restyle()
{
    const MeterStyle now = look_ ? look_->meterStyle() : MeterStyle{};
    if (now == style_)
        return;
    state_.restyle(std::exchange(style_, now), now);
    if (ticker_)
        ticker_->wake();
    update();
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

MeterItem::Wanted MeterItem::wanted() const
{
    if (!source_)
        return {};
    const auto rms = [&] {
        return MeterBallistics::fraction(source_->rms(index_), style_.rangeDb, style_.rmsGainDb);
    };
    const auto held = [&] {
        return MeterBallistics::fraction(source_->heldPeak(index_), style_.rangeDb);
    };
    switch (style_.shows) {
    case MeterStyle::Peak:
        return { MeterBallistics::fraction(source_->peak(index_), style_.rangeDb), held() };
    case MeterStyle::Rms:
        return { rms(), 0.0 };
    case MeterStyle::Both:
        break;
    }
    return { rms(), held() };
}

bool MeterItem::atRest() const
{
    if (!source_)
        return true;
    const Wanted now = wanted();
    return state_.settled(now.bar, now.hold) && drawn_ == toDraw();
}

bool MeterItem::advance(double seconds)
{
    if (!source_)
        return false;
    const Wanted to = wanted();
    state_.advance(to.bar, to.hold, seconds, style_);
    const Drawn now = toDraw();
    if (now != drawn_) {
        drawn_ = now;
        update();
    }
    return !state_.settled(to.bar, to.hold);
}

double MeterItem::pixelRatio() const
{
    return window() ? window()->effectiveDevicePixelRatio() : 1.0;
}

MeterSegments MeterItem::segments() const
{
    const double length = (height() - kOverHeight - kOverGap) * pixelRatio();
    return MeterSegments::of(int(std::floor(length + 1e-3)), pixelRatio());
}

MeterItem::Drawn MeterItem::toDraw() const
{
    const bool over = source_ && source_->over(index_);
    if (style_.segments) {
        const MeterSegments s = segments();
        return { s.top(s.lit(state_.bar)), s.top(s.lit(state_.hold)), over };
    }
    const double length = std::max(0.0, height() - kOverHeight - kOverGap) * pixelRatio();
    return { int(std::lround(state_.bar * length)), int(std::lround(state_.hold * length)), over };
}

QSGNode *MeterItem::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
{
    drawn_ = toDraw(); // the size may be new
    ++paintCount_;
    const float w = float(width()), h = float(height());
    if (!colors_ || w <= 0 || h <= kOverHeight + kOverGap) {
        delete old;
        return nullptr;
    }

    const Color well = rgb(colors_->well), unlit = rgb(colors_->unlit), line = rgb(colors_->line),
                overLight = rgb(colors_->over), top = rgb(colors_->top);
    const std::array bar{ rgb(colors_->low), rgb(colors_->mid), rgb(colors_->high), top, top };
    static_assert(bar.size() == kStops.size());
    const bool bands = colors_->bands;
    const float ratio = float(pixelRatio());
    const MeterSegments steps = style_.segments ? segments() : MeterSegments{};
    const int vertices = style_.segments ? kVertices + 6 * (1 + steps.count) : kVertices;
    auto *node = static_cast<QSGGeometryNode *>(old);
    if (!node) {
        node = new QSGGeometryNode;
        auto *geometry =
            new QSGGeometry(QSGGeometry::defaultAttributes_ColoredPoint2D(), vertices);
        geometry->setDrawingMode(QSGGeometry::DrawTriangles);
        node->setGeometry(geometry);
        node->setMaterial(new QSGVertexColorMaterial);
        node->setFlags(QSGNode::OwnsGeometry | QSGNode::OwnsMaterial);
    } else if (node->geometry()->vertexCount() != vertices) {
        node->geometry()->allocate(vertices);
    }
    Writer out(node->geometry()->vertexDataAsColoredPoint2D());

    // The well, with its corners taken off.
    out.rect(1, 0, w - 2, 1, well);
    out.rect(0, 1, w, h - 1, well);
    out.rect(1, h - 1, w - 2, h, well);

    // The bar up to a height, in colours that belong to a full length.
    const auto drawBar = [&](float bottom, float length, float height) {
        const float part = length > 0 ? std::min(length, height) / length : 0;
        for (size_t i = 0; i + 1 < kStops.size(); ++i) {
            const float low = kStops[i], high = kStops[i + 1];
            const float from = std::min(part, low), to = std::min(part, high);
            const Color above = bands ? bar[i] : mix(bar[i], bar[i + 1], (to - low) / (high - low));
            out.rect(0, bottom - to * length, w, bottom - from * length, to > low ? above : bar[i], bar[i]);
        }
    };

    if (style_.segments) {
        // Whole device pixels from the item's top. A strip may stand between two of
        // them, or be scrolled there. The little more keeps every edge away from the
        // middle of a pixel, where rounding would make some segments higher.
        const auto y = [&](int pixels) { return (float(pixels) + 0.06f) / ratio; };
        const int bottom = int(std::floor(h * ratio + 1e-3f)), full = steps.length();
        const auto up = [&](int pixels) { return y(bottom - pixels); };
        out.rect(0, y(0), w, y(steps.height), drawn_.over ? overLight : unlit);
        out.rect(0, up(full), w, y(bottom), unlit);
        drawBar(y(bottom), float(full) / ratio, float(drawn_.bar) / ratio);
        out.rect(0, up(drawn_.hold), w, up(std::max(0, drawn_.hold - steps.height)), line);
        for (int i = 1; i <= steps.count; ++i) // the last one is above them all
            out.rect(0, up(steps.top(i) + steps.gap), w, up(steps.top(i)), well);
    } else {
        // Always there, so that the number of vertices stays the same.
        out.rect(1, 1, w - 2, drawn_.over ? kOverHeight : 1, overLight);
        const float length = h - kOverHeight - kOverGap;
        drawBar(h, length, float(drawn_.bar) / ratio);
        const float hold = drawn_.hold > 0 ? std::max(float(drawn_.hold) / ratio, kLineHeight) : 0;
        out.rect(0, h - hold, w, h - std::max(0.0f, hold - kLineHeight), line);
    }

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
