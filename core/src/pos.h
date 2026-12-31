// Copyright (c) 2014-2018 The BlackCoin Developers
// Copyright (c) 2011-2013 The PPCoin developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

// Stake cache by Qtum
// Copyright (c) 2016-2018 The Qtum developers

#ifndef BLACKCOIN_POS_H
#define BLACKCOIN_POS_H

#include <chain.h>
#include <primitives/transaction.h>
#include <txdb.h>
#include <validation.h>
#include <arith_uint256.h>
#include <consensus/validation.h>
#include <hash.h>
#include <util/time.h>
#include <chainparams.h>
#include <script/sign.h>
#include <consensus/consensus.h>
#include <stdint.h>

using namespace std;

/** The wallet puts at most this many coins into one coinstake. */
static constexpr unsigned int MAX_COINSTAKE_INPUTS{10};
/** Room that a block needs for a coinstake of that many Q coins (about 3800 bytes and
 * PQ_SIGOP_COST signature checks each) and for its outputs. */
static constexpr unsigned int COINSTAKE_RESERVED_WEIGHT{WITNESS_SCALE_FACTOR * 4000 * MAX_COINSTAKE_INPUTS};
static constexpr int64_t COINSTAKE_RESERVED_SIGOPS_COST{WITNESS_SCALE_FACTOR * (PQ_SIGOP_COST + 1) * MAX_COINSTAKE_INPUTS};

/** Compute the hash modifier for proof-of-stake */
uint256 ComputeStakeModifier(const CBlockIndex* pindexPrev, const uint256& kernel);

struct CStakeCache{
    CStakeCache(int blockFromHeight_, const uint256& blockFromHash_, uint32_t blockFromTime_, CAmount amount_)
        : blockFromHeight(blockFromHeight_), blockFromHash(blockFromHash_), blockFromTime(blockFromTime_), amount(amount_) {
    }
    int blockFromHeight;
    uint256 blockFromHash;
    uint32_t blockFromTime;
    CAmount amount;
}; // blackcoin: stakecache

// Check whether the coinstake timestamp meets protocol
bool CheckCoinStakeTimestamp(int64_t nTimeBlock, int64_t nTimeTx);
bool CheckStakeBlockTimestamp(int64_t nTimeBlock);
bool CheckKernel(CBlockIndex* pindexPrev, unsigned int nBits, uint32_t nTime, const COutPoint& prevout, CCoinsViewCache& view);
bool CheckKernel(CBlockIndex* pindexPrev, unsigned int nBits, uint32_t nTime, const COutPoint& prevout, CCoinsViewCache& view, const std::map<COutPoint, CStakeCache>& cache);
bool CheckStakeKernelHash(const CBlockIndex* pindexPrev, unsigned int nBits, uint32_t blockFromTime, CAmount prevoutValue, const COutPoint& prevout, unsigned int nTimeTx, bool fPrintProofOfStake = false);
bool CheckProofOfStake(CBlockIndex* pindexPrev, const CTransaction& tx, unsigned int nBits, BlockValidationState& state, CCoinsViewCache& view, unsigned int nTimeTx, const ChainstateManager& chainman);
void CacheKernel(std::map<COutPoint, CStakeCache>& cache, const COutPoint& prevout, CBlockIndex* pindexPrev, CCoinsViewCache& view); // blackcoin: stakecache
#endif // BLACKCOIN_POS_H
