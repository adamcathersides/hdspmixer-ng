// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/control_value.h"

#include "core/gain.h"

#include <algorithm>
#include <cmath>

namespace hdsp {

ControlShape shapeOf(Kind kind)
{
    switch (kind) {
    case Kind::SendLevel:
    case Kind::OutputLevel:
    case Kind::DimLevel:
    case Kind::TalkbackLevel: return ControlShape::Level;
    case Kind::SendPan: return ControlShape::Pan;
    case Kind::Talkback: return ControlShape::Hold;
    case Kind::Mute:
    case Kind::Solo:
    case Kind::Link:
    case Kind::MuteMaster:
    case Kind::SoloMaster:
    case Kind::Dim:
    case Kind::Mono:
    case Kind::SpeakerB:
    case Kind::FaderGroup:
    case Kind::MuteGroup:
    case Kind::SoloGroup: break;
    }
    return ControlShape::Switch;
}

ControlShape shapeOf(const Target &target)
{
    const ParamId *id = std::get_if<ParamId>(&target);
    return id ? shapeOf(id->kind) : ControlShape::Press;
}

double positionOf(const ParamId &id, double value)
{
    if (shapeOf(id.kind) != ControlShape::Level)
        return value;
    return id.kind == Kind::SendLevel ? levelToPos(value) : outputToPos(value);
}

double valueAt(const ParamId &id, double position)
{
    if (!(position > 0.0))
        return 0.0;
    position = std::min(position, 1.0);
    switch (shapeOf(id.kind)) {
    case ControlShape::Level: {
        const double level =
            id.kind == Kind::SendLevel ? posToLevel(position) : posToOutput(position);
        return std::abs(level - 1.0) < kSameGain ? 1.0 : level;
    }
    case ControlShape::Pan: return position;
    case ControlShape::Switch:
    case ControlShape::Hold:
    case ControlShape::Press: break;
    }
    return position >= 0.5 ? 1.0 : 0.0;
}

double midiPosition(const ParamId &id, int value, int steps)
{
    if (steps <= 0)
        return 0.0;
    value = std::clamp(value, 0, steps);
    const double position = double(value) / steps;
    if (id.kind == Kind::SendPan) {
        const int middle = (steps + 1) / 2;
        return value <= middle ? 0.5 * value / middle
                               : 0.5 + 0.5 * (value - middle) / (steps - middle);
    }
    if (id.kind == Kind::SendLevel && steps <= 127) {
        const double unity = levelToPos(1.0);
        if (std::abs(position - unity) <= 0.5 / steps)
            return unity;
    }
    return position;
}

} // namespace hdsp
