// SPDX-License-Identifier: GPL-2.0-or-later
// The user interface's view of the service. Edits show at once and are sent
// afterwards; what the service says then settles any difference.
#pragma once

#include "client/meter_store.h"
#include "client/midi_model.h"
#include "client/card_model.h"
#include "client/osc_model.h"
#include "client/web_model.h"
#include "client/snapshot_model.h"
#include "client/strip_model.h"
#include "core/groups.h"
#include "core/mixer.h"
#include "ipc/frame.h"
#include "ipc/messages.h"

#include <QList>
#include <QLocalSocket>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariant>

#include <array>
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
    // Whether each input and playback shows the send to an output pair of its own, as
    // the original hdspmixer without "Submix". Of no concern to the service.
    Q_PROPERTY(bool perStrip READ perStrip WRITE setPerStrip NOTIFY perStripChanged)
    // The pairs that were chosen for strips, by names that are the same at every speed,
    // to be kept for the next time. What makes no sense is ignored.
    Q_PROPERTY(QStringList stripOutputs READ stripOutputs WRITE setStripOutputs NOTIFY stripOutputsChanged)
    // The pairs of strips that are hidden, to be kept in the same way. Only a matter of
    // what is shown: see StripModel::hiddenPairs.
    Q_PROPERTY(QStringList hiddenStrips READ hiddenStrips WRITE setHiddenStrips NOTIFY hiddenStripsChanged)
    Q_PROPERTY(QStringList pairNames READ pairNames NOTIFY pairNamesChanged)
    Q_PROPERTY(bool metersWanted READ metersWanted WRITE setMetersWanted NOTIFY metersWantedChanged)
    // Whether mute and solo buttons have any effect; "/master/mute" and
    // "/master/solo" set them.
    Q_PROPERTY(bool muteMaster READ muteMaster NOTIFY muteMasterChanged)
    Q_PROPERTY(bool soloMaster READ soloMaster NOTIFY soloMasterChanged)
    // Muted and soloed strips, also while that master is off.
    Q_PROPERTY(int muteCount READ muteCount NOTIFY muteCountChanged)
    Q_PROPERTY(int soloCount READ soloCount NOTIFY soloCountChanged)
    // Whether the meters of these rows show what comes after the fader, mute and solo of
    // the strip. Those of the outputs always do: that is where the card measures.
    Q_PROPERTY(bool inputsPostFader READ inputsPostFader WRITE setInputsPostFader NOTIFY metersPostFaderChanged)
    Q_PROPERTY(bool playbacksPostFader READ playbacksPostFader WRITE setPlaybacksPostFader NOTIFY metersPostFaderChanged)
    // The switches "/master/dim", "/master/mono", "/master/speakerB" and
    // "/talkback/on". Talkback is on only while a client that set it on is connected,
    // and the service may end it earlier. Then it takes a new press, that is another
    // set, to have it back.
    Q_PROPERTY(bool dim READ dim NOTIFY dimChanged)
    Q_PROPERTY(bool mono READ mono NOTIFY monoChanged)
    Q_PROPERTY(bool speakerB READ speakerB NOTIFY speakerBChanged)
    Q_PROPERTY(bool talkback READ talkback NOTIFY talkbackChanged)
    // "/master/dimLevel" and "/talkback/level": linear, up to 1
    Q_PROPERTY(double dimLevel READ dimLevel NOTIFY dimLevelChanged)
    Q_PROPERTY(double talkbackLevel READ talkbackLevel NOTIFY talkbackLevelChanged)
    // What output pairs and an input are used for, from 0; -1 for none.
    Q_PROPERTY(int mainPair READ mainPair NOTIFY rolesChanged)
    Q_PROPERTY(int speakerBPair READ speakerBPair NOTIFY rolesChanged)
    Q_PROPERTY(QList<int> phonesPairs READ phonesPairs NOTIFY rolesChanged) // always 4
    Q_PROPERTY(int talkInput READ talkInput NOTIFY rolesChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY canUndoChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY canRedoChanged)
    // Whether each group works: four for faders, then mutes, then solos.
    // "/group/fader/1" and so on set them.
    Q_PROPERTY(QList<bool> groupSwitches READ groupSwitches NOTIFY groupSwitchesChanged)
    // In the same order, whether it has any strip of the present layout
    Q_PROPERTY(QList<bool> groupsFilled READ groupsFilled NOTIFY groupsFilledChanged)
    Q_PROPERTY(hdsp::SnapshotModel *snapshots READ snapshots CONSTANT)
    Q_PROPERTY(hdsp::MidiModel *midi READ midi CONSTANT)
    Q_PROPERTY(hdsp::OscModel *osc READ osc CONSTANT)
    Q_PROPERTY(hdsp::WebModel *web READ web CONSTANT)
    Q_PROPERTY(hdsp::CardModel *card READ card CONSTANT)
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
    bool perStrip() const { return perStrip_; }
    void setPerStrip(bool);
    QStringList stripOutputs() const;
    void setStripOutputs(const QStringList &);
    QStringList hiddenStrips() const { return { hiddenStrips_.begin(), hiddenStrips_.end() }; }
    void setHiddenStrips(const QStringList &);
    QStringList pairNames() const { return pairNames_; }
    bool metersWanted() const { return metersWanted_; }
    bool inputsPostFader() const { return postFader_[0]; }
    void setInputsPostFader(bool on) { setPostFader(Row::Input, on); }
    bool playbacksPostFader() const { return postFader_[1]; }
    void setPlaybacksPostFader(bool on) { setPostFader(Row::Playback, on); }
    void setMetersWanted(bool);
    bool muteMaster() const { return muteMaster_; }
    bool soloMaster() const { return soloMaster_; }
    int muteCount() const { return muteCount_; }
    int soloCount() const { return soloCount_; }
    bool dim() const { return monitor_.dim; }
    bool mono() const { return monitor_.mono; }
    bool speakerB() const { return monitor_.speakerB; }
    bool talkback() const { return monitor_.talkback; }
    double dimLevel() const { return monitor_.dimLevel; }
    double talkbackLevel() const { return monitor_.talkbackLevel; }
    int mainPair() const { return roles_.main; }
    int speakerBPair() const { return roles_.speakerB; }
    QList<int> phonesPairs() const { return { roles_.phones.begin(), roles_.phones.end() }; }
    int talkInput() const { return roles_.talkInput; }
    bool canUndo() const { return history_.undo; }
    bool canRedo() const { return history_.redo; }
    QList<bool> groupSwitches() const { return groupSwitches_; }
    QList<bool> groupsFilled() const { return groupsFilled_; }
    SnapshotModel *snapshots() { return &snapshots_; }
    MidiModel *midi() { return &midi_; }
    OscModel *osc() { return &osc_; }
    WebModel *web() { return &web_; }
    CardModel *card() { return &cardModel_; }
    StripModel *inputs() { return &inputs_; }
    const StripModel *inputs() const { return &inputs_; }
    StripModel *playbacks() { return &playbacks_; }
    StripModel *outputs() { return &outputs_; }
    MeterStore *meters() { return &meters_; }

    // What is shown now.
    const Mixer &mixer() const { return mixer_; }

    Q_INVOKABLE void set(const QString &path, double v);
    // In between, others' changes of this control are held back, so that it does
    // not move under the user's hand. All that is set in one edit is undone together,
    // and so is a cell of a send whose level is being edited. Talkback is never held
    // back. A lost connection and a new layout end every edit: until endEdit or a new
    // beginEdit, what is set on those controls is ignored. So it is after a beginEdit
    // while the control cannot be edited.
    Q_INVOKABLE void beginEdit(const QString &path);
    Q_INVOKABLE void endEdit(const QString &path);
    // Shows a strip's send to that pair: selects the pair, or with perStrip chooses it for
    // the strip and a linked partner.
    Q_INVOKABLE void showPair(int row, int ch, int pair);
    // The pair counts within its row. The last one shown of a row cannot be hidden. In
    // place of a selected output, the one before it is selected, or else the nearest. If a
    // hidden one is selected later, it is shown for as long.
    Q_INVOKABLE void setPairHidden(int row, int pair, bool hidden);
    Q_INVOKABLE bool canHide(int row, int pair) const;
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

    // What these do shows once the service has done it. Pairs, channels, groups and
    // slots count from 0; what does not exist is ignored.

    // "none", "main", "speakerB", "phones1" to "phones4". Another pair that has the
    // role loses it.
    Q_INVOKABLE void setRole(int pair, const QString &role);
    Q_INVOKABLE void setTalkInput(int ch); // -1 for none
    // The kind is "fader", "mute" or "solo"; outputs can only be in fader groups. A
    // linked partner goes along.
    Q_INVOKABLE void setGroupMember(const QString &kind, int group, int row, int ch, bool member);
    Q_INVOKABLE void storeSnapshot(int slot);
    Q_INVOKABLE void recallSnapshot(int slot);
    Q_INVOKABLE void renameSnapshot(int slot, const QString &name); // empty restores the original
    Q_INVOKABLE void clearSnapshot(int slot);
    // Also right after an edit, when canUndo does not know of it yet
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();

    // MIDI; see midi for what comes of these. The path is a control's or an action's, as
    // in core/target.h. What is moved next on a device is then for that. Learning
    // never changes a control.
    Q_INVOKABLE void learn(const QString &path);
    Q_INVOKABLE void cancelLearn();
    // The option is "pickup", "encoder" or "button", with a value as in the protocol.
    Q_INVOKABLE void editMapping(int id, const QString &option, const QString &value);
    Q_INVOKABLE void removeMapping(int id);
    Q_INVOKABLE void keepOnlyMapping(int id); // of those with the same source
    Q_INVOKABLE void setMidiFeedback(const QString &device, bool on);

signals:
    void connectedChanged();
    void cardPresentChanged();
    void cardNameChanged();
    void sampleSpeedChanged();
    void warningsChanged();
    void lastErrorChanged();
    void selectedPairChanged();
    void chosenPairChanged();
    void perStripChanged();
    void stripOutputsChanged();
    void hiddenStripsChanged();
    void pairNamesChanged();
    void metersWantedChanged();
    void metersPostFaderChanged();
    void muteMasterChanged();
    void soloMasterChanged();
    void muteCountChanged();
    void soloCountChanged();
    void dimChanged();
    void monoChanged();
    void speakerBChanged();
    void talkbackChanged();
    void dimLevelChanged();
    void talkbackLevelChanged();
    void rolesChanged();
    void canUndoChanged();
    void canRedoChanged();
    void groupSwitchesChanged();
    void groupsFilledChanged();
    // Any cell, of any pair. Muting and soloing do not change cells.
    void cellsChanged();

private:
    // A request that waits for the end of the event loop pass.
    struct Pending {
        Request request;
        qint64 n;
        qint64 edit; // see Numbers::e
    };
    // Copies of what mixer_ says, to tell what is new.
    struct Monitor {
        bool dim = false, mono = false, speakerB = false, talkback = false;
        double dimLevel = 0.1, talkbackLevel = 1.0;
    };
    using NameKey = std::pair<Row, int>;

    void tryToConnect();
    void onConnected();
    void onNotConnected();
    void onDisconnected();
    void onReadyRead();
    bool handle(const Frame &); // false if it makes no sense
    void apply(const State &, qint64 ack);
    void apply(const OscEvent &, qint64 ack);
    void apply(const WebEvent &, qint64 ack);
    void apply(const Changed &, qint64 ack);
    void apply(const ChannelName &, qint64 ack);
    void apply(const Status &);
    void apply(const RolesEvent &);
    void apply(const GroupsEvent &);
    void apply(const HistoryEvent &);
    void apply(const Error &);
    void setLastError(const QString &);

    QString nameOf(const Target &) const;
    QString nameOf(const QString &key) const; // of a MIDI mapping
    bool canEdit() const;
    std::optional<ParamId> control(const QString &path) const;
    void set(const ParamId &, double, qint64 edit);
    void interruptEdits();
    qint64 editOf(const ParamId &) const; // 0 if it is not held
    void act(int slot, SnapshotAction::Do, const QString &name = {});
    void edited(qint64 n, const std::vector<ParamId> &own, const std::vector<Change> &);
    bool settle(const ParamId &);
    bool settleMoved(qint64 ack, const std::vector<ParamId> &links);
    void setPostFader(Row, bool);
    void acceptMeters(QByteArrayView payload);
    void refresh(bool cells);
    void placeStrips(bool keep);
    void givePairs();
    void placeStripsAnew(); // and refreshes the models
    void updateHiddenPairs();
    void updatePairNames();
    void updateSwitches();
    void updateGroupsFilled();

    qint64 enqueue(Request, qint64 edit = 0);
    bool orderMatters(const Request &, const Request &) const;
    bool shareGroup(const ParamId &, const ParamId &) const;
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
    int previousPair_ = -1; // that was selected before
    bool perStrip_ = false;
    std::map<QString, QString> stripOutputs_; // by channelKey
    std::set<QString> hiddenStrips_; // the first of each pair, by channelKey
    std::array<std::vector<int>, 2> stripPairs_; // of inputs and playbacks, while perStrip_
    bool metersWanted_ = false;
    std::array<bool, 2> postFader_{}; // of inputs and playbacks
    std::vector<int> metered_; // the pair whose fader is in a meter, by meterIndex; -1: none
    bool muteMaster_ = true, soloMaster_ = true;
    int muteCount_ = 0, soloCount_ = 0;
    Monitor monitor_;
    Roles roles_; // of mixer_, like monitor_
    QList<bool> groupSwitches_ = QList<bool>(3 * kGroups, true);
    HistoryEvent history_;
    Groups groups_;
    QList<bool> groupsFilled_ = QList<bool>(3 * kGroups, false); // of groups_
    SnapshotModel snapshots_;
    MidiModel midi_;
    OscModel osc_;
    WebModel web_;
    CardModel cardModel_;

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
    // Between beginEdit and endEdit, with the edit's number
    std::map<ParamId, qint64> held_;
    // Held when the connection or the layout was lost, or pressed when it could not be
    // edited, and not let go since
    std::set<ParamId> interrupted_;
    std::map<NameKey, qint64> nameEdits_;

    std::deque<Pending> pending_;
    qint64 lastNumber_ = 0;
    qint64 oscNumber_ = 0, webNumber_ = 0; // of the last change of these settings
    qint64 lastEdit_ = 0; // goes on after a lost connection
    qint64 g_ = 0; // the layout's number, as the service counts

    StripModel inputs_{ Row::Input };
    StripModel playbacks_{ Row::Playback };
    StripModel outputs_{ Row::Output };
    MeterStore meters_;
};

} // namespace hdsp
