// SPDX-License-Identifier: GPL-2.0-or-later
// Ported from the original hdspmixer: channelmap.cxx (hardware indices),
// HDSPMixerCard::adjustSettings (which table and how many channels) and the
// strip labels in HDSPMixerOutput.cxx. Labels spell out ADAT and SPDIF.
#include "core/layout.h"

#include <array>
#include <span>

namespace hdsp {
namespace {

using Map = std::span<const int>;

// Sources, and also the meter positions, per strip.

// The original reads two entries past its 26 for the Digiface headphone
// meters; 26 and 27 are the headphone channels, as in the tables below.
constexpr int kDfSs[] = { 0,  1,  2,  3,  4,  5,  6,  7,  8,  9,  10, 11, 12, 13,
                          14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27 };
// 26, 27 are the phones: only a destination.
constexpr int kMfSs[] = { 0,  1,  2,  3,  4,  5,  6,  7,  16, 17,
                          18, 19, 20, 21, 22, 23, 24, 25, 26, 27 };
// Meter positions in double speed. Multiface and Digiface also use this as the
// source map, unlike the 9652 which uses kDs. On the Multiface that puts the
// analog inputs at 0-3 and 8-11, not 0-7 as in single speed.
constexpr int kDsMeter[] = { 0, 1, 2, 3, 8, 9, 10, 11, 16, 17, 18, 19, 24, 25, 26, 27 };
constexpr int kDs[] = { 1, 3, 5, 7, 9, 11, 13, 15, 17, 19, 21, 23, 24, 25 };
constexpr int kRpm[] = { 0, 1, 2, 3, 4, 5 };
constexpr int k9632Ss[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 };
constexpr int k9632Ds[] = { 0, 1, 2, 3, 8, 9, 10, 11, 12, 13, 14, 15 };
constexpr int k9632Qs[] = { 8, 9, 10, 11, 12, 13, 14, 15 };
// MADI uses the identity map at every speed; the original's channel_map_unity_ds
// and _qs tables (every 2nd and 4th channel) are never used.
constexpr auto kUnity = [] {
    std::array<int, 64> map{};
    for (int i = 0; i < 64; ++i)
        map[i] = i;
    return map;
}();
constexpr int kRaydatSs[] = { 4,  5,  6,  7,  8,  9,  10, 11, 12, 13, 14, 15,
                              16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27,
                              28, 29, 30, 31, 32, 33, 34, 35, 0,  1,  2,  3 };
constexpr int kRaydatDs[] = { 4,  5,  6,  7,  8,  9,  10, 11, 12, 13,
                              14, 15, 16, 17, 18, 19, 0,  1,  2,  3 };
constexpr int kRaydatQs[] = { 4, 5, 6, 7, 8, 9, 10, 11, 0, 1, 2, 3 };
// AIO: AES is at 8, 9 and SPDIF at 10, 11.
constexpr int kAioInSs[] = { 0, 1, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 2, 3, 4, 5 };
constexpr int kAioOutSs[] = { 0,  1,  8,  9,  10, 11, 12, 13, 14, 15,
                              16, 17, 18, 19, 6,  7,  2,  3,  4,  5 };
constexpr int kAioInDs[] = { 0, 1, 8, 9, 10, 11, 12, 14, 16, 18, 2, 3, 4, 5 };
constexpr int kAioOutDs[] = { 0, 1, 8, 9, 10, 11, 12, 14, 16, 18, 6, 7, 2, 3, 4, 5 };
constexpr int kAioInQs[] = { 0, 1, 8, 9, 10, 11, 12, 16, 2, 3, 4, 5 };
constexpr int kAioOutQs[] = { 0, 1, 8, 9, 10, 11, 12, 16, 6, 7, 2, 3, 4, 5 };

// Left hardware channel of each output pair; the right one follows it.

constexpr int kDestDfSs[] = { 0, 2, 4, 6, 8, 10, 12, 14, 16, 18, 20, 22, 24, 26 };
constexpr int kDestMfSs[] = { 0, 2, 4, 6, 16, 18, 20, 22, 24, 26 };
constexpr int kDestDs[] = { 0, 2, 8, 10, 16, 18, 24, 26 };
constexpr int kDestRpm[] = { 0, 2, 4 };
constexpr int kDest9652Ss[] = { 0, 2, 4, 6, 8, 10, 12, 14, 16, 18, 20, 22, 24 };
constexpr int kDest9652Ds[] = { 0, 2, 8, 10, 16, 18, 24 };
constexpr int kDest9632Ss[] = { 0, 2, 4, 6, 8, 10, 12, 14 };
constexpr int kDest9632Ds[] = { 0, 2, 8, 10, 12, 14 };
constexpr int kDest9632Qs[] = { 8, 10, 12, 14 };
constexpr int kDestUnity[] = { 0,  2,  4,  6,  8,  10, 12, 14, 16, 18, 20,
                               22, 24, 26, 28, 30, 32, 34, 36, 38, 40, 42,
                               44, 46, 48, 50, 52, 54, 56, 58, 60, 62 };
constexpr int kDestRaydatSs[] = { 4,  6,  8,  10, 12, 14, 16, 18, 20,
                                  22, 24, 26, 28, 30, 32, 34, 0,  2 };
constexpr int kDestRaydatDs[] = { 4, 6, 8, 10, 12, 14, 16, 18, 0, 2 };
constexpr int kDestRaydatQs[] = { 4, 6, 8, 10, 0, 2 };
// Doubtful for ADAT in double and quad speed, but kept as the original has it: the
// outputs are at 12, 13, 16, 17 and 12, 13 here, while the sources and meters above,
// which are also the kernel driver's, take 12, 14, 16, 18 and 12, 16. The separate
// driver snd-hdspe has 12, 13, 14, 15 and 12, 13 for all of them, and says that it
// fixes these speeds; with that driver we do the same, see the tables below. For the
// kernel's, a real AIO at 96 kHz has to settle it.
constexpr int kDestAioSs[] = { 0, 8, 10, 12, 14, 16, 18, 6, 2, 4 };
constexpr int kDestAioDs[] = { 0, 8, 10, 12, 16, 6, 2, 4 };
constexpr int kDestAioQs[] = { 0, 8, 10, 12, 6, 2, 4 };
// channel_map_aio_* in snd-hdspe's hdspe_raio.c. Its other tables are like the kernel's.
constexpr int kSndHdspeAioInDs[] = { 0, 1, 8, 9, 10, 11, 12, 13, 14, 15, 2, 3, 4, 5 };
constexpr int kSndHdspeAioOutDs[] = { 0, 1, 8, 9, 10, 11, 12, 13, 14, 15, 6, 7, 2, 3, 4, 5 };
constexpr int kSndHdspeAioInQs[] = { 0, 1, 8, 9, 10, 11, 12, 13, 2, 3, 4, 5 };
constexpr int kSndHdspeAioOutQs[] = { 0, 1, 8, 9, 10, 11, 12, 13, 6, 7, 2, 3, 4, 5 };
constexpr int kSndHdspeDestAioDs[] = { 0, 8, 10, 12, 14, 6, 2, 4 };
constexpr int kDestAes[] = { 0, 2, 4, 6, 8, 10, 12, 14 };

// A run of like channels on one row, in strip order.
struct Port {
    const char *id;   // "adat1" gives ids adat1.1, adat1.2, ...
    const char *name; // label before the channel number, L or R
    int count;
    enum Style { Numbered, Stereo, Single } style = Numbered;
};
using Ports = std::vector<Port>;

Port stereo(const char *id, const char *name)
{
    return { id, name, 2, Port::Stereo };
}

struct Tables {
    Ports inputPorts, playbackPorts, outputPorts;
    Map inputMap, playbackMap; // the outputs meter through playbackMap
    Map dest;                  // at least one entry per output pair
    int playbackOffset;
    Map meter = {};            // set only where it differs from the source maps
};

// The same ports and source map on all three rows, as most cards have.
Tables symmetric(const Ports &ports, Map map, Map dest, int playbackOffset)
{
    return { ports, ports, ports, map, map, dest, playbackOffset };
}

// Multiface and Digiface outputs add the phones to the inputs' channels.
Tables withPhones(const Ports &ports, Map map, Map dest)
{
    Tables t = symmetric(ports, map, dest, 26);
    t.outputPorts.push_back(stereo("phones", "AN"));
    return t;
}

Ports adatPorts(int perPort)
{
    return { { "adat1", "ADAT1 ", perPort },
             { "adat2", "ADAT2 ", perPort },
             { "adat3", "ADAT3 ", perPort },
             stereo("spdif", "SPDIF") };
}

std::optional<Tables> multiface(Speed speed)
{
    const auto ports = [](int adat) {
        return Ports{ { "an", "AN ", 8 }, { "adat", "ADAT ", adat }, stereo("spdif", "SPDIF") };
    };
    switch (speed) {
    case Speed::Single: return withPhones(ports(8), kMfSs, kDestMfSs);
    case Speed::Double: return withPhones(ports(4), kDsMeter, kDestDs);
    case Speed::Quad: break;
    }
    return std::nullopt;
}

std::optional<Tables> digiface(Speed speed)
{
    switch (speed) {
    case Speed::Single: return withPhones(adatPorts(8), kDfSs, kDestDfSs);
    case Speed::Double: return withPhones(adatPorts(4), kDsMeter, kDestDs);
    case Speed::Quad: break;
    }
    return std::nullopt;
}

// adjustSettings ignores the speed for the RPM, but the card stops at double
// speed (and restoreDefaults only has two modes for it).
std::optional<Tables> rpm(Speed speed)
{
    if (speed == Speed::Quad)
        return std::nullopt;
    const Ports in = { stereo("phono1", "Phono 1"), stereo("phono2", "Phono 2"),
                       { "mic", "Mic", 1, Port::Single } };
    const Ports out = { stereo("main", "Main"), stereo("mon", "Mon"), stereo("phones", "PH") };
    return Tables{ in, out, out, Map(kRpm).first(5), kRpm, kDestRpm, 26 };
}

std::optional<Tables> h9652(Speed speed)
{
    switch (speed) {
    case Speed::Single:
        return symmetric(adatPorts(8), Map(kDfSs).first(26), kDest9652Ss, 26);
    case Speed::Double: {
        // The matrix is addressed through kDs but the meters through kDsMeter.
        Tables t = symmetric(adatPorts(4), kDs, kDest9652Ds, 26);
        t.meter = kDsMeter;
        return t;
    }
    case Speed::Quad: break;
    }
    return std::nullopt;
}

Tables h9632(Speed speed, Expansion exp)
{
    const auto ports = [speed](bool aeb) {
        Ports p;
        if (speed != Speed::Quad)
            p.push_back({ "adat", "ADAT ", speed == Speed::Single ? 8 : 4 });
        p.push_back(stereo("spdif", "SPDIF"));
        p.push_back({ "an", "AN ", aeb ? 6 : 2 });
        return p;
    };
    Map map = k9632Ss, dest = kDest9632Ss;
    if (speed == Speed::Double) {
        map = k9632Ds;
        dest = kDest9632Ds;
    } else if (speed == Speed::Quad) {
        map = k9632Qs;
        dest = kDest9632Qs;
    }
    return { ports(exp.in), ports(exp.out), ports(exp.out), map, map, dest, 16 };
}

Tables madi(Speed speed)
{
    const int count = speed == Speed::Single ? 64 : speed == Speed::Double ? 32 : 16;
    return symmetric({ { "madi", "", count } }, kUnity, kDestUnity, 64);
}

Tables aes()
{
    return symmetric({ { "aes", "AES ", 16 } }, Map(kUnity).first(16), kDestAes, 64);
}

Tables raydat(Speed speed)
{
    const auto ports = [](int adat) {
        return Ports{ { "adat1", "ADAT1 ", adat }, { "adat2", "ADAT2 ", adat },
                      { "adat3", "ADAT3 ", adat }, { "adat4", "ADAT4 ", adat },
                      stereo("aes", "AES"),        stereo("spdif", "SPDIF") };
    };
    switch (speed) {
    case Speed::Single: return symmetric(ports(8), kRaydatSs, kDestRaydatSs, 64);
    case Speed::Double: return symmetric(ports(4), kRaydatDs, kDestRaydatDs, 64);
    case Speed::Quad: break;
    }
    return symmetric(ports(2), kRaydatQs, kDestRaydatQs, 64);
}

Tables aio(Speed speed, CardDriver driver)
{
    const int adat = speed == Speed::Single ? 8 : speed == Speed::Double ? 4 : 2;
    // As in the original's maps and destination names, and in the driver. Its strip
    // labels have AES and SPDIF the other way round, and in quad speed those of
    // double speed for playbacks and outputs, wrong from the third ADAT channel on.
    const Ports in = { { "an", "AN ", 2 }, stereo("aes", "AES"), stereo("spdif", "SPDIF"),
                       { "adat", "ADAT ", adat }, { "aeb", "AEB ", 4 } };
    Ports out = in;
    out.insert(out.end() - 1, stereo("phones", "PH"));
    const auto tables = [&](Map inMap, Map outMap, Map dest) {
        return Tables{ in, out, out, inMap, outMap, dest, 64 };
    };
    if (driver == CardDriver::SndHdspe && speed == Speed::Double)
        return tables(kSndHdspeAioInDs, kSndHdspeAioOutDs, kSndHdspeDestAioDs);
    if (driver == CardDriver::SndHdspe && speed == Speed::Quad)
        return tables(kSndHdspeAioInQs, kSndHdspeAioOutQs, kDestAioQs);
    switch (speed) {
    case Speed::Single: return tables(kAioInSs, kAioOutSs, kDestAioSs);
    case Speed::Double: return tables(kAioInDs, kAioOutDs, kDestAioDs);
    case Speed::Quad: break;
    }
    return tables(kAioInQs, kAioOutQs, kDestAioQs);
}

std::optional<Tables> tablesFor(CardType type, Speed speed, Expansion exp, CardDriver driver)
{
    switch (type) {
    case CardType::Multiface: return multiface(speed);
    case CardType::Digiface: return digiface(speed);
    case CardType::Rpm: return rpm(speed);
    case CardType::H9652: return h9652(speed);
    case CardType::H9632: return h9632(speed, exp);
    case CardType::Madi: return madi(speed);
    case CardType::Aes: return aes();
    case CardType::RayDat: return raydat(speed);
    case CardType::Aio: return aio(speed, driver);
    }
    return std::nullopt;
}

// Labels the strips of one row; hw and meter are taken by strip position.
std::vector<Channel> row(const Ports &ports, Map hw, Map meter)
{
    std::vector<Channel> channels;
    for (const Port &port : ports) {
        for (int n = 0; n < port.count; ++n) {
            const size_t at = channels.size();
            std::string name = port.name;
            if (port.style == Port::Numbered)
                name += std::to_string(n + 1);
            else if (port.style == Port::Stereo)
                name += n == 0 ? " L" : " R";
            channels.push_back({ hw[at], meter[at],
                                 std::string(port.id) + '.' + std::to_string(n + 1),
                                 std::move(name) });
        }
    }
    return channels;
}

} // namespace

const std::vector<Channel> &Layout::channels(Row row) const
{
    return row == Row::Input ? inputs : row == Row::Playback ? playbacks : outputs;
}

std::optional<Layout> layoutFor(CardType type, Speed speed, Expansion exp, CardDriver driver)
{
    const std::optional<Tables> t = tablesFor(type, speed, exp, driver);
    if (!t)
        return std::nullopt;

    size_t outputs = 0;
    for (const Port &port : t->outputPorts)
        outputs += port.count;

    Layout layout;
    layout.playbackOffset = t->playbackOffset;

    std::vector<int> destinations;
    for (size_t i = 0; i < outputs / 2; ++i) {
        const int left = t->dest[i];
        layout.pairs.push_back({ left, left + 1 });
        destinations.push_back(left);
        destinations.push_back(left + 1);
    }

    const Map inputMeter = t->meter.empty() ? t->inputMap : t->meter;
    const Map playbackMeter = t->meter.empty() ? t->playbackMap : t->meter;

    layout.inputs = row(t->inputPorts, t->inputMap, inputMeter);
    layout.playbacks = row(t->playbackPorts, t->playbackMap, playbackMeter);
    layout.outputs = row(t->outputPorts, destinations, playbackMeter);
    return layout;
}

bool hasCrosspoint(CardType type, int src, int dst)
{
    int channels = 26, phones = 0;
    switch (type) {
    case CardType::H9652: break;
    case CardType::Multiface:
    case CardType::Digiface:
    case CardType::Rpm: phones = 2; break; // on the I/O boxes; destinations only
    case CardType::H9632: channels = 16; break;
    case CardType::Madi:
    case CardType::Aes:
    case CardType::RayDat:
    case CardType::Aio: channels = 64; break;
    }
    return src >= 0 && src < 2 * channels && dst >= 0 && dst < channels + phones;
}

std::optional<CardType> cardTypeFromLongName(std::string_view name)
{
    // Prefixes and order from the original hdspmixer's main().
    static constexpr std::pair<std::string_view, CardType> kPrefixes[] = {
        { "RME Hammerfall DSP + Multiface", CardType::Multiface },
        { "RME Hammerfall DSP + Digiface", CardType::Digiface },
        { "RME Hammerfall DSP + RPM", CardType::Rpm },
        { "RME Hammerfall HDSP 9652", CardType::H9652 },
        { "RME Hammerfall HDSP 9632", CardType::H9632 },
        { "RME MADIface", CardType::Madi },
        { "RME MADI", CardType::Madi },
        { "RME AES32", CardType::Aes },
        { "RME RayDAT", CardType::RayDat },
        { "RME AIO", CardType::Aio },
    };
    for (const auto &[prefix, type] : kPrefixes)
        if (name.starts_with(prefix))
            return type;
    return std::nullopt;
}

} // namespace hdsp
