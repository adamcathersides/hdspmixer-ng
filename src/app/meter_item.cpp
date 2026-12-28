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
// Well (3) and over light; 6 vertices each.
constexpr int kAlways = 6 * (3 + 1);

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
    // Makes what is there darker.
    void shade(float x, float top, float width, float bottom, float part)
    {
        alpha_ = uchar(std::lround(part * 255));
        rect(x, top, width, bottom, Color{ 0, 0, 0 });
        alpha_ = 255;
    }

private:
    void point(float x, float y, Color c)
    {
        const auto byte = [](float v) { return uchar(std::lround(v * 255)); };
        (out_++)->set(x, y, byte(c.r), byte(c.g), byte(c.b), alpha_);
    }
    QSGGeometry::ColoredPoint2D *out_;
    uchar alpha_ = 255;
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

void MeterItem::setOverLight(bool on)
{
    if (std::exchange(overLight_, on) == on)
        return;
    update();
    emit overLightChanged();
}

void MeterItem::setZoom(double zoom)
{
    if (zoom <= 0 || std::exchange(zoom_, zoom) == zoom)
        return;
    update();
    emit zoomChanged();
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
        return MeterBallistics::fraction(source_->rms(index_), style_.rangeDb,
                                         source_->hasRms(index_) ? style_.rmsGainDb : 0.0);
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
    return zoom_ * (window() ? window()->effectiveDevicePixelRatio() : 1.0);
}

MeterSegments MeterItem::segments() const
{
    const int length = int(std::floor(barLength() * pixelRatio() + 1e-3));
    return colors_ && colors_->shaded > 0 ? MeterSegments::shaded(length, pixelRatio())
                                          : MeterSegments::of(length, pixelRatio());
}

double MeterItem::head() const
{
    return frame() + (overLight_ ? kOverHeight + kOverGap : 0.0f);
}

double MeterItem::barLength() const
{
    return std::max(0.0, height() - head() - frame());
}

MeterItem::Drawn MeterItem::toDraw() const
{
    const bool over = source_ && source_->over(index_);
    if (style_.segments) {
        const MeterSegments s = segments();
        return { s.top(s.lit(state_.bar)), s.top(s.lit(state_.hold)), over };
    }
    const double length = barLength() * pixelRatio();
    return { int(std::lround(state_.bar * length)), int(std::lround(state_.hold * length)), over };
}

QSGNode *MeterItem::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
{
    drawn_ = toDraw(); // the size may be new
    ++paintCount_;
    const float w = float(width()), h = float(height());
    if (!colors_ || w <= 0 || h <= kOverHeight + kOverGap || barLength() <= 0 || w <= 2 * frame()) {
        delete old;
        return nullptr;
    }

    const Color well = rgb(colors_->well), unlit = rgb(colors_->unlit), line = rgb(colors_->line),
                overLight = rgb(colors_->over), top = rgb(colors_->top);
    const std::array four{ rgb(colors_->low), rgb(colors_->mid), rgb(colors_->high), top, top };
    static_assert(four.size() == kStops.size());
    // The bar's colours and where they are
    const bool ramp = colors_->ramp.size() > 1 && colors_->ramp.size() == colors_->rampAt.size();
    const int stops = ramp ? int(colors_->ramp.size()) : int(kStops.size());
    const auto bar = [&](int i) { return ramp ? rgb(colors_->ramp[i]) : four[size_t(i)]; };
    const auto stop = [&](int i) { return ramp ? float(colors_->rampAt[i]) : kStops[size_t(i)]; };
    const int rows = std::max(1, int(colors_->lineRows.size()));
    const float frame = float(this->frame()), inner = w - 2 * frame;
    const bool bands = colors_->bands;
    const float ratio = float(pixelRatio());
    const MeterSegments steps = style_.segments ? segments() : MeterSegments{};
    // Segments need one more for the unlit ones, and one for each gap or dark half.
    const int vertices = kAlways + 6 * (stops - 1 + rows + (style_.segments ? 1 + steps.count : 0));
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

    // The well. Without a frame its corners are taken off.
    const float corner = frame > 0 ? 0 : 1;
    out.rect(corner, 0, w - 2 * corner, 1, well);
    out.rect(0, 1, w, h - 1, well);
    out.rect(corner, h - 1, w - 2 * corner, h, well);

    // The bar up to a height, in colours that belong to a full length.
    const auto drawBar = [&](float bottom, float length, float height) {
        const float part = length > 0 ? std::min(length, height) / length : 0;
        for (int i = 0; i + 1 < stops; ++i) {
            const float low = stop(i), high = stop(i + 1);
            const float from = std::min(part, low), to = std::min(part, high);
            const Color above = bands ? bar(i) : mix(bar(i), bar(i + 1), (to - low) / (high - low));
            out.rect(frame, bottom - to * length, inner, bottom - from * length, to > low ? above : bar(i), bar(i));
        }
    };

    const auto drawLine = [&](float top, float bottom) {
        if (colors_->lineRows.isEmpty()) {
            out.rect(frame, top, inner, bottom, line);
            return;
        }
        for (int i = 0; i < rows; ++i)
            out.rect(frame, top + (bottom - top) * float(i) / float(rows), inner,
                     top + (bottom - top) * float(i + 1) / float(rows), rgb(colors_->lineRows[i]));
    };

    if (style_.segments) {
        // Whole device pixels from the item's top. A strip may stand between two of
        // them, or be scrolled there. The little more keeps every edge away from the
        // middle of a pixel, where rounding would make some segments higher.
        const auto y = [&](int pixels) { return (float(pixels) + 0.06f) / ratio; };
        const int edge = int(std::lround(frame * ratio));
        const int bottom = int(std::floor(h * ratio + 1e-3f)) - edge, full = steps.length();
        const auto up = [&](int pixels) { return y(bottom - pixels); };
        const int light = !overLight_ ? 0
            : steps.foot > 0          ? int(std::lround(kOverHeight * ratio)) : steps.height;
        out.rect(frame, y(edge), inner, y(edge + light), drawn_.over ? overLight : unlit);
        out.rect(frame, up(full), inner, y(bottom), unlit);
        drawBar(y(bottom), float(full) / ratio, float(drawn_.bar) / ratio);
        const int high = colors_->lineRows.isEmpty() ? steps.height : int(std::lround(float(rows) * ratio));
        // Whole at the bottom, too, and nothing at all without a level
        const int foot = drawn_.hold > 0 ? std::max(0, drawn_.hold - high) : 0;
        if (steps.foot > 0) {
            for (int i = 1; i <= steps.count; ++i) {
                const int at = steps.top(i - 1);
                out.shade(frame, up(at + steps.foot), inner, up(at), float(colors_->shaded));
            }
            drawLine(up(drawn_.hold), up(foot));
        } else {
            drawLine(up(drawn_.hold), up(foot));
            for (int i = 1; i <= steps.count; ++i) // the last one is above them all
                out.rect(frame, up(steps.top(i) + steps.gap), inner, up(steps.top(i)), well);
        }
    } else {
        // Always there, so that the number of vertices stays the same.
        const float left = std::max(1.0f, frame);
        out.rect(left, left, w - 2 * left, drawn_.over && overLight_ ? left - 1 + kOverHeight : left, overLight);
        const float bottom = h - frame;
        drawBar(bottom, float(barLength()), float(drawn_.bar) / ratio);
        const float high = colors_->lineRows.isEmpty() ? kLineHeight : float(rows);
        const float hold = drawn_.hold > 0 ? std::max(float(drawn_.hold) / ratio, high) : 0;
        drawLine(bottom - hold, bottom - std::max(0.0f, hold - high));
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
