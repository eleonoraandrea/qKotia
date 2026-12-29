// Copyright (c) 2009-2010 Satoshi Nakamoto
// Copyright (c) 2009-2022 The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_CONSENSUS_PARAMS_H
#define BITCOIN_CONSENSUS_PARAMS_H

#include <consensus/consensus.h>
#include <uint256.h>

#include <chrono>
#include <limits>
#include <map>
#include <vector>

namespace Consensus {

/**
 * A buried deployment is one where the height of the activation has been hardcoded into
 * the client implementation long after the consensus change has activated. See BIP 90.
 */
enum BuriedDeployment : int16_t {
    // buried deployments get negative values to avoid overlap with DeploymentPos
    DEPLOYMENT_CSV = std::numeric_limits<int16_t>::min(),
    DEPLOYMENT_SEGWIT,
    DEPLOYMENT_TAPROOT, // Schnorr/Taproot (BIPs 340-342), on Kotia at the same height as SegWit
    DEPLOYMENT_PQ, // The check of the signatures for coins on Q... addresses (SCRIPT_VERIFY_CHECKPQ)
};
constexpr bool ValidDeployment(BuriedDeployment dep) { return dep <= DEPLOYMENT_PQ; }

enum DeploymentPos : uint16_t {
    DEPLOYMENT_TESTDUMMY,
    /** Kotia: turns on SegWit, Taproot and the check of the Q... addresses together, whatever their heights are. Nodes
     *  without these rules let anyone take such coins, so they are only safe if most staked blocks come from others. */
    DEPLOYMENT_NEWADDRESSES,
    // NOTE: Also add new deployments to VersionBitsDeploymentInfo in deploymentinfo.cpp
    MAX_VERSION_BITS_DEPLOYMENTS
};
constexpr bool ValidDeployment(DeploymentPos dep) { return dep < MAX_VERSION_BITS_DEPLOYMENTS; }

/**
 * Struct for each individual consensus rule change using BIP9.
 */
struct BIP9Deployment {
    /** Bit position to select the particular bit in nVersion. */
    int bit{28};
    /** Start MedianTime for version bits miner confirmation. Can be a date in the past */
    int64_t nStartTime{NEVER_ACTIVE};
    /** Timeout/expiry MedianTime for the deployment attempt. */
    int64_t nTimeout{NEVER_ACTIVE};
    /** If lock in occurs, delay activation until at least this block
     *  height.  Note that activation will only occur on a retarget
     *  boundary.
     */
    int min_activation_height{0};

    /** Constant for nTimeout very far in the future. */
    static constexpr int64_t NO_TIMEOUT = std::numeric_limits<int64_t>::max();

    /** Special value for nStartTime indicating that the deployment is always active.
     *  This is useful for testing, as it means tests don't need to deal with the activation
     *  process (which takes at least 3 BIP9 intervals). Only tests that specifically test the
     *  behaviour during activation cannot use this. */
    static constexpr int64_t ALWAYS_ACTIVE = -1;

    /** Special value for nStartTime indicating that the deployment is never active.
     *  This is useful for integrating the code changes for a new feature
     *  prior to deploying it on some or all networks. */
    static constexpr int64_t NEVER_ACTIVE = -2;
};

/**
 * Parameters that influence chain consensus.
 */
struct Params {
    uint256 hashGenesisBlock;
    int nMaxReorganizationDepth;
    /**
     * Hashes of blocks that
     * - are known to be consensus valid, and
     * - buried in the chain, and
     * - fail if the default script verify flags are applied.
     */
    std::map<uint256, uint32_t> script_flag_exceptions;
    /** Block height at which CSV (BIP68, BIP112 and BIP113) becomes active */
    int CSVHeight;
    /** Block height at which the rules for all witness versions become active together: Segwit (BIP141, BIP143 and
     * BIP147), Taproot (BIPs 340 to 342) and P2MR (doc/p2mr.md). Before it nobody checks the witness of an input.
     * DEPLOYMENT_NEWADDRESSES can turn them on too. */
    int SegwitHeight;
    /** Block height at which coins on Q... addresses need a valid signature. The same applies. */
    int PQHeight;
    /** Don't warn about unknown BIP 9 activations below this height. */
    int MinBIP9WarningHeight;
    /**
     * Every nMinerConfirmationWindow blocks the last nMinerConfirmationWindow staked blocks are looked at, see
     * CountsForDeployments(). A BIP9 deployment is locked in if at least nRuleChangeActivationThreshold of them signal
     * readiness. Examples: 750 of 1000 for 75%, 108 of 144 on the test chains.
     */
    uint32_t nRuleChangeActivationThreshold;
    uint32_t nMinerConfirmationWindow;
    /** For how many of these periods a deployment stays locked in, so that the others can update. BIP9 has one. */
    int nLockedInPeriods{1};
    BIP9Deployment vDeployments[MAX_VERSION_BITS_DEPLOYMENTS];
    /** Proof of work parameters */
    uint256 powLimit;
    uint256 posLimit;
    uint256 posLimitV2;
    bool fPowAllowMinDifficultyBlocks;
    int64_t nTargetSpacingV1;
    /**
      * Enfore BIP94 timewarp attack mitigation. On testnet4 this also enforces
      * the block storm mitigation.
      */
    bool enforce_BIP94;
    bool fPowNoRetargeting;
    bool fPoSNoRetargeting;
    int64_t nTargetSpacing;
    int64_t nTargetTimespan;
    std::chrono::seconds TargetSpacing() const
    {
        return std::chrono::seconds{nTargetSpacing};
    }
    int64_t DifficultyAdjustmentInterval() const { return nTargetTimespan / nTargetSpacing; }
    int64_t nProtocolV1RetargetingFixedTime;
    int64_t nProtocolV2Time;
    int64_t nProtocolV3Time;
    // Blackcoin upgrades that Kotia does not have
    int64_t nProtocolV3_1Time{std::numeric_limits<int64_t>::max()};
    int64_t nProtocolV3_2Time{std::numeric_limits<int64_t>::max()};
    bool IsProtocolV1RetargetingFixed(int64_t nTime) const { return nTime > nProtocolV1RetargetingFixedTime; }
    bool IsProtocolV2(int64_t nTime) const { return nTime > nProtocolV2Time; }
    bool IsProtocolV3(int64_t nTime) const { return nTime > nProtocolV3Time; }
    bool IsProtocolV3_1(int64_t nTime) const { return nTime > nProtocolV3_1Time; }
    bool IsProtocolV3_2(int64_t nTime) const { return nTime > nProtocolV3_2Time; }
    /** Kotia: last block of the first proof-of-work phase. */
    int nLastPOWBlock;
    /** Kotia: median time of the parent block from which proof-of-work blocks are
     * allowed again above nLastPOWBlock; 0 disables it. */
    int64_t nScryptReactivationTime{0};
    int nStakeTimestampMask;
    int nCoinbaseMaturity;
    /** The best chain should have at least this much work */
    uint256 nMinimumChainWork;
    /** By default assume that the signatures in ancestors of this block are valid */
    uint256 defaultAssumeValid;

    /**
     * If true, witness commitments contain a payload equal to a Bitcoin Script solution
     * to the signet challenge. See BIP325.
     */
    bool signet_blocks{false};
    std::vector<uint8_t> signet_challenge;

    /** Whether DEPLOYMENT_NEWADDRESSES turns on this deployment too */
    static constexpr bool IsNewAddressRule(BuriedDeployment dep) { return dep == DEPLOYMENT_SEGWIT || dep == DEPLOYMENT_TAPROOT || dep == DEPLOYMENT_PQ; }

    /** Whether SegWit is in force on this chain or can still come into force. If not, anyone can spend the coins of a SegWit address for ever. */
    bool HasSegwit() const
    {
        return SegwitHeight != std::numeric_limits<int>::max() || vDeployments[DEPLOYMENT_NEWADDRESSES].nStartTime != BIP9Deployment::NEVER_ACTIVE;
    }

    int DeploymentHeight(BuriedDeployment dep) const
    {
        switch (dep) {
        case DEPLOYMENT_CSV:
            return CSVHeight;
        case DEPLOYMENT_SEGWIT:
        case DEPLOYMENT_TAPROOT:
            return SegwitHeight;
        case DEPLOYMENT_PQ:
            return PQHeight;
        } // no default case, so the compiler can warn about missing cases
        return std::numeric_limits<int>::max();
    }
};

} // namespace Consensus

#endif // BITCOIN_CONSENSUS_PARAMS_H
