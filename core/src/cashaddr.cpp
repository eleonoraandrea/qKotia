// Copyright (c) 2017 Pieter Wuille
// Copyright (c) 2017 The Bitcoin developers
// Copyright (c) 2026 The Kotia developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <cashaddr.h>

#include <util/strencodings.h>

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <string>
#include <vector>

namespace cashaddr {
namespace {

/** The same characters as in Bech32 */
constexpr std::string_view CHARSET{"qpzry9x8gf2tvdw0s3jn54khce6mua7l"};

constexpr size_t CHECKSUM_SIZE{8};
//! One byte for the version and 20 for the hash, in groups of five bits
constexpr size_t PAYLOAD_SIZE{(21 * 8 + 4) / 5};

constexpr uint8_t VERSION_PUBKEY_HASH{0 << 3};
constexpr uint8_t VERSION_SCRIPT_HASH{1 << 3};

/**
 * The checksum is a BCH code over GF(32) with the generator
 * x^8 + {19}x^7 + {3}x^6 + {25}x^5 + {11}x^4 + {25}x^3 + {3}x^2 + {19}x + {1}.
 * It finds up to six wrong characters in an address.
 */
uint64_t PolyMod(const std::vector<uint8_t>& values)
{
    uint64_t c{1};
    for (const uint8_t value : values) {
        const uint8_t c0 = c >> 35;
        c = ((c & 0x07ffffffff) << 5) ^ value;
        if (c0 & 0x01) c ^= 0x98f2bc8e61;
        if (c0 & 0x02) c ^= 0x79b76d99e2;
        if (c0 & 0x04) c ^= 0xf33e5fb3c4;
        if (c0 & 0x08) c ^= 0xae2eabe2a8;
        if (c0 & 0x10) c ^= 0x1e4f43e470;
    }
    return c;
}

} // namespace

bool HasPrefix(std::string_view text, std::string_view prefix)
{
    return text.size() > prefix.size() && text[prefix.size()] == ':' && ToLower(text.substr(0, prefix.size())) == prefix;
}

std::optional<Content> Decode(std::string_view address, std::string_view prefix)
{
    // Lower and upper case must not be mixed
    const std::string lower{ToLower(address)};
    if (address != lower && address != ToUpper(address)) return std::nullopt;

    std::string_view text{lower};
    if (HasPrefix(text, prefix)) text.remove_prefix(prefix.size() + 1);
    if (text.size() != PAYLOAD_SIZE + CHECKSUM_SIZE) return std::nullopt;

    // The checksum covers the lower five bits of the characters of the prefix, a zero and the rest of the address
    std::vector<uint8_t> values;
    values.reserve(prefix.size() + 1 + text.size());
    for (const char c : prefix) values.push_back(c & 0x1f);
    values.push_back(0);
    for (const char c : text) {
        const size_t value{CHARSET.find(c)};
        if (value == std::string_view::npos) return std::nullopt;
        values.push_back(value);
    }
    if (PolyMod(values) != 1) return std::nullopt;

    std::vector<uint8_t> data;
    data.reserve(1 + uint160::size());
    if (!ConvertBits<5, 8, false>([&](uint8_t byte) { data.push_back(byte); }, std::prev(values.end(), text.size()), std::prev(values.end(), CHECKSUM_SIZE))) return std::nullopt;
    if (data.size() != 1 + uint160::size()) return std::nullopt;
    if (data.front() != VERSION_PUBKEY_HASH && data.front() != VERSION_SCRIPT_HASH) return std::nullopt;

    Content content;
    content.is_script = data.front() == VERSION_SCRIPT_HASH;
    std::copy(std::next(data.begin()), data.end(), content.hash.begin());
    return content;
}

} // namespace cashaddr
