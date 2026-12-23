// SPDX-License-Identifier: GPL-2.0-or-later
#include "midi/ports.h"

#include <chrono>

namespace hdsp {

qint64 steadyMs()
{
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

} // namespace hdsp
