// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/gain.h"
#include "osc/address.h"
#include "osc/pattern.h"

#include <QtTest>

#include <cmath>
#include <limits>
#include <set>

using namespace hdsp;
using namespace hdsp::osc;

namespace {

const Address kSend{ { Kind::SendLevel, Row::Input, 2, 1 }, Unit::Position };
const Address kSendDb{ kSend.id, Unit::Db };
const Address kOutput{ { Kind::OutputLevel, Row::Output, 0 }, Unit::Position };
const Address kOutputDb{ kOutput.id, Unit::Db };
const Address kPan{ { Kind::SendPan, Row::Input, 2, 1 }, Unit::Pan };
const Address kMute{ { Kind::Mute, Row::Input, 2 }, Unit::Switch };
constexpr double kInfinity = std::numeric_limits<double>::infinity();

// "/input/<n>/mute" as "/input/*/mute"
std::string asPattern(std::string_view address)
{
    std::string pattern;
    bool inside = false;
    for (char c : address) {
        if (c == '<')
            pattern += '*';
        inside = c == '<' || (inside && c != '>');
        if (!inside && c != '>')
            pattern += c;
    }
    return pattern;
}

} // namespace

class TstOscAddress : public QObject {
    Q_OBJECT
private slots:
    void everyControlHasAnAddress()
    {
        std::set<const Entry *> used;
        for (const Change &control : Mixer(*layoutFor(CardType::H9652, Speed::Single)).all()) {
            int entries = 0;
            for (const Entry &entry : table()) {
                const Address target{ control.id, entry.unit };
                if (entry.kind != control.id.kind || !matches(asPattern(entry.address), addressOf(target)))
                    continue;
                QVERIFY(parseAddress(addressOf(target), {}) == target);
                used.insert(&entry);
                ++entries;
            }
            QVERIFY2(entries > 0, toPath(control.id).c_str());
        }
        QCOMPARE(used.size(), table().size());
    }

    void addresses()
    {
        const Roles roles{ .main = 1 };
        QVERIFY(parseAddress("/input/3/send/main/level", roles) == kSend);
        QVERIFY(parseAddress("/input/3/send/main/level/db", roles) == kSendDb);
        for (const char *wrong : { "/input/3/send/phones1/level", "/input/3/send/speakerB/level", "/input/3/mute/db",
                                   "/input/3/send/2/pan/db", "/input/0/mute", "/db", "", "/input/3/send/", "/send/main" })
            QVERIFY2(!parseAddress(wrong, roles), wrong);
        QVERIFY(!parseAddress("/input/3/send/main/level", {}));
    }

    void values()
    {
        QVERIFY(std::abs(levelToDb(*toValue(kSend, 0.785f))) < 0.05);
        QCOMPARE(toValue(kSend, 1), std::optional(kMaxLevel));
        QCOMPARE(toValue(kOutput, 1.0f), std::optional(1.0));
        QCOMPARE(toValue(kSend, 1.0005f), std::optional(kMaxLevel)); // rounding
        QCOMPARE(toValue(kSendDb, 6.04), std::optional(kMaxLevel));
        for (double off : { -144.0, -200.0, -kInfinity })
            QCOMPARE(toValue(kSendDb, off), std::optional(0.0));
        QVERIFY(toArgument(kSendDb, 0.0) == Argument(-144.0f));
        QVERIFY(toArgument(kSendDb, 1.0) == Argument(0.0f));
        QVERIFY(toArgument(kMute, 1.0) == Argument(1));
        QCOMPARE(toValue(kMute, true), std::optional(1.0));
        QCOMPARE(toValue(kMute, 0.4f), std::optional(0.0));
        for (const Address &target : { kSend, kSendDb, kOutput, kOutputDb, kPan })
            QVERIFY(std::abs(*toValue(target, toArgument(target, 0.3)) - 0.3) < 1e-6);
    }

    void loudness()
    {
        for (const Address &target : { kSend, kOutput, kPan })
            for (double wrong : { 1.01, 100.0, 127.0, -1.0, kInfinity, -kInfinity, std::nan("") })
                QVERIFY2(!toValue(target, wrong), qPrintable(QString::number(wrong)));
        for (double wrong : { 6.2, 100.0, kInfinity, std::nan("") })
            QVERIFY(!toValue(kSendDb, wrong));
        QVERIFY(!toValue(kOutputDb, 0.1));
        for (const Address &target : { kSend, kSendDb, kMute }) {
            QVERIFY(!toValue(target, std::string("1")));
            QVERIFY(!toValue(target, Nil{}));
        }
        QVERIFY(!toValue(kSend, true));
    }
};

QTEST_APPLESS_MAIN(TstOscAddress)
#include "tst_osc_address.moc"
