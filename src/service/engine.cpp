// SPDX-License-Identifier: GPL-2.0-or-later
#include "service/engine.h"

#include <QDir>
#include <QFile>

#include <algorithm>
#include <cstdlib>
#include <optional>
#include <utility>

namespace hdsp {
namespace {

constexpr int kSaveDelayMs = 500;
constexpr int kRetryMs = 1000;
constexpr int kMaxNameLength = 64;

QString speedKey(Speed speed)
{
    switch (speed) {
    case Speed::Single: return QStringLiteral("single");
    case Speed::Double: return QStringLiteral("double");
    case Speed::Quad: break;
    }
    return QStringLiteral("quad");
}

QString nameKey(Row row, const Channel &channel)
{
    const QLatin1String rowName(row == Row::Input      ? "input"
                                : row == Row::Playback ? "playback"
                                                       : "output");
    return rowName + QLatin1Char('/') + QString::fromStdString(channel.id);
}

QString cleanName(QString name)
{
    name.removeIf([](QChar c) {
        return c.category() == QChar::Other_Control || c.category() == QChar::Separator_Line
            || c.category() == QChar::Separator_Paragraph;
    });
    // Counted in code points, so that a surrogate pair is never split.
    const QList<uint> characters = name.trimmed().toUcs4().mid(0, kMaxNameLength);
    return QString::fromUcs4(reinterpret_cast<const char32_t *>(characters.constData()),
                             characters.size())
        .trimmed();
}

// The controls that are not at their default.
QJsonObject toJson(const Mixer &mixer)
{
    const std::vector<Change> values = mixer.all();
    const std::vector<Change> defaults = Mixer(mixer.layout()).all(); // in the same order
    QJsonObject json;
    for (size_t i = 0; i < values.size(); ++i)
        if (values[i].value != defaults[i].value)
            json[QString::fromStdString(toPath(values[i].id))] = values[i].value;
    return json;
}

// The mixer must be new. It ignores controls it lacks and clamps the values.
void restore(Mixer &mixer, const QJsonObject &json)
{
    // Links come last: a linked strip would pass its values on to its partner,
    // which may have its own mute and pan. Levels are equal by then, so that
    // making the link does not change them.
    std::vector<Change> links;
    for (auto it = json.begin(); it != json.end(); ++it) {
        const std::optional<ParamId> id = fromPath(it.key().toStdString());
        if (!id)
            continue;
        if (id->kind == Kind::Link)
            links.push_back({ *id, it->toDouble() });
        else
            mixer.set(*id, it->toDouble());
    }
    for (const Change &link : links)
        mixer.set(link.id, link.value);
}

} // namespace

bool stockMixerRunning(const QString &procDir)
{
    const QDir proc(procDir);
    const QStringList processes = proc.entryList({ QStringLiteral("[0-9]*") }, QDir::Dirs);
    return std::any_of(processes.begin(), processes.end(), [&](const QString &pid) {
        QFile comm(proc.filePath(pid + QLatin1String("/comm")));
        return comm.open(QIODevice::ReadOnly) && comm.readAll().trimmed() == "hdspmixer";
    });
}

Engine::Engine(CardBackend &card, Store &store, std::function<bool()> otherMixerRunning)
    : card_(card), store_(store), otherMixerRunning_(std::move(otherMixerRunning)),
      writer_(card), mixer_(Layout{})
{
    for (QTimer *timer : { &flushTimer_, &retryTimer_, &saveTimer_ })
        timer->setSingleShot(true);
    connect(&flushTimer_, &QTimer::timeout, this, &Engine::flush);
    connect(&retryTimer_, &QTimer::timeout, this, &Engine::onRetry);
    connect(&saveTimer_, &QTimer::timeout, this, &Engine::save);
}

Engine::~Engine()
{
    const QSignalBlocker quiet(this); // nobody should look at us any more
    savePending();
}

bool Engine::savePending()
{
    if (flushTimer_.isActive()) {
        flushTimer_.stop();
        flush();
    }
    if (dirty_)
        save();
    return !dirty_;
}

void Engine::start()
{
    connect(&card_, &CardBackend::lost, this, &Engine::onLost);
    connect(&card_, &CardBackend::found, this, &Engine::onFound);
    connect(&card_, &CardBackend::speedChanged, this, &Engine::onSpeedChanged);
    cardPresent_ = true;

    QString warning;
    const std::optional<QJsonObject> saved = store_.load(card_.identity(), &warning);
    setWarning(Warning::File, warning);
    if (saved) {
        speeds_ = (*saved)[QLatin1String("speeds")].toObject();
        const QJsonObject names = (*saved)[QLatin1String("names")].toObject();
        for (auto it = names.begin(); it != names.end(); ++it)
            if (const QString name = cleanName(it->toString()); !name.isEmpty())
                names_[it.key()] = name;
    }

    const bool otherMixer = otherMixerRunning_();
    if (otherMixer)
        setWarning(Warning::OtherMixer,
                   QStringLiteral("hdspmixer is running too, so the card's current gains are "
                                  "used. Close it: both programs change the same gains."));
    keepPrevious_ = otherMixer && saved;
    // Only here: later speed changes restore even if another mixer is running.
    enterSpeed(!otherMixer);
}

void Engine::set(const ParamId &id, double value, int origin)
{
    // Without strips the master switches would still exist.
    if (!mixer_.layout().pairs.empty())
        report(mixer_.set(id, value), origin);
}

void Engine::setCell(Row row, int ch, int outCh, double gain, int origin)
{
    report(mixer_.setCell(row, ch, outCh, gain), origin);
}

void Engine::report(const std::vector<Change> &changes, int origin)
{
    if (changes.empty())
        return;
    flushTimer_.start(0);
    if (haveMix_)
        scheduleSave();
    emit changed(changes, origin);
}

const Channel *Engine::channel(Row row, int ch) const
{
    const Layout &layout = mixer_.layout();
    const std::vector<Channel> &channels = row == Row::Input ? layout.inputs
        : row == Row::Playback                               ? layout.playbacks
                                                             : layout.outputs;
    return ch >= 0 && size_t(ch) < channels.size() ? &channels[size_t(ch)] : nullptr;
}

QString Engine::name(Row row, int ch) const
{
    const Channel *strip = channel(row, ch);
    if (!strip)
        return {};
    return names_[nameKey(row, *strip)].toString(QString::fromStdString(strip->name));
}

void Engine::setName(Row row, int ch, const QString &name, int origin)
{
    const Channel *strip = channel(row, ch);
    if (!strip)
        return;
    const QString key = nameKey(row, *strip);
    const QString cleaned = cleanName(name);
    if (cleaned == names_.value(key).toString()) // empty if it has none
        return;
    if (cleaned.isEmpty())
        names_.remove(key);
    else
        names_[key] = cleaned;
    scheduleSave();
    emit nameChanged(row, ch, this->name(row, ch), origin);
}

void Engine::readFromCard()
{
    if (!cardPresent_)
        return;
    sync_ = Sync::Adopt;
    if (syncWithCard())
        emit reset();
}

QStringList Engine::warnings() const
{
    QStringList texts;
    for (const auto &[warning, text] : warnings_)
        texts.append(text);
    return texts;
}

void Engine::setWarning(Warning warning, const QString &text)
{
    const auto it = warnings_.find(warning);
    if (text == (it == warnings_.end() ? QString() : it->second))
        return;
    if (text.isEmpty())
        warnings_.erase(it);
    else
        warnings_[warning] = text;
    emit statusChanged();
}

void Engine::onLost()
{
    cardPresent_ = false;
    // A card that comes back has lost its gains. Whatever was going on, the mix
    // we have is then the right one.
    if (haveMix_)
        sync_ = Sync::Restore;
    retryTimer_.stop();
    setWarning(Warning::Read, {});
    setWarning(Warning::Write, {});
    emit statusChanged();
}

void Engine::onFound()
{
    cardPresent_ = true;
    const Expansion expansion = card_.expansion();
    if (card_.speed() != speed_ || expansion.in != expansion_.in
        || expansion.out != expansion_.out) {
        changeSpeed();
    } else {
        if (haveMix_)
            sync_ = Sync::Restore;
        if (syncWithCard())
            emit reset();
    }
    emit statusChanged();
}

void Engine::onSpeedChanged()
{
    if (card_.speed() != speed_)
        changeSpeed();
}

void Engine::onRetry()
{
    if (sync_ == Sync::Done)
        flush();
    else if (syncWithCard())
        emit reset();
}

void Engine::changeSpeed()
{
    if (haveMix_) {
        speeds_ = speedsToSave();
        scheduleSave();
    }
    enterSpeed(true);
}

// Makes the mixer for the card's present speed, with its saved mix if there is
// one and it may be restored.
void Engine::enterSpeed(bool mayRestore)
{
    speed_ = card_.speed();
    expansion_ = card_.expansion();
    const std::optional<Layout> layout = layoutFor(card_.type(), speed_, expansion_);
    const QJsonValue saved = speeds_.value(speedKey(speed_));

    mixer_ = Mixer(layout.value_or(Layout{}));
    haveMix_ = layout && mayRestore && saved.isObject();
    sync_ = haveMix_ ? Sync::Restore : Sync::Adopt;
    if (haveMix_)
        restore(mixer_, saved.toObject());

    retryTimer_.stop();
    setWarning(Warning::Read, {});
    setWarning(Warning::Write, {});
    setWarning(Warning::Layout,
               layout ? QString()
                      : QStringLiteral("The mixer does not support this card at its current "
                                       "sample rate."));
    syncWithCard();
    emit reset();
}

// Until every gain could be read, nothing is adopted and nothing written.
bool Engine::syncWithCard()
{
    if (!cardPresent_ || mixer_.layout().pairs.empty())
        return false;

    std::vector<GainWrite> atCard;
    bool complete = true;
    Mixer adopted = mixer_;
    adopted.adopt([&](int src, int dst) {
        const std::optional<int> value = complete ? card_.readGain(src, dst) : std::nullopt;
        complete = value.has_value();
        atCard.push_back({ src, dst, value.value_or(0) });
        return value.value_or(0);
    });
    if (!complete) {
        retryTimer_.start(kRetryMs);
        setWarning(Warning::Read, QStringLiteral("The card's gains cannot be read, so nothing "
                                                 "is sent to it. Trying again."));
        return false;
    }

    // Seeding with the gains as the model sees them, not as read, keeps those it
    // cannot hold from being rewritten before the user changes them.
    const std::vector<GainWrite> seen = adopted.gains();
    writer_.seed(seen);
    // Both lists hold each send's left and right side next to each other, in the
    // same order.
    const auto differs = [&](size_t i) { return std::abs(seen[i].value - atCard[i].value) > 1; };
    for (size_t i = 0; i + 1 < seen.size(); i += 2)
        if (differs(i) || differs(i + 1))
            writer_.tie(seen[i].src, seen[i].dst, seen[i + 1].dst);
    const bool adopt = sync_ == Sync::Adopt;
    sync_ = Sync::Done;
    if (adopt) {
        mixer_ = std::move(adopted);
        if (haveMix_) // the user asked to replace it
            scheduleSave();
        haveMix_ = true;
    } else {
        flushTimer_.start(0);
    }
    setWarning(Warning::Read, {});
    return adopt;
}

void Engine::flush()
{
    if (!cardPresent_ || sync_ != Sync::Done)
        return;
    const std::vector<GainWrite> wanted = mixer_.gains();
    writer_.flush(wanted);
    if (writer_.holds(wanted)) {
        retryTimer_.stop();
        setWarning(Warning::Write, {});
    } else {
        retryTimer_.start(kRetryMs);
        setWarning(Warning::Write,
                   QStringLiteral("The card does not accept changes. Trying again."));
    }
}

void Engine::scheduleSave()
{
    dirty_ = true;
    saveTimer_.start(kSaveDelayMs);
}

// If this fails, the next change or the end of the program tries again.
void Engine::save()
{
    const QString identity = card_.identity();
    if (keepPrevious_ && store_.keepPrevious(identity))
        keepPrevious_ = false;
    const bool saved = !keepPrevious_
        && store_.save(identity, { { QStringLiteral("names"), names_ },
                                   { QStringLiteral("speeds"), speedsToSave() } });
    dirty_ = !saved;
    setWarning(Warning::Save, saved ? QString() : QStringLiteral("The mix could not be saved."));
}

// What is not known, or not loaded, stays as it was in the file.
QJsonObject Engine::speedsToSave() const
{
    QJsonObject speeds = speeds_;
    if (haveMix_)
        speeds[speedKey(speed_)] = toJson(mixer_);
    return speeds;
}

} // namespace hdsp
