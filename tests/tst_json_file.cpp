// SPDX-License-Identifier: GPL-2.0-or-later
#include "service/json_file.h"

#include <QDir>
#include <QFile>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QtTest>

#include <unistd.h>

using namespace hdsp;

namespace {

QByteArray read(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

void write(const QString &path, const QByteArray &data)
{
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(data), data.size());
}

bool isGood(const QJsonObject &object)
{
    return object["on"].isBool();
}

struct Rig {
    QTemporaryDir dir;
    QString path = dir.filePath("a.json");
    JsonFile open() const { return JsonFile(path, 1, isGood); }
    QStringList files() const { return QDir(dir.path()).entryList(QDir::Files, QDir::Name); }
};

} // namespace

class TestJsonFile : public QObject {
    Q_OBJECT
private slots:
    void roundTrip()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("new/folder/a.json");
        QString warning;
        QVERIFY(!JsonFile(path, 1, isGood).load(&warning));
        QCOMPARE(warning, QString());
        QVERIFY(JsonFile(path, 1, isGood).save({ { "on", true } }));
        const auto loaded = JsonFile(path, 1, isGood).load(&warning);
        QVERIFY(loaded);
        QCOMPARE(*loaded, (QJsonObject{ { "on", true }, { "version", 1 } }));
        QCOMPARE(warning, QString());
    }

    void badFilesAreKept_data()
    {
        QTest::addColumn<QByteArray>("data");
        QTest::newRow("empty") << QByteArray();
        QTest::newRow("cut") << QByteArray("{\"version\":1,\"on\":tr");
        QTest::newRow("array") << QByteArray("[1]");
        QTest::newRow("no version") << QByteArray("{\"on\":true}");
        QTest::newRow("later version") << QByteArray("{\"version\":2,\"on\":true}");
        QTest::newRow("version is text") << QByteArray("{\"version\":\"1\",\"on\":true}");
        QTest::newRow("not good") << QByteArray("{\"version\":1,\"on\":1}");
    }
    void badFilesAreKept()
    {
        QFETCH(QByteArray, data);
        Rig rig;
        for (const char *name : { "a.json.bad", "a.json.bad.2" }) { // the second beside the first
            write(rig.path, data);
            QString warning;
            JsonFile file = rig.open();
            QVERIFY(!file.load(&warning));
            QVERIFY2(warning.contains("renamed to " + rig.dir.filePath(name)), qPrintable(warning));
            QVERIFY(file.save({ { "on", true } }));
            QVERIFY(QFile::exists(rig.dir.filePath(name)));
            QCOMPARE(read(rig.dir.filePath(name)), data);
        }
        QCOMPARE(rig.files(), (QStringList{ "a.json", "a.json.bad", "a.json.bad.2" }));
        QVERIFY(rig.open().load(nullptr));
    }

    void savingWithoutLoadingLosesNothing()
    {
        Rig rig;
        write(rig.path, "precious");
        QVERIFY(rig.open().save({ { "on", true } }));
        QCOMPARE(read(rig.path + ".bad"), QByteArray("precious"));
    }

    void badFileThatCannotBeRenamed()
    {
        if (::geteuid() == 0)
            QSKIP("Root can write anywhere.");
        Rig rig;
        write(rig.path, "precious");
        const auto setWritable = [&](bool on) {
            QVERIFY(QFile::setPermissions(rig.dir.path(), on ? QFile::Permissions(0x7700)
                                                             : QFile::Permissions(0x5500)));
        };
        const auto restore = qScopeGuard([&] { setWritable(true); });
        setWritable(false);
        JsonFile file = rig.open();
        QString warning;
        QVERIFY(!file.load(&warning));
        QVERIFY2(warning.contains("Nothing is saved"), qPrintable(warning));
        QVERIFY(!file.save({ { "on", true } }));
        QCOMPARE(read(rig.path), QByteArray("precious"));
        setWritable(true);
        QVERIFY(file.save({ { "on", true } }));
        QCOMPARE(read(rig.path + ".bad"), QByteArray("precious"));
        QVERIFY(rig.open().load(nullptr));
    }

    void failedSaveKeepsTheOldFile()
    {
        if (::geteuid() == 0)
            QSKIP("Root can write anywhere.");
        Rig rig;
        JsonFile file = rig.open();
        QVERIFY(file.save({ { "on", true } }));
        const QByteArray before = read(rig.path);
        QVERIFY(QFile::setPermissions(rig.dir.path(), QFile::Permissions(0x5500)));
        const auto restore = qScopeGuard(
            [&] { QFile::setPermissions(rig.dir.path(), QFile::Permissions(0x7700)); });
        QVERIFY(!file.save({ { "on", false } }));
        QCOMPARE(read(rig.path), before);
    }
};

QTEST_GUILESS_MAIN(TestJsonFile)
#include "tst_json_file.moc"
