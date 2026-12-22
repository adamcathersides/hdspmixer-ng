// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/gain.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace hdsp {
namespace {

// Steepness of the fader curve, as in the original hdspmixer.
constexpr double kCurve = 3.0;
constexpr double kHwUnity = 32768.0;
constexpr double kHwMax = 65535.0;

// Clamps to 0..1; NaN gives 0 so bad input can never raise a level.
double unit(double x)
{
    return x > 0.0 ? std::min(x, 1.0) : 0.0;
}

} // namespace

double posToOutput(double pos)
{
    return std::expm1(kCurve * unit(pos)) / std::expm1(kCurve);
}

double outputToPos(double level)
{
    return std::log1p(unit(level) * std::expm1(kCurve)) / kCurve;
}

double posToLevel(double pos)
{
    return kMaxLevel * posToOutput(pos);
}

double levelToPos(double level)
{
    return outputToPos(level / kMaxLevel);
}

double levelToDb(double level)
{
    if (!(level > 0.0))
        return -std::numeric_limits<double>::infinity();
    return 20.0 * std::log10(level);
}

double dbToLevel(double db)
{
    return std::pow(10.0, db / 20.0);
}

int crosspoint(double level, double output, double side)
{
    if (!(level > 0.0 && output > 0.0 && side > 0.0))
        return 0;
    const double value = level * output * side * kHwUnity;
    if (!std::isfinite(value))
        return 0;
    return static_cast<int>(std::lround(std::min(value, kHwMax)));
}

} // namespace hdsp
