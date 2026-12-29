// SPDX-License-Identifier: GPL-2.0-or-later
// One row of the mixer as a list model: all inputs, playbacks or outputs.
#pragma once

#include "core/groups.h"
#include "core/mixer.h"
#include "core/param.h"

#include <QAbstractListModel>
#include <QList>
#include <QString>

#include <array>
#include <utility>
#include <vector>

namespace hdsp {

class StripModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    // The pairs that the user does not want to see, in order; see MixerClient::setPairHidden
    Q_PROPERTY(QList<int> hiddenPairs READ hiddenPairs NOTIFY hiddenPairsChanged)
    Q_PROPERTY(bool hiddenSoloed READ hiddenSoloed NOTIFY hiddenSoloedChanged) // any of them
public:
    enum Role {
        NameRole = Qt::UserRole, // "name": the user's, or else the original
        OriginalNameRole,        // "originalName"
        PathRole,                // "path": e.g. "/input/3", without a control
        // For an input or playback the send to its pair, see PairRole; for an output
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
        // "role": "main", "speakerB" or "phones1" to "phones4" for both strips of such
        // an output pair, "talk" for the talkback input, or else empty.
        UsedAsRole,
        // Bit 0 for the first group of that kind
        FaderGroupsRole,         // "faderGroups"
        MuteGroupsRole,          // "muteGroups"
        SoloGroupsRole,          // "soloGroups"
        // "routedTo": while the send to the selected pair is off, the other output
        // pairs that the strip has a send to. Without Speaker B's own, which nobody hears.
        RoutedToRole,
        PairRole,                // "pair": the output pair that level and pan are for
        LastRole = PairRole,
    };
    Q_ENUM(Role)

    explicit StripModel(Row row, QObject *parent = nullptr);

    int count() const { return int(strips_.size()); }
    QList<int> hiddenPairs() const { return hiddenPairs_; }
    bool hiddenSoloed() const { return hiddenSoloed_; }
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    // Both empty if there is no such strip.
    QString name(int ch) const;
    QString originalName(int ch) const;

    // --- For MixerClient. The names are those to show, one per strip.

    void reset(const Mixer &, int pair, const std::vector<QString> &names);
    void setName(int ch, const QString &);
    void setGroups(const Groups &); // to be repeated after reset
    // For the next reset or refresh: the pair that each strip shows, in place of the one
    // given there. Empty if all show that one.
    void setPairs(std::vector<int> pairs) { pairs_ = std::move(pairs); }

    void setHiddenPairs(const QList<int> &);

    enum class Report {
        Exact,  // one signal for each run of rows with the same changes
        AsOne,  // a single signal
    };
    void refresh(const Mixer &, int pair, Report = Report::Exact);

signals:
    void countChanged();
    void hiddenPairsChanged();
    void hiddenSoloedChanged();

private:
    struct Strip {
        QString name, originalName, path;
        int meterIndex = 0;
        int partnerRow = -1;
        double level = 0.0, pos = 0.0, db = 0.0, pan = 0.5;
        bool muted = false, soloed = false, linked = false, audible = true;
        QString usedAs;
        std::array<int, 3> groups{}; // by GroupKind, a bit for each
        QList<int> routedTo;
        int pair = 0;
    };
    using Roles = quint32; // a bit for each, from NameRole

    Roles update(Strip &, int ch, const Mixer &, int pair) const;
    void report(const std::vector<Roles> &, Report); // by strip
    void report(int first, int last, Roles);
    void updateHiddenSoloed();

    const Row row_;
    std::vector<Strip> strips_;
    std::vector<int> pairs_;
    QList<int> hiddenPairs_;
    bool hiddenSoloed_ = false;
};

} // namespace hdsp
