// SPDX-License-Identifier: GPL-2.0-or-later
// Owns the mixer's state: sends changed gains to the card, and saves and
// restores the mix of each speed, the channel names and roles, and the monitor's
// levels.
#pragma once

#include "card/backend.h"
#include "card/gain_writer.h"
#include "core/mixer.h"
#include "service/store.h"

#include <QElapsedTimer>
#include <QJsonObject>
#include <QObject>
#include <QStringList>
#include <QTimer>

#include <functional>
#include <map>
#include <optional>
#include <set>
#include <vector>

namespace hdsp {

// Whether the original hdspmixer runs: it changes the same gains.
bool stockMixerRunning(const QString &procDir = QStringLiteral("/proc"));

// Of an output pair.
enum class Role { None, Main, SpeakerB, Phones1, Phones2, Phones3, Phones4 };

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
    // gains by the time it ends, another warning stays until they are read, or are
    // as before. Until then nothing is restored: the user has not decided yet
    // which mix is the right one. So each speed takes over what the card plays.
    //
    // If the speed changes while we run, all is silenced that the new layout has no
    // controls for: the mix that needed it is saved by then. Not if the speed has no
    // mix yet and takes over what the card plays, because that may include it.
    //
    // Dim, mono, the Speaker B switch, and whether adoption has taken Speaker B's
    // role away belong to each speed's mix: what is adopted has them in its gains
    // already. Talkback carries over to a speed with a mix, but is off after a start.
    // It ends before gains are adopted, and at the end. If we know what the card
    // holds, that and all other pending changes are sent first; else what is there is
    // adopted as it is. Only in the first case can a speed without a mix keep the
    // switches, and Main's and Speaker B's output levels: see
    // Mixer::adoptKeepingSwitches.
    // Known limits: until the next visit to that speed, gains that its layout has no
    // controls for do not follow the switches. And where they are not kept, they are
    // in the gains, so using them at one speed can still make the other jump.
    void start();

    // Has no strips while the card runs at a speed without a layout.
    const Mixer &mixer() const { return mixer_; }
    // What the mixer's layout is for. An absent card may already say otherwise.
    Speed speed() const { return speed_; }
    Expansion expansion() const { return expansion_; }

    // origin is passed on to the signal. Edits that change nothing, and those
    // of unknown controls, are ignored. Dim, mono and the Speaker B switch go to the
    // saved mixes of the other speeds as well.
    void set(const ParamId &, double value, int origin);
    void setCell(Row, int ch, int outCh, double gain, int origin);
    void restoreSend(Row, int ch, int pair, const SendState &, int origin);
    void setName(Row, int ch, const QString &, int origin); // empty restores the original
    QString name(Row, int ch) const; // empty if there is no such strip

    // Takes the role from its present pair, and the pair's present role; None only
    // does the latter. Roles are for all speeds. Ignored if there is no such pair, or
    // if it has that role here.
    void setRole(int pair, Role);
    void setTalkInput(int input); // -1 for none

    // Replaces the current speed's mix with the card's gains; names stay, and roles
    // as Mixer::adopt says. Ignored while the card is absent.
    void readFromCard();

    bool cardPresent() const { return cardPresent_; }
    QStringList warnings() const;

signals:
    void changed(const std::vector<Change> &, int origin);
    void nameChanged(Row, int ch, const QString &name, int origin);
    void rolesChanged(); // by setRole or setTalkInput; mixer().roles() has them
    void reset(); // layout or whole state replaced, roles included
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
    // Whether the card holds other gains than we left there; nothing if that
    // cannot be told now.
    std::optional<bool> cardWasChanged();
    void showChangedLevels();
    void showOtherMixer();

    bool knowsTheCard() const; // as far as we know when we last looked for the other mixer
    void prepareAdoption();
    void changeSpeed(bool gainsLost);
    bool hasSavedMix() const; // for the card's present speed
    void enterSpeed(bool mayRestore, bool silenceRest, bool keepSwitches);
    struct CardGains {
        std::vector<GainWrite> values;
        Mixer mixer; // what we make of them
    };
    // All of the layout's, or nothing
    std::optional<CardGains> readGains(bool keepSwitches = false);
    std::optional<std::vector<GainWrite>> readRest(); // those of rest_, likewise
    bool syncWithCard(); // true if it adopted the card's gains
    void flush();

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

    QJsonObject speeds_; // as saved; out of date for the current speed
    QJsonObject names_;  // by "<row>/<channel id>"
    QJsonObject roles_;  // "<row>/<channel id>" by role, a pair's left channel
    bool noSpeakerB_ = false; // adoption has taken the role away at this speed
    bool otherMixerRuns_ = false; // when we last looked
    bool unchecked_ = false; // it has run since the gains were last compared or read
    std::set<Speed> changed_; // whose mix the other mixer has replaced at the card
    bool dirty_ = false;
    bool keepPrevious_ = false; // copy the saved file before overwriting it
    std::map<Warning, QString> warnings_;

    QTimer flushTimer_, retryTimer_, saveTimer_, otherMixerTimer_;
    QElapsedTimer firstUnsaved_; // since the save timer was first started
};

} // namespace hdsp
