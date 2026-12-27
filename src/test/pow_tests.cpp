// Copyright (c) 2015 The Bitcoin Core developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "amount.h"
#include "chain.h"
#include "chainparams.h"
#include "coins.h"
#include "main.h"
#include "pos.h"
#include "pow.h"
#include "primitives/transaction.h"
#include "random.h"
#include "script/script.h"
#include "util.h"
#include "test/test_bitcoin.h"

#include <boost/test/unit_test.hpp>

using namespace std;

BOOST_FIXTURE_TEST_SUITE(pow_tests, BasicTestingSetup)

BOOST_AUTO_TEST_CASE(scrypt_reactivation)
{
    const Consensus::Params& params = Params(CBaseChainParams::MAIN).GetConsensus();
    BOOST_CHECK_EQUAL(params.nScryptReactivationTime, 1798761660);

    std::vector<CBlockIndex> history(CBlockIndex::nMedianTimeSpan);
    for (size_t i = 0; i < history.size(); ++i) {
        history[i].pprev = i > 0 ? &history[i - 1] : nullptr;
        history[i].nHeight = params.nLastPOWBlock - (history.size() - 1 - i);
        history[i].nTime = params.nScryptReactivationTime - 6 + i;
    }

    CBlockIndex& tip = history.back();
    BOOST_CHECK(IsProofOfWorkAllowed(tip.pprev, params)); // The legacy boundary is inclusive.
    BOOST_CHECK_EQUAL(tip.GetMedianTimePast(), params.nScryptReactivationTime - 1);
    BOOST_CHECK(!IsProofOfWorkAllowed(&tip, params));

    CBlockIndex next;
    next.pprev = &tip;
    next.nHeight = tip.nHeight + 1;
    next.nTime = tip.nTime + 1;
    BOOST_CHECK_EQUAL(next.GetMedianTimePast(), params.nScryptReactivationTime);
    BOOST_CHECK(IsScryptReactivationEnabled(&next, params));
    BOOST_CHECK(IsProofOfWorkAllowed(&next, params));
    BOOST_CHECK(!IsScryptReactivationEnabled(&next, Params(CBaseChainParams::REGTEST).GetConsensus()));
}

BOOST_AUTO_TEST_CASE(get_next_work)
{
    const Consensus::Params& params = Params().GetConsensus();
    CBlockIndex last;
    last.nTime = params.nProtocolV3Time + 10000;
    last.nBits = 0x1c300000;
    // At target spacing the target stays put. Twice the spacing increases
    // the target by one third (five-block averaging interval on mainnet).
    BOOST_CHECK_EQUAL(CalculateNextTargetRequired(&last, last.nTime - params.nTargetSpacing, params, false), last.nBits);
    BOOST_CHECK_EQUAL(CalculateNextTargetRequired(&last, last.nTime - 2 * params.nTargetSpacing, params, false), 0x1c400000U);
}

BOOST_AUTO_TEST_CASE(get_next_work_pow_limit)
{
    const Consensus::Params& params = Params().GetConsensus();
    CBlockIndex last;
    last.nTime = params.nProtocolV3Time + 10000;
    last.nBits = UintToArith256(params.powLimit).GetCompact();
    BOOST_CHECK_EQUAL(CalculateNextTargetRequired(&last, last.nTime - 2 * params.nTargetSpacing, params, false), last.nBits);
}

BOOST_AUTO_TEST_CASE(get_next_work_lower_limit_actual)
{
    const Consensus::Params& params = Params().GetConsensus();
    CBlockIndex last;
    last.nTime = params.nProtocolV3Time + 10000;
    last.nBits = 0x1c300000;
    // Negative spacing uses the target spacing; zero spacing still retargets.
    BOOST_CHECK_EQUAL(CalculateNextTargetRequired(&last, last.nTime + 1, params, false), last.nBits);
    BOOST_CHECK_EQUAL(CalculateNextTargetRequired(&last, last.nTime, params, false), 0x1c200000U);
}

BOOST_AUTO_TEST_CASE(get_next_work_upper_limit_actual)
{
    const Consensus::Params& params = Params().GetConsensus();
    CBlockIndex last;
    last.nTime = params.nProtocolV3Time + 10000;
    last.nBits = 0x1c100000;
    // V3 caps actual spacing at ten times target, a fourfold adjustment.
    BOOST_CHECK_EQUAL(CalculateNextTargetRequired(&last, last.nTime - 10 * params.nTargetSpacing, params, false), 0x1c400000U);
    BOOST_CHECK_EQUAL(CalculateNextTargetRequired(&last, last.nTime - 20 * params.nTargetSpacing, params, false), 0x1c400000U);
}

BOOST_AUTO_TEST_CASE(pow_subsidy_by_height)
{
    BOOST_CHECK_EQUAL(GetProofOfWorkSubsidy(1), 100000 * COIN);
    BOOST_CHECK_EQUAL(GetProofOfWorkSubsidy(2), 100 * COIN);
    BOOST_CHECK_EQUAL(GetProofOfWorkSubsidy(1000000), 100 * COIN);
    BOOST_CHECK_EQUAL(GetProofOfWorkSubsidy(1000001), 100 * COIN);
}

BOOST_AUTO_TEST_CASE(initial_target_and_stake_time)
{
    const Consensus::Params& params = Params(CBaseChainParams::REGTEST).GetConsensus();
    BOOST_CHECK_EQUAL(GetNextTargetRequired(nullptr, nullptr, params, false),
                      UintToArith256(params.powLimit).GetCompact());
    BOOST_CHECK_EQUAL(GetStakeBlockTime(params.nProtocolV2Time, params), params.nProtocolV2Time);

    const int64_t aligned = (params.nProtocolV2Time | params.nStakeTimestampMask) + 1;
    BOOST_CHECK_EQUAL(GetStakeBlockTime(aligned + params.nStakeTimestampMask, params), aligned);
}

BOOST_AUTO_TEST_CASE(pos_kernel_bounds_checked)
{
    CBlockIndex prev;
    prev.nTime = 100;
    prev.nStakeModifier = uint256S("01");
    CMutableTransaction mtx;
    mtx.nTime = 50;
    mtx.vout.push_back(CTxOut(COIN, CScript() << OP_TRUE));
    CTransaction tx(mtx);
    CCoins coins(tx, 1);

    BOOST_CHECK(!CheckStakeKernelHash(&prev, 0x1e0fffff, &coins,
                                      COutPoint(tx.GetHash(), 1), 200));
    BOOST_CHECK(!CheckStakeKernelHash(&prev, 0, &coins,
                                      COutPoint(tx.GetHash(), 0), 200));
    BOOST_CHECK(!CheckStakeKernelHash(&prev, 0x1e0fffff, &coins,
                                      COutPoint(tx.GetHash(), 0), 49));
}

BOOST_AUTO_TEST_CASE(GetBlockProofEquivalentTime_test)
{
    SelectParams(CBaseChainParams::MAIN);
    const Consensus::Params& params = Params().GetConsensus();

    std::vector<CBlockIndex> blocks(10000);
    for (int i = 0; i < 10000; i++) {
        blocks[i].pprev = i ? &blocks[i - 1] : NULL;
        blocks[i].nHeight = i;
        blocks[i].nTime = 1269211443 + i * params.nTargetSpacing;
        blocks[i].nBits = 0x207fffff; /* target 0x7fffff000... */
        blocks[i].nChainWork = i ? blocks[i - 1].nChainWork + GetBlockProof(blocks[i - 1]) : arith_uint256(0);
    }

    for (int j = 0; j < 1000; j++) {
        CBlockIndex *p1 = &blocks[GetRand(10000)];
        CBlockIndex *p2 = &blocks[GetRand(10000)];
        CBlockIndex *p3 = &blocks[GetRand(10000)];

        int64_t tdiff = GetBlockProofEquivalentTime(*p1, *p2, *p3, params);
        BOOST_CHECK_EQUAL(tdiff, p1->GetBlockTime() - p2->GetBlockTime());
    }
}

BOOST_AUTO_TEST_SUITE_END()
