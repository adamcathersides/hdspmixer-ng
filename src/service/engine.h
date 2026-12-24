// SPDX-License-Identifier: GPL-2.0-or-later
// Owns the mixer's state: sends changed gains to the card, and saves and
// restores the mix of each speed, the channel names, roles and groups, the
// monitor's levels, and the snapshots. Keeps the undo history.
#pragma once

#include "card/backend.h"
#include "card/gain_writer.h"
#include "core/groups.h"
#include "core/history.h"
#include "core/mixer.h"
#include "core/origins.h"
#include "service/channel_groups.h"
#include "service/snapshots.h"
#include "service/store.h"

#include <QElapsedTimer>
#include <QJsonObject>
#include <QObject>
#include <QStringList>
#include <QTimer>

#include <array>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <utility>
#include <vector>

namespace hdsp {

// Whether the original hdspmixer runs: it changes the same gains.
bool stockMixerRunning(const QString &procDir = QStringLiteral("/proc"));

class Engine : public QObject {
    Q_OBJECT
public:
    // The card and the store must outlive the engine.
    Engine(CardBackend &, Store &,
           std::function<bool()> otherMixerRunning = [] { return stockMixerRunning(); },
           int lookMs = 3000);
    ~Engine() override; // ends talkback and does savePending

    // Sends to the card and saves, at once, what is pending. False if saving
    // failed.
    bool savePending();

    // Restores the saved mix, or adopts the card's gains if there is none or
    // another mixer is running. Until then there are no controls. What was adopted
    // because there is none is saved, unless it is silence.
    // Later, a warning says while another mixer is running. If that has changed
    // gains by the time it ends, another warning stays until they are as before.
    // Until then only the next start, or the card being lost and found, restores the
    // mix. If the speed changes, the new one takes over what the card plays.
    //
    // If the speed changes while we run, all is silenced that the new layout has no
    // controls for: the mix that needed it is saved by then. Not if the speed has no
    // mix yet and takes over what the card plays, because that may include it.
    //
    // Dim, mono, the Speaker B switch, and whether adoption has taken Speaker B's
    // role away belong to each speed's mix: what is adopted has them in its gains
    // already. Talkback carries over to a speed with a mix, but is off after a start.
    // It ends before gains are adopted, and at the end. If we know what the card
    // holds, that and all other pending changes are sent first; else only the
    // microphone is closed, see closeTalk, and the rest is adopted as it is. Only in the first case can a speed without a mix keep the
    // switches, and Main's and Speaker B's output levels: see
    // Mixer::adoptKeepingSwitches. The other output levels are kept in any case, from
    // the speed before or, if that lacks the output, from a saved mix: talkback must
    // not get louder in the phones.
    // Known limits: until the next visit to that speed, gains that its layout has no
    // controls for do not follow the switches. And where they are not kept, they are
    // in the gains, so using them at one speed can still make the other jump.
    void start();

    // Has no strips while the card runs at a speed without a layout.
    const Mixer &mixer() const { return mixer_; }
    // What the mixer's layout is for. An absent card may already say otherwise.
    Speed speed() const { return speed_; }
    Expansion expansion() const { return expansion_; }

    // origin says who asks, see core/origins.h, and is passed on to the signal. Edits that change nothing, and those
    // of unknown controls, are ignored. Dim, mono and the Speaker B switch go to the
    // saved mixes of the other speeds as well.
    // Edits of one gesture have the same number, not 0, and are undone together.
    // Only set moves the groups, and only if it changes the control itself. If
    // something else has moved the control during the gesture, the next set moves it
    // alone: the others are not to make the jump back to the hand. Without a number
    // there is no telling, and they do make it.
    void set(const ParamId &, double value, int origin, qint64 edit = 0);
    // The gesture starts with the control at this value, as far as the hand knows.
    // Changes nothing, but counts as if the gesture had set it: see set.
    void hold(const ParamId &, double value, int origin, qint64 edit);
    void setCell(Row, int ch, int outCh, double gain, int origin, qint64 edit = 0);
    void restoreSend(Row, int ch, int pair, const SendState &, int origin, qint64 edit = 0);

    // Talkback belongs to those who hold it, by their origins: it is on while anybody
    // does. The microphone must not stay open for somebody who is gone, so whoever
    // holds it has to release it then. If it ends by itself or by set, nobody holds it
    // any more, and it has to be held again.
    void holdTalk(int holder); // without strips there is no talkback, and nothing to hold
    void releaseTalk(int holder); // changes nothing while somebody else holds it
    bool holdsTalk(int holder) const;

    // Give the mix controls exactly their earlier or later values. The origin of
    // changed is 0, so that whoever asked is told, too.
    void undo();
    void redo();
    bool canUndo() const { return history_.canUndo(); }
    bool canRedo() const { return history_.canRedo(); }

    // A linked partner goes along. Outputs can only be in fader groups.
    void setGroupMember(GroupKind, int group, Row, int ch, bool member);
    const Groups &groups() const { return groupsHere_; } // of the present layout

    // A snapshot holds the mix controls of one or more speeds.
    std::array<SnapshotInfo, Snapshots::kSlots> snapshots() const;
    // Last stored or recalled in this layout, -1 for none
    int activeSnapshot() const { return snapshots_.active(); }
    // Whether a mix control has changed since
    bool snapshotModified() const { return snapshots_.modified(); }
    // For the present speed; those of the others stay. False, and ignored, without a
    // mix.
    bool storeSnapshot(int slot);
    // False, and ignored, if there is none for the present speed, or no mix yet that it
    // could replace; true even if the mix is like that already. One step for undo. The
    // origin of changed is 0.
    bool recallSnapshot(int slot);
    void renameSnapshot(int slot, const QString &); // empty restores the default name
    void clearSnapshot(int slot); // for all speeds, and the name

    void setName(Row, int ch, const QString &, int origin); // empty restores the original
    QString name(Row, int ch) const; // empty if there is no such strip

    // Takes the role from its present pair, and the pair's present role; None only
    // does the latter. Roles are for all speeds. Ignored if there is no such pair, or
    // if it has that role here.
    // A dimmed output that is no longer Main or Speaker B stays as quiet as it is: its
    // own level becomes the dimmed one, also in the mixes of the other speeds. As undo
    // would bring the old level back, the history ends then.
    void setRole(int pair, Role);
    void setTalkInput(int input); // -1 for none

    bool cardPresent() const { return cardPresent_; }
    QStringList warnings() const;

signals:
    void changed(const std::vector<Change> &, int origin);
    void nameChanged(Row, int ch, const QString &name, int origin);
    void rolesChanged(); // by setRole or setTalkInput; mixer().roles() has them
    void historyChanged(); // canUndo or canRedo
    void groupsChanged();
    void snapshotsChanged(); // or the active one, or whether it is modified
    // Layout or whole state replaced: roles, groups, snapshots and history may have
    // changed as well, without a signal of their own.
    void reset();
    void statusChanged();

private:
    // What has to happen before gains may be written.
    enum class Sync {
        Done,
        Adopt,        // take over the card's gains
        AdoptKeeping, // the same, with the switches that are on
        Restore,      // find out what the card holds, then send the mix
    };
    enum class Warning { OtherMixer, ChangedLevels, File, Layout, Read, Write, Save };

    void onLost();
    void onFound();
    void onSpeedChanged();
    void onRetry();
    void checkOtherMixer();
    bool lookForOtherMixer(); // whether it runs
    std::vector<GainWrite> gainsResetByDriver();
    void undoDriverReset(); // with snd-hdspe only
    // Whether the card holds other gains than we left there; nothing if that
    // cannot be told now.
    std::optional<bool> cardWasChanged();
    void showChangedLevels();

    bool talks() const { return mixer_.get({ Kind::Talkback }) == 1.0; }
    std::set<int> talkHolders_; // out of date while talkback is off

    bool knowsTheCard() const; // as far as we know when we last looked for the other mixer
    void changeSpeed(bool gainsLost);
    // The present one, or that in a saved mix; 1 if none has the output.
    double lastOutputLevel(const Mixer &previous, const std::string &id) const;
    bool hasSavedMix() const; // for the card's present speed
    void enterSpeed(bool mayRestore, bool silenceRest, bool keepSwitches);
    struct CardGains {
        std::vector<GainWrite> values;
        Mixer mixer; // what we make of them
    };
    // All of the layout's, or nothing
    std::optional<CardGains> readGains(Sync how);
    Sync seededBy_ = Sync::Adopt; // how the gains were read that the writer started with
    std::optional<std::vector<GainWrite>> readRest(); // those of rest_, likewise
    bool syncWithCard(); // true if it adopted the card's gains
    void flush();
    void silenceTied();

    std::map<std::pair<int, int>, int> gainsWithoutTalk() const; // by crosspoint
    void noteTalk();
    void forgetClosedTalk();
    // Takes the gains that Talk has opened back at the card, and nothing else, whoever
    // else changes gains and whatever the layout. Never makes one louder. Without all,
    // leaves those alone that flush sees to. Tries again until it is done.
    void closeTalk(bool all);

    // What the user has changed: adds it to the history as well.
    void reportEdit(const std::vector<Change> &, int origin, qint64 edit);
    bool mayMoveGroups(const ParamId &, int origin, qint64 edit) const;
    void rememberGesture(const ParamId &, double value, int origin, qint64 edit);
    void showHistory(); // emits historyChanged if it has
    void forgetHistory(); // and the balance of the groups
    // Sets each control by itself. Returns what has changed.
    std::vector<Change> store(std::vector<Change> values);
    void report(const std::vector<Change> &, int origin);
    void scheduleSave();
    void save();
    bool savesMix() const { return haveMix_ && !onlySilence_ && !keepsSavedMix_; }
    QJsonObject speedsToSave() const;

    Roles rolesHere() const; // those of roles_ that the mixer's layout has
    void changeRoles(const QJsonObject &roles, bool setsSpeakerB);

    const Channel *channel(Row, int ch) const;
    void setWarning(Warning, const QString &text); // empty clears it

    CardBackend &card_;
    Store &store_;
    const std::function<bool()> otherMixerRunning_;
    GainWriter writer_;

    Mixer mixer_;
    Speed speed_ = Speed::Single; // of mixer_, as is the expansion
    Expansion expansion_;
    bool haveMix_ = false; // mixer_ was restored or adopted, so it may be saved
    // But not this: the silence of a card that nobody has set yet.
    bool onlySilence_ = false;
    // Nor this: what was adopted although the file has a mix. It stays until the
    // user edits this one, or changes the speed.
    bool keepsSavedMix_ = false;
    Sync sync_ = Sync::Adopt;
    bool cardPresent_ = false;
    // Crosspoints that the layout lacks, so that no control shows them, with the
    // value 0. They are written along with the mix until the card has them, but
    // never while another mixer runs.
    std::vector<GainWrite> rest_;

    // The crosspoints that Talk has opened at the card and that are not known to be
    // closed again, with the gains they have without it.
    std::vector<GainWrite> talkGains_;

    QJsonObject speeds_; // as saved; out of date for the current speed
    QJsonObject names_;  // by "<row>/<channel id>"
    QJsonObject roles_;  // "<row>/<channel id>" by role, a pair's left channel
    ChannelGroups groups_;
    Groups groupsHere_; // those of groups_ that the mixer's layout has
    Snapshots snapshots_;

    History history_;
    std::pair<bool, bool> shownHistory_{}; // canUndo and canRedo as last told
    QElapsedTimer clock_;                  // for the history
    qint64 recalls_ = 0;
    GroupBalance balance_;
    // A gesture's control, and the value it gave that last, or found it at.
    struct Gesture {
        int origin;
        qint64 edit;
        ParamId id;
        double value;
    };
    std::vector<Gesture> gestures_; // the latest used at the back

    bool noSpeakerB_ = false; // adoption has taken the role away at this speed
    bool otherMixerRuns_ = false; // when we last looked
    bool unchecked_ = false; // it has run since the gains were last compared or read
    std::set<Speed> changed_; // whose mix the other mixer has replaced at the card
    bool dirty_ = false;
    bool keepPrevious_ = false; // copy the saved file before overwriting it
    std::map<Warning, QString> warnings_;

    QTimer flushTimer_, retryTimer_, saveTimer_, otherMixerTimer_, talkTimer_;
    QTimer driverTimer_; // runs with snd-hdspe only
    QElapsedTimer firstUnsaved_; // since the save timer was first started
};

} // namespace hdsp
