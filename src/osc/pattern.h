// SPDX-License-Identifier: GPL-2.0-or-later
// Address patterns of OSC: ? * [a-z] [!a] {one,two}. None of them crosses a '/'.
#pragma once

#include <string_view>

namespace hdsp::osc {

bool isPattern(std::string_view);
// A bad pattern, or one longer than an address may be, matches nothing.
bool matches(std::string_view pattern, std::string_view address);
// Whether it matches the address or any parent of it. "/" covers all.
bool covers(std::string_view pattern, std::string_view address);

} // namespace hdsp::osc
