// Copyright (c) 2009-2010 Satoshi Nakamoto
// Copyright (c) 2009-2022 The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_OUTPUTTYPE_H
#define BITCOIN_OUTPUTTYPE_H

#include <addresstype.h>
#include <script/signingprovider.h>

#include <array>
#include <optional>
#include <string>
#include <vector>

enum class OutputType {
    LEGACY,
    P2SH_SEGWIT,
    BECH32,
    BECH32M,
    UNKNOWN,
    // Kotia: addresses of ML-DSA-44 keys. The numbers are part of wallet files.
    PQ_LEGACY = 100, //!< Q...
    PQ_SEGWIT = 101, //!< Pay to the Merkle root of a tree with only this key (P2MR)
};

/** The types of addresses for ECDSA and Schnorr keys */
static constexpr auto OUTPUT_TYPES = std::array{
    OutputType::LEGACY,
    OutputType::P2SH_SEGWIT,
    OutputType::BECH32,
    OutputType::BECH32M,
};

/** The types of Q addresses */
static constexpr auto PQ_OUTPUT_TYPES = std::array{
    OutputType::PQ_LEGACY,
    OutputType::PQ_SEGWIT,
};

constexpr bool IsPQOutputType(OutputType type) { return type == OutputType::PQ_LEGACY || type == OutputType::PQ_SEGWIT; }

std::optional<OutputType> ParseOutputType(const std::string& str);
/** Whether the rules of the chain protect the coins of addresses of this type */
bool IsOutputTypeAvailable(OutputType type);
const std::string& FormatOutputType(OutputType type);

/**
 * Get a destination of the requested type (if possible) to the specified key.
 * The caller must make sure LearnRelatedScripts has been called beforehand.
 */
CTxDestination GetDestinationForKey(const CPubKey& key, OutputType);

/** Get all destinations (potentially) supported by the wallet for the given key. */
std::vector<CTxDestination> GetAllDestinationsForKey(const CPubKey& key);

/**
 * Get a destination of the requested type (if possible) to the specified script.
 * This function will automatically add the script (and any other
 * necessary scripts) to the keystore.
 */
CTxDestination AddAndGetDestinationForScript(FlatSigningProvider& keystore, const CScript& script, OutputType);

/** Get the OutputType for a CTxDestination */
std::optional<OutputType> OutputTypeFromDestination(const CTxDestination& dest);

#endif // BITCOIN_OUTPUTTYPE_H
