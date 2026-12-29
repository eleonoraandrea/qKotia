// Copyright (c) 2026 The Kotia developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

// The rules that make a block of the Kotia chain differ from one of Bitcoin or Blackcoin.

#include <addresstype.h>
#include <chain.h>
#include <chainparams.h>
#include <coins.h>
#include <consensus/merkle.h>
#include <consensus/tx_verify.h>
#include <consensus/validation.h>
#include <deploymentstatus.h>
#include <hash.h>
#include <key.h>
#include <node/miner.h>
#include <policy/policy.h>
#include <pos.h>
#include <pow.h>
#include <pqkey.h>
#include <primitives/block.h>
#include <primitives/transaction.h>
#include <script/interpreter.h>
#include <script/sign.h>
#include <script/signingprovider.h>
#include <script/solver.h>
#include <streams.h>
#include <test/util/setup_common.h>
#include <util/strencodings.h>
#include <util/time.h>
#include <validation.h>

#include <limits>
#include <string>
#include <vector>

#include <boost/test/unit_test.hpp>

namespace {

// Block 900619, mined
const std::string MINED_BLOCK{"00000020e92facdc3092cf16ad5ec325cf81f8afc171b74d544db410ccbb92ea6d79f8750a97c8d105f6e3da3b0a85d3d67a0eff72ed55eb9e911238f895697d24d351a9ad29e5653932031c18002d150101000000ad29e565010000000000000000000000000000000000000000000000000000000000000000ffffffff18030bbe0d04ad29e565088100039a1a0000007969696d7000000000000100e40b54020000002321025aa489b419c8800ef8d59bb806f2725a5ff79ad9fe5c05622ef49addc58eae4cac0000000000"};
// Block 1515664, staked
const std::string STAKED_BLOCK{"000000201852dc43d43f1a30215ce93b3cd2d672e61919952b49788055e963683047c884d8bc4b0a0a83a5a9c73d16c588d62cddce042baee10d38294a4d64a1229f09d5906fbf6a2ba6091a000000000201000000906fbf6a010000000000000000000000000000000000000000000000000000000000000000ffffffff050390201700ffffffff010000000000000000000000000001000000906fbf6a01289cfa0d3d0b2517bd2580e39e1773c6e2319d72c4f2ec8c8fa9c34ddfaa1fa20100000047463043021f38eaf6eb68d53920ebd1db87dbd66cf48b946aaf491adb01b6df2daa18d583022072fbffac784b1feeccbc8a41ca90827de11d34138c993921dc392c974b3402c301ffffffff0200000000000000000040a7cb3a0d000000232102a6063e4ec6d22365e30a4fce44d96d0d75667f9995efa5b80c7fa427cbaac513ac0000000045304302205263c105b9a22bc9de073d00cd118b034245bc3de578bcdbd96e463ff2d1122d021f628e81c9e2a06b68818249cda845598734a7d3415d256f2c7def58f7c7cb40"};

CBlock ReadBlock(const std::string& hex)
{
    CBlock block;
    DataStream stream{ParseHex(hex)};
    stream >> TX_WITH_WITNESS(block);
    BOOST_CHECK(stream.empty());
    DataStream again;
    again << TX_WITH_WITNESS(block);
    BOOST_CHECK_EQUAL(HexStr(again), hex);
    return block;
}

CPQKey TestPQKey(unsigned char first)
{
    CPQSeed seed(MLDSA44_SEED_SIZE);
    for (size_t i = 0; i < seed.size(); ++i) seed[i] = first + i;
    CPQKey key;
    BOOST_REQUIRE(key.SetSeed(seed));
    return key;
}

} // namespace

BOOST_FIXTURE_TEST_SUITE(kotia_tests, TestingSetup)

BOOST_AUTO_TEST_CASE(blocks_of_the_main_network)
{
    const Consensus::Params& consensus = Params().GetConsensus();
    Chainstate& chainstate = m_node.chainman->ActiveChainstate();

    CBlock mined{ReadBlock(MINED_BLOCK)};
    BOOST_CHECK_EQUAL(mined.GetHash().ToString(), "369a4924a39c241de15c2b370f1ed00c9c108097b376750f184c8f8ecf9e3379");
    BOOST_CHECK(mined.IsProofOfWork());
    BOOST_CHECK(CheckProofOfWork(mined.GetPoWHash(), mined.nBits, consensus));
    BlockValidationState state;
    BOOST_CHECK(CheckBlock(mined, state, consensus, chainstate));
    mined.fChecked = false;
    ++mined.nNonce;
    BOOST_CHECK(!CheckBlock(mined, state, consensus, chainstate));
    BOOST_CHECK_EQUAL(state.GetRejectReason(), "high-hash");

    CBlock staked{ReadBlock(STAKED_BLOCK)};
    BOOST_CHECK_EQUAL(staked.GetHash().ToString(), "68098aae23edb3a735af80917b7e86174d2e06b7716bd5b5e5610cbdb272282d");
    BOOST_CHECK(staked.IsProofOfStake());
    BOOST_CHECK(!CheckProofOfWork(staked.GetPoWHash(), staked.nBits, consensus));
    state = {};
    BOOST_CHECK(CheckBlock(staked, state, consensus, chainstate));
    staked.fChecked = false;
    staked.vchBlockSig[10] ^= 1;
    BOOST_CHECK(!CheckBlock(staked, state, consensus, chainstate));
    BOOST_CHECK_EQUAL(state.GetRejectReason(), "bad-blk-signature");
}

// Nothing but the block itself goes over the wire, a header has 80 bytes
BOOST_AUTO_TEST_CASE(headers_have_eighty_bytes)
{
    const CBlock block{ReadBlock(STAKED_BLOCK)};
    BOOST_CHECK_EQUAL(GetSerializeSize(block.GetBlockHeader()), 80U);
    // The headers message sends blocks without transactions and without signature
    BOOST_CHECK_EQUAL(GetSerializeSize(TX_NO_WITNESS(CBlock{block.GetBlockHeader()})), 82U);
}

BOOST_AUTO_TEST_CASE(every_transaction_has_a_time)
{
    for (const uint32_t version : {0U, 1U, 2U, 3U, 0xffffffffU}) {
        CMutableTransaction mtx;
        mtx.version = version;
        mtx.nTime = 1700000016;
        mtx.vin.emplace_back(COutPoint{Txid::FromUint256(uint256{7}), 1});
        mtx.vout.emplace_back(COIN, CScript() << OP_1);
        DataStream stream;
        stream << TX_WITH_WITNESS(mtx);
        BOOST_CHECK_EQUAL(stream.size(), 4U + 4 + 1 + 41 + 1 + 10 + 4);
        const CTransaction tx{deserialize, TX_WITH_WITNESS, stream};
        BOOST_CHECK_EQUAL(tx.version, version);
        BOOST_CHECK_EQUAL(tx.nTime, 1700000016U);

        // The time is signed
        const uint256 before{SignatureHash(CScript() << OP_1, mtx, 0, SIGHASH_ALL, 0, SigVersion::BASE)};
        ++mtx.nTime;
        BOOST_CHECK(SignatureHash(CScript() << OP_1, mtx, 0, SIGHASH_ALL, 0, SigVersion::BASE) != before);
        BOOST_CHECK(CTransaction{mtx}.GetHash() != tx.GetHash());
    }
}

BOOST_AUTO_TEST_CASE(mined_blocks_end_and_come_back)
{
    const Consensus::Params& consensus = Params().GetConsensus();
    BOOST_CHECK_EQUAL(consensus.nLastPOWBlock, 1000000);
    BOOST_CHECK_EQUAL(consensus.nScryptReactivationTime, 1798761660); // 2027-01-01 00:01:00 UTC

    CBlockHeader stake_header;
    stake_header.nVersion = 0x20000000;
    CBlockHeader work_header;
    work_header.nVersion = 0x20000000 | SCRYPT_POW_VERSION_BIT;

    // Eleven blocks, of which the last five are newer than the date and the sixth is as new
    std::vector<CBlockIndex> blocks(11);
    for (size_t i = 0; i < blocks.size(); ++i) {
        blocks[i].pprev = i ? &blocks[i - 1] : nullptr;
        blocks[i].nHeight = 1700000 + i;
        blocks[i].nTime = consensus.nScryptReactivationTime + (int64_t(i) - 5) * 16;
    }
    CBlockIndex& tip = blocks.back();
    BOOST_CHECK_EQUAL(tip.GetMedianTimeOfLastBlocks(), consensus.nScryptReactivationTime);
    BOOST_CHECK(IsProofOfWorkAllowed(&tip, consensus));
    BOOST_CHECK(GetHeaderProof(work_header, &tip, consensus) == HeaderProof::WORK);
    BOOST_CHECK(GetHeaderProof(stake_header, &tip, consensus) == HeaderProof::STAKE);

    // One second earlier nothing changes, no matter how new the last block is
    blocks[5].nTime -= 1;
    BOOST_CHECK(tip.GetBlockTime() > consensus.nScryptReactivationTime);
    BOOST_CHECK(!IsProofOfWorkAllowed(&tip, consensus));
    BOOST_CHECK(GetHeaderProof(work_header, &tip, consensus) == HeaderProof::STAKE);
    BOOST_CHECK(GetHeaderProof(stake_header, &tip, consensus) == HeaderProof::STAKE);

    // Block 1000000 is the last one that may be mined, and its header does not say what it is
    CBlockIndex parent;
    parent.nTime = 1717185620;
    parent.nHeight = 999999;
    BOOST_CHECK(IsProofOfWorkAllowed(&parent, consensus));
    BOOST_CHECK(GetHeaderProof(stake_header, &parent, consensus) == HeaderProof::UNKNOWN);
    BOOST_CHECK(GetHeaderProof(work_header, &parent, consensus) == HeaderProof::UNKNOWN);
    parent.nHeight = 1000000;
    BOOST_CHECK(!IsProofOfWorkAllowed(&parent, consensus));
    BOOST_CHECK(GetHeaderProof(work_header, &parent, consensus) == HeaderProof::STAKE);
}

// Only mined blocks need hashes, and the old ones say nothing about the miners after the pause
BOOST_AUTO_TEST_CASE(hashes_per_second_of_the_miners)
{
    Consensus::Params consensus{Params().GetConsensus()};
    consensus.nLastPOWBlock = 20;
    std::vector<CBlockIndex> blocks(60);
    const auto add = [&](const int height, const int64_t time, const bool staked) {
        CBlockIndex& block{blocks.at(height)};
        block.pprev = height ? &blocks[height - 1] : nullptr;
        block.nHeight = height;
        block.nTime = time;
        // A staked block weighs far more
        block.nBits = staked ? 0x1a00ffff : 0x1e0fffff;
        if (staked) block.SetProofOfStake();
    };
    const auto estimate = [&](const int height, const int lookup) { return EstimateNetworkHashPS(&blocks.at(height), lookup, consensus); };
    const double work{0x100001}; // of a mined block
    const int64_t again{consensus.nScryptReactivationTime};

    // Every other block is a mined one, and there is one per minute
    for (int height = 0; height <= 20; ++height) add(height, again - 1000000 + height * 60, height % 2 == 1);
    BOOST_CHECK_EQUAL(estimate(0, 120), 0);
    BOOST_CHECK_EQUAL(estimate(1, 120), 0);
    BOOST_CHECK_EQUAL(estimate(2, 120), work / 120);
    BOOST_CHECK_EQUAL(estimate(20, 3), 3 * work / 360);
    BOOST_CHECK_EQUAL(estimate(19, 3), 3 * work / 360);
    BOOST_CHECK_EQUAL(estimate(20, 1000), 10 * work / 1200);
    // Since the last change of the difficulty: 18 % 5 + 1
    BOOST_CHECK_EQUAL(consensus.DifficultyAdjustmentInterval(), 5);
    BOOST_CHECK_EQUAL(estimate(19, -1), 4 * work / 480);

    // In the pause nothing changes
    for (int height = 21; height <= 40; ++height) add(height, again + (height - 41) * 16, true);
    BOOST_CHECK_EQUAL(estimate(21, 3), 3 * work / 360);
    BOOST_CHECK_EQUAL(estimate(40, 3), 3 * work / 360);

    // After it only the new blocks count, and there have to be two of them
    for (int height = 41; height <= 50; ++height) add(height, again + (height - 41) * 16, height != 48 && height != 50);
    BOOST_CHECK(!IsProofOfWorkAllowed(&blocks[45], consensus));
    BOOST_CHECK_EQUAL(estimate(45, 3), 3 * work / 360);
    BOOST_CHECK(IsProofOfWorkAllowed(&blocks[46], consensus));
    for (const int height : {46, 47, 48, 49}) BOOST_CHECK_EQUAL(estimate(height, 120), 0);
    for (const int lookup : {-1, 1, 120}) BOOST_CHECK_EQUAL(estimate(50, lookup), work / 32);
}

// No transaction is newer than its block
BOOST_AUTO_TEST_CASE(no_transaction_is_newer_than_its_block)
{
    const Consensus::Params& consensus = Params().GetConsensus();
    CMutableTransaction payment;
    payment.vin.emplace_back(COutPoint{Txid::FromUint256(uint256{7}), 1});
    payment.vout.emplace_back(COIN, CScript() << OP_1);

    for (const std::string& hex : {MINED_BLOCK, STAKED_BLOCK}) {
        CBlock block{ReadBlock(hex)};
        const auto check = [&](const CMutableTransaction& tx) {
            block.vtx.push_back(MakeTransactionRef(tx));
            block.hashMerkleRoot = BlockMerkleRoot(block);
            BlockValidationState state;
            const bool ok{CheckBlock(block, state, consensus, m_node.chainman->ActiveChainstate(), /*fCheckPOW=*/false, /*fCheckMerkleRoot=*/true, /*fCheckSig=*/false)};
            BOOST_CHECK_EQUAL(ok, state.IsValid());
            return state.GetRejectReason();
        };
        payment.nTime = block.nTime;
        BOOST_CHECK_EQUAL(check(payment), "");
        ++payment.vin[0].prevout.n;
        ++payment.nTime;
        BOOST_CHECK_EQUAL(check(payment), "bad-tx-time");
        --payment.nTime;
    }
}

// The second output of the coinstake says which key signs the block, with or without paying to it
BOOST_AUTO_TEST_CASE(key_of_a_staked_block)
{
    const CKey key{GenerateRandomKey()};
    const std::vector<unsigned char> pubkey{ToByteVector(key.GetPubKey())};
    const auto check = [&](const CScript& script) {
        CBlock block{ReadBlock(STAKED_BLOCK)};
        CMutableTransaction coinstake{*block.vtx[1]};
        coinstake.vout[1].scriptPubKey = script;
        block.vtx[1] = MakeTransactionRef(coinstake);
        block.hashMerkleRoot = BlockMerkleRoot(block);
        BOOST_REQUIRE(key.Sign(block.GetHash(), block.vchBlockSig));
        BlockValidationState state;
        const bool ok{CheckBlock(block, state, Params().GetConsensus(), m_node.chainman->ActiveChainstate(), /*fCheckPOW=*/false, /*fCheckMerkleRoot=*/true, /*fCheckSig=*/true)};
        BOOST_CHECK_EQUAL(ok, state.IsValid());
        return state.GetRejectReason();
    };
    // Scripts with the key pushed the short way and with a separate length
    const auto script = [&](std::vector<unsigned char> raw, bool long_push, std::vector<unsigned char> end) {
        if (long_push) raw.push_back(OP_PUSHDATA1);
        raw.push_back(pubkey.size());
        raw.insert(raw.end(), pubkey.begin(), pubkey.end());
        raw.insert(raw.end(), end.begin(), end.end());
        return CScript{raw.begin(), raw.end()};
    };

    for (const bool long_push : {false, true}) {
        BOOST_CHECK_EQUAL(check(script({}, long_push, {OP_CHECKSIG})), "");
        BOOST_CHECK_EQUAL(check(script({OP_RETURN}, long_push, {})), "");
        BOOST_CHECK_EQUAL(check(script({OP_RETURN}, long_push, {2, 0xab, 0xcd})), "");
        // Something else follows
        BOOST_CHECK_EQUAL(check(script({}, long_push, {})), "bad-blk-signature");
        BOOST_CHECK_EQUAL(check(script({}, long_push, {OP_CHECKSIG, OP_NOP})), "bad-blk-signature");
        BOOST_CHECK_EQUAL(check(script({OP_RETURN}, long_push, {OP_CHECKSIG})), "bad-blk-signature");
        BOOST_CHECK_EQUAL(check(script({OP_RETURN}, long_push, {OP_PUSHDATA1})), "bad-blk-signature");
        // The key is not the first thing behind OP_RETURN
        BOOST_CHECK_EQUAL(check(script({OP_RETURN, 1, 0xab}, long_push, {})), "bad-blk-signature");
    }
    BOOST_CHECK_EQUAL(check(GetScriptForDestination(PKHash(key.GetPubKey()))), "bad-blk-signature");
    BOOST_CHECK_EQUAL(check(CScript() << OP_RETURN), "bad-blk-signature");
    BOOST_CHECK_EQUAL(check(GetScriptForRawPubKey(GenerateRandomKey().GetPubKey())), "bad-blk-signature");
}

BOOST_AUTO_TEST_CASE(empty_outputs_are_no_coins)
{
    CMutableTransaction mtx;
    mtx.nTime = 1700000016;
    mtx.vin.emplace_back(COutPoint{Txid::FromUint256(uint256{7}), 1});
    mtx.vout.emplace_back(0, CScript{});
    mtx.vout.emplace_back(0, CScript() << OP_1);
    mtx.vout.emplace_back(COIN, CScript() << OP_RETURN);
    mtx.vout.emplace_back(COIN, CScript{});
    const CTransaction tx{mtx};

    CCoinsView base;
    CCoinsViewCache view{&base};
    AddCoins(view, tx, 100);
    BOOST_CHECK(!view.HaveCoin(COutPoint{tx.GetHash(), 0}));
    BOOST_CHECK(view.HaveCoin(COutPoint{tx.GetHash(), 1}));
    BOOST_CHECK(!view.HaveCoin(COutPoint{tx.GetHash(), 2}));
    BOOST_CHECK(view.HaveCoin(COutPoint{tx.GetHash(), 3}));
    BOOST_CHECK_EQUAL(view.AccessCoin(COutPoint{tx.GetHash(), 1}).nTime, 1700000016);
}

// A transaction is not older than the coins it spends. The wallet waits until a reward has
// matured, the network does not ask for it.
BOOST_AUTO_TEST_CASE(age_of_spent_coins)
{
    const auto check = [](uint32_t coin_time, uint32_t tx_time) {
        CCoinsView base;
        CCoinsViewCache view{&base};
        const COutPoint reward{Txid::FromUint256(uint256{7}), 0};
        view.AddCoin(reward, Coin{CTxOut{100 * COIN, CScript() << OP_1}, 500, /*fCoinBaseIn=*/true, /*fCoinStakeIn=*/false, int(coin_time)}, false);
        CMutableTransaction mtx;
        mtx.nTime = tx_time;
        mtx.vin.emplace_back(reward);
        mtx.vout.emplace_back(100 * COIN, CScript() << OP_1);
        TxValidationState state;
        CAmount fee{0};
        (void)Consensus::CheckTxInputs(CTransaction{mtx}, state, view, /*nSpendHeight=*/501, fee);
        return state.GetRejectReason();
    };
    BOOST_CHECK_EQUAL(check(1700000000, 1700000000), "");
    BOOST_CHECK_EQUAL(check(1700000001, 1700000000), "bad-txns-time-earlier-than-input");
}

BOOST_AUTO_TEST_CASE(q_address_rule)
{
    const CPQKey key{TestPQKey(1)};
    std::vector<unsigned char> pubkey;
    BOOST_REQUIRE(key.GetPubKey(pubkey));
    FlatSigningProvider provider;
    const CPQKeyID id{GetPQKeyID(pubkey)};
    provider.pq_keys.emplace(id, key);
    provider.pq_pubkeys.emplace(id, pubkey);

    const CScript q_script{GetScriptForDestination(PQKeyHash{id})};
    BOOST_CHECK_EQUAL(q_script.size(), 22U);
    BOOST_CHECK(q_script.IsPayToPQKeyHash());
    std::vector<std::vector<unsigned char>> solutions;
    BOOST_CHECK(Solver(q_script, solutions) == TxoutType::PQKEYHASH);

    CMutableTransaction mtx;
    mtx.nTime = 1700000016;
    mtx.vin.emplace_back(COutPoint{Txid::FromUint256(uint256{7}), 0});
    mtx.vout.emplace_back(COIN, CScript() << OP_1);
    SignatureData sigdata;
    BOOST_REQUIRE(SignSignature(provider, q_script, mtx, 0, COIN, SIGHASH_ALL, sigdata));
    BOOST_CHECK_EQUAL(mtx.vin[0].scriptSig.size(), PQ_SCRIPTSIG_SIZE);
    BOOST_CHECK_EQUAL(GetSerializeSize(mtx.vin[0]), PQ_INPUT_SIZE);

    const auto verify = [&](const CMutableTransaction& tx, const CScript& script_sig, unsigned int flags = SCRIPT_VERIFY_P2SH | SCRIPT_VERIFY_CHECKPQ) {
        const CTransaction spend{tx};
        ScriptError error;
        const bool ok{VerifyScript(script_sig, q_script, nullptr, flags, TransactionSignatureChecker{&spend, 0, COIN, MissingDataBehavior::FAIL}, &error)};
        BOOST_CHECK_EQUAL(ok, error == SCRIPT_ERR_OK);
        return error;
    };
    const CScript good{mtx.vin[0].scriptSig};
    BOOST_CHECK(verify(mtx, good) == SCRIPT_ERR_OK);
    BOOST_CHECK(verify(mtx, good, MANDATORY_SCRIPT_VERIFY_FLAGS) == SCRIPT_ERR_OK);
    BOOST_CHECK(verify(mtx, good, STANDARD_SCRIPT_VERIFY_FLAGS) == SCRIPT_ERR_OK);

    // The signature is about the whole transaction, including its time
    CMutableTransaction other{mtx};
    ++other.nTime;
    BOOST_CHECK(verify(other, good) == SCRIPT_ERR_EVAL_FALSE);
    other = mtx;
    --other.vout[0].nValue;
    BOOST_CHECK(verify(other, good) == SCRIPT_ERR_EVAL_FALSE);
    other = mtx;
    other.vin.emplace_back(COutPoint{Txid::FromUint256(uint256{8}), 0});
    BOOST_CHECK(verify(other, good) == SCRIPT_ERR_EVAL_FALSE);

    // Take the scriptSig apart and put it together again in many wrong ways
    std::vector<std::vector<unsigned char>> parts;
    BOOST_REQUIRE(EvalScript(parts, good, SCRIPT_VERIFY_NONE, BaseSignatureChecker{}, SigVersion::BASE));
    BOOST_REQUIRE_EQUAL(parts.size(), 8U);
    const auto join = [](const std::vector<std::vector<unsigned char>>& items) {
        CScript script;
        for (const auto& item : items) script << item;
        return script;
    };
    BOOST_CHECK(join(parts) == good);
    for (size_t i = 0; i < parts.size(); ++i) {
        auto wrong{parts};
        wrong[i][wrong[i].size() / 2] ^= 1;
        BOOST_CHECK(verify(mtx, join(wrong)) == SCRIPT_ERR_EVAL_FALSE);
        wrong = parts;
        wrong[i].pop_back();
        BOOST_CHECK(verify(mtx, join(wrong)) == SCRIPT_ERR_INVALID_STACK_OPERATION);
        wrong = parts;
        wrong.erase(wrong.begin() + i);
        BOOST_CHECK(verify(mtx, join(wrong)) == SCRIPT_ERR_INVALID_STACK_OPERATION);
        wrong = parts;
        wrong.insert(wrong.begin() + i, std::vector<unsigned char>{});
        BOOST_CHECK(verify(mtx, join(wrong)) == SCRIPT_ERR_INVALID_STACK_OPERATION);
    }
    BOOST_CHECK(verify(mtx, CScript{}) == SCRIPT_ERR_INVALID_STACK_OPERATION);

    // The key of somebody else
    const CPQKey other_key{TestPQKey(2)};
    std::vector<unsigned char> other_pubkey;
    BOOST_REQUIRE(other_key.GetPubKey(other_pubkey));
    const auto sign = [&](const CPQKey& with_key, const std::vector<unsigned char>& with_pubkey, const CScript& script_code) {
        std::vector<unsigned char> signature;
        BOOST_REQUIRE(with_key.Sign(SignatureHash(script_code, mtx, 0, SIGHASH_ALL, COIN, SigVersion::BASE), signature));
        CScript script_sig;
        for (const auto& data : {with_pubkey, signature}) {
            for (size_t pos = 0; pos < data.size(); pos += MAX_SCRIPT_ELEMENT_SIZE) {
                script_sig << std::vector<unsigned char>(data.begin() + pos, data.begin() + std::min<size_t>(pos + MAX_SCRIPT_ELEMENT_SIZE, data.size()));
            }
        }
        return script_sig;
    };
    BOOST_CHECK(verify(mtx, sign(key, pubkey, q_script)) == SCRIPT_ERR_OK);
    BOOST_CHECK(verify(mtx, sign(other_key, other_pubkey, q_script)) == SCRIPT_ERR_EVAL_FALSE);

    // The signature is about the whole script, also about what comes after the check
    CScript longer{q_script};
    longer << OP_NOT << OP_NOT;
    const auto verify_longer = [&](const CScript& script_sig) {
        const CTransaction spend{mtx};
        return VerifyScript(script_sig, longer, nullptr, SCRIPT_VERIFY_P2SH | SCRIPT_VERIFY_CHECKPQ, TransactionSignatureChecker{&spend, 0, COIN, MissingDataBehavior::FAIL});
    };
    BOOST_CHECK(verify_longer(sign(key, pubkey, longer)));
    BOOST_CHECK(!verify_longer(sign(key, pubkey, q_script)));

    // Programs that do not know the rule take anything
    BOOST_CHECK(verify(mtx, CScript{}, SCRIPT_VERIFY_P2SH) == SCRIPT_ERR_OK);
}

// Q coins cost a block more signature checks than others
BOOST_AUTO_TEST_CASE(q_coins_count_as_a_hundred_signature_checks)
{
    CCoinsView base;
    CCoinsViewCache view{&base};
    CMutableTransaction mtx;
    for (unsigned int i = 0; i < 3; ++i) {
        const COutPoint coin{Txid::FromUint256(uint256{7}), i};
        view.AddCoin(coin, Coin{CTxOut{COIN, GetScriptForDestination(PQKeyHash{uint160{}})}, 1, false, false, 0}, false);
        mtx.vin.emplace_back(coin);
    }
    BOOST_CHECK_EQUAL(GetTransactionSigOpCost(CTransaction{mtx}, view, SCRIPT_VERIFY_P2SH | SCRIPT_VERIFY_CHECKPQ), 3 * 100 * WITNESS_SCALE_FACTOR);
    BOOST_CHECK_EQUAL(GetTransactionSigOpCost(CTransaction{mtx}, view, SCRIPT_VERIFY_P2SH), 0);
}

// Two rules that hold since the first block, although Bitcoin or Blackcoin do not have them
BOOST_AUTO_TEST_CASE(script_rules_since_the_first_block)
{
    const std::vector<unsigned char> secret(32, 1);
    CKey key;
    key.Set(secret.begin(), secret.end(), /*fCompressedIn=*/false);
    CMutableTransaction mtx;
    mtx.version = 2;
    mtx.vin.emplace_back(COutPoint{Txid::FromUint256(uint256{7}), 0});
    mtx.vin[0].nSequence = 10;
    mtx.vout.emplace_back(COIN, CScript() << OP_1);

    // A public key in the hybrid form (6 or 7 in front) is refused
    std::vector<unsigned char> pubkey{ToByteVector(key.GetPubKey())};
    for (const bool hybrid : {false, true}) {
        if (hybrid) pubkey[0] = 6 + (pubkey[64] & 1);
        const CScript script{CScript() << pubkey << OP_CHECKSIG};
        std::vector<unsigned char> signature;
        BOOST_REQUIRE(key.Sign(SignatureHash(script, mtx, 0, SIGHASH_ALL, COIN, SigVersion::BASE), signature));
        signature.push_back(SIGHASH_ALL);
        const CTransaction tx{mtx};
        ScriptError error;
        BOOST_CHECK_EQUAL(VerifyScript(CScript() << signature, script, nullptr, SCRIPT_VERIFY_P2SH | SCRIPT_VERIFY_DERKEY, TransactionSignatureChecker{&tx, 0, COIN, MissingDataBehavior::FAIL}, &error), !hybrid);
        if (hybrid) BOOST_CHECK(error == SCRIPT_ERR_PUBKEYTYPE);
    }

    // OP_CHECKSEQUENCEVERIFY compares with the sequence of the input
    for (const int64_t sequence : {10, 11}) {
        const CTransaction tx{mtx};
        const CScript script{CScript() << sequence << OP_CHECKSEQUENCEVERIFY};
        BOOST_CHECK_EQUAL(VerifyScript(CScript{}, script, nullptr, SCRIPT_VERIFY_P2SH | SCRIPT_VERIFY_CHECKSEQUENCEVERIFY, TransactionSignatureChecker{&tx, 0, COIN, MissingDataBehavior::FAIL}), sequence == 10);
    }
}

// Anyone can take the coins of SegWit, Taproot and P2MR as long as the blocks do not have to follow their rules
BOOST_AUTO_TEST_CASE(new_addresses_start_together)
{
    for (const ChainType chain : {ChainType::MAIN, ChainType::TESTNET, ChainType::REGTEST}) {
        const auto params{CreateChainParams(*m_node.args, chain)};
        const Consensus::Params& consensus{params->GetConsensus()};
        const int height{chain == ChainType::MAIN ? std::numeric_limits<int>::max() : chain == ChainType::TESTNET ? 1 : 0};
        for (const auto dep : {Consensus::DEPLOYMENT_SEGWIT, Consensus::DEPLOYMENT_TAPROOT}) {
            BOOST_CHECK_EQUAL(consensus.DeploymentHeight(dep), height);
            BOOST_CHECK(DeploymentEnabled(consensus, dep));
        }
        // The coins on Q... addresses are protected in every block
        BOOST_CHECK_EQUAL(consensus.DeploymentHeight(Consensus::DEPLOYMENT_PQ), 0);
        BOOST_CHECK(consensus.HasSegwit());
        BOOST_CHECK(!DeploymentEnabled(consensus, Consensus::DEPLOYMENT_CSV));
        // The stakers of the main network decide
        BOOST_CHECK_EQUAL(DeploymentEnabled(consensus, Consensus::DEPLOYMENT_NEWADDRESSES), chain == ChainType::MAIN);
    }
    // 750 of 1000 blocks, then ten times 1000 blocks for the others
    const Consensus::Params& consensus{Params().GetConsensus()};
    BOOST_CHECK_EQUAL(consensus.nRuleChangeActivationThreshold, 750U);
    BOOST_CHECK_EQUAL(consensus.nMinerConfirmationWindow, 1000U);
    BOOST_CHECK_EQUAL(consensus.nLockedInPeriods, 10);
    const auto& deployment{consensus.vDeployments[Consensus::DEPLOYMENT_NEWADDRESSES]};
    BOOST_CHECK_EQUAL(deployment.bit, 3);
    BOOST_CHECK_EQUAL(deployment.nStartTime, 1798761600); // 2027-01-01 00:00:00 UTC
    BOOST_CHECK_EQUAL(deployment.nTimeout, Consensus::BIP9Deployment::NO_TIMEOUT);
    BOOST_CHECK_EQUAL(deployment.min_activation_height, 0);

    // Until then nothing changes in a block
    BOOST_CHECK(!m_node.chainman->ActivationHeight(Consensus::DEPLOYMENT_SEGWIT));
    BOOST_CHECK_EQUAL(m_node.chainman->ActivationHeight(Consensus::DEPLOYMENT_PQ).value_or(-1), 0);
    CBlock block{ReadBlock(STAKED_BLOCK)};
    const CBlock before{block};
    m_node.chainman->GenerateCoinbaseCommitment(block, WITH_LOCK(::cs_main, return m_node.chainman->ActiveChain().Tip()));
    BOOST_CHECK_EQUAL(block.vtx[0]->GetHash().ToString(), before.vtx[0]->GetHash().ToString());
}

// A staked block has the commitment to its witnesses where versions without SegWit accept it
BOOST_FIXTURE_TEST_CASE(witness_commitment_of_a_staked_block, RegTestingSetup)
{
    ChainstateManager& chainman{*m_node.chainman};
    const CBlockIndex* tip{WITH_LOCK(::cs_main, return chainman.ActiveChain().Tip())};
    CBlock block{ReadBlock(STAKED_BLOCK)};
    const CBlock before{block};
    BOOST_REQUIRE(block.IsProofOfStake());
    BOOST_CHECK(!GetWitnessCommitment(block));

    const auto commitment{chainman.GenerateCoinbaseCommitment(block, tip)};
    BOOST_CHECK_EQUAL(commitment.size(), STAKED_WITNESS_COMMITMENT);
    BOOST_CHECK(block.vtx[0]->vout == before.vtx[0]->vout);
    BOOST_CHECK_EQUAL(HexStr(block.vtx[0]->vin[0].scriptSig), HexStr(before.vtx[0]->vin[0].scriptSig) + HexStr(commitment));
    BOOST_CHECK_LE(block.vtx[0]->vin[0].scriptSig.size(), 100U);
    const uint256 nonce{};
    uint256 expected{BlockWitnessMerkleRoot(block)};
    CHash256().Write(expected).Write(nonce).Finalize(expected);
    BOOST_CHECK_EQUAL(GetWitnessCommitment(block)->ToString(), expected.ToString());
    BOOST_CHECK(block.vtx[0]->vin[0].scriptWitness.stack == std::vector<std::vector<unsigned char>>{ToByteVector(nonce)});
    BOOST_CHECK(chainman.GenerateCoinbaseCommitment(block, tip).empty()); // It has one already
    block.hashMerkleRoot = BlockMerkleRoot(block);
    BOOST_CHECK(!IsBlockMutated(block, /*check_witness_root=*/true));

    // Every witness counts, also the one of the coinstake
    CBlock other{block};
    other.m_checked_witness_commitment = false; // It remembers the check from above
    CMutableTransaction coinstake{*other.vtx[1]};
    coinstake.vin[0].scriptWitness.stack.push_back({1});
    other.vtx[1] = MakeTransactionRef(coinstake);
    BOOST_CHECK(IsBlockMutated(other, /*check_witness_root=*/true));
    // The old commitment is replaced, not followed by another one
    node::RegenerateCommitments(other, chainman);
    BOOST_CHECK(!IsBlockMutated(other, /*check_witness_root=*/true));
    BOOST_CHECK_EQUAL(other.vtx[0]->vin[0].scriptSig.size(), block.vtx[0]->vin[0].scriptSig.size());
    BOOST_CHECK(GetWitnessCommitment(other) != GetWitnessCommitment(block));

    // Only the last 37 bytes are looked at
    CMutableTransaction coinbase{*block.vtx[0]};
    coinbase.vin[0].scriptSig << OP_0;
    other = block;
    other.vtx[0] = MakeTransactionRef(coinbase);
    BOOST_CHECK(!GetWitnessCommitment(other));
    coinbase.vin[0].scriptSig = CScript(commitment.begin(), commitment.end());
    other.vtx[0] = MakeTransactionRef(coinbase);
    BOOST_CHECK(GetWitnessCommitment(other) == GetWitnessCommitment(block));
    coinbase.vin[0].scriptSig = CScript(commitment.begin() + 1, commitment.end());
    other.vtx[0] = MakeTransactionRef(coinbase);
    BOOST_CHECK(!GetWitnessCommitment(other));

    // An output does not count in a staked block, and the scriptSig does not in a mined one
    coinbase.vout.emplace_back(0, CScript() << OP_RETURN << std::vector<unsigned char>(commitment.begin() + 1, commitment.end()));
    other.vtx[0] = MakeTransactionRef(coinbase);
    BOOST_CHECK_EQUAL(GetWitnessCommitmentIndex(other), 1);
    BOOST_CHECK(!GetWitnessCommitment(other));
    other.vtx.resize(1);
    BOOST_CHECK(GetWitnessCommitment(other) == GetWitnessCommitment(block));
    other.vtx[0] = block.vtx[0];
    BOOST_CHECK(!GetWitnessCommitment(other));
}

// After a day without blocks the stakers and miners must be able to go on, or the chain would stand still for good
BOOST_FIXTURE_TEST_CASE(the_chain_goes_on_after_a_standstill, TestChain100Setup)
{
    ChainstateManager& chainman{*m_node.chainman};
    CBlockIndex* tip{WITH_LOCK(cs_main, return chainman.ActiveTip())};
    const auto wait_until = [&](int64_t seconds) { SetMockTime(tip->GetBlockTime() + seconds); };
    constexpr int64_t DAY{24 * 60 * 60};

    // The tip is from today, no matter when it came
    wait_until(DAY);
    BOOST_CHECK(!chainman.IsCatchingUp());
    chainman.m_last_tip_change = NodeClock::now();
    BOOST_CHECK(!chainman.IsCatchingUp());

    // An old tip that came just now: there are more blocks to come
    wait_until(DAY + 1);
    BOOST_CHECK(chainman.IsCatchingUp());
    wait_until(DAY + 599);
    BOOST_CHECK(chainman.IsCatchingUp());
    // Nothing came for ten minutes
    wait_until(DAY + 600);
    BOOST_CHECK(!chainman.IsCatchingUp());

    // Another tip that is old
    BlockValidationState state;
    BOOST_CHECK(chainman.ActiveChainstate().InvalidateBlock(state, tip));
    BOOST_CHECK_EQUAL(WITH_LOCK(cs_main, return chainman.ActiveHeight()), 99);
    BOOST_CHECK(chainman.IsCatchingUp());
    // The next block is a new one
    CreateAndProcessBlock({}, CScript() << OP_TRUE);
    BOOST_CHECK_EQUAL(WITH_LOCK(cs_main, return chainman.ActiveTip()->GetBlockTime()), GetTime());
    BOOST_CHECK(!chainman.IsCatchingUp());
}

BOOST_AUTO_TEST_SUITE_END()
