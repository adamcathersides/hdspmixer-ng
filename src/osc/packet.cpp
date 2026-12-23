// SPDX-License-Identifier: GPL-2.0-or-later
#include "osc/packet.h"

#include <bit>
#include <cmath>
#include <string_view>
#include <type_traits>

namespace hdsp::osc {
namespace {

using Bytes = std::span<const std::byte>;

constexpr std::string_view kBundle = "#bundle";
constexpr size_t kBundleHeader = 16; // with the time tag

constexpr size_t padded(size_t size)
{
    return (size + 3) & ~size_t(3);
}

// Takes values from the front. Once something is missing it has failed, and gives 0.
class Reader {
public:
    explicit Reader(Bytes bytes) : rest_(bytes) {}

    bool failed() const { return failed_; }
    Bytes rest() const { return rest_; }

    Bytes take(size_t size)
    {
        if (failed_ || size > rest_.size()) {
            failed_ = true;
            return {};
        }
        const Bytes taken = rest_.first(size);
        rest_ = rest_.subspan(size);
        return taken;
    }
    template<typename T> T integer()
    {
        T value = 0;
        for (std::byte b : take(sizeof(T)))
            value = T(value << 8) | T(b);
        return value;
    }
    // Up to its 0; the padding goes too.
    std::string_view text()
    {
        const std::string_view all(reinterpret_cast<const char *>(rest_.data()), rest_.size());
        const size_t end = all.find('\0');
        if (end == std::string_view::npos)
            failed_ = true;
        else
            take(padded(end + 1));
        return failed_ ? std::string_view() : all.substr(0, end);
    }

private:
    Bytes rest_;
    bool failed_ = false;
};

bool readArgument(char tag, Reader &reader, std::vector<Argument> &arguments)
{
    switch (tag) {
    case 'i': arguments.emplace_back(int32_t(reader.integer<uint32_t>())); break;
    case 'h': arguments.emplace_back(int64_t(reader.integer<uint64_t>())); break;
    case 'f': arguments.emplace_back(std::bit_cast<float>(reader.integer<uint32_t>())); break;
    case 'd': arguments.emplace_back(std::bit_cast<double>(reader.integer<uint64_t>())); break;
    case 'T': arguments.emplace_back(true); break;
    case 'F': arguments.emplace_back(false); break;
    case 's':
    case 'S': arguments.emplace_back(std::string(reader.text())); break;
    case 'N':
    case 'I': arguments.emplace_back(Nil{}); break;
    case 'c':
    case 'r':
    case 'm':
        reader.take(4);
        arguments.emplace_back(Nil{});
        break;
    case 't':
        reader.take(8);
        arguments.emplace_back(Nil{});
        break;
    case 'b': {
        const uint32_t size = reader.integer<uint32_t>();
        if (size > kMaxPacket)
            return false;
        reader.take(padded(size));
        arguments.emplace_back(Nil{});
        break;
    }
    default: return false;
    }
    return !reader.failed();
}

bool readMessage(Bytes bytes, std::vector<Message> &messages)
{
    if (messages.size() == kMaxMessages)
        return false;
    Reader reader(bytes);
    const std::string_view address = reader.text();
    if (!address.starts_with('/') || address.size() > kMaxAddress)
        return false;
    for (char c : address)
        if (c <= ' ' || c > '~')
            return false;
    Message message{ std::string(address), {} };
    // Without type tags, what follows cannot be told.
    if (!reader.rest().empty() && reader.rest().front() == std::byte(',')) {
        std::string_view tags = reader.text();
        if (reader.failed())
            return false;
        tags.remove_prefix(1);
        for (char tag : tags)
            if (!readArgument(tag, reader, message.arguments))
                return false;
        if (!reader.rest().empty())
            return false;
    }
    messages.push_back(std::move(message));
    return true;
}

bool readElement(Bytes bytes, int depth, std::vector<Message> &messages)
{
    if (bytes.empty() || bytes.size() % 4 != 0)
        return false;
    if (bytes.front() != std::byte('#'))
        return readMessage(bytes, messages);
    Reader reader(bytes);
    if (depth == kMaxDepth || reader.text() != kBundle)
        return false;
    reader.take(8);
    while (!reader.failed() && !reader.rest().empty()) {
        const uint32_t size = reader.integer<uint32_t>();
        const Bytes element = reader.take(size);
        if (reader.failed() || !readElement(element, depth + 1, messages))
            return false;
    }
    return !reader.failed();
}

template<typename T> void append(std::vector<std::byte> &out, T value)
{
    for (int shift = int(sizeof(T)) * 8 - 8; shift >= 0; shift -= 8)
        out.push_back(std::byte(value >> shift));
}

void appendText(std::vector<std::byte> &out, std::string_view text)
{
    text = text.substr(0, text.find('\0'));
    for (char c : text)
        out.push_back(std::byte(c));
    out.resize(padded(out.size() + 1)); // everything before is a multiple of 4
}

std::vector<std::byte> encodeOne(const Message &message)
{
    std::string tags = ",";
    std::vector<std::byte> values;
    for (const Argument &argument : message.arguments) {
        std::visit(
            [&](const auto &value) {
                using T = std::decay_t<decltype(value)>;
                if constexpr (std::is_same_v<T, int32_t>) {
                    tags += 'i';
                    append(values, uint32_t(value));
                } else if constexpr (std::is_same_v<T, int64_t>) {
                    tags += 'h';
                    append(values, uint64_t(value));
                } else if constexpr (std::is_same_v<T, float>) {
                    tags += 'f';
                    append(values, std::bit_cast<uint32_t>(value));
                } else if constexpr (std::is_same_v<T, double>) {
                    tags += 'd';
                    append(values, std::bit_cast<uint64_t>(value));
                } else if constexpr (std::is_same_v<T, bool>) {
                    tags += value ? 'T' : 'F';
                } else if constexpr (std::is_same_v<T, std::string>) {
                    tags += 's';
                    appendText(values, value);
                } else {
                    tags += 'N';
                }
            },
            argument);
    }
    std::vector<std::byte> out;
    appendText(out, message.address);
    appendText(out, tags);
    out.insert(out.end(), values.begin(), values.end());
    return out;
}

} // namespace

std::optional<std::vector<Message>> decode(std::span<const std::byte> packet)
{
    std::vector<Message> messages;
    if (packet.size() > kMaxPacket || !readElement(packet, 0, messages))
        return std::nullopt;
    return messages;
}

std::vector<std::vector<std::byte>> encode(std::span<const Message> messages)
{
    std::vector<std::vector<std::byte>> packets;
    std::vector<std::byte> bundle;
    size_t count = 0; // of the messages in it
    const auto finish = [&] {
        if (count == 1)
            bundle.erase(bundle.begin(), bundle.begin() + kBundleHeader + 4);
        if (count > 0)
            packets.push_back(bundle);
        bundle.clear();
        count = 0;
    };
    for (const Message &message : messages) {
        const std::vector<std::byte> one = encodeOne(message);
        if (one.size() > kMaxSent)
            continue;
        if (count > 0 && bundle.size() + 4 + one.size() > kMaxSent)
            finish();
        if (count == 0) {
            appendText(bundle, kBundle);
            append(bundle, uint64_t(1)); // the time tag for "now"
        }
        append(bundle, uint32_t(one.size()));
        bundle.insert(bundle.end(), one.begin(), one.end());
        ++count;
    }
    finish();
    return packets;
}

std::optional<double> number(const Argument &argument)
{
    return std::visit(
        [](const auto &value) -> std::optional<double> {
            if constexpr (std::is_arithmetic_v<std::decay_t<decltype(value)>>)
                return std::isnan(double(value)) ? std::nullopt : std::optional(double(value));
            else
                return std::nullopt;
        },
        argument);
}

} // namespace hdsp::osc
