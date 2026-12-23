// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/mixer.h"
#include "service/control_key.h"

#include <QtTest>

#include <set>
#include <vector>

using namespace hdsp;

namespace {

const Layout kSingle = *layoutFor(CardType::H9652, Speed::Single);
const Layout kDouble = *layoutFor(CardType::H9652, Speed::Double);

const std::vector<Channel> &row(const Layout &layout, Row row)
{
    return row == Row::Input ? layout.inputs : row == Row::Playback ? layout.playbacks : layout.outputs;
}

// Every control once; a link belongs to two strips.
std::vector<ParamId> controls(const Layout &layout)
{
    std::vector<ParamId> ids;
    for (const Change &control : Mixer(layout).all())
        if (control.id.kind != Kind::Link || control.id.ch % 2 == 0)
            ids.push_back(control.id);
    return ids;
}

} // namespace

class TestControlKey : public QObject {
    Q_OBJECT
private slots:
    void everyControlAndBack()
    {
        for (const Layout *layout : { &kSingle, &kDouble }) {
            std::set<QString> keys;
            for (const ParamId &id : controls(*layout)) {
                const QString key = controlKey(*layout, id);
                QVERIFY(!key.isEmpty());
                QVERIFY(keys.insert(key).second);
                QVERIFY(controlFor(*layout, key) == Target(id));
            }
        }
        QCOMPARE(controlKey(kSingle, *fromPath("/input/3/send/6/level")),
                 QString("/input/adat1.3/send/adat2.3/level"));
        QCOMPARE(controlKey(kSingle, *fromPath("/input/4/link")), QString("/input/adat1.3/link"));
        QCOMPARE(controlKey(kSingle, Action{ Action::RecallSnapshot, 2 }), QString("/snapshot/3/recall"));
    }

    // The same number is another channel there.
    void neverAnotherChannelAtAnotherRate()
    {
        int kept = 0, lost = 0;
        for (const ParamId &here : controls(kSingle)) {
            const auto there = controlFor(kDouble, controlKey(kSingle, here));
            if (!there) {
                ++lost;
                continue;
            }
            ++kept;
            const ParamId id = std::get<ParamId>(*there);
            QVERIFY(id.kind == here.kind && id.row == here.row);
            if (!isStripControl(id.kind))
                continue;
            QCOMPARE(row(kDouble, id.row)[size_t(id.ch)].id,
                     row(kSingle, id.row)[size_t(here.ch)].id);
            QCOMPARE(kDouble.outputs[size_t(2 * id.pair)].id,
                     kSingle.outputs[size_t(2 * here.pair)].id);
        }
        QVERIFY(kept > 0 && lost > 0);
    }

    void notInThisLayout()
    {
        for (const char *bad : { "", "/", "/input/3/mute", "/input/adat1.9/mute", "/input/adat1.4/link",
                                 "/input/adat1.1/send/adat1.2/level", "/input/adat1.1/send/1/level",
                                 "/input/adat1.1/send/nothing/level", "/output/adat1.1/mute",
                                 "/input//mute", "/input/adat1.1/mute/", "/bus/adat1.1/mute" })
            QVERIFY2(!controlFor(kSingle, bad), bad);
        QCOMPARE(controlKey(kSingle, ParamId{ Kind::Mute, Row::Input, 26 }), QString());
        QCOMPARE(controlKey(kSingle, ParamId{ Kind::SendLevel, Row::Input, 0, 13 }), QString());
        QCOMPARE(controlKey(Layout{}, ParamId{ Kind::Mute, Row::Input, 0 }), QString());
    }
};

QTEST_APPLESS_MAIN(TestControlKey)
#include "tst_control_key.moc"
