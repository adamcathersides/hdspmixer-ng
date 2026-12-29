// SPDX-License-Identifier: GPL-2.0-or-later
#include "client/midi_model.h"

#include "core/control_value.h"

#include <QJsonObject>

#include <algorithm>
#include <utility>

namespace hdsp {
namespace {

constexpr int kWaitingMs = 2000;

QString shapeName(const Target &target)
{
    switch (shapeOf(target)) {
    case ControlShape::Level: return QStringLiteral("level");
    case ControlShape::Pan: return QStringLiteral("pan");
    case ControlShape::Switch: return QStringLiteral("switch");
    case ControlShape::Hold: return QStringLiteral("hold");
    case ControlShape::Press: break;
    }
    return QStringLiteral("press");
}

QString pathOf(const Target &target)
{
    return QString::fromStdString(toPath(target));
}

// A control that the present layout lacks has the same shape as its path with other
// numbers.
QString shapeOfKey(const QString &key)
{
    QStringList parts = key.split(u'/');
    for (int i : { 2, 4 })
        if (parts.size() > std::max(i, 3) && parts[1] != QLatin1String("group")
            && parts[1] != QLatin1String("snapshot"))
            parts[i] = QStringLiteral("1");
    const auto target = targetFromPath(parts.join(u'/').toStdString());
    return target ? shapeName(*target) : QString();
}

QString sourceName(const MidiSource &source)
{
    switch (source.type) {
    case SourceType::Cc: return MidiModel::tr("CC %1").arg(source.number);
    case SourceType::Cc14:
        return MidiModel::tr("CC %1 and %2").arg(source.number).arg(source.number + 32);
    case SourceType::PitchBend: return MidiModel::tr("Pitch bend");
    case SourceType::Note: break;
    }
    return MidiModel::tr("Note %1").arg(source.number);
}

} // namespace

MidiModel::MidiModel(Lookup lookup, QObject *parent)
    : QAbstractListModel(parent), lookup_(std::move(lookup))
{
    waitingTimer_.setSingleShot(true);
    waitingTimer_.setInterval(kWaitingMs);
    connect(&waitingTimer_, &QTimer::timeout, this, &MidiModel::clearWaiting);
}

// --- The list

int MidiModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : count();
}

QHash<int, QByteArray> MidiModel::roleNames() const
{
    return { { MappingIdRole, "mappingId" }, { DeviceRole, "device" },   { FirstRole, "first" },
             { PresentRole, "present" },     { SourceRole, "source" },   { TargetRole, "target" },
             { PathRole, "path" },           { ShapeRole, "shape" },     { TypeRole, "type" },
             { PickupRole, "pickup" },       { EncoderRole, "encoder" }, { ButtonRole, "button" } };
}

QVariant MidiModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= count())
        return {};
    const Row &row = rows_[size_t(index.row())];
    const Mapping &mapping = row.entry.mapping;
    switch (role) {
    case MappingIdRole: return mapping.id;
    case DeviceRole: return mapping.source.device;
    case FirstRole:
        return index.row() == 0
            || rows_[size_t(index.row() - 1)].entry.mapping.source.device != mapping.source.device;
    case PresentRole: {
        const MidiEvent::Device *const from = device(mapping.source.device);
        return from && from->present;
    }
    case SourceRole:
        return tr("%1, channel %2").arg(sourceName(mapping.source)).arg(mapping.source.channel + 1);
    case Qt::DisplayRole:
    case TargetRole: return row.target;
    case PathRole: return row.entry.target ? pathOf(*row.entry.target) : QString();
    case ShapeRole:
        return row.entry.target ? shapeName(*row.entry.target) : shapeOfKey(mapping.target);
    case TypeRole: return toJson(mapping)[QLatin1String("type")].toVariant();
    case PickupRole: return toJson(mapping)[QLatin1String("pickup")].toVariant();
    case EncoderRole: return toJson(mapping)[QLatin1String("encoder")].toVariant();
    case ButtonRole: return toJson(mapping)[QLatin1String("button")].toVariant();
    }
    return {};
}

MidiModel::Row MidiModel::rowFor(const MidiEvent::Entry &entry) const
{
    if (!lookup_.name)
        return { entry, entry.mapping.target };
    return { entry, entry.target ? lookup_.name(*entry.target) : lookup_.keyName(entry.mapping.target) };
}

const MidiModel::Row *MidiModel::find(int id) const
{
    const auto it = std::find_if(rows_.begin(), rows_.end(),
                                 [&](const Row &row) { return row.entry.mapping.id == id; });
    return it == rows_.end() ? nullptr : &*it;
}

const MidiEvent::Device *MidiModel::device(const QString &name) const
{
    const auto it = std::find_if(devices_.begin(), devices_.end(),
                                 [&](const MidiEvent::Device &device) { return device.name == name; });
    return it == devices_.end() ? nullptr : &*it;
}

QVariantList MidiModel::devices() const
{
    QVariantList all;
    for (const MidiEvent::Device &device : devices_)
        all.append(QVariantMap{ { "name", device.name }, { "present", device.present },
                                { "output", device.output }, { "feedback", device.feedback } });
    return all;
}

bool MidiModel::anyPresent() const
{
    return std::any_of(devices_.begin(), devices_.end(),
                       [](const MidiEvent::Device &device) { return device.present; });
}

QVariantList MidiModel::mappingsOf(const QString &path) const
{
    QVariantList all;
    const std::optional<Target> target = targetFromPath(path.toStdString());
    for (const Row &row : rows_)
        if (target && row.entry.target == target) {
            const Mapping &mapping = row.entry.mapping;
            all.append(QVariantMap{ { "id", mapping.id }, { "source", sourceName(mapping.source) },
                                    { "device", mapping.source.device } });
        }
    return all;
}

// Rows that stay are not made anew, so that a view can keep the keyboard's place.
void MidiModel::set(const MidiEvent &event)
{
    const int before = count();
    problem_ = event.problem;
    devices_ = event.devices;
    std::vector<Row> rows;
    for (const MidiEvent::Entry &entry : event.mappings)
        rows.push_back(rowFor(entry));
    const auto place = [](const Row &row) {
        return std::pair(row.entry.mapping.source.device, row.entry.mapping.id);
    };
    const auto isBefore = [&](const Row &a, const Row &b) { return place(a) < place(b); };
    std::sort(rows.begin(), rows.end(), isBefore);

    for (int i = count() - 1; i >= 0; --i)
        if (!std::binary_search(rows.begin(), rows.end(), rows_[size_t(i)], isBefore)) {
            beginRemoveRows({}, i, i);
            rows_.erase(rows_.begin() + i);
            endRemoveRows();
        }
    for (int i = 0; i < int(rows.size()); ++i)
        if (i == count() || place(rows_[size_t(i)]) != place(rows[size_t(i)])) {
            beginInsertRows({}, i, i);
            rows_.insert(rows_.begin() + i, rows[size_t(i)]);
            endInsertRows();
        } else {
            rows_[size_t(i)] = std::move(rows[size_t(i)]);
        }
    if (!rows_.empty()) // the devices may have come or gone as well
        emit dataChanged(index(0), index(count() - 1));
    if (before != count())
        emit countChanged();
    QStringList idle;
    for (const MidiEvent::Device &device : devices_)
        if (std::none_of(rows_.begin(), rows_.end(), [&](const Row &row) {
                return row.entry.mapping.source.device == device.name;
            }))
            idle.append(device.name);
    if (std::exchange(idleDevices_, idle) != idle)
        emit idleDevicesChanged();
    emit stateChanged();
    if (learnedId_)
        emit learnChanged();
}

std::optional<Mapping> MidiModel::mapping(int id) const
{
    const Row *const row = find(id);
    return row ? std::optional(row->entry.mapping) : std::nullopt;
}

std::vector<int> MidiModel::othersOfSource(int id) const
{
    std::vector<int> others;
    if (const Row *const own = find(id))
        for (const Row &row : rows_)
            if (row.entry.mapping.id != id && row.entry.mapping.source == own->entry.mapping.source)
                others.push_back(row.entry.mapping.id);
    return others;
}

void MidiModel::edit(const Mapping &mapping)
{
    for (int i = 0; i < count(); ++i)
        if (rows_[size_t(i)].entry.mapping.id == mapping.id) {
            rows_[size_t(i)].entry.mapping = mapping;
            emit dataChanged(index(i), index(i));
        }
}

void MidiModel::namesChanged()
{
    for (int i = 0; i < count(); ++i) {
        Row &row = rows_[size_t(i)];
        const QString name = rowFor(row.entry).target;
        if (std::exchange(row.target, name) != name)
            emit dataChanged(index(i), index(i), { TargetRole, Qt::DisplayRole });
    }
    if (learn_)
        emit learnChanged();
    if (waiting_)
        emit waitingChanged();
}

// --- Learning

QString MidiModel::learnPath() const
{
    return learn_ ? pathOf(*learn_) : QString();
}

QString MidiModel::learnTarget() const
{
    return learn_ && lookup_.name ? lookup_.name(*learn_) : learnPath();
}

QString MidiModel::learnShape() const
{
    return learn_ ? shapeName(*learn_) : QString();
}

QString MidiModel::learnedSource() const
{
    const Row *const row = find(learnedId_);
    return row ? sourceName(row->entry.mapping.source) : QString();
}

QString MidiModel::learnedDevice() const
{
    const Row *const row = find(learnedId_);
    return row ? row->entry.mapping.source.device : QString();
}

QStringList MidiModel::learnedAlso() const
{
    QStringList names;
    for (int id : othersOfSource(learnedId_))
        names.append(find(id)->target);
    return names;
}

bool MidiModel::learnedWaits() const
{
    const Row *const row = find(learnedId_);
    if (!row || !learn_ || learnedMoved_)
        return false;
    const ControlShape shape = shapeOf(*learn_);
    const MappingOptions &options = row->entry.mapping.options;
    return (shape == ControlShape::Level || shape == ControlShape::Pan)
        && options.encoder == Encoder::Absolute && options.pickup == Pickup::Soft;
}

void MidiModel::set(const MidiLearnEvent &event)
{
    learn_ = event.target;
    learnOneWay_ = event.oneWay;
    learnedId_ = event.how == MidiLearnEvent::Learned ? event.mapping : 0;
    learnPosition_ = positionOf(event.target);
    learnedMoved_ = false;
    switch (event.how) {
    case MidiLearnEvent::Learning: learnState_ = QStringLiteral("learning"); break;
    case MidiLearnEvent::Learned: learnState_ = QStringLiteral("learned"); break;
    case MidiLearnEvent::TimedOut: learnState_ = QStringLiteral("timedOut"); break;
    case MidiLearnEvent::Busy: learnState_ = QStringLiteral("busy"); break;
    case MidiLearnEvent::Cancelled:
        learnState_.clear();
        learn_.reset();
        break;
    }
    emit learnChanged();
}

void MidiModel::dismiss()
{
    if (learnState_ != QLatin1String("learning"))
        endLearning();
}

void MidiModel::forgetLearning()
{
    clearWaiting();
    endLearning();
}

void MidiModel::endLearning()
{
    if (!learn_)
        return;
    learnState_.clear();
    learn_.reset();
    learnedId_ = 0;
    emit learnChanged();
}

// --- Waiting

double MidiModel::positionOf(const Target &target) const
{
    const auto *const id = std::get_if<ParamId>(&target);
    return id && lookup_.position ? lookup_.position(*id) : 0.0;
}

QString MidiModel::waitingPath() const
{
    return waiting_ ? pathOf(*waiting_) : QString();
}

QString MidiModel::waitingTarget() const
{
    return waiting_ && lookup_.name ? lookup_.name(*waiting_) : waitingPath();
}

QString MidiModel::waitingShape() const
{
    return waiting_ ? shapeName(*waiting_) : QString();
}

void MidiModel::set(const MidiWaitEvent &event)
{
    waiting_ = event.id;
    waitingPosition_ = event.position;
    waitingFor_ = positionOf(event.id);
    waitingTimer_.start();
    emit waitingChanged();
}

void MidiModel::clearWaiting()
{
    waitingTimer_.stop();
    if (std::exchange(waiting_, std::nullopt))
        emit waitingChanged();
}

// A control that moves is no longer waited for. If its knob still is without effect,
// the service says so again.
void MidiModel::positionsChanged()
{
    if (waiting_ && positionOf(*waiting_) != waitingFor_)
        clearWaiting();
    if (!learn_ || positionOf(*learn_) == learnPosition_)
        return;
    learnPosition_ = positionOf(*learn_);
    learnedMoved_ = learnState_ == QLatin1String("learned");
    emit learnChanged();
}

} // namespace hdsp
