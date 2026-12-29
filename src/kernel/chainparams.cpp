// Copyright (c) 2010 Satoshi Nakamoto
// Copyright (c) 2009-2021 The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <kernel/chainparams.h>

#include <chainparamsseeds.h>
#include <consensus/amount.h>
#include <consensus/merkle.h>
#include <consensus/params.h>
#include <hash.h>
#include <kernel/messagestartchars.h>
#include <logging.h>
#include <primitives/block.h>
#include <primitives/transaction.h>
#include <script/interpreter.h>
#include <script/script.h>
#include <uint256.h>
#include <util/chaintype.h>
#include <util/strencodings.h>

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <type_traits>

// Workaround MSVC bug triggering C7595 when calling consteval constructors in
// initializer lists.
// A fix may be on the way:
// https://developercommunity.visualstudio.com/t/consteval-conversion-function-fails/1579014
#if defined(_MSC_VER)
auto consteval_ctor(auto&& input) { return input; }
#else
#define consteval_ctor(input) (input)
#endif

static CBlock CreateGenesisBlock(const char* pszTimestamp, uint32_t nTime, uint32_t nNonce, uint32_t nBits, int32_t nVersion, const CAmount& genesisReward)
{
    CMutableTransaction txNew;
    txNew.version = 1;
    txNew.nTime = nTime;
    txNew.vin.resize(1);
    txNew.vout.resize(1);
    txNew.vin[0].scriptSig = CScript() << 0 << CScriptNum(42) << std::vector<unsigned char>((const unsigned char*)pszTimestamp, (const unsigned char*)pszTimestamp + strlen(pszTimestamp));
    txNew.vout[0].nValue = genesisReward;

    CBlock genesis;
    genesis.nTime    = nTime;
    genesis.nBits    = nBits;
    genesis.nNonce   = nNonce;
    genesis.nVersion = nVersion;
    genesis.vtx.push_back(MakeTransactionRef(std::move(txNew)));
    genesis.hashPrevBlock.SetNull();
    genesis.hashMerkleRoot = BlockMerkleRoot(genesis);
    return genesis;
}

/**
 * Build the genesis block. Its only output is empty and can not be spent.
 *
 * CBlock(hash=000008e4586479cd9dc5832b262414a60f152381e371cf7940ffe9f5aa4b80a0, ver=1, hashPrevBlock=0000000000000000000000000000000000000000000000000000000000000000, hashMerkleRoot=f0701c31be26a51c1c8d1bc857c4b49a5d54349ad912b42102ca2c0a164d1513, nTime=1635954624, nBits=1e0fffff, nNonce=3843, vtx=1, vchBlockSig=)
 */
static CBlock CreateGenesisBlock(uint32_t nTime, uint32_t nNonce, uint32_t nBits, int32_t nVersion, const CAmount& genesisReward)
{
    return CreateGenesisBlock("omnia vincit amor", nTime, nNonce, nBits, nVersion, genesisReward);
}

/** Rules that are the same on every Kotia network. */
static void SetKotiaRules(Consensus::Params& consensus)
{
    consensus.signet_blocks = false;
    consensus.signet_challenge.clear();

    // BIP68 (relative lock times) and BIP113 (median time) are not part of
    // Kotia. OP_CHECKSEQUENCEVERIFY is, see GetBlockScriptFlags().
    consensus.CSVHeight = std::numeric_limits<int>::max();
    // SegWit, Taproot, the Q script trees (see doc/p2mr.md) and the check of the Q... addresses start
    // together. The test networks have them from the beginning, on the main network the stakers decide.
    consensus.SegwitHeight = std::numeric_limits<int>::max();
    consensus.PQHeight = std::numeric_limits<int>::max();
    consensus.MinBIP9WarningHeight = 0;
    for (auto& deployment : consensus.vDeployments) {
        deployment.nStartTime = Consensus::BIP9Deployment::NEVER_ACTIVE;
        deployment.nTimeout = Consensus::BIP9Deployment::NO_TIMEOUT;
        deployment.min_activation_height = 0;
    }
    consensus.vDeployments[Consensus::DEPLOYMENT_TESTDUMMY].bit = 28;
    // Older versions had names for the bits 0 to 2, and 27 marks mined blocks
    consensus.vDeployments[Consensus::DEPLOYMENT_NEWADDRESSES].bit = 3;

    consensus.enforce_BIP94 = false;
    consensus.nTargetTimespan = 10 * 60;
    consensus.nProtocolV1RetargetingFixedTime = 1635954624;
    consensus.nProtocolV2Time = 1635954625;
    consensus.nProtocolV3Time = 1635954626;
    consensus.nStakeTimestampMask = 0xf; // 15
}

/**
 * Main network on which people trade goods and services.
 */
class CMainParams : public CChainParams {
public:
    CMainParams() {
        m_chain_type = ChainType::MAIN;
        SetKotiaRules(consensus);
        consensus.nMaxReorganizationDepth = 500;
        consensus.powLimit = uint256{"00000fffffffffffffffffffffffffffffffffffffffffffffffffffffffffff"};
        consensus.posLimit = uint256{"00000fffffffffffffffffffffffffffffffffffffffffffffffffffffffffff"};
        consensus.posLimitV2 = uint256{"00000fffffffffffffffffffffffffffffffffffffffffffffffffffffffffff"};
        consensus.nTargetSpacingV1 = 2 * 60;
        consensus.nTargetSpacing = 2 * 60;
        consensus.fPowAllowMinDifficultyBlocks = false;
        consensus.fPowNoRetargeting = false;
        consensus.fPoSNoRetargeting = false;
        // At every full thousand blocks the last 1000 staked ones decide. A staked block comes every two minutes,
        // so they are the work of about a day and a half. Then everybody has about a week to update.
        consensus.nRuleChangeActivationThreshold = 750; // 75%
        consensus.nMinerConfirmationWindow = 1000;
        consensus.nLockedInPeriods = 10;
        consensus.vDeployments[Consensus::DEPLOYMENT_NEWADDRESSES].nStartTime = 1798761600; // 2027-01-01 00:00:00 UTC

        // The work up to block 1567000. It was 685 blocks deep then, nodes do not go back that far (nMaxReorganizationDepth)
        consensus.nMinimumChainWork = uint256{"0000000000000000000000000000000000000000000002cb1ccd59e68c913f47"};
        consensus.defaultAssumeValid = uint256{};

        consensus.nLastPOWBlock = 1000000;
        consensus.nScryptReactivationTime = 1798761660; // 2027-01-01 00:01:00 UTC
        consensus.nCoinbaseMaturity = 20;

        pchMessageStart[0] = 0x3d;
        pchMessageStart[1] = 0xb5;
        pchMessageStart[2] = 0x80;
        pchMessageStart[3] = 0x00;
        nDefaultPort = 46174;
        m_assumed_blockchain_size = 3;

        genesis = CreateGenesisBlock(1635954624, 3843, 0x1e0fffff, 1, 0);
        consensus.hashGenesisBlock = genesis.GetHash();
        assert(consensus.hashGenesisBlock == uint256{"000008e4586479cd9dc5832b262414a60f152381e371cf7940ffe9f5aa4b80a0"});
        assert(genesis.hashMerkleRoot == uint256{"f0701c31be26a51c1c8d1bc857c4b49a5d54349ad912b42102ca2c0a164d1513"});

        vSeeds.emplace_back("node1.kotia.cash");
        vSeeds.emplace_back("node2.kotia.cash");
        vSeeds.emplace_back("secondnode.kotia.cash");

        base58Prefixes[PUBKEY_ADDRESS] = std::vector<unsigned char>(1,46);
        base58Prefixes[SCRIPT_ADDRESS] = std::vector<unsigned char>(1,45);
        base58Prefixes[SECRET_KEY] =     std::vector<unsigned char>(1,173);
        base58Prefixes[EXT_PUBLIC_KEY] = {0x04, 0x88, 0xB2, 0x1E};
        base58Prefixes[EXT_SECRET_KEY] = {0x04, 0x88, 0xAD, 0xE4};
        base58Prefixes[PQ_ADDRESS] =     std::vector<unsigned char>(1,58);
        m_bip44_coin_type = 10; // as in Electrum-Kotia

        bech32_hrp = "kot";
        m_p2mr_hrp = "qkot";
        m_cashaddr_prefix = "kotia";

        vFixedSeeds = std::vector<uint8_t>(std::begin(chainparams_seed_main), std::end(chainparams_seed_main));

        fDefaultConsistencyChecks = false;
        m_is_mockable_chain = false;

        checkpointData = {
            {
                {      0, uint256{"000008e4586479cd9dc5832b262414a60f152381e371cf7940ffe9f5aa4b80a0"}},
            }
        };

        // Do not add snapshots here before their hash has the times of the coins (see TxOutSer in
        // coinstats.cpp): staking depends on these times, and nobody would notice a wrong one.
        m_assumeutxo_data = {};

        // Counted in the whole chain up to block 1566053
        chainTxData = ChainTxData{
            // Data from RPC: getchaintxstats 21600 2d7ad66a917d07622d7c5a07a8173f19c1d4f20548c8cf5b5380707fe424cb6f
            .nTime    = 1798274400,
            .tx_count = 2763065,
            .dTxRate  = 0.01355648468537742,
        };
    }
};

/**
 * Testnet: public test network which is reset from time to time.
 */
class CTestNetParams : public CChainParams {
public:
    CTestNetParams() {
        m_chain_type = ChainType::TESTNET;
        SetKotiaRules(consensus);
        consensus.nMaxReorganizationDepth = 500;
        consensus.powLimit = uint256{"0000ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff"};
        consensus.posLimit = uint256{"00000fffffffffffffffffffffffffffffffffffffffffffffffffffffffffff"};
        consensus.posLimitV2 = uint256{"00000fffffffffffffffffffffffffffffffffffffffffffffffffffffffffff"};
        consensus.nTargetSpacingV1 = 2 * 60;
        consensus.nTargetSpacing = 2 * 60;
        consensus.fPowAllowMinDifficultyBlocks = true;
        consensus.fPowNoRetargeting = false;
        consensus.fPoSNoRetargeting = false;
        consensus.SegwitHeight = 1;
        consensus.PQHeight = 1;
        consensus.nRuleChangeActivationThreshold = 108; // 75% for test chains
        consensus.nMinerConfirmationWindow = 144;

        consensus.nMinimumChainWork = uint256{"0000000000000000000000000000000000000000000000000000000000100001"};
        consensus.defaultAssumeValid = uint256{};

        consensus.nLastPOWBlock = 0x7fffffff;
        consensus.nCoinbaseMaturity = 10;

        pchMessageStart[0] = 0x42;
        pchMessageStart[1] = 0x56;
        pchMessageStart[2] = 0x41;
        pchMessageStart[3] = 0xb1;
        nDefaultPort = 56174;
        m_assumed_blockchain_size = 1;

        genesis = CreateGenesisBlock(1635954624, 75365, 0x1f00ffff, 1, 0);
        consensus.hashGenesisBlock = genesis.GetHash();
        assert(consensus.hashGenesisBlock == uint256{"0000f268e5ae1e5cc6f2faba70d88d0382e26d438439a61c2f9668daddbc2edf"});
        assert(genesis.hashMerkleRoot == uint256{"f0701c31be26a51c1c8d1bc857c4b49a5d54349ad912b42102ca2c0a164d1513"});

        vFixedSeeds.clear();
        vSeeds.clear();
        vSeeds.emplace_back("node1.kotia.cash");
        vSeeds.emplace_back("liteworlds.quest");

        base58Prefixes[PUBKEY_ADDRESS] = std::vector<unsigned char>(1,66);
        base58Prefixes[SCRIPT_ADDRESS] = std::vector<unsigned char>(1,65);
        base58Prefixes[SECRET_KEY] =     std::vector<unsigned char>(1,239);
        base58Prefixes[EXT_PUBLIC_KEY] = {0x04, 0x35, 0x87, 0xCF};
        base58Prefixes[EXT_SECRET_KEY] = {0x04, 0x35, 0x83, 0x94};
        base58Prefixes[PQ_ADDRESS] =     std::vector<unsigned char>(1,58);

        bech32_hrp = "tkot";
        m_p2mr_hrp = "tqkot";
        m_cashaddr_prefix = "kottest";

        fDefaultConsistencyChecks = false;
        m_is_mockable_chain = false;

        checkpointData = {
            {
                {0, uint256{"0000f268e5ae1e5cc6f2faba70d88d0382e26d438439a61c2f9668daddbc2edf"}},
            }
        };

        m_assumeutxo_data = {};

        chainTxData = ChainTxData{
            .nTime    = 0,
            .tx_count = 0,
            .dTxRate  = 0,
        };
    }
};

/**
 * Regression test: intended for private networks only. Has minimal difficulty to ensure that
 * blocks can be found instantly.
 */
class CRegTestParams : public CChainParams
{
public:
    explicit CRegTestParams(const RegTestOptions& opts)
    {
        m_chain_type = ChainType::REGTEST;
        SetKotiaRules(consensus);
        consensus.nMaxReorganizationDepth = 50;
        consensus.powLimit = uint256{"0000ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff"};
        consensus.posLimit = uint256{"00000fffffffffffffffffffffffffffffffffffffffffffffffffffffffffff"};
        consensus.posLimitV2 = uint256{"00000fffffffffffffffffffffffffffffffffffffffffffffffffffffffffff"};
        consensus.nTargetSpacingV1 = 64;
        consensus.nTargetSpacing = 2 * 60;
        consensus.fPowAllowMinDifficultyBlocks = true;
        consensus.fPowNoRetargeting = true;
        consensus.fPoSNoRetargeting = true;
        consensus.SegwitHeight = 0; // Always active unless overridden
        consensus.PQHeight = 0;
        consensus.nRuleChangeActivationThreshold = 108; // 75% for regtest
        consensus.nMinerConfirmationWindow = 144; // Faster than normal for regtest (144 instead of 2016)
        consensus.vDeployments[Consensus::DEPLOYMENT_TESTDUMMY].nStartTime = 0;

        consensus.nMinimumChainWork = uint256{};
        consensus.defaultAssumeValid = uint256{};

        consensus.nLastPOWBlock = 1000;
        consensus.nCoinbaseMaturity = 10;

        pchMessageStart[0] = 0x3d;
        pchMessageStart[1] = 0xb5;
        pchMessageStart[2] = 0x80;
        pchMessageStart[3] = 0x06;
        nDefaultPort = 35714;
        m_assumed_blockchain_size = 0;

        if (opts.low_difficulty) {
            consensus.powLimit = uint256{"7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff"};
            consensus.posLimit = consensus.powLimit;
            consensus.posLimitV2 = consensus.powLimit;
        }
        if (opts.last_pow_block) consensus.nLastPOWBlock = *opts.last_pow_block;

        for (const auto& [deployment_pos, version_bits_params] : opts.version_bits_parameters) {
            consensus.vDeployments[deployment_pos].nStartTime = version_bits_params.start_time;
            consensus.vDeployments[deployment_pos].nTimeout = version_bits_params.timeout;
            consensus.vDeployments[deployment_pos].min_activation_height = version_bits_params.min_activation_height;
            if (deployment_pos == Consensus::DEPLOYMENT_NEWADDRESSES) {
                // The blocks decide as on the main network, unless there is a height too
                consensus.SegwitHeight = std::numeric_limits<int>::max();
                consensus.PQHeight = std::numeric_limits<int>::max();
            }
        }

        for (const auto& [dep, height] : opts.activation_heights) {
            switch (dep) {
            case Consensus::BuriedDeployment::DEPLOYMENT_SEGWIT:
            case Consensus::BuriedDeployment::DEPLOYMENT_TAPROOT:
                consensus.SegwitHeight = int{height};
                break;
            case Consensus::BuriedDeployment::DEPLOYMENT_PQ:
                consensus.PQHeight = int{height};
                break;
            case Consensus::BuriedDeployment::DEPLOYMENT_CSV:
                consensus.CSVHeight = int{height};
                break;
            }
        }

        genesis = CreateGenesisBlock(1635954624, 75365, 0x1f00ffff, 1, 0);
        consensus.hashGenesisBlock = genesis.GetHash();
        assert(consensus.hashGenesisBlock == uint256{"0000f268e5ae1e5cc6f2faba70d88d0382e26d438439a61c2f9668daddbc2edf"});
        assert(genesis.hashMerkleRoot == uint256{"f0701c31be26a51c1c8d1bc857c4b49a5d54349ad912b42102ca2c0a164d1513"});

        vFixedSeeds.clear(); //!< Regtest mode doesn't have any fixed seeds.
        vSeeds.clear();
        vSeeds.emplace_back("dummySeed.invalid.");

        fDefaultConsistencyChecks = true;
        m_is_mockable_chain = true;

        checkpointData = {
            {
                {0, uint256{"0000f268e5ae1e5cc6f2faba70d88d0382e26d438439a61c2f9668daddbc2edf"}},
            }
        };

        m_assumeutxo_data = {
            {   // For use by unit tests
                .height = 110,
                .hash_serialized = AssumeutxoHash{uint256{"7bd195bb5b7006742f0d3c2590a7d04030d84bd022d25e940e895379a690d5ea"}},
                .m_chain_tx_count = 111,
                .blockhash = consteval_ctor(uint256{"569e4c5ce5c7daccd0782c9facdcde1edecb431394748b0b6e05e21395d9b132"}),
            },
            {
                // For use by test/functional/feature_assumeutxo.py
                .height = 299,
                .hash_serialized = AssumeutxoHash{uint256{"5aba7143078099d8796b40adea0d75374e2ce4634bd54caf1c52ce7965d1e1d2"}},
                .m_chain_tx_count = 334,
                .blockhash = consteval_ctor(uint256{"c76e1b28b7dfcbb94c6fea3a85398b8bbf867c2a96d4f6c5f53240648f40b3ee"}),
            },
        };

        chainTxData = ChainTxData{
            0,
            0,
            0
        };

        base58Prefixes[PUBKEY_ADDRESS] = std::vector<unsigned char>(1,66);
        base58Prefixes[SCRIPT_ADDRESS] = std::vector<unsigned char>(1,65);
        base58Prefixes[SECRET_KEY] =     std::vector<unsigned char>(1,193);
        base58Prefixes[EXT_PUBLIC_KEY] = {0x04, 0x88, 0xB2, 0x1E};
        base58Prefixes[EXT_SECRET_KEY] = {0x04, 0x88, 0xAD, 0xE4};
        base58Prefixes[PQ_ADDRESS] =     std::vector<unsigned char>(1,58);

        bech32_hrp = "kotrt";
        m_p2mr_hrp = "qkotrt";
        m_cashaddr_prefix = "kotreg";
    }
};

std::unique_ptr<const CChainParams> CChainParams::SigNet(const SigNetOptions& options)
{
    throw std::runtime_error("Kotia has no signet");
}

std::unique_ptr<const CChainParams> CChainParams::RegTest(const RegTestOptions& options)
{
    return std::make_unique<const CRegTestParams>(options);
}

std::unique_ptr<const CChainParams> CChainParams::Main()
{
    return std::make_unique<const CMainParams>();
}

std::unique_ptr<const CChainParams> CChainParams::TestNet()
{
    return std::make_unique<const CTestNetParams>();
}

std::unique_ptr<const CChainParams> CChainParams::TestNet4()
{
    throw std::runtime_error("Kotia has no testnet4");
}

std::vector<int> CChainParams::GetAvailableSnapshotHeights() const
{
    std::vector<int> heights;
    heights.reserve(m_assumeutxo_data.size());

    for (const auto& data : m_assumeutxo_data) {
        heights.emplace_back(data.height);
    }
    return heights;
}

std::optional<ChainType> GetNetworkForMagic(const MessageStartChars& message)
{
    // Kotia has no testnet4 and no signet
    const auto mainnet_msg = CChainParams::Main()->MessageStart();
    const auto testnet_msg = CChainParams::TestNet()->MessageStart();
    const auto regtest_msg = CChainParams::RegTest({})->MessageStart();

    if (std::equal(message.begin(), message.end(), mainnet_msg.data())) {
        return ChainType::MAIN;
    } else if (std::equal(message.begin(), message.end(), testnet_msg.data())) {
        return ChainType::TESTNET;
    } else if (std::equal(message.begin(), message.end(), regtest_msg.data())) {
        return ChainType::REGTEST;
    }
    return std::nullopt;
}
