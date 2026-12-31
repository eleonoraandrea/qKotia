// Copyright (c) 2017 Pieter Wuille
// Copyright (c) 2017 The Bitcoin developers
// Copyright (c) 2026 The Kotia developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_CASHADDR_H
#define BITCOIN_CASHADDR_H

#include <uint256.h>

#include <optional>
#include <string_view>

/**
 * The address format of Bitcoin Cash ("kotia:q..." and "kotia:p..."). Kotia
 * wallets show addresses in Base58, but they have always understood this
 * format as well. Only hashes of 20 bytes are in use.
 */
namespace cashaddr {

struct Content {
    bool is_script; //!< hash of a script, otherwise of a public key
    uint160 hash;
};

/** Read an address, with or without the prefix and the colon. Returns nothing if it is not valid. */
std::optional<Content> Decode(std::string_view address, std::string_view prefix);

/** Whether a text starts with the prefix and the colon, in lower or upper case */
bool HasPrefix(std::string_view text, std::string_view prefix);

} // namespace cashaddr

#endif // BITCOIN_CASHADDR_H
