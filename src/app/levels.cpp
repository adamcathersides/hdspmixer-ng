// SPDX-License-Identifier: GPL-2.0-or-later
#include "app/levels.h"

#include "core/gain.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace hdsp {
namespace {

constexpr double kLowestStepDb = -60.0;

} // namespace

double Levels::fromPosition(double position, double maxLevel)
{
    return maxLevel * posToOutput(position);
}

double Levels::toPosition(double level, double maxLevel)
{
    return outputToPos(level / maxLevel);
}

double Levels::step(double position, double db, double maxLevel)
{
    const double level = fromPosition(position, maxLevel);
    if (!(level > 0.0) && db <= 0.0)
        return 0.0;
    const double target = (level > 0.0 ? levelToDb(level) : kLowestStepDb) + db;
    // The margin is for rounding: ten steps of 0.1 must be one of 1.
    if (db < 0.0 && target < kLowestStepDb - 1e-6)
        return 0.0;
    return toPosition(dbToLevel(target), maxLevel);
}

QString Levels::text(double level)
{
    const double db = levelToDb(level);
    if (!std::isfinite(db))
        return QStringLiteral("off");
    const double tenths = std::round(db * 10.0);
    if (tenths == 0.0)
        return QStringLiteral("0.0"); // never "-0.0"
    return (tenths > 0 ? QStringLiteral("+") : QString()) + QString::number(tenths / 10.0, 'f', 1);
}

double Levels::parse(const QString &text, double maxLevel)
{
    QString s = text.trimmed().toLower();
    s.replace(QChar(0x2212), u'-').replace(u',', u'.'); // a real minus sign
    if (s.endsWith(QLatin1String("db")))
        s = s.chopped(2).trimmed();
    if (s == QLatin1String("off") || s == QLatin1String("-inf") || s == QStringLiteral("-\u221e"))
        return 0.0;
    bool ok = false;
    const double db = s.toDouble(&ok);
    if (!ok || !std::isfinite(db))
        return std::numeric_limits<double>::quiet_NaN();
    return std::min(dbToLevel(db), maxLevel);
}

} // namespace hdsp
