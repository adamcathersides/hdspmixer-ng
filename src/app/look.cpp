// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/look.h"

#include "app/save_changed.h"

#include <algorithm>
#include <initializer_list>
#include <utility>

namespace hdsp {
namespace {

constexpr int kSaveDelayMs = 500;
constexpr std::initializer_list<const char *> kThemes{ "dark",    "light",         "contrast",
                                                       "classic", "solarizedDark", "solarizedLight" };

template <typename T, typename U>
void keepOneOf(T &value, std::initializer_list<U> allowed, const T &otherwise)
{
    if (std::find(allowed.begin(), allowed.end(), value) == allowed.end())
        value = otherwise;
}

constexpr std::initializer_list<const char *> kSizings{ "traditional", "scaled", "zoom" };
constexpr int kLeastZoom = 50, kMostZoom = 300;

} // namespace

Look::Look(const QString &file)
{
    saveTimer_.setSingleShot(true);
    saveTimer_.setInterval(kSaveDelayMs);
    connect(&saveTimer_, &QTimer::timeout, this, &Look::save);
    if (file.isEmpty())
        return;
    settings_.emplace(file, QSettings::IniFormat);
    load();
    connect(this, &Look::changed, &saveTimer_, qOverload<>(&QTimer::start));
}

Look::~Look()
{
    if (saveTimer_.isActive())
        save();
    if (instance == this)
        instance = nullptr;
}

Look *Look::create(QQmlEngine *, QJSEngine *)
{
    if (!instance)
        return new Look({}); // the engine deletes it
    QJSEngine::setObjectOwnership(instance, QJSEngine::CppOwnership);
    return instance;
}

Look::Meters Look::valid(Meters m)
{
    const Meters otherwise;
    keepOneOf(m.shows, { "both", "peak", "rms" }, otherwise.shows);
    keepOneOf(m.range, { 40, 60, 90 }, otherwise.range);
    keepOneOf(m.fall, { "slow", "medium", "fast" }, otherwise.fall);
    keepOneOf(m.hold, { 0.0, 1.5, 5.0, -1.0 }, otherwise.hold);
    if (m.overSamples < 1 || m.overSamples > 15)
        m.overSamples = otherwise.overSamples;
    keepOneOf(m.overHold, { "click", "3" }, otherwise.overHold);
    return m;
}

Look::Meters Look::defaults(const QString &theme)
{
    Meters m;
    m.segments = m.segmentsByTheme = theme == u"classic";
    return m;
}

void Look::setTheme(const QString &theme)
{
    QString now = theme;
    keepOneOf(now, kThemes, QStringLiteral("dark"));
    if (now == theme_)
        return;
    theme_ = now;
    if (meters_.segmentsByTheme)
        meters_.segments = meters_.segmentsByTheme = false;
    else if (now == u"classic" && !meters_.segments)
        meters_.segments = meters_.segmentsByTheme = true;
    emit changed();
}

void Look::set(const Meters &meters)
{
    const Meters now = valid(meters);
    if (now == meters_)
        return;
    meters_ = now;
    emit changed();
}

void Look::setMeterShows(const QString &shows)
{
    Meters m = meters_;
    m.shows = shows;
    set(m);
}

void Look::setMeterRange(int range)
{
    Meters m = meters_;
    m.range = range;
    set(m);
}

void Look::setMeterFall(const QString &fall)
{
    Meters m = meters_;
    m.fall = fall;
    set(m);
}

void Look::setMeterHold(double hold)
{
    Meters m = meters_;
    m.hold = hold;
    set(m);
}

void Look::setMeterRmsPlus3(bool plus3)
{
    Meters m = meters_;
    m.rmsPlus3 = plus3;
    set(m);
}

void Look::setMeterSegments(bool segments)
{
    Meters m = meters_;
    m.segments = segments;
    m.segmentsByTheme = false;
    set(m);
}

void Look::setPeakReadout(bool shown)
{
    Meters m = meters_;
    m.peakReadout = shown;
    set(m);
}

void Look::setOverSamples(int samples)
{
    Meters m = meters_;
    m.overSamples = samples;
    set(m);
}

void Look::setOverHold(const QString &hold)
{
    Meters m = meters_;
    m.overHold = hold;
    set(m);
}

void Look::setFaderDoubleClick(bool resets)
{
    if (resets == faderDoubleClick_)
        return;
    faderDoubleClick_ = resets;
    emit changed();
}

void Look::setPerStripOutputs(bool on)
{
    if (std::exchange(perStripOutputs_, on) != on)
        emit changed();
}

void Look::setViewButtons(bool shown)
{
    if (std::exchange(viewButtons_, shown) != shown)
        emit changed();
}

void Look::setInputsPostFader(bool post)
{
    if (std::exchange(inputsPostFader_, post) != post)
        emit changed();
}

void Look::setPlaybacksPostFader(bool post)
{
    if (std::exchange(playbacksPostFader_, post) != post)
        emit changed();
}

void Look::setSizing(const QString &sizing)
{
    QString now = sizing;
    keepOneOf(now, kSizings, QStringLiteral("traditional"));
    if (std::exchange(sizing_, now) != now)
        emit changed();
}

void Look::setZoom(int percent)
{
    const int now = percent < kLeastZoom || percent > kMostZoom ? 100 : percent;
    if (std::exchange(zoom_, now) != now)
        emit changed();
}

void Look::setTrayIcon(bool on)
{
    if (std::exchange(trayIcon_, on) != on)
        emit changed();
}

void Look::resetMeters()
{
    set(defaults(theme_));
}

MeterStyle Look::meterStyle() const
{
    return {
        .shows = meters_.shows == u"peak" ? MeterStyle::Peak
            : meters_.shows == u"rms"     ? MeterStyle::Rms
                                          : MeterStyle::Both,
        .rangeDb = double(meters_.range),
        // As the original hdspmixer has them.
        .fallDb = meters_.fall == u"slow" ? 8.3 : meters_.fall == u"medium" ? 15.0 : 23.7,
        // Until clicked: MeterStore holds it, for the channel.
        .holdSeconds = std::max(meters_.hold, 0.0),
        .rmsGainDb = meters_.rmsPlus3 ? 3.01 : 0.0,
        .segments = meters_.segments,
    };
}

void Look::load()
{
    // Anybody can edit the file, so nothing in it is taken for granted.
    const auto text = [&](const char *key) { return settings_->value(key).toString(); };
    const auto flag = [&](const char *key) { return text(key) == u"true"; };
    theme_ = text("theme");
    keepOneOf(theme_, kThemes, QStringLiteral("dark"));
    Meters m;
    m.shows = text("meterShows");
    m.range = settings_->value("meterRange").toInt();
    m.fall = text("meterFall");
    bool isNumber = false; // 0 is a value, too
    const double hold = settings_->value("meterHold").toDouble(&isNumber);
    if (isNumber)
        m.hold = hold;
    m.rmsPlus3 = flag("meterRmsPlus3");
    // Another window may have changed the theme without knowing of its segments.
    const bool byTheme = flag("segmentsByTheme");
    m.segments = flag("meterSegments") && (!byTheme || theme_ == u"classic");
    m.segmentsByTheme = m.segments && byTheme;
    m.peakReadout = text("peakReadout") != u"false";
    m.overSamples = settings_->value("overSamples").toInt();
    m.overHold = text("overHold");
    meters_ = valid(m);
    faderDoubleClick_ = text("faderDoubleClick") != u"false";
    perStripOutputs_ = flag("perStripOutputs");
    viewButtons_ = flag("viewButtons");
    inputsPostFader_ = flag("inputsPostFader");
    playbacksPostFader_ = flag("playbacksPostFader");
    sizing_ = text("sizing");
    keepOneOf(sizing_, kSizings, QStringLiteral("traditional"));
    zoom_ = settings_->value("zoom").toInt();
    if (zoom_ < kLeastZoom || zoom_ > kMostZoom)
        zoom_ = 100;
    trayIcon_ = flag("trayIcon");
    saved_ = values();
    if (byTheme && !m.segmentsByTheme) // then the file is not what these say
        saved_.removeIf([](const auto &value) { return value.key() == u"meterSegments" || value.key() == u"segmentsByTheme"; });
}

QVariantMap Look::values() const
{
    return {
        { "theme", theme_ },
        { "meterShows", meters_.shows },
        { "meterRange", meters_.range },
        { "meterFall", meters_.fall },
        { "meterHold", meters_.hold },
        { "meterRmsPlus3", meters_.rmsPlus3 },
        { "meterSegments", meters_.segments },
        { "segmentsByTheme", meters_.segmentsByTheme },
        { "peakReadout", meters_.peakReadout },
        { "overSamples", meters_.overSamples },
        { "overHold", meters_.overHold },
        { "faderDoubleClick", faderDoubleClick_ },
        { "perStripOutputs", perStripOutputs_ },
        { "viewButtons", viewButtons_ },
        { "inputsPostFader", inputsPostFader_ },
        { "playbacksPostFader", playbacksPostFader_ },
        { "sizing", sizing_ },
        { "zoom", zoom_ },
        { "trayIcon", trayIcon_ },
    };
}

void Look::save()
{
    saveChanged(*settings_, saved_, values());
}

} // namespace hdsp
