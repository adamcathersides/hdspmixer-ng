// SPDX-License-Identifier: GPL-2.0-or-later
#include "client/control_names.h"

#include <QCoreApplication>
#include <QStringList>
#include <QStringView>

#include <optional>
#include <utility>

namespace hdsp {
namespace {

QString tr(const char *text)
{
    return QCoreApplication::translate("hdsp::ControlNames", text);
}

// The name without the given last word, if it ends in that.
std::optional<QStringView> withoutSuffix(QStringView name, QLatin1String suffix)
{
    if (!name.endsWith(suffix, Qt::CaseInsensitive))
        return std::nullopt;
    const QStringView stem = name.chopped(suffix.size());
    if (stem.isEmpty())
        return std::nullopt;
    // "MainL" ends in a word of its own, "Hall" does not.
    const QChar before = stem.back(), first = name[stem.size()];
    if (before.isLetter() && !(before.isLower() && first.isUpper()))
        return std::nullopt;
    return stem;
}

QStringView withoutNumber(QStringView name)
{
    while (!name.isEmpty() && name.back().isDigit())
        name.chop(1);
    return name;
}

} // namespace

QString commonName(const QString &a, const QString &b)
{
    if (a == b)
        return a;
    for (const auto &[left, right] : { std::pair(QLatin1String("left"), QLatin1String("right")),
                                       std::pair(QLatin1String("l"), QLatin1String("r")) }) {
        QStringView stem = withoutSuffix(a, left).value_or(QStringView());
        if (stem != withoutSuffix(b, right).value_or(QStringView()))
            continue;
        while (!stem.isEmpty() && (stem.back().isSpace() || stem.back() == u'-' || stem.back() == u'_'))
            stem.chop(1);
        if (!stem.isEmpty())
            return stem.trimmed().toString();
    }
    const QStringView stem = withoutNumber(a);
    if (stem == withoutNumber(b) && stem.size() < a.size() && stem.size() < b.size())
        return a + u'+' + b.mid(stem.size());
    return a + QLatin1String(" / ") + b;
}

QString controlName(const Target &target, const QString &strip, const QString &pair)
{
    if (const Action *action = std::get_if<Action>(&target)) {
        switch (action->what) {
        case Action::RecallSnapshot: return tr("Recall snapshot %1").arg(action->slot + 1);
        case Action::StoreSnapshot: return tr("Store snapshot %1").arg(action->slot + 1);
        case Action::Undo: return tr("Undo");
        case Action::Redo: break;
        }
        return tr("Redo");
    }
    const ParamId &id = std::get<ParamId>(target);
    switch (id.kind) {
    case Kind::SendLevel: return tr("%1, mix to %2").arg(strip, pair);
    case Kind::SendPan: return tr("Pan of %1, mix to %2").arg(strip, pair);
    case Kind::Mute: return tr("Mute %1").arg(strip);
    case Kind::Solo: return tr("Solo %1").arg(strip);
    case Kind::Link: return tr("Stereo link of %1").arg(strip);
    case Kind::OutputLevel: return tr("Output %1").arg(strip);
    case Kind::MuteMaster: return tr("Mutes in use");
    case Kind::SoloMaster: return tr("Solos in use");
    case Kind::Dim: return tr("Dim");
    case Kind::DimLevel: return tr("Dim level");
    case Kind::Mono: return tr("Mono");
    case Kind::SpeakerB: return tr("Speaker B");
    case Kind::Talkback: return tr("Talk");
    case Kind::TalkbackLevel: return tr("Talk level");
    case Kind::FaderGroup: return tr("Fader group %1").arg(id.ch + 1);
    case Kind::MuteGroup: return tr("Mute group %1").arg(id.ch + 1);
    case Kind::SoloGroup: break;
    }
    return tr("Solo group %1").arg(id.ch + 1);
}

QString controlNameFromKey(const QString &key, const std::vector<Layout> &layouts)
{
    const QStringList parts = key.split(u'/');
    if (const auto target = targetFromPath(key.toStdString()); target && parts.size() < 4)
        return controlName(*target, {}, {});
    if (parts.size() < 4)
        return key;
    QStringList numbered = parts;
    numbered[2] = QStringLiteral("1");
    if (parts.size() > 5)
        numbered[4] = QStringLiteral("1");
    const auto target = targetFromPath(numbered.join(u'/').toStdString());
    if (!target)
        return key;
    for (const Layout &layout : layouts) {
        const auto &channels = parts[1] == QLatin1String("input") ? layout.inputs
            : parts[1] == QLatin1String("playback")               ? layout.playbacks
                                                                  : layout.outputs;
        QString strip, pair;
        for (const Channel &channel : channels)
            if (parts[2] == QString::fromStdString(channel.id))
                strip = QString::fromStdString(channel.name);
        for (size_t left = 0; parts.size() > 5 && left + 1 < layout.outputs.size(); left += 2)
            if (parts[4] == QString::fromStdString(layout.outputs[left].id))
                pair = commonName(QString::fromStdString(layout.outputs[left].name),
                                  QString::fromStdString(layout.outputs[left + 1].name));
        if (parts[1] == QLatin1String("playback") && !strip.isEmpty())
            strip = tr("Playback %1").arg(strip);
        if (!strip.isEmpty() && (parts.size() < 6 || !pair.isEmpty()))
            return controlName(*target, strip, pair);
    }
    return key;
}

} // namespace hdsp
