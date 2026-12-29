// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/matrix_item.h"

#include "app/levels.h"
#include "core/gain.h"

#include <QFontMetricsF>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QQuickWindow>
#include <QSGGeometryNode>
#include <QSGTexture>
#include <QSGTextureMaterial>
#include <QSGVertexColorMaterial>

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace hdsp {
namespace {

constexpr QLatin1StringView kGlyphs("0123456789+-.");
constexpr int kDigits = 10; // the first of them
constexpr int kMaxText = 5; // "-96.3" is the longest
constexpr int kTexturedQuads = 1 + kMaxText; // hatching, then text

constexpr int kQuadVertices = 4, kQuadIndices = 6;

int byte(double v)
{
    return int(std::lround(v));
}

} // namespace

// Everything that cells show besides a colour, in one picture: the characters,
// once as usual and once for silenced cells, and the hatching with a shade for those.
struct MatrixAtlas {
    QImage image;
    double ratio = 1.0; // device pixels per unit
    double glyphHeight = 0.0, glyphWidth = 0.0;
    double glyphTop = 0.0; // within a cell
    std::array<double, kGlyphs.size()> advances{};
    QSizeF cell;

    static constexpr double kMargin = 1.0; // around each character

    MatrixAtlas(const QFont &font, QSizeF cellSize, double pixelRatio,
                const MatrixColors &colors)
        : ratio(pixelRatio), cell(cellSize)
    {
        const QFontMetricsF metrics(font);
        const auto whole = [&](double v) { return std::round(v * ratio) / ratio; };
        const auto widthOf = [&](int i) { return metrics.horizontalAdvance(kGlyphs[i]); };
        double widest = 0.0;
        for (int i = 0; i < kDigits; ++i)
            widest = std::max(widest, widthOf(i));
        // Digits of equal width, and all in whole pixels, so that every character is
        // as sharp as the first.
        for (int i = 0; i < kGlyphs.size(); ++i)
            advances[size_t(i)] = whole(i < kDigits ? widest : widthOf(i));
        widest = *std::max_element(advances.begin(), advances.end());
        glyphWidth = std::ceil(widest) + 2 * kMargin;
        glyphHeight = std::ceil(metrics.height()) + 2 * kMargin;
        const double baseline = kMargin + std::ceil(metrics.ascent());
        glyphTop = whole((cell.height() + metrics.capHeight()) / 2 - baseline);

        const QSizeF size(std::max(glyphWidth * kGlyphs.size(), cell.width() + kMargin),
                          2 * glyphHeight + cell.height() + kMargin);
        image = QImage((size * ratio).toSize() + QSize(1, 1), QImage::Format_ARGB32_Premultiplied);
        image.setDevicePixelRatio(ratio);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        painter.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
        painter.setFont(font);
        for (const bool silenced : { false, true }) {
            painter.setPen(silenced ? colors.silencedInk : colors.ink);
            for (int i = 0; i < kGlyphs.size(); ++i)
                painter.drawText(QPointF(i * glyphWidth + kMargin + (advances[size_t(i)] - widthOf(i)) / 2,
                                         silenced * glyphHeight + baseline),
                                 QString(kGlyphs[i]));
        }
        paintHatching(painter, colors, metrics.horizontalAdvance(QStringLiteral("-00.0")), metrics.capHeight());
    }

    QRectF glyph(int index, bool silenced) const
    {
        return { index * glyphWidth, silenced * glyphHeight, glyphWidth, glyphHeight };
    }
    QRectF hatching() const { return { QPointF(0, 2 * glyphHeight), cell }; }

private:
    void paintHatching(QPainter &painter, const MatrixColors &colors, double textWidth,
                       double textHeight) const
    {
        const QRectF area = hatching();
        painter.setClipRect(area);
        painter.translate(area.topLeft());
        painter.setPen(QPen(colors.hatch, 3));
        const double w = cell.width(), h = cell.height();
        for (double x = -h; x < w + h; x += 6 * M_SQRT2)
            painter.drawLine(QPointF(x, -1), QPointF(x + h + 2, h + 1));
        painter.setPen(Qt::NoPen);
        constexpr int kSteps = 6;
        for (int i = 0; i < kSteps; ++i) { // softly
            const QRectF shade = QRectF((w - textWidth) / 2, (h - textHeight) / 2, textWidth, textHeight)
                                     .adjusted(i - 3, i - 4, 3 - i, 4 - i);
            painter.setBrush(colors.shade);
            painter.drawRoundedRect(shade, 5, 5);
        }
    }
};

namespace {

// Quads that stay where they are in the buffer, so that one can change alone.
class QuadNode : public QSGGeometryNode {
public:
    QuadNode(const QSGGeometry::AttributeSet &attributes, int quads)
        // Indices of 32 bits: a MADI card has 8192 cells, with 196608 corners for text.
        : geometry_(attributes, quads * kQuadVertices, quads * kQuadIndices, QSGGeometry::UnsignedIntType)
    {
        // Two triangles each: 0 1 2, 2 1 3
        uint *index = geometry_.indexDataAsUInt();
        for (int i = 0; i < quads; ++i)
            for (int corner : { 0, 1, 2, 2, 1, 3 })
                *index++ = uint(i * kQuadVertices + corner);
        geometry_.setDrawingMode(QSGGeometry::DrawTriangles);
        geometry_.setVertexDataPattern(QSGGeometry::DynamicPattern);
        setGeometry(&geometry_);
    }

private:
    QSGGeometry geometry_;
};

class FillNode : public QuadNode {
public:
    explicit FillNode(int cells) : QuadNode(QSGGeometry::defaultAttributes_ColoredPoint2D(), cells)
    {
        setMaterial(&material_);
    }
    void set(int cell, const QRectF &r, QRgb color)
    {
        auto *v = geometry()->vertexDataAsColoredPoint2D() + cell * kQuadVertices;
        for (const QPointF &p : { r.topLeft(), r.topRight(), r.bottomLeft(), r.bottomRight() })
            (v++)->set(float(p.x()), float(p.y()), uchar(qRed(color)), uchar(qGreen(color)),
                       uchar(qBlue(color)), 255);
    }

private:
    QSGVertexColorMaterial material_;
};

class TextNode : public QuadNode {
public:
    explicit TextNode(int cells)
        : QuadNode(QSGGeometry::defaultAttributes_TexturedPoint2D(), cells * kTexturedQuads)
    {
        material_.setFiltering(QSGTexture::Linear);
        material_.setFlag(QSGMaterial::Blending);
        setMaterial(&material_);
    }
    void setAtlas(std::unique_ptr<MatrixAtlas> atlas, std::unique_ptr<QSGTexture> texture)
    {
        atlas_ = std::move(atlas);
        texture_ = std::move(texture);
        material_.setTexture(texture_.get());
        markDirty(DirtyMaterial);
    }
    bool hasAtlas() const { return atlas_ != nullptr; }

    void set(int cell, const QRectF &r, const QString &text, bool silenced)
    {
        const int first = cell * kTexturedQuads;
        if (text.isEmpty()) {
            for (int i = 0; i < kTexturedQuads; ++i)
                quad(first + i, {}, {});
            return;
        }
        quad(first, silenced ? r : QRectF(), atlas_->hatching());
        double width = 0.0;
        std::array<int, kMaxText> glyphs;
        glyphs.fill(-1);
        for (int i = 0; i < std::min(int(text.size()), kMaxText); ++i) {
            glyphs[size_t(i)] = int(kGlyphs.indexOf(text[i]));
            if (glyphs[size_t(i)] >= 0)
                width += atlas_->advances[size_t(glyphs[size_t(i)])];
        }
        double x = std::round((r.x() + (r.width() - width) / 2) * atlas_->ratio) / atlas_->ratio;
        for (int i = 0; i < kMaxText; ++i) {
            const int glyph = glyphs[size_t(i)];
            if (glyph < 0) {
                quad(first + 1 + i, {}, {});
                continue;
            }
            const QRectF from = atlas_->glyph(glyph, silenced);
            quad(first + 1 + i,
                 { QPointF(x - MatrixAtlas::kMargin, r.y() + atlas_->glyphTop), from.size() }, from);
            x += atlas_->advances[size_t(glyph)];
        }
    }

private:
    // from is in the atlas. An empty quad is not drawn.
    void quad(int index, const QRectF &to, const QRectF &from)
    {
        auto *v = geometry()->vertexDataAsTexturedPoint2D() + index * kQuadVertices;
        const double sx = atlas_->ratio / atlas_->image.width(), sy = atlas_->ratio / atlas_->image.height();
        const auto point = [&](QPointF p, QPointF t) {
            (v++)->set(float(p.x()), float(p.y()), float(t.x() * sx), float(t.y() * sy));
        };
        point(to.topLeft(), from.topLeft());
        point(to.topRight(), from.topRight());
        point(to.bottomLeft(), from.bottomLeft());
        point(to.bottomRight(), from.bottomRight());
    }

    std::unique_ptr<MatrixAtlas> atlas_;
    std::unique_ptr<QSGTexture> texture_;
    QSGTextureMaterial material_;
};

// One node for all cells, and one for all that is written on them.
struct MatrixNode : QSGNode {
    explicit MatrixNode(int cells) : cells(cells), fills(new FillNode(cells)), texts(new TextNode(cells))
    {
        appendChildNode(fills); // which makes them ours to delete
        appendChildNode(texts);
    }
    const int cells;
    FillNode *const fills;
    TextNode *const texts;
};

} // namespace

// --- Properties

MatrixItem::MatrixItem(QQuickItem *parent) : QQuickItem(parent)
{
    setFlag(ItemHasContents);
    setAcceptHoverEvents(true);
    font_.setPixelSize(12);
    font_.setWeight(QFont::DemiBold);
}

MatrixItem::~MatrixItem() = default;

void MatrixItem::setMixer(MixerClient *mixer)
{
    if (mixer == mixer_)
        return;
    if (mixer_) {
        mixer_->disconnect(this);
        for (StripModel *strips : { mixer_->inputs(), mixer_->playbacks(), mixer_->outputs() })
            strips->disconnect(this);
    }
    mixer_ = mixer;
    if (mixer) {
        connect(mixer, &MixerClient::cellsChanged, this, &MatrixItem::refresh);
        for (StripModel *strips : { mixer->inputs(), mixer->playbacks() })
            connect(strips, &QAbstractItemModel::dataChanged, this,
                    [this](const QModelIndex &, const QModelIndex &, const QList<int> &roles) {
                        onData(roles);
                    });
        for (StripModel *strips : { mixer->inputs(), mixer->playbacks(), mixer->outputs() })
            connect(strips, &QAbstractItemModel::modelReset, this, &MatrixItem::readLayout);
        for (StripModel *strips : { mixer->inputs(), mixer->playbacks(), mixer->outputs() })
            connect(strips, &StripModel::hiddenPairsChanged, this, [this] {
                if (!readHidden())
                    return;
                resizeToCells();
                setHover(-1, -1);
                redrawAll();
                emit layoutChanged();
            });
    }
    readLayout();
    emit mixerChanged();
}

void MatrixItem::setCellSize(QSizeF size)
{
    if (size == cellSize_ || !(size.width() > 0 && size.height() > 0))
        return;
    cellSize_ = size;
    resizeToCells();
    atlasStale_ = true;
    redrawAll();
    emit cellSizeChanged();
}

void MatrixItem::setFont(const QFont &font)
{
    if (font == font_)
        return;
    font_ = font;
    atlasStale_ = true;
    redrawAll();
    emit fontChanged();
}

void MatrixItem::setHues(const QList<QColor> &hues)
{
    if (hues == hues_)
        return;
    hues_ = hues;
    redrawAll();
    emit huesChanged();
}

void MatrixItem::setColors(MatrixColors *colors)
{
    if (colors == colors_)
        return;
    colors_ = colors;
    atlasStale_ = true;
    redrawAll();
    emit colorsChanged();
}

// --- Where cells are

namespace {

// The place of the i-th of cells that stand in pairs.
double startOf(int i, double size, double pairGap)
{
    return i * (size + 1) + (i / 2) * pairGap;
}

// The other way round; -1 for none of count.
int indexAt(double at, int count, double size, double pairGap)
{
    if (!(at >= 0.0) || at >= startOf(count, size, pairGap))
        return -1;
    const double pair = 2 * (size + 1) + pairGap;
    const int first = 2 * int(at / pair);
    const double within = at - first / 2 * pair;
    if (within >= pair - pairGap)
        return -1;
    const int i = first + (within >= size + 1);
    return i < count ? i : -1;
}

} // namespace

double MatrixItem::columnX(int column) const
{
    return startOf(columnPlaces_.placeOf(column), cellSize_.width(), kPairGap);
}

int MatrixItem::columnAt(double x) const
{
    const int place = indexAt(x, columnPlaces_.shown(), cellSize_.width(), kPairGap);
    return place < 0 ? -1 : columnPlaces_.numbers[size_t(place)];
}

double MatrixItem::rowY(int row) const
{
    if (row < inputs_)
        return startOf(inputPlaces_.placeOf(row), cellSize_.height(), kRowPairGap);
    const double divider =
        inputs_ > 0 ? startOf(inputPlaces_.shown() - 1, cellSize_.height(), kRowPairGap) + cellSize_.height() + 1 + kSectionGap : 0;
    return divider + startOf(playbackPlaces_.placeOf(row - inputs_), cellSize_.height(), kRowPairGap);
}

int MatrixItem::rowAt(double y) const
{
    const int input = indexAt(y, inputPlaces_.shown(), cellSize_.height(), kRowPairGap);
    if (input >= 0)
        return inputPlaces_.numbers[size_t(input)];
    const int playback = indexAt(y - rowY(inputs_), playbackPlaces_.shown(), cellSize_.height(), kRowPairGap);
    return playback >= 0 ? inputs_ + playbackPlaces_.numbers[size_t(playback)] : -1;
}

void MatrixItem::resizeToCells()
{
    const bool none = rows() == 0 || columns_ == 0;
    setSize(none ? QSizeF()
                 : QSizeF(columnX(nearColumn(columns_ - 1, -1)) + cellSize_.width(),
                          rowY(nearRow(rows() - 1, -1)) + cellSize_.height()));
}

void MatrixItem::Places::set(int count, const QList<int> &hiddenPairs)
{
    numbers.clear();
    places.clear();
    visible.clear();
    for (int i = 0; i < count; ++i) {
        places.push_back(shown());
        visible.push_back(!hiddenPairs.contains(i / 2));
        if (visible.back())
            numbers.push_back(i);
    }
}

int MatrixItem::Places::placeOf(int number) const
{
    const int count = int(places.size());
    return number < 0 ? number : number < count ? places[size_t(number)] : shown() + number - count;
}

bool MatrixItem::readHidden()
{
    const Places before[] = { inputPlaces_, playbackPlaces_, columnPlaces_ };
    const auto hidden = [&](StripModel *strips) { return strips ? strips->hiddenPairs() : QList<int>(); };
    inputPlaces_.set(inputs_, hidden(mixer_ ? mixer_->inputs() : nullptr));
    playbackPlaces_.set(playbacks_, hidden(mixer_ ? mixer_->playbacks() : nullptr));
    columnPlaces_.set(columns_, hidden(mixer_ ? mixer_->outputs() : nullptr));
    return before[0].visible != inputPlaces_.visible || before[1].visible != playbackPlaces_.visible
        || before[2].visible != columnPlaces_.visible;
}

bool MatrixItem::showsRow(int row) const
{
    return row < inputs_ ? inputPlaces_.shows(row) : playbackPlaces_.shows(row - inputs_);
}

int MatrixItem::nearRow(int row, int direction) const
{
    while (row >= 0 && row < rows() && !showsRow(row))
        row += direction < 0 ? -1 : 1;
    return row < rows() ? std::max(row, -1) : -1;
}

int MatrixItem::nearColumn(int column, int direction) const
{
    while (column >= 0 && column < columns_ && !columnPlaces_.shows(column))
        column += direction < 0 ? -1 : 1;
    return column < columns_ ? std::max(column, -1) : -1;
}

void MatrixItem::readLayout()
{
    const Layout none{};
    const Layout &layout = mixer_ ? mixer_->mixer().layout() : none;
    inputs_ = int(layout.inputs.size());
    playbacks_ = int(layout.playbacks.size());
    columns_ = 2 * int(layout.pairs.size());
    cells_.assign(size_t(rows() * columns_), Cell{ NAN, true, {} });
    readHidden();
    resizeToCells();
    setHover(-1, -1);
    redrawAll();
    emit layoutChanged();
}

// --- What they show

bool MatrixItem::isOn(double gain)
{
    return crosspoint(gain, 1.0, 1.0) > 0;
}

MatrixItem::Look MatrixItem::look(int row, int column) const
{
    if (row < 0 || row >= rows() || column < 0 || column >= columns_)
        return {};
    return cells_[size_t(row * columns_ + column)].look;
}

QRgb MatrixItem::emptyFill() const
{
    return colors_ ? colors_->empty.rgb() : QRgb{};
}

QRgb MatrixItem::fillOf(int column, double gain) const
{
    if (hues_.isEmpty() || !colors_)
        return emptyFill();
    const QRgb hue = hues_[column / 2 % hues_.size()].rgb(), weak = colors_->weak.rgb();
    const double part = colors_->weakest
        + (1 - colors_->weakest) * std::min(1.0, levelToPos(gain) / levelToPos(1.0));
    const auto mix = [&](int to, int from) { return byte(from + (to - from) * part); };
    return qRgb(mix(qRed(hue), qRed(weak)), mix(qGreen(hue), qGreen(weak)), mix(qBlue(hue), qBlue(weak)));
}

void MatrixItem::onData(const QList<int> &roles)
{
    if (roles.contains(StripModel::AudibleRole))
        refresh();
    if (roles.contains(StripModel::LinkedRole))
        emit linksChanged();
}

void MatrixItem::refresh()
{
    if (isVisible())
        polish(); // once for all changes before the next frame
}

void MatrixItem::setZoom(double zoom)
{
    if (zoom <= 0 || std::exchange(zoom_, zoom) == zoom)
        return;
    atlasStale_ = true;
    redrawAll();
    emit zoomChanged();
}

void MatrixItem::redrawAll()
{
    allDirty_ = true;
    refresh();
}

void MatrixItem::updatePolish()
{
    if (!mixer_)
        return;
    if (atlasStale_ && window() && colors_) {
        atlas_ = std::make_unique<MatrixAtlas>(font_, cellSize_, zoom_ * window()->effectiveDevicePixelRatio(), *colors_);
        atlasStale_ = false;
        allDirty_ = true;
    }
    const Mixer &mixer = mixer_->mixer();
    for (int row = 0; row < rows(); ++row) {
        const Row strips = row < inputs_ ? Row::Input : Row::Playback;
        const int channel = row < inputs_ ? row : row - inputs_;
        const bool audible = mixer.audible(strips, channel);
        for (int column = 0; column < columns_; ++column) {
            const int i = row * columns_ + column;
            Cell &cell = cells_[size_t(i)];
            const double gain = mixer.cell(strips, channel, column);
            if (!allDirty_ && gain == cell.gain && audible == cell.audible)
                continue;
            cell.gain = gain;
            cell.audible = audible;
            const Look look = isOn(gain) ? Look{ fillOf(column, gain), Levels::text(gain), !audible }
                                         : Look{ emptyFill(), QString(), false };
            if (look == cell.look)
                continue;
            cell.look = look;
            dirty_.push_back(i);
        }
    }
    if (allDirty_ || !dirty_.empty())
        update();
}

QSGNode *MatrixItem::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
{
    if (!isVisible())
        return old; // all that is dirty stays so until it is
    auto *node = static_cast<MatrixNode *>(old);
    if (cells_.empty() || !colors_) {
        delete node;
        return nullptr;
    }
    if (node && node->cells != int(cells_.size())) {
        delete node;
        node = nullptr;
    }
    if (!node)
        node = new MatrixNode(int(cells_.size()));
    if (!atlas_ && !node->texts->hasAtlas())
        // The renderer has lost it, or it belonged to a node of another size.
        atlas_ = std::make_unique<MatrixAtlas>(font_, cellSize_, zoom_ * window()->effectiveDevicePixelRatio(), *colors_);
    if (atlas_) {
        std::unique_ptr<QSGTexture> texture(window()->createTextureFromImage(atlas_->image));
        node->texts->setAtlas(std::move(atlas_), std::move(texture));
        allDirty_ = true;
    }

    const auto write = [&](int i) {
        const Look &look = cells_[size_t(i)].look;
        if (!showsRow(i / columns_) || !columnPlaces_.shows(i % columns_)) {
            node->fills->set(i, {}, 0);
            node->texts->set(i, {}, {}, false);
            return;
        }
        const QRectF at(QPointF(columnX(i % columns_), rowY(i / columns_)), cellSize_);
        node->fills->set(i, at, look.fill);
        node->texts->set(i, at, look.text, look.silenced);
        ++written_;
    };
    if (allDirty_)
        for (int i = 0; i < int(cells_.size()); ++i)
            write(i);
    else
        std::for_each(dirty_.begin(), dirty_.end(), write);
    if (allDirty_ || !dirty_.empty()) {
        node->fills->markDirty(QSGNode::DirtyGeometry);
        node->texts->markDirty(QSGNode::DirtyGeometry);
    }
    allDirty_ = false;
    dirty_.clear();
    return node;
}

// --- Events

void MatrixItem::itemChange(ItemChange change, const ItemChangeData &data)
{
    if (change == ItemVisibleHasChanged) {
        if (data.boolValue)
            refresh();
        else
            setHover(-1, -1);
    } else if (change == ItemDevicePixelRatioHasChanged || (change == ItemSceneChange && data.window)) {
        atlasStale_ = true;
        redrawAll();
    }
    QQuickItem::itemChange(change, data);
}

void MatrixItem::setHover(int row, int column)
{
    if (row < 0 || column < 0)
        row = column = -1;
    if (row == hoverRow_ && column == hoverColumn_)
        return;
    hoverRow_ = row;
    hoverColumn_ = column;
    emit hoverChanged();
}

void MatrixItem::hoverEnterEvent(QHoverEvent *event)
{
    hoverMoveEvent(event);
}

void MatrixItem::hoverMoveEvent(QHoverEvent *event)
{
    setHover(rowAt(event->position().y()), columnAt(event->position().x()));
    event->ignore(); // what is around it wants to know as well
}

void MatrixItem::hoverLeaveEvent(QHoverEvent *)
{
    setHover(-1, -1);
}

} // namespace hdsp
