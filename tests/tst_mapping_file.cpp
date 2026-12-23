// SPDX-License-Identifier: GPL-2.0-or-later
#include "service/mapping_file.h"

#include <QtTest>

using namespace hdsp;

class TestMappingFile : public QObject {
    Q_OBJECT
};

QTEST_GUILESS_MAIN(TestMappingFile)
#include "tst_mapping_file.moc"
