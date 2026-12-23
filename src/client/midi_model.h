// SPDX-License-Identifier: GPL-2.0-or-later
// The MIDI mappings as a list model, what is being learned, and which knob waits.
#pragma once

#include "ipc/messages.h"

#include <QAbstractListModel>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariant>

#include <functional>
#include <optional>
#include <vector>

namespace hdsp {

// Rows are sorted by device. Shapes are "level", "pan", "switch", "hold" and "press";
// see ControlShape. Positions are 0..1, as on screen.
class MidiModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(QString problem READ problem NOTIFY stateChanged) // empty: MIDI works
    // Each has name, present, output (it can be told values) and feedback (and is).
    Q_PROPERTY(QVariantList devices READ devices NOTIFY stateChanged)
    // The names of those without a mapping
    Q_PROPERTY(QStringList idleDevices READ idleDevices NOTIFY idleDevicesChanged)
    Q_PROPERTY(bool anyPresent READ anyPresent NOTIFY stateChanged)

    // "learning"; afterwards "learned", "timedOut", or "busy" if somebody else learns.
    // Empty if there is nothing to say.
    Q_PROPERTY(QString learnState READ learnState NOTIFY learnChanged)
    // What that is about
    Q_PROPERTY(QString learnPath READ learnPath NOTIFY learnChanged)
    Q_PROPERTY(QString learnTarget READ learnTarget NOTIFY learnChanged)
    Q_PROPERTY(QString learnShape READ learnShape NOTIFY learnChanged)
    // A knob was turned one way only so far, and has to be turned back as well.
    Q_PROPERTY(bool learnOneWay READ learnOneWay NOTIFY learnChanged)
    // Once it is learned. The source is empty if that has been removed since.
    Q_PROPERTY(int learnedId READ learnedId NOTIFY learnChanged)
    Q_PROPERTY(QString learnedSource READ learnedSource NOTIFY learnChanged)
    Q_PROPERTY(QString learnedDevice READ learnedDevice NOTIFY learnChanged)
    // What else the same source controls
    Q_PROPERTY(QStringList learnedAlso READ learnedAlso NOTIFY learnChanged)
    // Whether it has to be turned to where the control is, and where that is
    Q_PROPERTY(bool learnedWaits READ learnedWaits NOTIFY learnChanged)
    Q_PROPERTY(double learnPosition READ learnPosition NOTIFY learnChanged)

    // The control whose knob was turned without effect just now, or empty; where the
    // knob is, and where the control.
    Q_PROPERTY(QString waitingPath READ waitingPath NOTIFY waitingChanged)
    Q_PROPERTY(QString waitingTarget READ waitingTarget NOTIFY waitingChanged)
    Q_PROPERTY(QString waitingShape READ waitingShape NOTIFY waitingChanged)
    Q_PROPERTY(double waitingPosition READ waitingPosition NOTIFY waitingChanged)
    Q_PROPERTY(double waitingFor READ waitingFor NOTIFY waitingChanged)
public:
    enum Role {
        MappingIdRole = Qt::UserRole, // "mappingId"
        DeviceRole,                   // "device"
        FirstRole,                    // "first": of its device
        PresentRole,                  // "present": the device
        SourceRole,                   // "source": "CC 7, channel 1"
        TargetRole,                   // "target": "Vox, mix to Main"
        PathRole,                     // "path": empty if the present layout lacks the control
        ShapeRole,                    // "shape": empty for an unknown target
        // As in the protocol
        TypeRole,    // "type"
        PickupRole,  // "pickup"
        EncoderRole, // "encoder"
        ButtonRole,  // "button"
    };
    Q_ENUM(Role)

    // What the client knows about controls
    struct Lookup {
        std::function<QString(const Target &)> name;
        std::function<QString(const QString &)> keyName; // see Mapping::target
        std::function<double(const ParamId &)> position;
    };
    explicit MidiModel(Lookup = {}, QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    // Each has id, source ("CC 7") and device.
    Q_INVOKABLE QVariantList mappingsOf(const QString &path) const;
    // Of the end of the learning; it was read. Nothing while something is being learned.
    Q_INVOKABLE void dismiss();

    int count() const { return int(rows_.size()); }
    QString problem() const { return problem_; }
    QVariantList devices() const;
    QStringList idleDevices() const { return idleDevices_; }
    bool anyPresent() const;
    QString learnState() const { return learnState_; }
    QString learnPath() const;
    QString learnTarget() const;
    QString learnShape() const;
    bool learnOneWay() const { return learnOneWay_; }
    int learnedId() const { return learnedId_; }
    QString learnedSource() const;
    QString learnedDevice() const;
    QStringList learnedAlso() const;
    bool learnedWaits() const;
    double learnPosition() const { return learnPosition_; }
    QString waitingPath() const;
    QString waitingTarget() const;
    QString waitingShape() const;
    double waitingPosition() const { return waitingPosition_; }
    double waitingFor() const { return waitingFor_; }

    // For MixerClient
    void set(const MidiEvent &);
    void set(const MidiLearnEvent &);
    void set(const MidiWaitEvent &);
    std::optional<Mapping> mapping(int id) const;
    std::vector<int> othersOfSource(int id) const;
    void edit(const Mapping &); // shown at once; the service has the last word
    void forgetLearning();      // the connection or the layout is gone
    void namesChanged();
    void positionsChanged();

signals:
    void countChanged();
    void stateChanged();
    void idleDevicesChanged();
    void learnChanged();
    void waitingChanged();

private:
    struct Row {
        MidiEvent::Entry entry;
        QString target; // its name
        bool operator==(const Row &) const = default;
    };
    Row rowFor(const MidiEvent::Entry &) const;
    const Row *find(int id) const;
    const MidiEvent::Device *device(const QString &name) const;
    double positionOf(const Target &) const;
    void clearWaiting();
    void endLearning();

    const Lookup lookup_;
    QString problem_;
    std::vector<MidiEvent::Device> devices_;
    QStringList idleDevices_;
    std::vector<Row> rows_;

    QString learnState_;
    std::optional<Target> learn_;
    bool learnOneWay_ = false;
    int learnedId_ = 0;
    double learnPosition_ = 0;
    bool learnedMoved_ = false; // the control has moved since

    std::optional<ParamId> waiting_;
    double waitingPosition_ = 0, waitingFor_ = 0;
    QTimer waitingTimer_;
};

} // namespace hdsp
