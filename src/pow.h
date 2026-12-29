// Copyright (c) 2009-2010 Satoshi Nakamoto
// Copyright (c) 2009-2022 The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_POW_H
#define BITCOIN_POW_H

#include <consensus/params.h>

#include <stdint.h>

class CBlockHeader;
class CBlockIndex;
class uint256;

/** Marks a mined block in nVersion once mining is back after the proof-of-stake-only era. */
static constexpr int32_t SCRYPT_POW_VERSION_BIT = 1 << 27;

/** Whether mined blocks are allowed again on top of pindexPrev, after the proof-of-stake-only era. */
bool IsScryptReactivationEnabled(const CBlockIndex* pindexPrev, const Consensus::Params& params);
/** Whether the block on top of pindexPrev may be a mined one. */
bool IsProofOfWorkAllowed(const CBlockIndex* pindexPrev, const Consensus::Params& params);

/**
 * Estimate the hashes per second of all miners from the last mined blocks up to pindex, or from those since the last
 * difficulty change if lookup is -1. Staked blocks need no hashes. During the proof-of-stake-only era these are the
 * last blocks before it, and after it only the new ones count: the result is 0 until there are two of them.
 */
double EstimateNetworkHashPS(const CBlockIndex* pindex, int lookup, const Consensus::Params& params);

/** What a header says about the proof of its block. */
enum class HeaderProof {
    UNKNOWN, //!< up to nLastPOWBlock only the transactions of a block tell
    WORK,
    STAKE,
};
HeaderProof GetHeaderProof(const CBlockHeader& header, const CBlockIndex* pindexPrev, const Consensus::Params& params);

unsigned int GetNextTargetRequired(const CBlockIndex* pindexLast, const Consensus::Params&, bool fProofOfStake);
unsigned int CalculateNextTargetRequired(const CBlockIndex* pindexLast, int64_t nFirstBlockTime, const Consensus::Params&, bool fProofOfStake);

/** Check whether a block hash satisfies the proof-of-work requirement specified by nBits */
bool CheckProofOfWork(uint256 hash, unsigned int nBits, const Consensus::Params&);

/** Whether nBits is a target that some block of this chain can have. */
bool IsPossibleTarget(unsigned int nBits, const Consensus::Params& params);

/**
 * Return false if no block at this height can have the target new_nbits. A header does
 * not say whether it follows a mined or a staked block, so old_nbits does not help.
 */
bool PermittedDifficultyTransition(const Consensus::Params& params, int64_t height, uint32_t old_nbits, uint32_t new_nbits);

#endif // BITCOIN_POW_H
