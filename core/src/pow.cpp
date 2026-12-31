// Copyright (c) 2009-2010 Satoshi Nakamoto
// Copyright (c) 2009-2022 The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <pow.h>

#include <arith_uint256.h>
#include <chain.h>
#include <primitives/block.h>
#include <uint256.h>

#include <algorithm>

bool IsScryptReactivationEnabled(const CBlockIndex* pindexPrev, const Consensus::Params& params)
{
    return pindexPrev && pindexPrev->nHeight >= params.nLastPOWBlock &&
           params.nScryptReactivationTime > 0 &&
           pindexPrev->GetMedianTimeOfLastBlocks() >= params.nScryptReactivationTime;
}

bool IsProofOfWorkAllowed(const CBlockIndex* pindexPrev, const Consensus::Params& params)
{
    return pindexPrev && (pindexPrev->nHeight < params.nLastPOWBlock ||
                          IsScryptReactivationEnabled(pindexPrev, params));
}

double EstimateNetworkHashPS(const CBlockIndex* pindex, int lookup, const Consensus::Params& params)
{
    const bool reactivated{IsScryptReactivationEnabled(pindex, params)};
    if (!reactivated && pindex->nHeight > params.nLastPOWBlock) pindex = pindex->GetAncestor(params.nLastPOWBlock);
    const auto last_mined = [&](const CBlockIndex* block) -> const CBlockIndex* {
        for (; block && (!reactivated || IsScryptReactivationEnabled(block->pprev, params)); block = block->pprev) {
            if (!block->IsProofOfStake()) return block;
        }
        return nullptr;
    };
    pindex = last_mined(pindex);
    if (!pindex) return 0;
    if (lookup == -1) lookup = pindex->nHeight % params.DifficultyAdjustmentInterval() + 1;

    int64_t min_time{pindex->GetBlockTime()};
    int64_t max_time{min_time};
    arith_uint256 work;
    for (int i = 0; i < lookup; ++i) {
        const CBlockIndex* previous{last_mined(pindex->pprev)};
        if (!previous) break;
        work += GetBlockProof(*pindex);
        pindex = previous;
        min_time = std::min(min_time, pindex->GetBlockTime());
        max_time = std::max(max_time, pindex->GetBlockTime());
    }
    return max_time == min_time ? 0 : work.getdouble() / (max_time - min_time);
}

HeaderProof GetHeaderProof(const CBlockHeader& header, const CBlockIndex* pindexPrev, const Consensus::Params& params)
{
    if (!pindexPrev || pindexPrev->nHeight < params.nLastPOWBlock) return HeaderProof::UNKNOWN;
    if (IsScryptReactivationEnabled(pindexPrev, params) && (header.nVersion & SCRYPT_POW_VERSION_BIT)) {
        return HeaderProof::WORK;
    }
    return HeaderProof::STAKE;
}

static arith_uint256 GetTargetLimit(int64_t nTime, const Consensus::Params& params, bool fProofOfStake)
{
    uint256 nLimit;

    if (fProofOfStake) {
        if (params.IsProtocolV2(nTime))
            nLimit = params.posLimitV2;
        else
            nLimit = params.posLimit;
    } else {
        nLimit = params.powLimit;
    }

    return UintToArith256(nLimit);
}

unsigned int GetNextTargetRequired(const CBlockIndex* pindexLast, const Consensus::Params& params, bool fProofOfStake)
{
    // Genesis block
    if (pindexLast == nullptr)
        return UintToArith256(params.powLimit).GetCompact();

    const CBlockIndex* pindexPrev = GetLastBlockIndex(pindexLast, fProofOfStake);
    unsigned int nTargetLimit = GetTargetLimit(pindexLast->GetBlockTime(), params, fProofOfStake).GetCompact();

    if (pindexPrev->pprev == nullptr)
        return nTargetLimit; // first block
    const CBlockIndex* pindexPrevPrev = GetLastBlockIndex(pindexPrev->pprev, fProofOfStake);
    if (pindexPrevPrev->pprev == nullptr)
        return nTargetLimit; // second block

    return CalculateNextTargetRequired(pindexPrev, pindexPrevPrev->GetBlockTime(), params, fProofOfStake);
}

unsigned int CalculateNextTargetRequired(const CBlockIndex* pindexLast, int64_t nFirstBlockTime, const Consensus::Params& params, bool fProofOfStake)
{
    if (fProofOfStake) {
        if (params.fPoSNoRetargeting)
            return pindexLast->nBits;
    } else {
        if (params.fPowNoRetargeting)
            return pindexLast->nBits;
    }

    int64_t nTargetSpacing = params.IsProtocolV2(pindexLast->GetBlockTime()) ? params.nTargetSpacing : params.nTargetSpacingV1;
    int64_t nActualSpacing = pindexLast->GetBlockTime() - nFirstBlockTime;

    // Limit adjustment step
    if (params.IsProtocolV1RetargetingFixed(pindexLast->GetBlockTime()) && nActualSpacing < 0)
        nActualSpacing = nTargetSpacing;
    if (params.IsProtocolV3(pindexLast->GetBlockTime()) && nActualSpacing > nTargetSpacing*10)
        nActualSpacing = nTargetSpacing*10;

    // retarget with exponential moving toward target spacing
    const arith_uint256 bnTargetLimit = GetTargetLimit(pindexLast->GetBlockTime(), params, fProofOfStake);
    arith_uint256 bnNew;
    bnNew.SetCompact(pindexLast->nBits);

    int64_t nInterval = params.nTargetTimespan / nTargetSpacing;
    bnNew *= ((nInterval - 1) * nTargetSpacing + nActualSpacing + nActualSpacing);
    bnNew /= ((nInterval + 1) * nTargetSpacing);

    if (bnNew <= 0 || bnNew > bnTargetLimit)
        bnNew = bnTargetLimit;

    return bnNew.GetCompact();
}

// Mined and staked blocks have their own difficulty, and most headers do not say which
// of the two they are. So all that can be checked here is that the target is possible.
bool PermittedDifficultyTransition(const Consensus::Params& params, int64_t height, uint32_t old_nbits, uint32_t new_nbits)
{
    return IsPossibleTarget(new_nbits, params);
}

bool IsPossibleTarget(unsigned int nBits, const Consensus::Params& params)
{
    bool fNegative;
    bool fOverflow;
    arith_uint256 bnTarget;
    bnTarget.SetCompact(nBits, &fNegative, &fOverflow);
    return !fNegative && !fOverflow && bnTarget != 0 &&
           bnTarget <= std::max(UintToArith256(params.powLimit), UintToArith256(params.posLimit));
}

bool CheckProofOfWork(uint256 hash, unsigned int nBits, const Consensus::Params& params)
{
    bool fNegative;
    bool fOverflow;
    arith_uint256 bnTarget;

    bnTarget.SetCompact(nBits, &fNegative, &fOverflow);

    // Check range
    if (fNegative || bnTarget == 0 || fOverflow || bnTarget > UintToArith256(params.powLimit))
        return false;

    // Check proof of work matches claimed amount
    if (UintToArith256(hash) > bnTarget)
        return false;

    return true;
}
