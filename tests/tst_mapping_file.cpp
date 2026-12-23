// SPDX-License-Identifier: GPL-2.0-or-later
#include "service/mapping_file.h"

#include "card/sim_card.h"
#include "fake_ports.h"
#include "service/service.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QtTest>

using namespace hdsp;

namespace {

QByteArray read(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

const MidiSetup kSetup{
    { { 1, { "Knob box: MIDI 1", SourceType::Cc, 0, 7 }, "/input/adat1.3/send/adat2.7/level" },
      { 2, { "Knob box: MIDI 1", SourceType::Cc14, 15, 31 }, "/output/adat1.1/level",
        { Pickup::Jump, Encoder::SignBitReversed, ButtonMode::Follow } },
      { 3, { "Pads", SourceType::Note, 9, 127 }, "/snapshot/1/recall" },
      { 4, { "Pads", SourceType::PitchBend, 3, 0 }, "/from/a/later/version" } },
    { "Pads" },
};

} // namespace

class TestMappingFile : public QObject {
    Q_OBJECT
private slots:
    void roundTrip()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("new/card.midi.json");
        QString warning;
        QCOMPARE(MappingFile(path).load(&warning), MidiSetup{});
        MidiSetup setup = kSetup;
        setup.mappings[0].id = 17; // ids are only for one run
        QVERIFY(MappingFile(path).save(setup));
        QCOMPARE(MappingFile(path).load(&warning), kSetup);
        QCOMPARE(warning, QString());
        const QJsonArray saved = QJsonDocument::fromJson(read(path))["mappings"].toArray();
        QCOMPARE(saved[0].toObject().keys(),
                 (QStringList{ "channel", "device", "number", "target", "type" }));
    }

    void badFilesAreNeverOverwritten_data()
    {
        QTest::addColumn<QByteArray>("data");
        const auto withMapping = [](const QByteArray &rest) {
            return QByteArray("{\"version\":1,\"mappings\":[{\"device\":\"a\",\"target\":\"/undo\",")
                + rest + "}]}";
        };
        QTest::newRow("cut") << QByteArray("{\"version\":1,\"mappings\":[{");
        QTest::newRow("newer") << QByteArray("{\"version\":2,\"mappings\":[]}");
        QTest::newRow("mappings") << QByteArray("{\"version\":1,\"mappings\":{}}");
        QTest::newRow("mapping") << QByteArray("{\"version\":1,\"mappings\":[7]}");
        QTest::newRow("silent") << QByteArray("{\"version\":1,\"silentDevices\":[7]}");
        QTest::newRow("word") << withMapping("\"type\":\"sysex\",\"channel\":1,\"number\":1");
        QTest::newRow("channel") << withMapping("\"type\":\"cc\",\"channel\":17,\"number\":1");
        QTest::newRow("option") << withMapping(
            "\"type\":\"cc\",\"channel\":1,\"number\":1,\"pickup\":\"later\"");
        QByteArray longName = withMapping("\"type\":\"cc\",\"channel\":1,\"number\":1");
        longName.replace("\"a\"", '"' + QByteArray(257, 'a') + '"');
        QTest::newRow("name") << longName;
        QJsonArray many;
        for (int i = 0; i <= kMaxMappings; ++i)
            many.append(toJson(kSetup.mappings[0]));
        QTest::newRow("too many") << QJsonDocument(
            QJsonObject{ { "version", 1 }, { "mappings", many } }).toJson();
    }
    void badFilesAreNeverOverwritten()
    {
        QFETCH(QByteArray, data);
        QTemporaryDir dir;
        const QString path = dir.filePath("card.midi.json");
        for (const char *kept : { ".bad", ".bad.2" }) {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly) && file.write(data) == data.size());
            file.close();
            QString warning;
            MappingFile mappings(path);
            QCOMPARE(mappings.load(&warning), MidiSetup{});
            QVERIFY(!warning.isEmpty());
            QVERIFY(mappings.save(kSetup));
            QCOMPARE(read(path + kept), data);
        }
        QCOMPARE(read(path + ".bad"), data);
        QCOMPARE(MappingFile(path).load(nullptr), kSetup);
    }

    void whatCouldNotBeLoadedIsNotSaved()
    {
        QTemporaryDir dir;
        MappingFile file(dir.filePath("card.midi.json"));
        QVERIFY(file.save(kSetup));
        MidiSetup tooMany;
        tooMany.mappings.assign(size_t(kMaxMappings) + 1, kSetup.mappings[0]);
        QVERIFY(!file.save(tooMany));
        QCOMPARE(file.load(nullptr), kSetup);
    }

    void serviceReadsTheFileBesideTheMix()
    {
        QTemporaryDir dir;
        QString path = Store(dir.path()).path(SimCard().identity());
        path.replace(".json", ".midi.json");
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly) && file.write("damaged") == 7);
        file.close();
        Service service([](QString *) { return std::make_unique<SimCard>(); }, dir.path(),
                        [] { return false; }, 2000, std::make_unique<FakePorts>());
        QSignalSpy opened(&service, &Service::cardOpened);
        service.start();
        QCOMPARE(opened.size(), 1);
        QCOMPARE(read(path + ".bad"), QByteArray("damaged"));
    }
};

QTEST_GUILESS_MAIN(TestMappingFile)
#include "tst_mapping_file.moc"
