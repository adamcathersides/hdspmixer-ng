// SPDX-License-Identifier: GPL-2.0-or-later
// Where the matrix's cells are, and what they show. The mouse and the keyboard
// are in qml/tst_matrix.qml.
#include "ui_rig.h"

#include "app/matrix_item.h"
#include "core/gain.h"

#include <QQuickWindow>
#include <QSGGeometryNode>
#include <QSGRendererInterface>
#include <QSignalSpy>
#include <QtTest>

#include <cmath>

using namespace hdsp;

namespace {

// Also when it is not started by ctest: no windows on somebody's desktop.
[[maybe_unused]] const bool offscreen =
    qEnvironmentVariableIsSet("QT_QPA_PLATFORM") || qputenv("QT_QPA_PLATFORM", "offscreen");

constexpr QRgb kEmpty = 0xff282c31;

// Lets the test see what it draws.
struct Matrix : MatrixItem {
    using MatrixItem::MatrixItem;
    QSGNode *node = nullptr;
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *data) override
    {
        return node = MatrixItem::updatePaintNode(old, data);
    }
};

struct MatrixRig {
    UiRig service;
    QQuickWindow window;
    QQuickItem scrolled{ window.contentItem() }; // as if in a view
    MatrixColors colors;
    Matrix matrix{ &scrolled };

    explicit MatrixRig(bool visible = true, bool madi = false)
    {
        matrix.setVisible(visible);
        window.resize(800, 600);
        colors.empty = colors.weak = QColor(kEmpty);
        colors.ink = QColor(0x0f1114);
        colors.silencedInk = QColor(0xeceae4);
        colors.hatch = QColor(0, 0, 0, 119);
        colors.shade = QColor(0, 0, 0, 34);
        colors.weakest = 0.38;
        matrix.setColors(&colors);
        matrix.setHues({ QColor(0x7ab8ff), QColor(0xc9a2ff) });
        matrix.setMixer(&service.client());
        madi ? service.startMadi() : service.start();
        QVERIFY(QTest::qWaitFor([&] { return service.client().connected(); }));
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        settle();
    }
    MixerClient &mixer() { return service.client(); }
    void settle() { QTest::qWait(60); }
    // What changes to the cells cost.
    int written(const std::function<void()> &act)
    {
        settle();
        const int before = matrix.writtenCells();
        act();
        settle();
        return matrix.writtenCells() - before;
    }
};

} // namespace

class TestMatrixItem : public QObject {
    Q_OBJECT
private slots:
    void init() { QTest::failOnWarning(); }

    void size()
    {
        MatrixRig rig;
        QCOMPARE(rig.matrix.rows(), 52);
        QCOMPARE(rig.matrix.inputRows(), 26);
        QCOMPARE(rig.matrix.columns(), 26);
        QCOMPARE(rig.matrix.columnX(1), 39.0);
        QCOMPARE(rig.matrix.columnX(2), 78.0 + MatrixItem::kPairGap);
        QCOMPARE(rig.matrix.rowY(1), 26.0);
        QCOMPARE(rig.matrix.rowY(2), 52.0 + MatrixItem::kRowPairGap);
        // A divider before the playbacks, wider than the gap between pairs
        QCOMPARE(rig.matrix.rowY(26) - rig.matrix.rowY(25), 26.0 + MatrixItem::kSectionGap);
        QCOMPARE(rig.matrix.width(), rig.matrix.columnX(25) + 38);
        QCOMPARE(rig.matrix.height(), rig.matrix.rowY(51) + 25);
        rig.matrix.setCellSize({ 50, 25 });
        QCOMPARE(rig.matrix.columnX(1), 51.0);
        QCOMPARE(rig.matrix.width(), rig.matrix.columnX(25) + 50);
    }

    void cellAt()
    {
        MatrixRig rig;
        for (int c = 0; c < 26; ++c) {
            const double left = rig.matrix.columnX(c);
            QCOMPARE(rig.matrix.columnAt(left), c);
            QCOMPARE(rig.matrix.columnAt(left + 37.9), c);
            QCOMPARE(rig.matrix.columnAt(left + 38.9), c); // the line after it
            const int next = c == 25 || c % 2 ? -1 : c + 1;
            QCOMPARE(rig.matrix.columnAt(left + 39), next);
        }
        for (int r = 0; r < 52; ++r) {
            const double top = rig.matrix.rowY(r);
            QCOMPARE(rig.matrix.rowAt(top), r);
            QCOMPARE(rig.matrix.rowAt(top + 25.9), r);
            QCOMPARE(rig.matrix.rowAt(top + 26), r % 2 ? -1 : r + 1);
        }
        QCOMPARE(rig.matrix.rowAt(rig.matrix.rowY(26) - 0.1), -1); // the divider
        for (double outside : { -0.1, -100.0, 5000.0, double(NAN) }) {
            QCOMPARE(rig.matrix.rowAt(outside), -1);
            QCOMPARE(rig.matrix.columnAt(outside), -1);
        }
    }

    void hover()
    {
        MatrixRig rig;
        const auto hovered = [&] { return QPoint(rig.matrix.hoverColumn(), rig.matrix.hoverRow()); };
        QTest::mouseMove(&rig.window, { 40, 30 });
        QTRY_COMPARE(hovered(), QPoint(1, 1));
        QTest::mouseMove(&rig.window, { 80, 30 }); // between two pairs
        QTRY_COMPARE(hovered(), QPoint(-1, -1));
        QTest::mouseMove(&rig.window, { 40, 30 });
        QTRY_COMPARE(hovered(), QPoint(1, 1));
        // Scrolled away under a resting pointer
        rig.scrolled.setPosition({ -rig.matrix.columnX(4), -rig.matrix.rowY(30) });
        QTRY_COMPARE(hovered(), QPoint(5, 31));
        rig.matrix.setVisible(false);
        QTRY_COMPARE(hovered(), QPoint(-1, -1));
    }

    void looks()
    {
        MatrixRig rig;
        const auto look = [&](int row, int column) {
            rig.settle();
            return rig.matrix.look(row, column);
        };
        QCOMPARE(look(0, 0), (MatrixItem::Look{ kEmpty, QString(), false }));
        QCOMPARE(look(26, 0), (MatrixItem::Look{ 0xff7ab8ff, QStringLiteral("0.0"), false }));
        QCOMPARE(look(28, 2).fill, 0xffc9a2ffu);
        QCOMPARE(look(30, 4).fill, 0xff7ab8ffu); // the hues begin again
        rig.mixer().setCell(0, 0, 0, dbToLevel(-6));
        const MatrixItem::Look quiet = look(0, 0);
        QCOMPARE(quiet.text, QStringLiteral("-6.0"));
        rig.mixer().setCell(0, 0, 0, dbToLevel(-20));
        QVERIFY(qBlue(quiet.fill) < 0xff && qBlue(quiet.fill) > qBlue(look(0, 0).fill));
        QVERIFY(qBlue(look(0, 0).fill) > qBlue(kEmpty));
        // Silent, but still with its level
        rig.mixer().set(QStringLiteral("/input/1/mute"), 1);
        QVERIFY(look(0, 0).silenced);
        QCOMPARE(look(0, 0).text, QStringLiteral("-20.0"));
        QVERIFY(!look(26, 0).silenced);
        rig.mixer().set(QStringLiteral("/input/1/mute"), 0);
        rig.mixer().set(QStringLiteral("/input/1/solo"), 1);
        QVERIFY(!look(0, 0).silenced && rig.matrix.look(26, 0).silenced);
        QVERIFY(!rig.matrix.look(0, 1).silenced && !rig.matrix.look(1, 1).silenced); // off
    }

    void isOn()
    {
        QVERIFY(!MatrixItem::isOn(0));
        QVERIFY(!MatrixItem::isOn(1e-12));
        QVERIFY(MatrixItem::isOn(1.0 / 32768)); // the smallest gain of the card
    }

    void onlyWhatChangedIsWritten()
    {
        MatrixRig rig;
        QCOMPARE(rig.written([&] { rig.mixer().setCell(0, 3, 6, 0.5); }), 1);
        QCOMPARE(rig.written([&] { rig.mixer().setCell(0, 3, 6, 0.5); }), 0);
        // DAW 1 goes to one cell only
        QCOMPARE(rig.written([&] { rig.mixer().set(QStringLiteral("/playback/1/mute"), 1); }), 1);
        // Many changes before a frame cost one
        QCOMPARE(rig.written([&] {
            for (int i = 0; i < 100; ++i)
                rig.mixer().setCell(0, 3, 6, 0.5 + 0.001 * i);
        }), 1);
        QCOMPARE(rig.written([&] { rig.scrolled.setY(-200); }), 0);
        QCOMPARE(rig.written([&] { rig.mixer().rename(0, 0, QStringLiteral("Vox")); }), 0);
    }

    void hiddenItCostsNothing()
    {
        MatrixRig rig;
        rig.matrix.setVisible(false);
        QCOMPARE(rig.written([&] { rig.mixer().setCell(0, 3, 6, 0.5); }), 0);
        QCOMPARE(rig.matrix.look(3, 6).text, QString());
        rig.matrix.setVisible(true);
        QTRY_COMPARE(rig.matrix.look(3, 6).text, QStringLiteral("-6.0"));
    }

    // Changed and resized while another view shows
    void shownAfterAChange_data()
    {
        QTest::addColumn<bool>("shownBefore");
        QTest::addColumn<bool>("resized");
        QTest::newRow("shown before") << true << false;
        QTest::newRow("shown before, resized") << true << true;
        QTest::newRow("never shown") << false << false;
    }
    void shownAfterAChange()
    {
        QFETCH(bool, shownBefore);
        QFETCH(bool, resized);
        MatrixRig rig(shownBefore);
        rig.matrix.setVisible(false);
        rig.service.setDoubleSpeed(true);
        QTRY_COMPARE(rig.matrix.rows(), 28);
        rig.settle();
        if (resized)
            rig.matrix.setCellSize({ 60, 25 });
        rig.window.update(); // the other view draws
        rig.settle();
        rig.matrix.setVisible(true);
        rig.settle();
        for (int row = 0; row < 28; ++row)
            for (int column = 0; column < 14; ++column) {
                const MatrixItem::Look look = rig.matrix.look(row, column);
                QVERIFY(look.text.isEmpty() ? look.fill == kEmpty : look.fill != kEmpty);
            }
    }

    void otherLayout()
    {
        MatrixRig rig;
        QSignalSpy spy(&rig.matrix, &MatrixItem::layoutChanged);
        rig.service.setDoubleSpeed(true);
        QTRY_COMPARE(rig.matrix.rows(), 28);
        QVERIFY(spy.count() > 0);
        QCOMPARE(rig.matrix.inputRows(), 14);
        QCOMPARE(rig.matrix.columns(), 14);
        QCOMPARE(rig.matrix.rowAt(rig.matrix.rowY(27) + 1), 27);
        QCOMPARE(rig.matrix.rowAt(rig.matrix.rowY(27) + 30), -1);
        rig.settle();
        QCOMPARE(rig.matrix.look(14, 1).text, QStringLiteral("0.0"));
        QCOMPARE(rig.matrix.look(40, 0), MatrixItem::Look{});
    }

    // Each quad has its own four corners, however many there are.
    void geometry_data()
    {
        QTest::addColumn<bool>("madi");
        QTest::addColumn<int>("rows");
        QTest::addColumn<int>("columns");
        QTest::newRow("9652") << false << 52 << 26;
        QTest::newRow("MADI") << true << 128 << 64;
    }
    void geometry()
    {
        QFETCH(bool, madi);
        QFETCH(int, rows);
        QFETCH(int, columns);
        MatrixRig rig(true, madi);
        QCOMPARE(rig.matrix.rows(), rows);
        QCOMPARE(rig.matrix.columns(), columns);
        const int cells = rows * columns;
        rig.mixer().setCell(1, rows / 2 - 1, columns - 1, 1);
        rig.settle();
        QVERIFY(rig.matrix.node);
        QCOMPARE(rig.matrix.node->childCount(), 2);
        for (int layer : { 0, 1 }) { // fills, texts
            const auto *node = static_cast<QSGGeometryNode *>(rig.matrix.node->childAtIndex(layer));
            const QSGGeometry *geometry = node->geometry();
            QCOMPARE(geometry->vertexCount(), cells * 4 * (layer ? 6 : 1));
            QCOMPARE(geometry->indexCount(), geometry->vertexCount() / 4 * 6);
            const bool wide = geometry->indexType() == QSGGeometry::UnsignedIntType;
            for (int i = 0; i < geometry->indexCount(); ++i) {
                constexpr int kCorners[] = { 0, 1, 2, 2, 1, 3 };
                const uint index = wide ? geometry->indexDataAsUInt()[i] : geometry->indexDataAsUShort()[i];
                if (index != uint(i / 6 * 4 + kCorners[i % 6]))
                    QFAIL(qPrintable(QStringLiteral("Layer %1: index %2 is %3").arg(layer).arg(i).arg(index)));
            }
        }
        // The last cell is where it belongs, and so is its text: "0.0" and two unused.
        const auto geometryOf = [&](int layer) {
            return static_cast<QSGGeometryNode *>(rig.matrix.node->childAtIndex(layer))->geometry();
        };
        const QRectF last(rig.matrix.columnX(columns - 1), rig.matrix.rowY(rows - 1), 38, 25);
        const auto *fill = geometryOf(0)->vertexDataAsColoredPoint2D() + (cells - 1) * 4;
        QCOMPARE(QPointF(fill[0].x, fill[0].y), last.topLeft());
        QCOMPARE(QPointF(fill[3].x, fill[3].y), last.bottomRight());
        const auto *text = geometryOf(1)->vertexDataAsTexturedPoint2D() + (cells * 6 - 5) * 4;
        for (int glyph = 0; glyph < 5; ++glyph, text += 4) {
            const QRectF quad(QPointF(text[0].x, text[0].y), QPointF(text[3].x, text[3].y));
            QVERIFY(glyph < 3 ? last.contains(quad.center()) && quad.width() > 0 : quad.isEmpty());
        }
        QCOMPARE(rig.matrix.look(rows - 1, columns - 1).text, QStringLiteral("0.0"));
        QCOMPARE(rig.written([&] { rig.mixer().setCell(1, rows / 2 - 1, columns - 1, 0.5); }), 1);
    }

    void links()
    {
        MatrixRig rig;
        QSignalSpy spy(&rig.matrix, &MatrixItem::linksChanged);
        rig.mixer().set(QStringLiteral("/input/3/mute"), 1);
        rig.mixer().set(QStringLiteral("/output/3/link"), 1);
        QCOMPARE(spy.count(), 0);
        rig.mixer().set(QStringLiteral("/input/3/link"), 1);
        QCOMPARE(spy.count(), 1);
    }

    void pixels()
    {
        MatrixRig rig;
        // Run it with QT_QUICK_BACKEND=rhi QSG_RHI_BACKEND=opengl to see it.
        if (rig.window.rendererInterface()->graphicsApi() == QSGRendererInterface::Software)
            QSKIP("Qt's software renderer draws no cells.");
        rig.mixer().set(QStringLiteral("/playback/1/send/2/level"), 1);
        rig.mixer().set(QStringLiteral("/playback/2/mute"), 1);
        rig.scrolled.setY(-rig.matrix.rowY(26));
        rig.settle();
        const QImage image = rig.window.grabWindow();
        const auto darkest = [&](QRect area) {
            int least = 255;
            for (int y = area.top(); y <= area.bottom(); ++y)
                for (int x = area.left(); x <= area.right(); ++x)
                    least = std::min(least, qGray(image.pixel(x, y)));
            return least;
        };
        QCOMPARE(image.pixelColor(2, 2), QColor(0x7ab8ff));
        QCOMPARE(image.pixelColor(84, 2), QColor(0xc9a2ff));
        QCOMPARE(image.pixelColor(41, 2), QColor(kEmpty));
        QVERIFY(darkest({ 8, 5, 22, 15 }) < 40);   // "0.0"
        QVERIFY(darkest({ 1, 1, 6, 23 }) > 150);   // none beside it
        QVERIFY(darkest({ 40, 27, 5, 23 }) < 110); // hatched
    }
};

QTEST_MAIN(TestMatrixItem)
#include "tst_matrix_item.moc"
