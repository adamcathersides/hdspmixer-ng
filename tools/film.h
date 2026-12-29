// SPDX-License-Identifier: GPL-2.0-or-later
// Films of the window for the documentation: a script moves a pointer that is drawn
// into the picture, and ffmpeg makes a video of what the window shows meanwhile.
//
//   crop X Y W H          what of the window is in the film; the first line
//   move TARGET [MS]      to the middle of a control; or: move X Y [MS]
//   click | rclick | dclick
//   hold MS               the button down for so long
//   drag DX DY MS
//   key KEY [LABEL]       as in "key S", and shows it
//   type TEXT
//   wait MS
//
// TARGET is inputs/3/fader (row, channel from 1, objectName in the strip), the objectName
// of anything else, or "entry TEXT" for an entry of the open menu.
#pragma once

#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QImage>
#include <QKeyEvent>
#include <QKeySequence>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTimer>

#include <functional>

namespace film {

class Film {
public:
    // `animate` is called before each picture with the seconds since the start.
    Film(QQuickWindow &window, std::function<void(double)> animate) : window_(window), animate_(std::move(animate)) { }

    void run(const QString &script, const QString &file)
    {
        QFile in(script);
        if (!in.open(QIODevice::ReadOnly | QIODevice::Text))
            qFatal("Cannot read %s.", qPrintable(script));
        file_ = file;
        while (!in.atEnd()) {
            const QString line = QString::fromUtf8(in.readLine()).trimmed();
            if (!line.isEmpty() && !line.startsWith(u'#'))
                step(line);
        }
        ffmpeg_.closeWriteChannel();
        if (!ffmpeg_.waitForFinished(120000) || ffmpeg_.exitCode() != 0)
            qFatal("ffmpeg failed: %s", ffmpeg_.readAllStandardError().constData());
    }

private:
    static constexpr int kFps = 30;

    void step(const QString &line)
    {
        const QString what = line.section(u' ', 0, 0), rest = line.section(u' ', 1);
        const QStringList words = rest.split(u' ', Qt::SkipEmptyParts);
        const auto number = [&](int i) { return words.value(i).toDouble(); };
        if (what == u"crop") {
            crop_ = QRectF(number(0), number(1), number(2), number(3));
            at_ = crop_.center() + QPointF(crop_.width() / 4, crop_.height() / 4);
            start();
        } else if (what == u"move") {
            bool xy = false;
            words.value(0).toDouble(&xy);
            if (xy)
                return moveTo({ number(0), number(1) }, words.size() > 2 ? number(2) : 700);
            bool timed = false;
            const double ms = words.size() > 1 ? words.last().toDouble(&timed) : 0;
            moveTo(middleOf(timed ? rest.section(u' ', 0, -2) : rest), timed ? ms : 700);
        } else if (what == u"click" || what == u"rclick") {
            press(what == u"click" ? Qt::LeftButton : Qt::RightButton, 110);
            show(250);
        } else if (what == u"dclick") {
            press(Qt::LeftButton, 60);
            show(60);
            send(QEvent::MouseButtonDblClick, Qt::LeftButton);
            show(60);
            send(QEvent::MouseButtonRelease, Qt::LeftButton);
            show(250);
        } else if (what == u"hold") {
            press(Qt::LeftButton, number(0));
        } else if (what == u"drag") {
            const QPointF from = at_, by(number(0), number(1));
            send(QEvent::MouseButtonPress, Qt::LeftButton);
            down_ = true;
            glide(from, from + by, number(2));
            down_ = false;
            send(QEvent::MouseButtonRelease, Qt::LeftButton);
        } else if (what == u"key") {
            key_ = words.size() > 1 ? rest.section(u' ', 1) : words.value(0);
            const QKeyCombination keys = QKeySequence::fromString(words.value(0))[0];
            const QString text = words.value(0).size() == 1 ? words.value(0).toLower() : QString();
            show(350);
            press(keys, text);
            show(900);
            key_.clear();
        } else if (what == u"type") {
            for (const QChar c : rest) {
                press(QKeyCombination(Qt::Key_unknown), c);
                show(70);
            }
        } else if (what == u"wait") {
            show(number(0));
        } else {
            qFatal("No such step: %s", qPrintable(line));
        }
    }

    void start()
    {
        const double ratio = window_.effectiveDevicePixelRatio();
        const auto even = [&](double v) { return int(v * ratio) / 2 * 2; };
        size_ = { even(crop_.width()), even(crop_.height()) };
        ffmpeg_.start(QStringLiteral("ffmpeg"),
                      { "-y", "-loglevel", "error", "-f", "rawvideo", "-pix_fmt", "rgb32", "-s",
                        QStringLiteral("%1x%2").arg(size_.width()).arg(size_.height()), "-r", QString::number(kFps),
                        "-i", "-", "-c:v", "libx264", "-preset", "slow", "-crf", "24", "-pix_fmt", "yuv420p",
                        "-movflags", "+faststart", file_ });
        if (!ffmpeg_.waitForStarted())
            qFatal("ffmpeg does not start.");
        clock_.start();
        send(QEvent::MouseMove, Qt::NoButton);
    }

    QPointF middleOf(const QString &target)
    {
        QQuickItem *item = nullptr;
        const QStringList parts = target.split(u'/');
        if (target.startsWith(u"entry ")) {
            const QString text = target.mid(6);
            item = find(window_.contentItem(), [&](QQuickItem *i) {
                return i->isVisible() && i->inherits("QQuickMenuItem") && i->property("text").toString() == text;
            });
        } else if (parts.size() == 3) {
            const int channel = parts[1].toInt() - 1;
            QQuickItem *const row = find(window_.contentItem(), [&](QQuickItem *i) { return i->objectName() == parts[0] && i->property("expanded").isValid(); });
            QQuickItem *const pair = row ? find(row, [&](QQuickItem *i) {
                return i->property("joined").isValid() && i->property("number") == channel / 2;
            }) : nullptr;
            int skip = pair && !pair->property("joined").toBool() ? channel % 2 : 0;
            item = pair ? find(pair, [&](QQuickItem *i) {
                return i->isVisible() && i->objectName() == parts[2] && skip-- == 0;
            }) : nullptr;
        } else {
            item = find(window_.contentItem(), [&](QQuickItem *i) { return i->isVisible() && i->objectName() == target; });
        }
        if (!item)
            qFatal("There is no %s.", qPrintable(target));
        // The cap of a fader is where its position is, not in the middle.
        const QVariant travel = item->property("travel");
        if (travel.isValid() && item->objectName() == u"fader")
            return item->mapToScene({ item->width() / 2, (1 - item->property("position").toDouble()) * travel.toDouble()
                                                             + (item->height() - travel.toDouble()) / 2 });
        return item->mapToScene({ item->width() / 2, item->height() / 2 });
    }

    static QQuickItem *find(QQuickItem *in, const std::function<bool(QQuickItem *)> &is)
    {
        if (is(in))
            return in;
        for (QQuickItem *child : in->childItems())
            if (QQuickItem *found = find(child, is))
                return found;
        return nullptr;
    }

    void moveTo(QPointF to, double ms) { glide(at_, to, ms); }
    void glide(QPointF from, QPointF to, double ms)
    {
        const int frames = std::max(1, int(ms * kFps / 1000));
        for (int i = 1; i <= frames; ++i) {
            const double t = double(i) / frames;
            at_ = from + (to - from) * (t * t * (3 - 2 * t));
            send(QEvent::MouseMove, Qt::NoButton);
            picture();
        }
    }
    void press(Qt::MouseButton button, double ms)
    {
        send(QEvent::MouseButtonPress, button);
        down_ = true;
        show(ms);
        down_ = false;
        send(QEvent::MouseButtonRelease, button);
    }
    void press(QKeyCombination keys, const QString &text)
    {
        for (const auto type : { QEvent::KeyPress, QEvent::KeyRelease }) {
            QKeyEvent event(type, keys.key(), keys.keyboardModifiers(), text);
            QCoreApplication::sendEvent(&window_, &event);
        }
    }
    void send(QEvent::Type type, Qt::MouseButton button)
    {
        const Qt::MouseButton with = type == QEvent::MouseMove ? Qt::NoButton : button;
        const Qt::MouseButtons held = type == QEvent::MouseButtonRelease ? Qt::NoButton
            : type == QEvent::MouseMove ? (down_ ? Qt::LeftButton : Qt::NoButton) : button;
        QMouseEvent event(type, at_, at_, with, held, Qt::NoModifier);
        event.setTimestamp(quint64(clock_.elapsed()) + 1000);
        QCoreApplication::sendEvent(&window_, &event);
    }
    void show(double ms)
    {
        for (int i = std::max(1, int(ms * kFps / 1000)); i > 0; --i)
            picture();
    }

    // Waits until it is time for the next one, so that animations have their speed.
    void picture()
    {
        const qint64 due = qint64(++pictures_) * 1000 / kFps;
        if (const qint64 left = due - clock_.elapsed(); left > 0) {
            QEventLoop loop;
            QTimer::singleShot(int(left), Qt::PreciseTimer, &loop, &QEventLoop::quit);
            loop.exec();
        } else {
            QCoreApplication::processEvents();
        }
        animate_(double(pictures_) / kFps);
        const double ratio = window_.effectiveDevicePixelRatio();
        QImage image = window_.grabWindow().convertToFormat(QImage::Format_RGB32);
        image.setDevicePixelRatio(1);
        image = image.copy(QRect(QPoint(int(crop_.x() * ratio), int(crop_.y() * ratio)), size_));
        {
            QPainter p(&image);
            p.setRenderHint(QPainter::Antialiasing);
            p.scale(ratio, ratio);
            p.translate(-crop_.topLeft());
            pointer(p);
            if (!key_.isEmpty())
                key(p);
        }
        for (int y = 0; y < image.height(); ++y)
            ffmpeg_.write(reinterpret_cast<const char *>(image.constScanLine(y)), qint64(image.width()) * 4);
        while (ffmpeg_.bytesToWrite() > 50'000'000)
            ffmpeg_.waitForBytesWritten();
    }
    void pointer(QPainter &p) const
    {
        if (down_) {
            p.setPen(QPen(QColor("#ffd84d"), 2.5));
            p.setBrush(QColor(255, 216, 77, 70));
            p.drawEllipse(at_, 15, 15);
        }
        QPainterPath arrow;
        arrow.addPolygon(QPolygonF({ { 0, 0 }, { 0, 18 }, { 4.4, 14 }, { 7.4, 20.6 }, { 10.4, 19.3 }, { 7.5, 12.8 }, { 13, 12.4 } }));
        arrow.closeSubpath();
        p.setPen(QPen(QColor("#15171a"), 1.4));
        p.setBrush(Qt::white);
        p.drawPath(arrow.translated(at_));
    }
    void key(QPainter &p) const
    {
        QFont font = p.font();
        font.setPixelSize(24);
        font.setBold(true);
        p.setFont(font);
        const double width = std::max(48.0, p.fontMetrics().horizontalAdvance(key_) + 28.0);
        const QRectF cap(crop_.center().x() - width / 2, crop_.bottom() - 70, width, 46);
        p.setPen(QPen(QColor("#15171a"), 2));
        p.setBrush(QColor("#ffd84d"));
        p.drawRoundedRect(cap, 7, 7);
        p.drawText(cap, Qt::AlignCenter, key_);
    }

    QQuickWindow &window_;
    std::function<void(double)> animate_;
    QProcess ffmpeg_;
    QElapsedTimer clock_;
    QString file_, key_;
    QRectF crop_;
    QSize size_;
    QPointF at_;
    bool down_ = false;
    int pictures_ = 0;
};

} // namespace film
