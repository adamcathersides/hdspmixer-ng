// SPDX-License-Identifier: GPL-2.0-or-later
#include "osc/packet.h"
#include "osc/pattern.h"

#include <QElapsedTimer>
#include <QtTest>

#include <cmath>
#include <initializer_list>
#include <random>
#include <string>

using namespace hdsp::osc;

namespace {

using Bytes = std::vector<std::byte>;

Bytes bytes(const std::string &text)
{
    Bytes out;
    for (char c : text)
        out.push_back(std::byte(c));
    return out;
}

// A literal, with the zeros in it
template<size_t N> std::string raw(const char (&text)[N])
{
    return std::string(text, N - 1);
}

std::string size(uint32_t n)
{
    return { char(n >> 24), char(n >> 16), char(n >> 8), char(n) };
}

const std::string kHead = raw("#bundle\0\0\0\0\0\0\0\0\1");
const std::string kSmall = raw("/a\0\0,\0\0\0");

std::string bundle(std::initializer_list<std::string> elements)
{
    std::string out = kHead;
    for (const std::string &element : elements)
        out += size(uint32_t(element.size())) + element;
    return out;
}

} // namespace

class TstOsc : public QObject {
    Q_OBJECT
private slots:
    void bytesByHand()
    {
        const Bytes half = bytes(raw("/a\0\0,f\0\0\x3f\0\0\0"));
        const Message message{ "/a", { 0.5f } };
        QVERIFY(decode(half) == std::vector{ message });
        QVERIFY(encode(std::vector{ message }) == std::vector<Bytes>{ half });
        QVERIFY(decode(bytes(raw("/a\0\0"))) == (std::vector{ Message{ "/a", {} } })); // no tags
        // Padding that is not 0, and types that are read over
        QVERIFY(decode(bytes(raw("/a\0x,i\0y\0\0\0\2"))) == (std::vector{ Message{ "/a", { 2 } } }));
        QVERIFY(decode(bytes(raw("/a\0\0,bti\0\0\0\0\0\0\0\1x\0\0\0") + "12345678" + size(7)))
                == (std::vector{ Message{ "/a", { Nil{}, Nil{}, 7 } } }));
    }

    void roundTrip()
    {
        const std::vector<Message> all{
            { "/x", { -5, int64_t(-5000000000), 1.5f, -2.25, true, false, std::string("four"),
                      std::string(), Nil{} } },
            { "/longer/address", {} } };
        const auto packets = encode(all);
        QCOMPARE(packets.size(), size_t(1));
        QVERIFY(decode(packets[0]) == all);

        std::vector<Message> many;
        for (int i = 0; i < 1000; ++i)
            many.push_back({ "/input/3/send/" + std::to_string(i), { float(i) } });
        std::vector<Message> back;
        for (const Bytes &packet : encode(many)) {
            QVERIFY(packet.size() <= kMaxSent);
            const auto some = decode(packet);
            QVERIFY(some);
            back.insert(back.end(), some->begin(), some->end());
        }
        QVERIFY(back == many);
        QVERIFY(encode(std::vector{ Message{ "/a", { std::string(2000, 'x') } } }).empty());
    }

    void malformed_data()
    {
        QTest::addColumn<std::string>("packet");
        const auto row = [](const char *name, const std::string &packet) { QTest::newRow(name) << packet; };
        row("empty", "");
        row("3 bytes", raw("/a\0"));
        row("no slash", raw("abc\0,\0\0\0"));
        row("no end", "/abc");
        row("control character", raw("/\n\0\0"));
        row("long address", "/" + std::string(130, 'a') + raw("\0"));
        row("text past the end", raw("/a\0\0,s\0\0abcd"));
        row("tags past the end", raw("/a\0\0,fff"));
        row("too few floats", raw("/a\0\0,fffff\0\0\0\0\0\0"));
        row("bytes left over", raw("/a\0\0,i\0\0\0\0\0\1\0\0\0\2"));
        row("array", raw("/a\0\0,[i]\0\0\0\0\0\0\0\1"));
        row("blob of -1", raw("/a\0\0,b\0\0\xff\xff\xff\xff"));
        row("blob past the end", raw("/a\0\0,b\0\0\0\0\0\x09") + "12345678");
        row("no time tag", raw("#bundle\0"));
        row("half a time tag", raw("#bundle\0\0\0\0\0"));
        row("other bundle", raw("#bundlx\0\0\0\0\0\0\0\0\1"));
        for (uint32_t n : { 0u, 3u, 0xfffffffcu, 0x7fffffffu })
            row(qPrintable(QStringLiteral("element of %1").arg(n)), kHead + size(n) + kSmall);
        row("one bad of two", bundle({ kSmall, raw("abc\0") }));
        std::string deep = kSmall;
        for (int i = 0; i < kMaxDepth + 1; ++i)
            deep = bundle({ deep });
        row("too deep", deep);
        std::string many = kHead;
        for (size_t i = 0; i < kMaxMessages + 1; ++i)
            many += size(8) + kSmall;
        row("too many", many);
        std::string big = raw("/a\0\0");
        big.resize(kMaxPacket + 4);
        row("too big", big);
    }
    void malformed()
    {
        QFETCH(std::string, packet);
        QVERIFY(!decode(bytes(packet)));
    }

    void limitsThatAreFine()
    {
        std::string deep = kSmall;
        for (int i = 0; i < kMaxDepth; ++i)
            deep = bundle({ deep });
        QVERIFY(decode(bytes(deep)));
        std::string many = kHead;
        for (size_t i = 0; i < kMaxMessages; ++i)
            many += size(8) + kSmall;
        QCOMPARE(decode(bytes(many))->size(), kMaxMessages);
    }

    // Of interest with -fsanitize=address,undefined.
    void damaged()
    {
        const Bytes good = bytes(bundle(
            { raw("/a\0\0,sfb\0\0\0\0abc\0\x3f\0\0\0\0\0\0\2xy\0\0"),
              bundle({ kSmall, raw("/b\0\0,hdT\0\0\0\0") + std::string(16, '\1') }) }));
        QCOMPARE(decode(good)->size(), size_t(3));
        for (size_t n = 0; n < good.size(); ++n)
            decode(Bytes(good.begin(), good.begin() + long(n))); // a copy, to notice reads behind it
        std::mt19937 random(1);
        for (int i = 0; i < 200000; ++i) {
            Bytes bad = good;
            for (unsigned changes = 1 + random() % 8; changes > 0; --changes)
                bad[random() % bad.size()] = std::byte(random());
            if (const auto messages = decode(bad))
                QVERIFY(messages->size() < 16);
        }
    }

    void numbers()
    {
        QCOMPARE(number(Argument(int64_t(3))), std::optional(3.0));
        QCOMPARE(number(Argument(true)), std::optional(1.0));
        QVERIFY(!number(Argument(std::nanf(""))));
        QVERIFY(!number(Argument(std::string("1"))));
        QVERIFY(!number(Argument(Nil{})));
    }

    void patterns()
    {
        QVERIFY(matches("/input/*/mute", "/input/3/mute"));
        QVERIFY(!matches("/input/*/mute", "/input/3/send/1/mute"));
        QVERIFY(!matches("/input/*", "/input/3/mute"));
        QVERIFY(matches("/input/[1-3]/mute", "/input/3/mute"));
        QVERIFY(!matches("/input/[!1-3]/mute", "/input/3/mute"));
        QVERIFY(matches("/input/1?/mute", "/input/12/mute"));
        QVERIFY(!matches("/input/1?/mute", "/input/1/mute"));
        QVERIFY(matches("/{input,playback}/1/solo", "/playback/1/solo"));
        QVERIFY(!matches("/{input,playback}/1/solo", "/output/1/solo"));
        QVERIFY(matches("/{a,ab}c", "/abc"));
        QVERIFY(matches("/*b*d", "/abcbd"));
        for (const char *bad : { "/[", "/{a", "/[]", "/a]", "/{a/b}", "", "a", "/" })
            QVERIFY2(!matches(bad, "/a"), bad);
        QVERIFY(!matches("/" + std::string(200, '*'), "/a"));

        const std::string text = "/" + std::string(120, 'a');
        QElapsedTimer timer;
        timer.start();
        QVERIFY(!matches("/*a*a*a*a*a*a*a*b", text));
        QVERIFY(timer.elapsed() < 5);
    }

    void parents()
    {
        QVERIFY(covers("/", "/input/3/mute"));
        QVERIFY(covers("/input/3", "/input/3/mute"));
        QVERIFY(covers("/*/3", "/input/3/send/1/level"));
        QVERIFY(covers("/input/3/mute", "/input/3/mute"));
        QVERIFY(!covers("/input/3", "/input/31/mute"));
        QVERIFY(!covers("/input/3/mute/x", "/input/3/mute"));
        QVERIFY(!covers("", "/input/3/mute"));
    }
};

QTEST_APPLESS_MAIN(TstOsc)
#include "tst_osc.moc"
