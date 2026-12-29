// SPDX-License-Identifier: GPL-2.0-or-later
// Draws the cells of the routing matrix: a row for each input and then each
// playback, a column for each output. It knows where cells are and which one is
// under the pointer; what the mouse and keyboard do to them is in MatrixCells.qml.
#pragma once

#include "app/theme_colors.h"
#include "client/mixer_client.h"

#include <QColor>
#include <QFont>
#include <QList>
#include <QPointer>
#include <QQuickItem>
#include <QSizeF>
#include <QtQml/qqmlregistration.h>

#include <memory>
#include <vector>

namespace hdsp {

struct MatrixAtlas;

class MatrixItem : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(hdsp::MixerClient *mixer READ mixer WRITE setMixer NOTIFY mixerChanged)
    // Without the line between cells. Its size comes from this.
    Q_PROPERTY(QSizeF cellSize READ cellSize WRITE setCellSize NOTIFY cellSizeChanged)
    Q_PROPERTY(QFont font READ font WRITE setFont NOTIFY fontChanged)
    // The colours of the output pairs, used over and over.
    Q_PROPERTY(QList<QColor> hues READ hues WRITE setHues NOTIFY huesChanged)
    Q_PROPERTY(hdsp::MatrixColors *colors READ colors WRITE setColors NOTIFY colorsChanged)
    // How much larger than its size it is drawn: see Theme.zoom
    Q_PROPERTY(double zoom READ zoom WRITE setZoom NOTIFY zoomChanged)
    Q_PROPERTY(int rows READ rows NOTIFY layoutChanged)
    Q_PROPERTY(int inputRows READ inputRows NOTIFY layoutChanged)
    Q_PROPERTY(int columns READ columns NOTIFY layoutChanged)
    // Hidden rows and columns keep their numbers, but take no room.
    Q_PROPERTY(int shownColumns READ shownColumns NOTIFY layoutChanged)
    Q_PROPERTY(int pairGap READ pairGap CONSTANT) // between two pairs of columns
    // The cell under the pointer, or -1.
    Q_PROPERTY(int hoverRow READ hoverRow NOTIFY hoverChanged)
    Q_PROPERTY(int hoverColumn READ hoverColumn NOTIFY hoverChanged)
public:
    static constexpr int kPairGap = 4, kRowPairGap = 3, kSectionGap = 14;

    explicit MatrixItem(QQuickItem *parent = nullptr);
    ~MatrixItem() override;

    MixerClient *mixer() const { return mixer_; }
    void setMixer(MixerClient *);
    QSizeF cellSize() const { return cellSize_; }
    void setCellSize(QSizeF);
    QFont font() const { return font_; }
    void setFont(const QFont &);
    QList<QColor> hues() const { return hues_; }
    void setHues(const QList<QColor> &);
    MatrixColors *colors() const { return colors_; }
    void setColors(MatrixColors *); // it has to have some before it is drawn
    double zoom() const { return zoom_; }
    void setZoom(double);
    int rows() const { return inputs_ + playbacks_; }
    int inputRows() const { return inputs_; }
    int columns() const { return columns_; }
    int shownColumns() const { return columnPlaces_.shown(); }
    int pairGap() const { return kPairGap; }
    int hoverRow() const { return hoverRow_; }
    int hoverColumn() const { return hoverColumn_; }

    // The row or column itself, or if it is hidden the next one in that direction, 1 or -1.
    // -1 if there is none.
    Q_INVOKABLE int nearRow(int row, int direction) const;
    Q_INVOKABLE int nearColumn(int column, int direction) const;
    // -1 in the gaps between pairs and outside. The line after a cell is its own.
    Q_INVOKABLE int rowAt(double y) const;
    Q_INVOKABLE int columnAt(double x) const;
    Q_INVOKABLE double rowY(int row) const;
    Q_INVOKABLE double columnX(int column) const;
    // Whether the card plays anything at this gain. Rounding can leave a trace.
    Q_INVOKABLE static bool isOn(double gain);

    // What a cell shows, once drawn.
    struct Look {
        QRgb fill = 0;
        QString text; // empty if it is off
        bool silenced = false;
        bool operator==(const Look &) const = default;
    };
    Look look(int row, int column) const;
    // For tests: how many cells were written for the graphics card so far.
    int writtenCells() const { return written_; }

signals:
    void mixerChanged();
    void cellSizeChanged();
    void fontChanged();
    void huesChanged();
    void colorsChanged();
    void zoomChanged();
    void hoverChanged();
    // Rows and columns may be other channels now, even if there are as many.
    void layoutChanged();
    // Strips were linked or unlinked, inputs and playbacks only.
    void linksChanged();
    // The left button went down on a cell. That alone changes nothing.
    void cellPressed(int row, int column);

protected:
    QSGNode *updatePaintNode(QSGNode *, UpdatePaintNodeData *) override;
    void updatePolish() override;
    void itemChange(ItemChange, const ItemChangeData &) override;
    void hoverEnterEvent(QHoverEvent *) override;
    void hoverMoveEvent(QHoverEvent *) override;
    void hoverLeaveEvent(QHoverEvent *) override;

private:
    struct Cell {
        double gain = 0.0;
        bool audible = true;
        Look look;
    };

    // Which of the numbers from 0 are shown, and where among those
    struct Places {
        std::vector<int> numbers; // of those shown
        std::vector<int> places;  // of each number; of a hidden one that of the next
        std::vector<bool> visible;

        void set(int count, const QList<int> &hiddenPairs);
        int shown() const { return int(numbers.size()); }
        int placeOf(int number) const;
        bool shows(int number) const { return number >= 0 && number < int(visible.size()) && visible[size_t(number)]; }
    };

    void onData(const QList<int> &roles);
    bool readHidden(); // whether that is new
    bool showsRow(int row) const;
    void readLayout();
    void refresh(); // at the next frame, and only if it is in view
    void resizeToCells();
    void setHover(int row, int column);
    void redrawAll();
    QRgb emptyFill() const;
    QRgb fillOf(int column, double gain) const;

    QPointer<MixerClient> mixer_;
    QSizeF cellSize_{ 38, 25 };
    QFont font_;
    QList<QColor> hues_;
    QPointer<MatrixColors> colors_;
    double zoom_ = 1.0;
    int inputs_ = 0, playbacks_ = 0, columns_ = 0;
    Places inputPlaces_, playbackPlaces_, columnPlaces_;
    int hoverRow_ = -1, hoverColumn_ = -1;

    std::vector<Cell> cells_; // by row
    std::vector<int> dirty_;  // cells to write again
    bool allDirty_ = true;
    std::unique_ptr<MatrixAtlas> atlas_; // new ones wait here for the renderer
    bool atlasStale_ = true;
    int written_ = 0;
};

} // namespace hdsp
