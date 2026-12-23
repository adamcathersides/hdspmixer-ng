// SPDX-License-Identifier: GPL-2.0-or-later
// One row of the mixer as a list model: all inputs, playbacks or outputs.
#pragma once

#include "core/mixer.h"
#include "core/param.h"

#include <QAbstractListModel>
#include <QString>

#include <vector>

namespace hdsp {

class StripModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
public:
    enum Role {
        NameRole = Qt::UserRole, // "name": the user's, or else the original
        OriginalNameRole,        // "originalName"
        PathRole,                // "path": e.g. "/input/3", without a control
        // For an input or playback the send to the selected pair, for an output
        // its own level.
        LevelRole,               // "level": linear, 1 = 0 dB
        PosRole,                 // "pos": the fader's position, 0..1
        DbRole,                  // "db": -infinity for off
        PanRole,                 // "pan": 0 left, 1 right; 0.5 for outputs
        MutedRole,               // "muted"
        SoloedRole,              // "soloed"
        LinkedRole,              // "linked"
        AudibleRole,             // "audible": mute and solo let it through
        MeterIndexRole,          // "meterIndex": for MeterStore
        PartnerRowRole,          // "partnerRow": of the strip it can be linked to, or -1
    };
    Q_ENUM(Role)

    explicit StripModel(Row row, QObject *parent = nullptr);

    int count() const { return int(strips_.size()); }
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    // Both empty if there is no such strip.
    QString name(int ch) const;
    QString originalName(int ch) const;

    // --- For MixerClient. The names are those to show, one per strip.

    void reset(const Mixer &, int pair, const std::vector<QString> &names);
    void setName(int ch, const QString &);

    enum class Report {
        Exact,  // one signal for each run of rows with the same changes
        AsOne,  // a single signal
    };
    void refresh(const Mixer &, int pair, Report = Report::Exact);

signals:
    void countChanged();

private:
    struct Strip {
        QString name, originalName, path;
        int meterIndex = 0;
        int partnerRow = -1;
        double level = 0.0, pos = 0.0, db = 0.0, pan = 0.5;
        bool muted = false, soloed = false, linked = false, audible = true;
    };
    using Roles = quint32; // a bit for each, from NameRole

    Roles update(Strip &, int ch, const Mixer &, int pair) const;
    void report(int first, int last, Roles);

    const Row row_;
    std::vector<Strip> strips_;
};

} // namespace hdsp
