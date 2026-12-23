// SPDX-License-Identifier: GPL-2.0-or-later
// The user interface's view of the service. Edits show at once and are sent
// afterwards; what the service says then settles any difference.
#pragma once

#include "client/meter_store.h"
#include "client/strip_model.h"
#include "core/mixer.h"
#include "ipc/frame.h"
#include "ipc/messages.h"

#include <QLocalSocket>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariant>

#include <deque>
#include <map>
#include <optional>
#include <set>
#include <utility>
#include <vector>

namespace hdsp {

// Rows are 0 for inputs, 1 for playbacks and 2 for outputs; channels count
// from 0. Paths are those of core/param.h. While not connected, everything
// stays as it was last seen and edits are ignored, as are those of controls
// that do not exist.
class MixerClient : public QObject {
    Q_OBJECT
    // Whether we have the service's state.
    Q_PROPERTY(bool connected READ connected NOTIFY connectedChanged)
    Q_PROPERTY(bool cardPresent READ cardPresent NOTIFY cardPresentChanged)
    Q_PROPERTY(QString cardName READ cardName NOTIFY cardNameChanged)
    // "single", "double", "quad", or empty if no card was found yet.
    Q_PROPERTY(QString sampleSpeed READ sampleSpeed NOTIFY sampleSpeedChanged)
    Q_PROPERTY(QStringList warnings READ warnings NOTIFY warningsChanged)
    // What went wrong last: a refused request, or a service that this client cannot
    // use. Empty after a while, and once a service answers or there is none.
    Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged)
    // The output pair whose submix the inputs and playbacks show, from 0.
    // Limited to those there are.
    Q_PROPERTY(int selectedPair READ selectedPair WRITE setSelectedPair NOTIFY selectedPairChanged)
    // What it was last set to, there or not. When the layout changes, selectedPair
    // comes back to this if it can.
    Q_PROPERTY(int chosenPair READ chosenPair NOTIFY chosenPairChanged)
    Q_PROPERTY(QStringList pairNames READ pairNames NOTIFY pairNamesChanged)
    Q_PROPERTY(bool metersWanted READ metersWanted WRITE setMetersWanted NOTIFY metersWantedChanged)
    // Whether mute and solo buttons have any effect; "/master/mute" and
    // "/master/solo" set them.
    Q_PROPERTY(bool muteMaster READ muteMaster NOTIFY muteMasterChanged)
    Q_PROPERTY(bool soloMaster READ soloMaster NOTIFY soloMasterChanged)
    // Muted and soloed strips, also while that master is off.
    Q_PROPERTY(int muteCount READ muteCount NOTIFY muteCountChanged)
    Q_PROPERTY(int soloCount READ soloCount NOTIFY soloCountChanged)
    Q_PROPERTY(hdsp::StripModel *inputs READ inputs CONSTANT)
    Q_PROPERTY(hdsp::StripModel *playbacks READ playbacks CONSTANT)
    Q_PROPERTY(hdsp::StripModel *outputs READ outputs CONSTANT)
    Q_PROPERTY(hdsp::MeterStore *meters READ meters CONSTANT)
public:
    // Connects as soon as there is a service, and again whenever it was lost.
    explicit MixerClient(const QString &socketPath = defaultSocketPath(),
                         QObject *parent = nullptr);
    ~MixerClient() override;

    bool connected() const { return connected_; }
    bool cardPresent() const { return cardPresent_; }
    QString cardName() const { return cardName_; }
    QString sampleSpeed() const { return sampleSpeed_; }
    QStringList warnings() const { return warnings_; }
    QString lastError() const { return lastError_; }
    // Whether something answered the last time we tried to connect, be it a
    // service that we can use or not.
    bool reached() const { return reached_; }
    // Tries to connect now, instead of at the next regular attempt.
    void tryNow();
    // For messages: what to type to stop a service that is of no use.
    void setStopCommand(const QString &command) { stopCommand_ = command; }
    int selectedPair() const { return selectedPair_; }
    void setSelectedPair(int);
    int chosenPair() const { return chosenPair_; }
    QStringList pairNames() const { return pairNames_; }
    bool metersWanted() const { return metersWanted_; }
    void setMetersWanted(bool);
    bool muteMaster() const { return muteMaster_; }
    bool soloMaster() const { return soloMaster_; }
    int muteCount() const { return muteCount_; }
    int soloCount() const { return soloCount_; }
    StripModel *inputs() { return &inputs_; }
    const StripModel *inputs() const { return &inputs_; }
    StripModel *playbacks() { return &playbacks_; }
    StripModel *outputs() { return &outputs_; }
    MeterStore *meters() { return &meters_; }

    // What is shown now.
    const Mixer &mixer() const { return mixer_; }

    Q_INVOKABLE void set(const QString &path, double v);
    // In between, others' changes of this control are held back, so that it does
    // not move under the user's hand. Losing the connection ends every edit.
    Q_INVOKABLE void beginEdit(const QString &path);
    Q_INVOKABLE void endEdit(const QString &path);
    // The gain from a strip to one output; see Mixer::setCell.
    Q_INVOKABLE void setCell(int row, int ch, int outCh, double gain);
    Q_INVOKABLE double cell(int row, int ch, int outCh) const;
    // For taking an edit back: all that an edit of this cell can change, which is
    // the send's level and pan and those of a linked partner. restoreSend puts
    // exactly that back, or does nothing if the strips' link has changed since.
    Q_INVOKABLE QVariant savedSend(int row, int ch, int outCh) const;
    Q_INVOKABLE void restoreSend(const QVariant &saved);
    // An empty name restores the original.
    Q_INVOKABLE void rename(int row, int ch, const QString &name);
    // One name for a strip and its partner, e.g. "Main" for "Main L" and
    // "Main R". Either strip can be given.
    Q_INVOKABLE QString pairName(int row, int ch) const;
    // Does nothing if this is the pair's name already. An empty name restores
    // both originals.
    Q_INVOKABLE void renamePair(int row, int ch, const QString &name);
    Q_INVOKABLE void clearSolos();
    // Replaces the mix with what the card plays.
    Q_INVOKABLE void readFromCard();

signals:
    void connectedChanged();
    void cardPresentChanged();
    void cardNameChanged();
    void sampleSpeedChanged();
    void warningsChanged();
    void lastErrorChanged();
    void selectedPairChanged();
    void chosenPairChanged();
    void pairNamesChanged();
    void metersWantedChanged();
    void muteMasterChanged();
    void soloMasterChanged();
    void muteCountChanged();
    void soloCountChanged();
    // Any cell, of any pair. Muting and soloing do not change cells.
    void cellsChanged();

private:
    // A request that waits for the end of the event loop pass.
    struct Pending {
        Request request;
        qint64 n;
    };
    using NameKey = std::pair<Row, int>;

    void tryToConnect();
    void onConnected();
    void onNotConnected();
    void onDisconnected();
    void onReadyRead();
    bool handle(const Frame &); // false if it makes no sense
    void apply(const State &, qint64 ack);
    void apply(const Changed &, qint64 ack);
    void apply(const ChannelName &, qint64 ack);
    void apply(const Status &);
    void apply(const Error &);
    void setLastError(const QString &);

    bool canEdit() const;
    std::optional<ParamId> control(const QString &path) const;
    void edited(qint64 n, const std::vector<ParamId> &own, const std::vector<Change> &);
    bool settle(const ParamId &);
    bool settleMoved(qint64 ack, const std::vector<ParamId> &links);
    void refresh(bool cells);
    void updatePairNames();
    void updateSwitches();

    qint64 enqueue(Request);
    bool orderMatters(const Request &, const Request &) const;
    void sendPending();
    void send(const Request &, Numbers = {});

    StripModel *model(int row);
    const StripModel *model(int row) const;

    const QString socketPath_;
    QLocalSocket socket_;
    FrameReader reader_;
    QTimer reconnectTimer_, sendTimer_, errorTimer_;
    QString lastError_;
    QString stopCommand_ = QStringLiteral("hdspmixerd --stop");

    bool reached_ = false;
    bool connected_ = false;
    bool cardPresent_ = false;
    std::optional<CardInfo> card_; // of the layout; none before the first state
    QString cardName_, sampleSpeed_;
    QStringList warnings_, pairNames_;
    int selectedPair_ = 0, chosenPair_ = 0;
    bool metersWanted_ = false;
    bool muteMaster_ = true, soloMaster_ = true;
    int muteCount_ = 0, soloCount_ = 0;

    // mixer_ is what we show. confirmed_ is what the service last told, or what
    // we have set since and it will not contradict. They differ only in the
    // controls listed in moved_ and held_. In all of these a link goes by the
    // pair's first strip, because both strips' links are one control.
    Mixer mixer_{ Layout{} };
    Mixer confirmed_{ Layout{} };
    // By control, the number of our newest request that set it. What the
    // service says is out of date until it has processed that.
    std::map<ParamId, qint64> edits_;
    // Controls of linked strips that moved here along with one we set. Whether
    // they moved in the service too, only the service knows.
    std::map<ParamId, qint64> moved_;
    std::set<ParamId> held_; // between beginEdit and endEdit
    std::map<NameKey, qint64> nameEdits_;

    std::deque<Pending> pending_;
    qint64 lastNumber_ = 0;
    qint64 g_ = 0; // the layout's number, as the service counts

    StripModel inputs_{ Row::Input };
    StripModel playbacks_{ Row::Playback };
    StripModel outputs_{ Row::Output };
    MeterStore meters_;
};

} // namespace hdsp
