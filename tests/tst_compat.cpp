// SPDX-License-Identifier: GPL-2.0-or-later
// Every card and speed of the original hdspmixer: the service must do with it what
// the original does. All of the service below the socket runs here, on a stand-in
// for the kernel's driver: this program has its own versions of the ALSA functions
// that reach a device, so it cannot open one.
#include "card/alsa_card.h"
#include "service/engine.h"
#include "service/store.h"

#include <QDir>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <poll.h>
#include <sys/eventfd.h>
#include <sys/ioctl.h>

#include <alsa/asoundlib.h>
#include <alsa/sound/hdsp.h>
#include <alsa/sound/hdspm.h>

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <numeric>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace {

using Ints = QList<int>;

// Another control than "Mixer", as the driver has them
struct Element {
    snd_ctl_elem_iface_t interface;
    std::string name;
    unsigned int index;
    std::vector<std::string> items; // a switch without any
    int value;
};

// What sound/pci/rme9652/hdsp.c and hdspm.c in the kernel do, as far as the mixer
// sees it.
struct Driver {
    std::string longName;
    bool hdspe = false;
    // Of the element "Mixer". The real drivers check nothing, or less than this.
    int sources = 0, destinations = 0;
    int rate = 48000; // of the element "System Sample Rate"
    snd_ctl_elem_iface_t rateInterface = SND_CTL_ELEM_IFACE_MIXER;
    int speed = 0; // an HDSPe's, reported with the levels
    hdsp_9632_aeb boards{};
    bool is9632 = false;
    std::vector<Element> elements; // whose numbers start at 1
    int writeError = 0;  // that setting one fails with, negative
    int levelsError = 0; // that reading the levels fails with, negative

    int levelReads = 0, rateReads = 0; // failed ones included
    int eventsTaken = 0;
    int handles = 0;                   // open now
    std::map<std::pair<int, int>, int> gains; // all that were written
    QStringList mistakes; // calls that the real drivers would not understand

    int mistake(const QString &what)
    {
        mistakes.append(what);
        return -EINVAL;
    }
};
Driver driver;

constexpr int kCard = 5;
char handle; // what the handles point to; nothing looks into it

// Readable while there are control events.
int eventsFd()
{
    static const int fd = ::eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC | EFD_SEMAPHORE);
    return fd;
}
void raiseEvent()
{
    QCOMPARE(::eventfd_write(eventsFd(), 1), 0);
}
bool takeEvent()
{
    eventfd_t one;
    return ::eventfd_read(eventsFd(), &one) == 0;
}

// Different for each position and row.
uint32_t peakAt(int row, int at)
{
    return uint32_t(row * 100 + at + 1) * 10000u << 8;
}
unsigned long long rmsAt(int row, int at)
{
    return 1125899638407184ull * (unsigned(row) * 100 + unsigned(at) + 1);
}

template <size_t N>
void fillPeaks(__u32 (&peaks)[N], int row)
{
    for (size_t i = 0; i < N; ++i)
        peaks[i] = peakAt(row, int(i));
}
template <size_t N>
void fillRms(__u64 (&rms)[N], int row)
{
    for (size_t i = 0; i < N; ++i)
        rms[i] = rmsAt(row, int(i));
}

Element *elementOf(unsigned int number)
{
    return number >= 1 && number <= driver.elements.size() ? &driver.elements[number - 1] : nullptr;
}
// What snd_ctl_elem_info was last asked for, and the item
unsigned int askedNumber = 0, askedItem = 0;

// The gain that an element is about, or null if it is not one.
int *gainOf(const snd_ctl_elem_value_t *value)
{
    if (std::strcmp(snd_ctl_elem_value_get_name(value), "Mixer") != 0
        || snd_ctl_elem_value_get_interface(value) != SND_CTL_ELEM_IFACE_HWDEP
        || snd_ctl_elem_value_get_numid(value) != 0 || snd_ctl_elem_value_get_index(value) != 0
        || snd_ctl_elem_value_get_device(value) != 0
        || snd_ctl_elem_value_get_subdevice(value) != 0)
        return nullptr;
    const long src = snd_ctl_elem_value_get_integer(value, 0);
    const long dst = snd_ctl_elem_value_get_integer(value, 1);
    if (src < 0 || src >= driver.sources || dst < 0 || dst >= driver.destinations)
        return nullptr;
    return &driver.gains[{ int(src), int(dst) }];
}

} // namespace

extern "C" {

int snd_ctl_open(snd_ctl_t **ctl, const char *name, int)
{
    if (name != "hw:" + std::to_string(kCard))
        return -ENOENT;
    *ctl = reinterpret_cast<snd_ctl_t *>(&handle);
    ++driver.handles;
    return 0;
}
int snd_ctl_close(snd_ctl_t *)
{
    --driver.handles;
    return 0;
}
int snd_ctl_card_info(snd_ctl_t *, snd_ctl_card_info_t *)
{
    return 0;
}
const char *snd_ctl_card_info_get_longname(const snd_ctl_card_info_t *)
{
    return driver.longName.c_str();
}
int snd_ctl_subscribe_events(snd_ctl_t *, int)
{
    return 0;
}
int snd_ctl_poll_descriptors(snd_ctl_t *, struct pollfd *descriptors, unsigned int)
{
    descriptors[0] = { eventsFd(), POLLIN, 0 };
    return 1;
}
int snd_ctl_read(snd_ctl_t *, snd_ctl_event_t *)
{
    if (!takeEvent())
        return -EAGAIN;
    ++driver.eventsTaken;
    return 1;
}
// The library's structure cannot be filled from here, so what reads it is ours as well.
void snd_ctl_elem_info_set_item(snd_ctl_elem_info_t *, unsigned int item)
{
    askedItem = item;
}
int snd_ctl_elem_info(snd_ctl_t *, snd_ctl_elem_info_t *info)
{
    const std::string name = snd_ctl_elem_info_get_name(info);
    for (size_t i = 0; i < driver.elements.size(); ++i) {
        const Element &element = driver.elements[i];
        if (element.name == name && element.index == snd_ctl_elem_info_get_index(info)
            && element.interface == snd_ctl_elem_info_get_interface(info)) {
            askedNumber = unsigned(i + 1);
            return 0;
        }
    }
    return -ENOENT;
}
unsigned int snd_ctl_elem_info_get_numid(const snd_ctl_elem_info_t *)
{
    return askedNumber;
}
snd_ctl_elem_type_t snd_ctl_elem_info_get_type(const snd_ctl_elem_info_t *)
{
    return elementOf(askedNumber)->items.empty() ? SND_CTL_ELEM_TYPE_BOOLEAN : SND_CTL_ELEM_TYPE_ENUMERATED;
}
unsigned int snd_ctl_elem_info_get_items(const snd_ctl_elem_info_t *)
{
    return unsigned(elementOf(askedNumber)->items.size());
}
const char *snd_ctl_elem_info_get_item_name(const snd_ctl_elem_info_t *)
{
    return elementOf(askedNumber)->items.at(askedItem).c_str();
}
int snd_ctl_elem_read(snd_ctl_t *, snd_ctl_elem_value_t *value)
{
    if (const Element *element = elementOf(snd_ctl_elem_value_get_numid(value))) {
        if (element->items.empty())
            snd_ctl_elem_value_set_integer(value, 0, element->value);
        else
            snd_ctl_elem_value_set_enumerated(value, 0, unsigned(element->value));
        return 0;
    }
    const char *name = snd_ctl_elem_value_get_name(value);
    if (std::strcmp(name, "System Sample Rate") == 0) {
        ++driver.rateReads;
        if (snd_ctl_elem_value_get_interface(value) != driver.rateInterface)
            return -ENOENT;
        snd_ctl_elem_value_set_integer(value, 0, driver.rate);
        return 0;
    }
    const int *gain = gainOf(value);
    if (!gain)
        return driver.mistake(QStringLiteral("read of ") + QLatin1String(name));
    snd_ctl_elem_value_set_integer(value, 2, *gain);
    return 0;
}
int snd_ctl_elem_write(snd_ctl_t *, snd_ctl_elem_value_t *value)
{
    if (Element *element = elementOf(snd_ctl_elem_value_get_numid(value))) {
        if (driver.writeError)
            return driver.writeError;
        element->value = element->items.empty() ? int(snd_ctl_elem_value_get_integer(value, 0))
                                                : int(snd_ctl_elem_value_get_enumerated(value, 0));
        return 1;
    }
    int *gain = gainOf(value);
    if (!gain)
        return driver.mistake(QStringLiteral("write of ")
                              + QLatin1String(snd_ctl_elem_value_get_name(value)));
    *gain = int(snd_ctl_elem_value_get_integer(value, 2));
    return 1;
}

int snd_hwdep_open(snd_hwdep_t **hwdep, const char *name, int)
{
    if (name != "hw:" + std::to_string(kCard))
        return -ENOENT;
    *hwdep = reinterpret_cast<snd_hwdep_t *>(&handle);
    ++driver.handles;
    return 0;
}
int snd_hwdep_close(snd_hwdep_t *)
{
    --driver.handles;
    return 0;
}
int snd_hwdep_ioctl(snd_hwdep_t *, unsigned int request, void *arg)
{
    if (request == SNDRV_HDSP_IOCTL_GET_9632_AEB && driver.is9632) {
        *static_cast<hdsp_9632_aeb *>(arg) = driver.boards;
        return 0;
    }
    if (request == SNDRV_HDSP_IOCTL_GET_PEAK_RMS && !driver.hdspe) {
        auto &levels = *static_cast<hdsp_peak_rms *>(arg);
        fillPeaks(levels.input_peaks, 0);
        fillPeaks(levels.playback_peaks, 1);
        fillPeaks(levels.output_peaks, 2);
        fillRms(levels.input_rms, 0);
        fillRms(levels.playback_rms, 1);
        // "These are only used for H96xx cards"
        std::fill(std::begin(levels.output_rms), std::end(levels.output_rms), 0);
        if (driver.destinations != 28)
            fillRms(levels.output_rms, 2);
        return 0;
    }
    if (request == SNDRV_HDSPM_IOCTL_GET_PEAK_RMS && driver.hdspe) {
        ++driver.levelReads;
        if (driver.levelsError)
            return driver.levelsError;
        auto &levels = *static_cast<hdspm_peak_rms *>(arg);
        fillPeaks(levels.input_peaks, 0);
        fillPeaks(levels.playback_peaks, 1);
        fillPeaks(levels.output_peaks, 2);
        fillRms(levels.input_rms, 0);
        fillRms(levels.playback_rms, 1);
        fillRms(levels.output_rms, 2);
        levels.speed = __u8(driver.speed);
        return 0;
    }
    return driver.mistake(QStringLiteral("ioctl ") + QString::number(request, 16));
}

} // extern "C"

using namespace hdsp;

namespace {

Ints upTo(int last, int first = 0)
{
    Ints numbers(last - first + 1);
    std::iota(numbers.begin(), numbers.end(), first);
    return numbers;
}

// What the original has in channelmap.cxx for a card at one speed, as chosen by
// HDSPMixerCard::adjustSettings; what a missing expansion board of the 9632 would
// have is hidden by actualizeStrips and left out by HDSPMixerSelector::setLabels.
struct Original {
    const char *tag;
    const char *longName; // as the driver writes it
    CardType type;
    Speed speed;
    int rate;
    Expansion boards;
    int sources, destinations; // of the driver's mixer
    int playbackOffset;
    Ints inputs, playbacks;    // channel_map_input, channel_map_playback
    Ints destinations_;        // dest_map: the left channel of each pair
    Ints inputMeters, outputMeters; // meter_map_input, meter_map_playback
};

const std::vector<Original> &originals()
{
    static const std::vector<Original> all = [] {
        const Speed ss = Speed::Single, ds = Speed::Double, qs = Speed::Quad;
        std::vector<Original> cards;

        const Ints mf = { 0,  1,  2,  3,  4,  5,  6,  7,  16,
                          17, 18, 19, 20, 21, 22, 23, 24, 25 };
        const Ints box = { 0, 1, 2, 3, 8, 9, 10, 11, 16, 17, 18, 19, 24, 25 };
        const Ints phones = { 26, 27 };
        const char *name = "RME Hammerfall DSP + Multiface at 0xfebf0000, irq 16";
        cards.push_back({ "Multiface single", name, CardType::Multiface, ss, 48000, {}, 52, 28, 26,
                          mf, mf, { 0, 2, 4, 6, 16, 18, 20, 22, 24, 26 }, mf, mf + phones });
        cards.push_back({ "Multiface double", name, CardType::Multiface, ds, 96000, {}, 52, 28, 26,
                          box, box, { 0, 2, 8, 10, 16, 18, 24, 26 }, box, box + phones });

        // The original reads the phones' meters at single speed past the end of its
        // table. These are the channels it has for them at double speed.
        name = "RME Hammerfall DSP + Digiface at 0xfebf0000, irq 16";
        cards.push_back({ "Digiface single", name, CardType::Digiface, ss, 44100, {}, 52, 28, 26,
                          upTo(25), upTo(25),
                          { 0, 2, 4, 6, 8, 10, 12, 14, 16, 18, 20, 22, 24, 26 },
                          upTo(25), upTo(25) + phones });
        cards.push_back({ "Digiface double", name, CardType::Digiface, ds, 88200, {}, 52, 28, 26,
                          box, box, { 0, 2, 8, 10, 16, 18, 24, 26 }, box, box + phones });

        name = "RME Hammerfall DSP + RPM at 0xfebf0000, irq 16";
        cards.push_back({ "RPM single", name, CardType::Rpm, ss, 48000, {}, 52, 28, 26,
                          { 0, 1, 2, 3, 4 }, { 0, 1, 2, 3, 4, 5 }, { 0, 2, 4 },
                          { 0, 1, 2, 3, 4 }, { 0, 1, 2, 3, 4, 5 } });
        cards.push_back({ "RPM double", name, CardType::Rpm, ds, 96000, {}, 52, 28, 26,
                          { 0, 1, 2, 3, 4 }, { 0, 1, 2, 3, 4, 5 }, { 0, 2, 4 },
                          { 0, 1, 2, 3, 4 }, { 0, 1, 2, 3, 4, 5 } });

        name = "RME Hammerfall HDSP 9652 at 0xfebf0000, irq 16";
        const Ints every2nd = { 1, 3, 5, 7, 9, 11, 13, 15, 17, 19, 21, 23, 24, 25 };
        cards.push_back({ "9652 single", name, CardType::H9652, ss, 48000, {}, 52, 26, 26,
                          upTo(25), upTo(25), { 0, 2, 4, 6, 8, 10, 12, 14, 16, 18, 20, 22, 24 },
                          upTo(25), upTo(25) });
        cards.push_back({ "9652 double", name, CardType::H9652, ds, 96000, {}, 52, 26, 26,
                          every2nd, every2nd, { 0, 2, 8, 10, 16, 18, 24 }, box, box });

        name = "RME Hammerfall HDSP 9632 at 0xfebf0000, irq 16";
        const Ints four = { 0, 1, 2, 3, 8, 9, 10, 11 }, boards = { 12, 13, 14, 15 };
        const Expansion none, in{ true, false }, out{ false, true }, both{ true, true };
        const auto h9632 = [&](const char *tag, Speed speed, int rate, Expansion exp, Ints inputs,
                               Ints outputs, Ints destinations) {
            cards.push_back({ tag, name, CardType::H9632, speed, rate, exp, 32, 16, 16, inputs,
                              outputs, destinations, inputs, outputs });
        };
        h9632("9632 single", ss, 48000, none, upTo(11), upTo(11), { 0, 2, 4, 6, 8, 10 });
        h9632("9632 single, input board", ss, 48000, in, upTo(15), upTo(11),
              { 0, 2, 4, 6, 8, 10 });
        h9632("9632 single, output board", ss, 48000, out, upTo(11), upTo(15),
              { 0, 2, 4, 6, 8, 10, 12, 14 });
        h9632("9632 single, both boards", ss, 48000, both, upTo(15), upTo(15),
              { 0, 2, 4, 6, 8, 10, 12, 14 });
        h9632("9632 double", ds, 96000, none, four, four, { 0, 2, 8, 10 });
        h9632("9632 double, input board", ds, 96000, in, four + boards, four, { 0, 2, 8, 10 });
        h9632("9632 double, output board", ds, 96000, out, four, four + boards,
              { 0, 2, 8, 10, 12, 14 });
        h9632("9632 double, both boards", ds, 96000, both, four + boards, four + boards,
              { 0, 2, 8, 10, 12, 14 });
        h9632("9632 quad", qs, 192000, none, upTo(11, 8), upTo(11, 8), { 8, 10 });
        h9632("9632 quad, input board", qs, 192000, in, upTo(15, 8), upTo(11, 8), { 8, 10 });
        h9632("9632 quad, output board", qs, 192000, out, upTo(11, 8), upTo(15, 8),
              { 8, 10, 12, 14 });
        h9632("9632 quad, both boards", qs, 192000, both, upTo(15, 8), upTo(15, 8),
              { 8, 10, 12, 14 });

        const auto hdspe = [&](const char *tag, const char *longName, CardType type, Speed speed,
                               int rate, Ints inputs, Ints playbacks, Ints destinations) {
            cards.push_back({ tag, longName, type, speed, rate, {}, 128, 64, 64, inputs, playbacks,
                              destinations, inputs, playbacks });
        };
        const Ints pairs8 = { 0, 2, 4, 6, 8, 10, 12, 14 };
        const Ints pairs16 = pairs8 + Ints{ 16, 18, 20, 22, 24, 26, 28, 30 };
        const Ints pairs32 = pairs16 + Ints{ 32, 34, 36, 38, 40, 42, 44, 46,
                                             48, 50, 52, 54, 56, 58, 60, 62 };
        const char *madi = "RME MADI S/N 0x1a2b3c at 0xfebf0000, irq 16";
        hdspe("MADI single", madi, CardType::Madi, ss, 48000, upTo(63), upTo(63), pairs32);
        hdspe("MADI double", madi, CardType::Madi, ds, 96000, upTo(31), upTo(31), pairs16);
        hdspe("MADI quad", madi, CardType::Madi, qs, 192000, upTo(15), upTo(15), pairs8);
        const char *face = "RME MADIface at 0xfebf0000, irq 16";
        hdspe("MADIface single", face, CardType::Madi, ss, 48000, upTo(63), upTo(63), pairs32);
        hdspe("MADIface double", face, CardType::Madi, ds, 96000, upTo(31), upTo(31), pairs16);
        hdspe("MADIface quad", face, CardType::Madi, qs, 192000, upTo(15), upTo(15), pairs8);

        // The AES32 and the HDSPe AES have the same name.
        const char *aes = "RME AES32 S/N 0x1a2b3c at 0xfebf0000, irq 16";
        hdspe("AES single", aes, CardType::Aes, ss, 48000, upTo(15), upTo(15), pairs8);
        hdspe("AES double", aes, CardType::Aes, ds, 96000, upTo(15), upTo(15), pairs8);
        hdspe("AES quad", aes, CardType::Aes, qs, 192000, upTo(15), upTo(15), pairs8);

        const char *raydat = "RME RayDAT S/N 0x1a2b3c at 0xfebf0000, irq 16";
        const Ints last = { 0, 1, 2, 3 };
        hdspe("RayDAT single", raydat, CardType::RayDat, ss, 48000, upTo(35, 4) + last,
              upTo(35, 4) + last,
              { 4, 6, 8, 10, 12, 14, 16, 18, 20, 22, 24, 26, 28, 30, 32, 34, 0, 2 });
        hdspe("RayDAT double", raydat, CardType::RayDat, ds, 96000, upTo(19, 4) + last,
              upTo(19, 4) + last, { 4, 6, 8, 10, 12, 14, 16, 18, 0, 2 });
        hdspe("RayDAT quad", raydat, CardType::RayDat, qs, 192000, upTo(11, 4) + last,
              upTo(11, 4) + last, { 4, 6, 8, 10, 0, 2 });

        const char *aio = "RME AIO S/N 0x1a2b3c at 0xfebf0000, irq 16";
        hdspe("AIO single", aio, CardType::Aio, ss, 48000,
              { 0, 1, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 2, 3, 4, 5 },
              { 0, 1, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 6, 7, 2, 3, 4, 5 },
              { 0, 8, 10, 12, 14, 16, 18, 6, 2, 4 });
        hdspe("AIO double", aio, CardType::Aio, ds, 96000,
              { 0, 1, 8, 9, 10, 11, 12, 14, 16, 18, 2, 3, 4, 5 },
              { 0, 1, 8, 9, 10, 11, 12, 14, 16, 18, 6, 7, 2, 3, 4, 5 },
              { 0, 8, 10, 12, 16, 6, 2, 4 });
        hdspe("AIO quad", aio, CardType::Aio, qs, 192000,
              { 0, 1, 8, 9, 10, 11, 12, 16, 2, 3, 4, 5 },
              { 0, 1, 8, 9, 10, 11, 12, 16, 6, 7, 2, 3, 4, 5 }, { 0, 8, 10, 12, 6, 2, 4 });
        return cards;
    }();
    return all;
}

// Makes the driver one for this card.
void plugIn(const Original &card)
{
    driver = {};
    while (takeEvent()) { }
    driver.longName = card.longName;
    driver.hdspe = card.playbackOffset == 64;
    driver.sources = card.sources;
    driver.destinations = card.destinations;
    driver.rate = card.rate;
    driver.speed = card.rate > 96000 ? qs : card.rate > 48000 ? ds : ss;
    driver.is9632 = card.type == CardType::H9632;
    driver.boards = { card.boards.in ? 4 : 0, card.boards.out ? 4 : 0 };
}

const Original &originalFor(const char *tag)
{
    const auto &all = originals();
    return *std::find_if(all.begin(), all.end(),
                         [&](const Original &o) { return std::strcmp(o.tag, tag) == 0; });
}

void addOriginals()
{
    QTest::addColumn<int>("at");
    for (size_t i = 0; i < originals().size(); ++i)
        QTest::newRow(originals()[i].tag) << int(i);
}

Ints numbers(const std::vector<Channel> &row, int Channel::*number)
{
    Ints all;
    for (const Channel &channel : row)
        all << channel.*number;
    return all;
}

} // namespace

class TestCompat : public QObject {
    Q_OBJECT

    QTemporaryDir sysfs_; // instead of /sys/class/sound

    std::unique_ptr<AlsaCard> open(QString *error = nullptr)
    {
        return AlsaCard::openFirst(error, AlsaCard::Access::ReadWrite, sysfs_.path());
    }

private slots:
    void initTestCase()
    {
        QVERIFY(QDir(sysfs_.path()).mkdir(QStringLiteral("card%1").arg(kCard)));
    }

    void cardAndTables_data() { addOriginals(); }
    void cardAndTables()
    {
        QFETCH(int, at);
        const Original &original = originals()[size_t(at)];
        plugIn(original);
        QString error;
        const auto card = open(&error);
        QVERIFY2(card, qPrintable(error));
        QCOMPARE(int(card->type()), int(original.type));
        QCOMPARE(int(card->speed()), int(original.speed));
        QVERIFY(card->expansion() == original.boards);

        const auto layout = layoutFor(card->type(), card->speed(), card->expansion());
        QVERIFY(layout);
        QCOMPARE(layout->playbackOffset, original.playbackOffset);
        QCOMPARE(numbers(layout->inputs, &Channel::hw), original.inputs);
        QCOMPARE(numbers(layout->playbacks, &Channel::hw), original.playbacks);
        Ints outputs;
        for (int left : original.destinations_)
            outputs << left << left + 1;
        QCOMPARE(numbers(layout->outputs, &Channel::hw), outputs);
        QCOMPARE(driver.mistakes, QStringList());
    }

    // Each send has a gain of its own, so it can only be in the right place.
    void sendsGoWhereTheOriginalWrites_data() { addOriginals(); }
    void sendsGoWhereTheOriginalWrites()
    {
        QFETCH(int, at);
        const Original &original = originals()[size_t(at)];
        plugIn(original);
        const auto card = open();
        QVERIFY(card);
        QTemporaryDir config;
        Store store(config.path());
        Engine engine(*card, store, [] { return false; });
        engine.start();
        driver.gains.clear(); // reading has made entries

        // As in HDSPMixerWindow::setMixer
        std::map<std::pair<int, int>, int> expected;
        const auto send = [&](Row row, const Ints &map, int offset) {
            for (int ch = 0; ch < map.size(); ++ch) {
                for (int pair = 0; pair < original.destinations_.size(); ++pair) {
                    for (int side : { 0, 1 }) {
                        const int gain = 4 * int(expected.size() + 1);
                        engine.setCell(row, ch, 2 * pair + side, gain / 32768.0, 1);
                        expected[{ offset + map[ch], original.destinations_[pair] + side }] = gain;
                    }
                }
            }
        };
        send(Row::Input, original.inputs, 0);
        send(Row::Playback, original.playbacks, original.playbackOffset);
        QCOMPARE(expected.size(), size_t(original.inputs.size() + original.playbacks.size())
                                      * size_t(original.destinations_.size()) * 2);

        QTRY_VERIFY(!driver.gains.empty()); // all are sent together
        QCOMPARE(driver.gains.size(), expected.size());
        for (auto written = driver.gains.begin(), wanted = expected.begin();
             wanted != expected.end(); ++written, ++wanted) {
            QCOMPARE(written->first, wanted->first);
            QVERIFY(std::abs(written->second - wanted->second) <= 1);
        }
        QCOMPARE(driver.mistakes, QStringList());
    }

    void ownSettings()
    {
        plugIn(originalFor("9652 single"));
        driver.elements = {
            { SND_CTL_ELEM_IFACE_MIXER, "Sample Clock Source", 0, { "AutoSync", "Internal 48.0 kHz" }, 1 },
            { SND_CTL_ELEM_IFACE_HWDEP, "IEC958 Professional Bit", 0, {}, 0 }, // as in old drivers
            { SND_CTL_ELEM_IFACE_MIXER, "ADAT Lock Status", 1, { "No Lock", "Lock", "Sync" }, 2 },
            { SND_CTL_ELEM_IFACE_MIXER, "ADAT Lock Status", 3, { "No Lock", "Lock", "Sync" }, 0 },
            { SND_CTL_ELEM_IFACE_MIXER, "Line Out", 0, {}, 1 },
        };
        const auto card = open();
        QVERIFY(card);
        const std::vector<CardControl> expected{
            { "Sample Clock Source", 0, true, { "AutoSync", "Internal 48.0 kHz" }, 1 },
            { "IEC958 Professional Bit", 0, true, {}, 0 },
            { "ADAT Lock Status", 1, false, { "No Lock", "Lock", "Sync" }, 2 },
            { "ADAT Lock Status", 3, false, { "No Lock", "Lock", "Sync" }, 0 },
        };
        QVERIFY(card->controls() == expected);

        QString error;
        QVERIFY(card->setControl("Sample Clock Source", 0, &error));
        QCOMPARE(driver.elements[0].value, 0);
        QVERIFY(card->setControl("IEC958 Professional Bit", 1, &error));
        QCOMPARE(driver.elements[1].value, 1);
        QVERIFY(!card->setControl("Sample Clock Source", 2, &error));
        QVERIFY(!card->setControl("ADAT Lock Status", 1, &error));
        QVERIFY(!card->setControl("Line Out", 0, &error)); // none of ours
        QCOMPARE(driver.elements[4].value, 1);
        QVERIFY(error.isEmpty());
        driver.writeError = -EBUSY;
        QVERIFY(!card->setControl("Sample Clock Source", 1, &error));
        QCOMPARE(error, QString("Other programs are using the card."));
        QCOMPARE(driver.elements[0].value, 0);
        QCOMPARE(driver.mistakes, QStringList());
    }
    // Some of its controls have the same names and mean something else.
    void noSettingsOfAnHdspe()
    {
        for (const Original &original : originals()) {
            plugIn(original);
            driver.elements = { { SND_CTL_ELEM_IFACE_MIXER, "Sample Clock Source", 0, { "AutoSync" }, 0 } };
            const auto card = open();
            QVERIFY(card);
            QCOMPARE(card->controls().size(), size_t(driver.hdspe ? 0 : 1));
        }
    }

    // The module's name decides, and only that of snd-hdspe.
    void cardDriver_data()
    {
        QTest::addColumn<QString>("module");
        QTest::addColumn<bool>("other");
        QTest::newRow("snd-hdspm") << "snd_hdspm" << false;
        QTest::newRow("snd-hdspe") << "snd_hdspe" << true;
        QTest::newRow("unknown") << QString() << false;
    }
    void cardDriver()
    {
        QFETCH(QString, module);
        QFETCH(bool, other);
        const QDir root(sysfs_.path());
        const QString device = root.filePath(QStringLiteral("card%1/device").arg(kCard));
        QVERIFY(root.mkpath(device));
        if (!module.isEmpty()) {
            QVERIFY(root.mkpath("drivers/" + module));
            QVERIFY(QFile::link(root.filePath("drivers/" + module), device + "/driver"));
        }
        const auto cleanUp = qScopeGuard([&] {
            QFile::remove(device + "/driver");
            QDir().rmdir(device);
        });
        plugIn(originalFor("AIO double"));
        driver.longName = "RME AIO Pro S/N 00012345 at 0xfebf0000 irq 16"; // as snd-hdspe has it
        const auto card = open();
        QVERIFY(card);
        QCOMPARE(int(card->type()), int(CardType::Aio));
        QCOMPARE(card->driver() == CardDriver::SndHdspe, other);

        // ADAT 3 to output ADAT 3
        QTemporaryDir config;
        Store store(config.path());
        Engine engine(*card, store, [] { return false; });
        engine.start();
        engine.setCell(Row::Playback, 8, 8, 0.5, 1);
        const std::pair at = other ? std::pair(64 + 14, 14) : std::pair(64 + 16, 16);
        QTRY_COMPARE(driver.gains[at], 16384);
        QCOMPARE(driver.mistakes, QStringList());
    }

    void meters_data() { addOriginals(); }
    void meters()
    {
        QFETCH(int, at);
        const Original &original = originals()[size_t(at)];
        plugIn(original);
        const auto card = open();
        QVERIFY(card);
        const auto layout = layoutFor(card->type(), card->speed(), card->expansion());
        QVERIFY(layout);
        Meters meters;
        QVERIFY(card->readMeters(*layout, meters));

        // As in readregisters_cb
        std::vector<float> peaks, rms;
        const auto expect = [&](int row, const Ints &map, bool hasRms = true) {
            for (int number : map) {
                peaks.push_back(peakToLinear(peakAt(row, number)));
                rms.push_back(hasRms ? rmsToLinear(rmsAt(row, number)) : peaks.back());
            }
        };
        expect(0, original.inputMeters);
        expect(1, original.outputMeters.first(original.playbacks.size()));
        // For the boxes the original shows what happens to be in memory.
        const bool box = original.type == CardType::Multiface || original.type == CardType::Digiface
            || original.type == CardType::Rpm;
        expect(2, original.outputMeters, !box);
        QCOMPARE(meters.peak, peaks);
        QCOMPARE(meters.rms, rms);
        QCOMPARE(card->hasOutputRms(), !box);
        QCOMPARE(driver.mistakes, QStringList());
    }

    // The settings of "Sample Clock Source" in hdsp.c, and what the original's getSpeed
    // makes of each. With a clock of its own the card has the rate that is set, so
    // "System Sample Rate" alone is enough.
    void clockSources_data()
    {
        QTest::addColumn<int>("rate");
        QTest::addColumn<int>("speed");
        QTest::newRow("1") << 32000 << 0;
        QTest::newRow("2") << 44100 << 0;
        QTest::newRow("3") << 48000 << 0;
        QTest::newRow("4") << 64000 << 1;
        QTest::newRow("5") << 88200 << 1;
        QTest::newRow("6") << 96000 << 1;
        QTest::newRow("7") << 128000 << 2;
        QTest::newRow("8") << 176400 << 2;
        QTest::newRow("9") << 192000 << 2;
    }
    void clockSources()
    {
        QFETCH(int, rate);
        QFETCH(int, speed);
        plugIn(originalFor("9632 single"));
        driver.rate = rate;
        auto card = open();
        QVERIFY(card);
        QCOMPARE(int(card->speed()), speed);
        // Where the element was before 2005
        driver.rateInterface = SND_CTL_ELEM_IFACE_HWDEP;
        card = open();
        QVERIFY(card);
        QCOMPARE(int(card->speed()), speed);
    }

    // An HDSPe's "System Sample Rate" is what it measures. With a clock from outside,
    // that is a few Hz off, on either side of the limits. The original goes by the
    // speed that comes with the levels, and so does the driver.
    void hdspeWithAClockFromOutside_data()
    {
        QTest::addColumn<QByteArray>("card");
        QTest::addColumn<int>("measured");
        QTest::addColumn<int>("speed");
        for (const char *card : { "MADI single", "MADIface single", "AES single", "RayDAT single",
                                  "AIO single" }) {
            const auto row = [&](int measured, int speed) {
                QTest::addRow("%s, %d Hz", card, measured) << QByteArray(card) << measured << speed;
            };
            row(47998, 0);
            row(48002, 0);
            row(95996, 1);
            row(96004, 1);
            row(191992, 2);
        }
    }
    void hdspeWithAClockFromOutside()
    {
        QFETCH(QByteArray, card);
        QFETCH(int, measured);
        QFETCH(int, speed);
        plugIn(originalFor(card));
        driver.rate = measured;
        driver.speed = speed;
        const auto opened = open();
        QVERIFY(opened);
        QCOMPARE(int(opened->speed()), speed);
    }

    void speedChangesWhileOpen_data()
    {
        QTest::addColumn<QByteArray>("card");
        QTest::newRow("HDSP") << QByteArray("9632 single");
        QTest::newRow("HDSPe") << QByteArray("RayDAT single");
    }
    void speedChangesWhileOpen()
    {
        QFETCH(QByteArray, card);
        plugIn(originalFor(card));
        const auto opened = open();
        QVERIFY(opened);
        QSignalSpy changed(opened.get(), &CardBackend::speedChanged);
        driver.rate = 192000;
        driver.speed = 2;
        QTRY_COMPARE(changed.count(), 1);
        QCOMPARE(int(opened->speed()), int(Speed::Quad));
    }

    // Our own writes raise events, and an HDSPe's speed takes hundreds of register
    // reads: a moving fader must not cause them.
    void eventsReadOnlyAnHdspsSpeed_data()
    {
        QTest::addColumn<QByteArray>("card");
        QTest::addColumn<bool>("reads");
        QTest::newRow("9652") << QByteArray("9652 single") << true;
        QTest::newRow("9632") << QByteArray("9632 single") << true;
        QTest::newRow("MADI") << QByteArray("MADI single") << false;
        QTest::newRow("RayDAT") << QByteArray("RayDAT single") << false;
    }
    void eventsReadOnlyAnHdspsSpeed()
    {
        QFETCH(QByteArray, card);
        QFETCH(bool, reads);
        plugIn(originalFor(card));
        const auto opened = open();
        QVERIFY(opened);
        QSignalSpy changed(opened.get(), &CardBackend::speedChanged);
        const int levelReads = driver.levelReads, rateReads = driver.rateReads;
        QElapsedTimer time;
        time.start();
        constexpr int kEvents = 50;
        driver.rate = 96000;
        for (int i = 0; i < kEvents; ++i) {
            raiseEvent();
            QTRY_COMPARE(driver.eventsTaken, i + 1);
        }
        const int polls = int(time.elapsed() / 500) + 1;
        if (reads) {
            QVERIFY(driver.rateReads - rateReads >= kEvents);
            QCOMPARE(changed.count(), 1);
        } else {
            QVERIFY(driver.levelReads - levelReads <= polls);
            QCOMPARE(driver.rateReads, rateReads);
        }
        QCOMPARE(driver.mistakes, QStringList());
    }

    void hdspeThatCannotBeReadAtFirst()
    {
        plugIn(originalFor("RayDAT single"));
        driver.levelsError = -EIO;
        QString error;
        QVERIFY(!open(&error));
        QVERIFY2(error.startsWith(QLatin1String("Cannot open RME RayDAT")), qPrintable(error));
        QCOMPARE(driver.handles, 0);
        driver.levelsError = 0;
        QVERIFY(open(&error)); // as the service does after a while
    }

    void hdspeThatCannotBeReadForAWhile()
    {
        plugIn(originalFor("RayDAT double"));
        const auto card = open();
        QVERIFY(card);
        QSignalSpy changed(card.get(), &CardBackend::speedChanged);
        QSignalSpy lost(card.get(), &CardBackend::lost);
        driver.levelsError = -EIO;
        driver.speed = qs;
        const int reads = driver.levelReads;
        QTRY_VERIFY(driver.levelReads >= reads + 2);
        QCoreApplication::processEvents();
        QCOMPARE(int(card->speed()), int(Speed::Double));
        QCOMPARE(changed.count(), 0);
        QCOMPARE(lost.count(), 0);
        driver.levelsError = 0;
        QTRY_COMPARE(changed.count(), 1);
        QCOMPARE(int(card->speed()), int(Speed::Quad));
    }

    void hdspeThatGoesAwayAndComesBack()
    {
        plugIn(originalFor("RayDAT single"));
        const auto card = open();
        QVERIFY(card);
        QCOMPARE(driver.handles, 2);
        QSignalSpy lost(card.get(), &CardBackend::lost);
        QSignalSpy found(card.get(), &CardBackend::found);
        driver.levelsError = -ENODEV;
        QTRY_COMPARE(lost.count(), 1);
        QCOMPARE(driver.handles, 0);

        // There again, but not ready
        driver.levelsError = -EIO;
        driver.speed = ds;
        const int reads = driver.levelReads;
        QTRY_VERIFY_WITH_TIMEOUT(driver.levelReads > reads, 10000);
        QCOMPARE(driver.handles, 0);
        QCOMPARE(found.count(), 0);

        driver.levelsError = 0;
        QTRY_COMPARE_WITH_TIMEOUT(found.count(), 1, 10000);
        QCOMPARE(driver.handles, 2);
        QCOMPARE(int(card->speed()), int(Speed::Double));
        QCOMPARE(lost.count(), 1);
    }

    // The original finds no card then, either.
    void cardWithoutFirmware()
    {
        driver = {};
        driver.longName = "RME Hammerfall DSP at 0xfebf0000, irq 16";
        QString error;
        QVERIFY(!open(&error));
        QVERIFY(error.contains(QLatin1String("hdsploader")));
        QCOMPARE(driver.mistakes, QStringList());
    }
};

QTEST_GUILESS_MAIN(TestCompat)
#include "tst_compat.moc"
