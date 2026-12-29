// SPDX-License-Identifier: GPL-2.0-or-later
// How the window looks, as the user likes it. Kept in a file.
#pragma once

#include "app/meter_ballistics.h"

#include <QObject>
#include <QQmlEngine>
#include <QSettings>
#include <QString>
#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <optional>
#include <utility>

namespace hdsp {

// The singleton Look. A value that is not one of those named here, from the file
// or from QML, becomes the default.
class Look : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // "dark", "light", "contrast", "classic", "solarizedDark", "solarizedLight"
    Q_PROPERTY(QString theme READ theme WRITE setTheme NOTIFY changed)
    // "both": RMS bar and peak line; "peak": peak bar and peak line; "rms": RMS bar
    Q_PROPERTY(QString meterShows READ meterShows WRITE setMeterShows NOTIFY changed)
    Q_PROPERTY(int meterRange READ meterRange WRITE setMeterRange NOTIFY changed) // 40, 60, 90 dB
    Q_PROPERTY(QString meterFall READ meterFall WRITE setMeterFall NOTIFY changed) // "slow", "medium", "fast"
    // Seconds: 0, 1.5, 5, or -1 for until clicked
    Q_PROPERTY(double meterHold READ meterHold WRITE setMeterHold NOTIFY changed)
    Q_PROPERTY(bool meterRmsPlus3 READ meterRmsPlus3 WRITE setMeterRmsPlus3 NOTIFY changed)
    Q_PROPERTY(bool meterSegments READ meterSegments WRITE setMeterSegments NOTIFY changed)
    Q_PROPERTY(bool peakReadout READ peakReadout WRITE setPeakReadout NOTIFY changed) // the highest peak in dB, above a fader
    Q_PROPERTY(int overSamples READ overSamples WRITE setOverSamples NOTIFY changed) // 1..15
    Q_PROPERTY(QString overHold READ overHold WRITE setOverHold NOTIFY changed) // "click", or "3" seconds
    Q_PROPERTY(bool faderDoubleClick READ faderDoubleClick WRITE setFaderDoubleClick NOTIFY changed) // sets 0 dB
    Q_PROPERTY(bool perStripOutputs READ perStripOutputs WRITE setPerStripOutputs NOTIFY changed) // see MixerClient::perStrip
    Q_PROPERTY(bool viewButtons READ viewButtons WRITE setViewButtons NOTIFY changed) // in the control panel
    // Whether the meters of these rows show the level after the fader
    Q_PROPERTY(bool inputsPostFader READ inputsPostFader WRITE setInputsPostFader NOTIFY changed)
    Q_PROPERTY(bool playbacksPostFader READ playbacksPostFader WRITE setPlaybacksPostFader NOTIFY changed)
    // How large everything is: "traditional"; "scaled", so that all channels fit into the
    // window; or "zoom", by the number of percent
    Q_PROPERTY(QString sizing READ sizing WRITE setSizing NOTIFY changed)
    Q_PROPERTY(int zoom READ zoom WRITE setZoom NOTIFY changed) // 50..300
    Q_PROPERTY(bool trayIcon READ trayIcon WRITE setTrayIcon NOTIFY changed) // if the desktop has a tray
    Q_PROPERTY(bool metersAreDefault READ metersAreDefault NOTIFY changed)
public:
    // Without a file nothing is kept.
    explicit Look(const QString &file);
    ~Look() override; // saves

    // Set it before loading any QML, and keep it for as long as the engine
    // lives. Else each engine has one of its own, without a file.
    static inline Look *instance = nullptr;
    static Look *create(QQmlEngine *, QJSEngine *);

    QString theme() const { return theme_; }
    QString meterShows() const { return meters_.shows; }
    int meterRange() const { return meters_.range; }
    QString meterFall() const { return meters_.fall; }
    double meterHold() const { return meters_.hold; }
    bool meterRmsPlus3() const { return meters_.rmsPlus3; }
    bool meterSegments() const { return meters_.segments; }
    bool peakReadout() const { return meters_.peakReadout; }
    int overSamples() const { return meters_.overSamples; }
    QString overHold() const { return meters_.overHold; }
    bool faderDoubleClick() const { return faderDoubleClick_; }
    bool perStripOutputs() const { return perStripOutputs_; }
    bool viewButtons() const { return viewButtons_; }
    bool inputsPostFader() const { return inputsPostFader_; }
    bool playbacksPostFader() const { return playbacksPostFader_; }
    QString sizing() const { return sizing_; }
    int zoom() const { return zoom_; }
    bool trayIcon() const { return trayIcon_; }
    bool metersAreDefault() const { return meters_ == defaults(theme_); }

    // The classic theme has segments as long as the user has not chosen otherwise.
    void setTheme(const QString &);
    void setMeterShows(const QString &shows) { change(&Meters::shows, shows); }
    void setMeterRange(int range) { change(&Meters::range, range); }
    void setMeterFall(const QString &fall) { change(&Meters::fall, fall); }
    void setMeterHold(double hold) { change(&Meters::hold, hold); }
    void setMeterRmsPlus3(bool plus3) { change(&Meters::rmsPlus3, plus3); }
    void setMeterSegments(bool);
    void setPeakReadout(bool shown) { change(&Meters::peakReadout, shown); }
    void setOverSamples(int samples) { change(&Meters::overSamples, samples); }
    void setOverHold(const QString &hold) { change(&Meters::overHold, hold); }
    void setFaderDoubleClick(bool resets) { change(faderDoubleClick_, resets); }
    void setPerStripOutputs(bool on) { change(perStripOutputs_, on); }
    void setViewButtons(bool shown) { change(viewButtons_, shown); }
    void setInputsPostFader(bool post) { change(inputsPostFader_, post); }
    void setPlaybacksPostFader(bool post) { change(playbacksPostFader_, post); }
    void setSizing(const QString &);
    void setZoom(int);
    void setTrayIcon(bool on) { change(trayIcon_, on); }
    Q_INVOKABLE void resetMeters();

    MeterStyle meterStyle() const;

signals:
    void changed(); // once, however many of them did

private:
    struct Meters {
        QString shows = QStringLiteral("both");
        int range = 60;
        QString fall = QStringLiteral("fast");
        double hold = 1.5;
        bool rmsPlus3 = false, segments = false, peakReadout = true;
        int overSamples = 1;
        QString overHold = QStringLiteral("click");
        bool segmentsByTheme = false; // they are on because of the theme
        bool operator==(const Meters &) const = default;
    };
    static Meters valid(Meters);
    static Meters defaults(const QString &theme);
    void set(const Meters &);
    template<typename T> void change(T Meters::*value, const T &now)
    {
        Meters m = meters_;
        m.*value = now;
        set(m);
    }
    template<typename T> void change(T &value, const T &now)
    {
        if (std::exchange(value, now) != now)
            emit changed();
    }
    void load();
    QVariantMap values() const; // as in the file
    void save();

    std::optional<QSettings> settings_;
    QVariantMap saved_; // the values that this window has read or saved
    QTimer saveTimer_;
    QString theme_ = QStringLiteral("dark");
    Meters meters_;
    bool faderDoubleClick_ = true;
    bool perStripOutputs_ = false;
    bool viewButtons_ = false;
    bool inputsPostFader_ = false, playbacksPostFader_ = false;
    QString sizing_ = QStringLiteral("traditional");
    int zoom_ = 100;
    bool trayIcon_ = false;
};

} // namespace hdsp
