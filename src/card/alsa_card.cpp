// SPDX-License-Identifier: GPL-2.0-or-later
#include "card/alsa_card.h"

#include <QDir>
#include <QFileInfo>
#include <QSocketNotifier>

#include <sys/ioctl.h> // the sound headers use _IOR without including it

#include <alsa/asoundlib.h>
#include <alsa/sound/hdsp.h>
#include <alsa/sound/hdspm.h>

#include <algorithm>
#include <cerrno>
#include <cmath>

namespace hdsp {
namespace {

constexpr int kSpeedPollMs = 500; // the rate can change without an event
constexpr int kReopenMs = 2000;

QByteArray deviceName(int index)
{
    return "hw:" + QByteArray::number(index);
}

// The cards present, by number. snd_card_next would hide those that may not be
// opened.
std::vector<int> cardIndexes(const QString &sysfs)
{
    std::vector<int> indexes;
    for (const QString &entry : QDir(sysfs).entryList({ QStringLiteral("card*") })) {
        bool ok = false;
        const int index = entry.mid(4).toInt(&ok);
        if (ok)
            indexes.push_back(index);
    }
    std::sort(indexes.begin(), indexes.end());
    return indexes;
}

// snd_card_get_longname would open the card for writing.
int readLongName(int index, QString &longName)
{
    snd_ctl_t *ctl = nullptr;
    int err = snd_ctl_open(&ctl, deviceName(index), SND_CTL_READONLY | SND_CTL_NONBLOCK);
    if (err < 0)
        return err;
    snd_ctl_card_info_t *info;
    snd_ctl_card_info_alloca(&info);
    err = snd_ctl_card_info(ctl, info);
    if (err >= 0)
        longName = QString::fromUtf8(snd_ctl_card_info_get_longname(info));
    snd_ctl_close(ctl);
    return err;
}

QString identityOf(const QString &sysfs, int index, const QString &longName)
{
    const QFileInfo device(QStringLiteral("%1/card%2/device").arg(sysfs).arg(index));
    return cardIdentity(longName, device.canonicalFilePath());
}

// Only this one module name makes a difference; whatever else it is, or if it cannot be
// told, the card is treated as with the kernel's driver.
CardDriver driverOf(const QString &sysfs, int index)
{
    const QFileInfo driver(QStringLiteral("%1/card%2/device/driver").arg(sysfs).arg(index));
    return QFileInfo(driver.canonicalFilePath()).fileName() == QLatin1String("snd_hdspe")
        ? CardDriver::SndHdspe : CardDriver::Stock;
}

QString openError(const QString &what, int err)
{
    if (err == -EACCES)
        return QStringLiteral("No permission to open %1. Add your user to the audio group "
                              "and log in again.").arg(what);
    return QStringLiteral("Cannot open %1: %2").arg(what, QString::fromUtf8(snd_strerror(err)));
}

void selectMixer(snd_ctl_elem_value_t *value, int src, int dst)
{
    snd_ctl_elem_value_set_interface(value, SND_CTL_ELEM_IFACE_HWDEP);
    snd_ctl_elem_value_set_name(value, "Mixer");
    snd_ctl_elem_value_set_index(value, 0);
    snd_ctl_elem_value_set_integer(value, 0, src);
    snd_ctl_elem_value_set_integer(value, 1, dst);
}

bool isHdspe(CardType type)
{
    switch (type) {
    case CardType::Madi:
    case CardType::Aes:
    case CardType::RayDat:
    case CardType::Aio: return true;
    default: return false;
    }
}

} // namespace

std::unique_ptr<AlsaCard> AlsaCard::openFirst(QString *error, Access access, const QString &sysfs)
{
    QString reason = QStringLiteral("No supported RME card found.");
    int denied = -1;
    bool noFirmware = false;

    const auto fail = [&](const QString &why) {
        if (error)
            *error = why;
        return nullptr;
    };

    for (int index : cardIndexes(sysfs)) {
        QString longName;
        const int err = readLongName(index, longName);
        if (err == -EACCES && denied < 0)
            denied = index;
        if (err < 0)
            continue;
        noFirmware = noFirmware || lacksFirmware(longName);
        const auto type = cardTypeFromLongName(longName.toStdString());
        if (!type)
            continue;

        const QString name = cardName(longName);
        std::unique_ptr<AlsaCard> card(
            new AlsaCard(access, *type, name, identityOf(sysfs, index, longName), sysfs,
                         driverOf(sysfs, index)));
        if (const int openErr = card->open(index); openErr < 0)
            return fail(openError(name, openErr));
        return card;
    }

    if (noFirmware)
        reason = QStringLiteral("The firmware of the RME Hammerfall DSP is not loaded. "
                                "Run hdsploader.");
    else if (denied >= 0)
        reason = openError(QStringLiteral("sound card %1").arg(denied), -EACCES);
    return fail(reason);
}

AlsaCard::AlsaCard(Access access, CardType type, const QString &name, const QString &identity,
                   const QString &sysfs, CardDriver driver)
    : access_(access), type_(type), name_(name), identity_(identity), sysfs_(sysfs),
      driver_(driver)
{
    connect(&timer_, &QTimer::timeout, this, &AlsaCard::poll);
}

AlsaCard::~AlsaCard()
{
    close();
}

int AlsaCard::open(int index)
{
    const QByteArray device = deviceName(index);
    const int readOnly = access_ == Access::ReadOnly ? SND_CTL_READONLY : 0;
    int err = snd_ctl_open(&ctl_, device, SND_CTL_NONBLOCK | readOnly);
    // Nothing here ever needs to write to the hwdep device.
    if (err >= 0)
        err = snd_hwdep_open(&hwdep_, device, SND_HWDEP_OPEN_READ | SND_HWDEP_OPEN_NONBLOCK);
    if (err >= 0)
        err = snd_ctl_subscribe_events(ctl_, 1);
    if (err >= 0)
        err = readSpeed();
    if (err < 0) {
        close();
        return err;
    }

    index_ = index;
    expansion_ = {};
    if (type_ == CardType::H9632) {
        hdsp_9632_aeb aeb{};
        if (snd_hwdep_ioctl(hwdep_, SNDRV_HDSP_IOCTL_GET_9632_AEB, &aeb) >= 0)
            expansion_ = { aeb.aebi != 0, aeb.aebo != 0 };
    }

    findControls();

    pollfd descriptor{};
    if (snd_ctl_poll_descriptors(ctl_, &descriptor, 1) == 1) {
        events_ = std::make_unique<QSocketNotifier>(descriptor.fd, QSocketNotifier::Read);
        connect(events_.get(), &QSocketNotifier::activated, this, &AlsaCard::drainEvents);
    }
    timer_.start(kSpeedPollMs);
    return 0;
}

void AlsaCard::close()
{
    found_.clear();
    events_.reset();
    if (hwdep_)
        snd_hwdep_close(hwdep_);
    if (ctl_)
        snd_ctl_close(ctl_);
    hwdep_ = nullptr;
    ctl_ = nullptr;
}

int AlsaCard::readSpeed()
{
    if (isHdspe(type_)) {
        // Its "System Sample Rate" is measured, and may be a few Hz above a limit
        // when the clock comes from outside. This is what the driver itself goes by,
        // and the original. It is the rate that was last set: if the clock outside
        // changes its speed, this stays behind until a stream sets the new rate.
        hdspm_peak_rms raw{};
        const int err = snd_hwdep_ioctl(hwdep_, SNDRV_HDSPM_IOCTL_GET_PEAK_RMS, &raw);
        if (err >= 0 && raw.speed <= qs)
            speed_ = Speed(raw.speed); // numbered alike
        return std::min(err, 0);
    }

    snd_ctl_elem_value_t *value;
    snd_ctl_elem_value_alloca(&value);
    snd_ctl_elem_value_set_name(value, "System Sample Rate");
    snd_ctl_elem_value_set_interface(value, SND_CTL_ELEM_IFACE_MIXER);
    int err = snd_ctl_elem_read(ctl_, value);
    if (err == -ENOENT) { // the original looks here too
        snd_ctl_elem_value_set_interface(value, SND_CTL_ELEM_IFACE_HWDEP);
        err = snd_ctl_elem_read(ctl_, value);
    }
    if (err < 0)
        return err;
    // Without a clock the last known speed stays.
    speed_ = speedFromRate(int(snd_ctl_elem_value_get_integer(value, 0))).value_or(speed_);
    return 0;
}

int AlsaCard::sampleRate() const
{
    snd_ctl_elem_value_t *value;
    snd_ctl_elem_value_alloca(&value);
    long rate = 0;
    for (const auto interface : { SND_CTL_ELEM_IFACE_MIXER, SND_CTL_ELEM_IFACE_HWDEP }) {
        snd_ctl_elem_value_set_name(value, "System Sample Rate");
        snd_ctl_elem_value_set_interface(value, interface);
        if (ctl_ && rate <= 0 && snd_ctl_elem_read(ctl_, value) >= 0)
            rate = snd_ctl_elem_value_get_integer(value, 0);
    }
    if (rate <= 0)
        return 48000;
    // An HDSPe measures it, and may be a few Hz off.
    static constexpr int kRates[] = { 32000, 44100, 48000, 64000, 88200, 96000, 128000, 176400, 192000 };
    return *std::ranges::min_element(kRates, {}, [&](int usual) { return std::abs(usual - rate); });
}

void AlsaCard::poll()
{
    if (ctl_)
        updateSpeed();
    else
        reopen();
}

void AlsaCard::refreshSpeed()
{
    if (ctl_)
        updateSpeed();
}

void AlsaCard::drainEvents()
{
    snd_ctl_event_t *event;
    snd_ctl_event_alloca(&event);
    int err;
    while ((err = snd_ctl_read(ctl_, event)) > 0) { }
    checkGone(err);
    // Else it could wake us without end. The timer still notices a new speed.
    if (eventsAreBroken(err))
        events_->setEnabled(false);
    // Our own gains cause events too, and for an HDSPe's speed the driver reads
    // hundreds of registers. The timer is enough there.
    if (!isHdspe(type_))
        updateSpeed();
}

void AlsaCard::updateSpeed()
{
    const Speed before = speed_;
    checkGone(readSpeed());
    if (speed_ != before)
        emit speedChanged();
}

// The card may turn out to be gone in the middle of any call, so its handles
// are released, and lost() sent, from the event loop.
void AlsaCard::checkGone(int err)
{
    if (err == -ENODEV)
        QMetaObject::invokeMethod(this, &AlsaCard::lose, Qt::QueuedConnection);
}

void AlsaCard::lose()
{
    if (!ctl_)
        return;
    close();
    timer_.start(kReopenMs);
    emit lost();
}

void AlsaCard::reopen()
{
    for (int index : cardIndexes(sysfs_)) {
        QString longName;
        if (readLongName(index, longName) < 0 || identityOf(sysfs_, index, longName) != identity_)
            continue;
        if (open(index) >= 0)
            emit found();
        return;
    }
}

std::optional<int> AlsaCard::readGain(int src, int dst)
{
    if (!ctl_ || !hasCrosspoint(type_, src, dst))
        return std::nullopt;
    snd_ctl_elem_value_t *value;
    snd_ctl_elem_value_alloca(&value);
    selectMixer(value, src, dst);
    const int err = snd_ctl_elem_read(ctl_, value);
    checkGone(err);
    if (err < 0)
        return std::nullopt;
    return int(snd_ctl_elem_value_get_integer(value, 2));
}

bool AlsaCard::writeGain(int src, int dst, int value)
{
    if (access_ != Access::ReadWrite)
        return false;
    if (!ctl_ || value < 0 || value > 65535 || !hasCrosspoint(type_, src, dst))
        return false;
    snd_ctl_elem_value_t *element;
    snd_ctl_elem_value_alloca(&element);
    selectMixer(element, src, dst);
    snd_ctl_elem_value_set_integer(element, 2, value);
    const int err = snd_ctl_elem_write(ctl_, element);
    checkGone(err);
    return err >= 0;
}

void AlsaCard::findControls()
{
    found_.clear();
    if (isHdspe(type_)) // some have the same names, but other values
        return;
    snd_ctl_elem_info_t *info;
    snd_ctl_elem_info_alloca(&info);
    for (const KnownControl &known : knownControls()) {
        for (int index = 0; index <= known.lastIndex; ++index) {
            // Where it is differs between versions of the driver; hdspconf looks as well.
            for (const auto interface : { SND_CTL_ELEM_IFACE_MIXER, SND_CTL_ELEM_IFACE_HWDEP, SND_CTL_ELEM_IFACE_PCM }) {
                snd_ctl_elem_info_clear(info);
                snd_ctl_elem_info_set_interface(info, interface);
                snd_ctl_elem_info_set_name(info, known.name);
                snd_ctl_elem_info_set_index(info, unsigned(index));
                if (snd_ctl_elem_info(ctl_, info) < 0)
                    continue;
                Found found{ { QString::fromLatin1(known.name), index, known.setting, {}, 0 },
                             snd_ctl_elem_info_get_numid(info) };
                if (snd_ctl_elem_info_get_type(info) == SND_CTL_ELEM_TYPE_ENUMERATED) {
                    const unsigned int items = snd_ctl_elem_info_get_items(info);
                    for (unsigned int item = 0; item < items; ++item) {
                        snd_ctl_elem_info_set_item(info, item);
                        if (snd_ctl_elem_info(ctl_, info) >= 0)
                            found.control.items.append(QString::fromUtf8(snd_ctl_elem_info_get_item_name(info)));
                    }
                    if (found.control.items.size() != qsizetype(items) || items == 0)
                        break;
                }
                found_.push_back(std::move(found));
                break;
            }
        }
    }
}

std::vector<CardControl> AlsaCard::controls()
{
    std::vector<CardControl> controls;
    snd_ctl_elem_value_t *value;
    snd_ctl_elem_value_alloca(&value);
    for (const Found &found : found_) {
        snd_ctl_elem_value_clear(value);
        snd_ctl_elem_value_set_numid(value, found.id);
        const int err = ctl_ ? snd_ctl_elem_read(ctl_, value) : -ENODEV;
        checkGone(err);
        if (err < 0)
            continue;
        CardControl control = found.control;
        const bool choice = !control.items.isEmpty();
        control.value = choice ? int(snd_ctl_elem_value_get_enumerated(value, 0))
                               : int(snd_ctl_elem_value_get_integer(value, 0));
        if (choice && control.value >= control.items.size())
            continue;
        controls.push_back(std::move(control));
    }
    return controls;
}

bool AlsaCard::setControl(const QString &name, int value, QString *error)
{
    const auto it = std::ranges::find_if(found_, [&](const Found &found) { return found.control.name == name; });
    if (access_ != Access::ReadWrite || !ctl_ || it == found_.end() || !it->control.writable)
        return false;
    const bool choice = !it->control.items.isEmpty();
    if (value < 0 || value >= (choice ? it->control.items.size() : 2))
        return false;
    snd_ctl_elem_value_t *element;
    snd_ctl_elem_value_alloca(&element);
    snd_ctl_elem_value_set_numid(element, it->id);
    if (choice)
        snd_ctl_elem_value_set_enumerated(element, 0, unsigned(value));
    else
        snd_ctl_elem_value_set_integer(element, 0, value);
    const int err = snd_ctl_elem_write(ctl_, element);
    checkGone(err);
    if (err < 0 && error)
        *error = err == -EBUSY ? QStringLiteral("Other programs are using the card.")
                               : QString::fromUtf8(snd_strerror(err));
    return err >= 0;
}

// The driver fills it for the 9652, the 9632 and the HDSPe cards only.
bool AlsaCard::hasOutputRms() const
{
    return type_ != CardType::Multiface && type_ != CardType::Digiface && type_ != CardType::Rpm;
}

bool AlsaCard::readMeters(const Layout &layout, Meters &meters)
{
    if (!hwdep_)
        return false;

    if (isHdspe(type_)) {
        hdspm_peak_rms raw{};
        const int err = snd_hwdep_ioctl(hwdep_, SNDRV_HDSPM_IOCTL_GET_PEAK_RMS, &raw);
        checkGone(err);
        if (err < 0)
            return false;
        fillMeters(layout, { raw.input_peaks, raw.input_rms },
                   { raw.playback_peaks, raw.playback_rms },
                   { raw.output_peaks, raw.output_rms }, meters);
        return true;
    }

    hdsp_peak_rms raw{};
    const int err = snd_hwdep_ioctl(hwdep_, SNDRV_HDSP_IOCTL_GET_PEAK_RMS, &raw);
    checkGone(err);
    if (err < 0)
        return false;
    MeterRow outputs{ raw.output_peaks, {} };
    if (hasOutputRms())
        outputs.rms = raw.output_rms;
    fillMeters(layout, { raw.input_peaks, raw.input_rms },
               { raw.playback_peaks, raw.playback_rms }, outputs, meters);
    return true;
}

bool eventsAreBroken(int err)
{
    return err < 0 && err != -EAGAIN && err != -EINTR && err != -ENODEV;
}

float peakToLinear(uint32_t raw)
{
    return float(((raw >> 8) & 0x7fffff) / 8388607.0);
}

int overCount(uint32_t raw)
{
    return int(raw & 0xf);
}

float rmsToLinear(uint64_t raw)
{
    return float(std::min(std::sqrt(double(raw) / (1125899638407184.0 * 8191.0)), 1.0));
}

std::optional<Speed> speedFromRate(int rate)
{
    if (rate <= 0)
        return std::nullopt;
    return rate > 96000 ? Speed::Quad : rate > 48000 ? Speed::Double : Speed::Single;
}

QString cardName(const QString &longName)
{
    return longName.left(longName.indexOf(QLatin1String(" at 0x")));
}

QString cardIdentity(const QString &longName, const QString &devicePath)
{
    const QString name = cardName(longName);
    const QString address = devicePath.section(QLatin1Char('/'), -1);
    return address.isEmpty() ? name : name + QLatin1String(" pci-") + address;
}

bool lacksFirmware(const QString &longName)
{
    return cardName(longName) == QLatin1String("RME Hammerfall DSP");
}

void fillMeters(const Layout &layout, const MeterRow &inputs, const MeterRow &playbacks,
                const MeterRow &outputs, Meters &meters)
{
    meters.peak.clear();
    meters.rms.clear();
    meters.over.clear();
    const auto append = [&](const std::vector<Channel> &channels, const MeterRow &row) {
        for (const Channel &channel : channels) {
            const auto at = size_t(channel.meter); // a negative one becomes huge
            const uint32_t raw = at < row.peaks.size() ? row.peaks[at] : 0;
            const float peak = peakToLinear(raw);
            meters.peak.push_back(peak);
            meters.over.push_back(uint8_t(overCount(raw)));
            if (row.rms.empty())
                meters.rms.push_back(peak);
            else
                meters.rms.push_back(at < row.rms.size() ? rmsToLinear(row.rms[at]) : 0.0f);
        }
    };
    append(layout.inputs, inputs);
    append(layout.playbacks, playbacks);
    append(layout.outputs, outputs);
}

} // namespace hdsp
