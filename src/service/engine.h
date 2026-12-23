// SPDX-License-Identifier: GPL-2.0-or-later
// Owns the mixer's state: sends changed gains to the card, and saves and
// restores the mix of each speed and the channel names.
#pragma once

#include "card/backend.h"
#include "card/gain_writer.h"
#include "core/mixer.h"
#include "service/store.h"

#include <QJsonObject>
#include <QObject>
#include <QStringList>
#include <QTimer>

#include <functional>
#include <map>
#include <vector>

namespace hdsp {

// Whether the original hdspmixer runs: it changes the same gains.
bool stockMixerRunning(const QString &procDir = QStringLiteral("/proc"));

class Engine : public QObject {
    Q_OBJECT
public:
    // The card and the store must outlive the engine.
    Engine(CardBackend &, Store &,
           std::function<bool()> otherMixerRunning = [] { return stockMixerRunning(); });
    ~Engine() override; // does savePending

    // Sends to the card and saves, at once, what is pending. False if saving
    // failed.
    bool savePending();

    // Restores the saved mix, or adopts the card's gains if there is none or
    // another mixer is running. Until then there are no controls. The warning
    // about that mixer comes and goes with it.
    void start();

    // Has no strips while the card runs at a speed without a layout.
    const Mixer &mixer() const { return mixer_; }
    // What the mixer's layout is for. An absent card may already say otherwise.
    Speed speed() const { return speed_; }
    Expansion expansion() const { return expansion_; }

    // origin is passed on to the signal. Edits that change nothing, and those
    // of unknown controls, are ignored.
    void set(const ParamId &, double value, int origin);
    void setCell(Row, int ch, int outCh, double gain, int origin);
    void restoreSend(Row, int ch, int pair, const SendState &, int origin);
    void setName(Row, int ch, const QString &, int origin); // empty restores the original
    QString name(Row, int ch) const; // empty if there is no such strip

    // Replaces the current speed's mix with the card's gains; names stay.
    // Ignored while the card is absent.
    void readFromCard();

    bool cardPresent() const { return cardPresent_; }
    QStringList warnings() const;

signals:
    void changed(const std::vector<Change> &, int origin);
    void nameChanged(Row, int ch, const QString &name, int origin);
    void reset(); // layout or whole state replaced
    void statusChanged();

private:
    // What has to happen before gains may be written.
    enum class Sync {
        Done,
        Adopt,   // take over the card's gains
        Restore, // find out what the card holds, then send the mix
    };
    enum class Warning { OtherMixer, File, Layout, Read, Write, Save };

    void onLost();
    void onFound();
    void onSpeedChanged();
    void onRetry();
    bool checkOtherMixer();

    void changeSpeed();
    void enterSpeed(bool mayRestore);
    bool syncWithCard(); // true if it adopted the card's gains
    void flush();

    void report(const std::vector<Change> &, int origin);
    void scheduleSave();
    void save();
    QJsonObject speedsToSave() const;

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
    Sync sync_ = Sync::Adopt;
    bool cardPresent_ = false;

    QJsonObject speeds_; // as saved; out of date for the current speed
    QJsonObject names_;  // by "<row>/<channel id>"
    bool dirty_ = false;
    bool keepPrevious_ = false; // copy the saved file before overwriting it
    std::map<Warning, QString> warnings_;

    QTimer flushTimer_, retryTimer_, saveTimer_, otherMixerTimer_;
};

} // namespace hdsp
