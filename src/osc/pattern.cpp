// SPDX-License-Identifier: GPL-2.0-or-later
#include "osc/pattern.h"

#include "osc/packet.h"

#include <bitset>

namespace hdsp::osc {
namespace {

// Where in the text one can be after a part of the pattern. The time it takes is
// limited by the lengths, whatever the pattern.
using Places = std::bitset<kMaxAddress + 1>;

template<typename Accepts> Places step(const Places &from, std::string_view text, Accepts accepts)
{
    Places to;
    for (size_t i = 0; i < text.size(); ++i)
        if (from[i] && accepts(text[i]))
            to.set(i + 1);
    return to;
}

// chars is what stands between the brackets.
bool inClass(std::string_view chars, char c)
{
    const bool inverted = chars.starts_with('!');
    if (inverted)
        chars.remove_prefix(1);
    bool found = false;
    for (size_t i = 0; i < chars.size(); ++i) {
        if (i + 2 < chars.size() && chars[i + 1] == '-') {
            found |= chars[i] <= c && c <= chars[i + 2];
            i += 2;
        } else {
            found |= chars[i] == c;
        }
    }
    return found != inverted;
}

// words is what stands between the braces.
Places afterWords(const Places &from, std::string_view text, std::string_view words)
{
    Places after;
    while (true) {
        const size_t comma = words.find(',');
        const std::string_view word = words.substr(0, comma);
        for (size_t i = 0; i + word.size() <= text.size(); ++i)
            if (from[i] && text.substr(i, word.size()) == word)
                after.set(i + word.size());
        if (comma == std::string_view::npos)
            return after;
        words.remove_prefix(comma + 1);
    }
}

bool matchesSegment(std::string_view pattern, std::string_view text)
{
    Places places;
    places.set(0);
    while (!pattern.empty()) {
        const char c = pattern.front();
        size_t length = 1;
        if (c == '*') {
            for (size_t i = 1; i <= text.size(); ++i)
                if (places[i - 1])
                    places.set(i);
        } else if (c == '?') {
            places = step(places, text, [](char) { return true; });
        } else if (c == '[' || c == '{') {
            const size_t end = pattern.find(c == '[' ? ']' : '}');
            if (end == std::string_view::npos || end == 1)
                return false;
            length = end + 1;
            const std::string_view inside = pattern.substr(1, end - 1);
            places = c == '{' ? afterWords(places, text, inside)
                              : step(places, text, [&](char t) { return inClass(inside, t); });
        } else if (c == ']' || c == '}') {
            return false;
        } else {
            places = step(places, text, [c](char t) { return t == c; });
        }
        if (places.none())
            return false;
        pattern.remove_prefix(length);
    }
    return places[text.size()];
}

// Removes and returns the text up to the next '/', which goes too.
std::string_view takeSegment(std::string_view &rest)
{
    const size_t slash = rest.find('/');
    const std::string_view segment = rest.substr(0, slash);
    rest = slash == std::string_view::npos ? std::string_view() : rest.substr(slash + 1);
    return segment;
}

bool matchesPath(std::string_view pattern, std::string_view address, bool parentsToo)
{
    if (!pattern.starts_with('/') || !address.starts_with('/') || pattern.ends_with('/')
        || address.ends_with('/') || pattern.size() > kMaxAddress || address.size() > kMaxAddress)
        return false;
    pattern.remove_prefix(1);
    address.remove_prefix(1);
    while (!pattern.empty() && !address.empty())
        if (!matchesSegment(takeSegment(pattern), takeSegment(address)))
            return false;
    return pattern.empty() && (parentsToo || address.empty());
}

} // namespace

bool isPattern(std::string_view text)
{
    return text.find_first_of("?*[]{}") != std::string_view::npos;
}

bool matches(std::string_view pattern, std::string_view address)
{
    return matchesPath(pattern, address, false);
}

bool covers(std::string_view pattern, std::string_view address)
{
    if (address.empty() || pattern == "/")
        return !address.empty();
    if (!isPattern(pattern)) // the common case, and there may be many addresses
        return pattern.size() > 1 && address.starts_with(pattern)
            && (address.size() == pattern.size() || address[pattern.size()] == '/');
    return matchesPath(pattern, address, true);
}

} // namespace hdsp::osc
