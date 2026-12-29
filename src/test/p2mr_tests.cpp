// Copyright (c) 2026 The Kotia developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

// Outputs that pay to the Merkle root of a tree of scripts, and the ML-DSA-44 keys in these scripts. See doc/p2mr.md.

#include <addresstype.h>
#include <bech32.h>
#include <coins.h>
#include <crypto/sha256.h>
#include <key.h>
#include <key_io.h>
#include <outputtype.h>
#include <policy/policy.h>
#include <pqkey.h>
#include <primitives/transaction.h>
#include <script/descriptor.h>
#include <script/interpreter.h>
#include <script/sigcache.h>
#include <script/sign.h>
#include <script/signingprovider.h>
#include <script/solver.h>
#include <serialize.h>
#include <streams.h>
#include <test/data/bip360_vectors.json.h>
#include <test/data/p2mr_vectors.json.h>
#include <test/util/json.h>
#include <test/util/setup_common.h>
#include <univalue.h>
#include <util/strencodings.h>
#include <util/translation.h>
#include <util/vector.h>

#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include <boost/test/unit_test.hpp>

namespace {

using valtype = std::vector<unsigned char>;

constexpr unsigned int BLOCK_FLAGS{SCRIPT_VERIFY_P2SH | SCRIPT_VERIFY_WITNESS | SCRIPT_VERIFY_P2MR};

struct TestPQKey {
    CPQKey key;
    valtype pubkey;
    //! As it stands in a script
    valtype in_script;

    explicit TestPQKey(unsigned char first)
    {
        CPQSeed seed(MLDSA44_SEED_SIZE);
        for (size_t i = 0; i < seed.size(); ++i) seed[i] = first + i;
        BOOST_REQUIRE(key.SetSeed(seed));
        BOOST_REQUIRE(key.GetPubKey(pubkey));
        uint256 hash;
        CSHA256().Write(pubkey.data(), pubkey.size()).Finalize(hash.begin());
        in_script = Cat(valtype{0x44}, ToByteVector(hash));
    }
};

CScript PayTo(const uint256& merkle_root) { return CScript() << OP_2 << ToByteVector(merkle_root); }
uint256 LeafHash(const CScript& script, uint8_t version = TAPROOT_LEAF_TAPSCRIPT) { return ComputeTapleafHash(version, script); }

//! What the signature for a script covers besides the transaction
struct SignOptions {
    int hash_type{SIGHASH_DEFAULT};
    std::optional<valtype> annex{};
    uint32_t code_separator{0xFFFFFFFF};
};

//! A transaction with two inputs. The first one is the subject of the tests.
struct Spend {
    CMutableTransaction tx;
    std::vector<CTxOut> coins;

    explicit Spend(const CScript& script)
    {
        tx.nTime = 1700000016;
        tx.vin.emplace_back(COutPoint{Txid::FromUint256(uint256{7}), 0});
        tx.vin.emplace_back(COutPoint{Txid::FromUint256(uint256{8}), 1});
        coins.emplace_back(5 * COIN, script);
        coins.emplace_back(3 * COIN, CScript() << OP_1);
        tx.vout.emplace_back(4 * COIN, CScript() << OP_1);
        tx.vout.emplace_back(3 * COIN, CScript() << OP_2);
    }

    std::vector<valtype>& Stack() { return tx.vin[0].scriptWitness.stack; }

    uint256 SignatureHash(const CScript& script, const SignOptions& options = {}) const
    {
        PrecomputedTransactionData txdata;
        txdata.Init(tx, std::vector<CTxOut>{coins}, /*force=*/true);
        ScriptExecutionData execdata;
        execdata.m_annex_init = true;
        execdata.m_annex_present = options.annex.has_value();
        if (options.annex) execdata.m_annex_hash = (HashWriter{} << *options.annex).GetSHA256();
        execdata.m_codeseparator_pos_init = true;
        execdata.m_codeseparator_pos = options.code_separator;
        execdata.m_tapleaf_hash_init = true;
        execdata.m_tapleaf_hash = LeafHash(script);
        uint256 hash;
        BOOST_REQUIRE(SignatureHashSchnorr(hash, execdata, tx, 0, options.hash_type, SigVersion::P2MR, txdata, MissingDataBehavior::FAIL));
        return hash;
    }

    valtype Sign(const TestPQKey& key, const CScript& script, const SignOptions& options = {}) const
    {
        valtype signature;
        BOOST_REQUIRE(key.key.Sign(SignatureHash(script, options), signature));
        valtype element{Cat(key.pubkey, signature)};
        if (options.hash_type) element.push_back(options.hash_type);
        return element;
    }

    ScriptError Verify(unsigned int flags = BLOCK_FLAGS) const
    {
        const CTransaction spend{tx};
        PrecomputedTransactionData txdata;
        txdata.Init(spend, std::vector<CTxOut>{coins});
        ScriptError error;
        const bool ok{VerifyScript(spend.vin[0].scriptSig, coins[0].scriptPubKey, &spend.vin[0].scriptWitness, flags,
                                   TransactionSignatureChecker{&spend, 0, coins[0].nValue, txdata, MissingDataBehavior::FAIL}, &error)};
        BOOST_CHECK_EQUAL(ok, error == SCRIPT_ERR_OK);
        return error;
    }
};

//! The result of a script with these elements on the stack. The script is the only one of its tree.
ScriptError Run(const CScript& script, const std::vector<valtype>& stack, unsigned int flags = BLOCK_FLAGS)
{
    Spend spend{PayTo(LeafHash(script))};
    spend.Stack() = Cat(stack, std::vector<valtype>{ToByteVector(script), {0xc1}});
    return spend.Verify(flags);
}

#define CHECK_ERROR(expression, error) BOOST_CHECK_EQUAL(ScriptErrorString(expression), ScriptErrorString(error))

std::string Address(const std::string& hrp, const uint256& merkle_root)
{
    std::vector<uint8_t> data{2};
    ConvertBits<8, 5, true>([&](uint8_t c) { data.push_back(c); }, merkle_root.begin(), merkle_root.end());
    return bech32::Encode(bech32::Encoding::BECH32M, hrp, data);
}

//! The scripts of a tree from left to right, with their versions
void GetLeaves(const UniValue& tree, std::vector<std::pair<CScript, uint8_t>>& leaves)
{
    if (tree.isArray()) {
        for (const UniValue& branch : tree.getValues()) GetLeaves(branch, leaves);
    } else {
        const auto script{ParseHex(tree["script"].get_str())};
        leaves.emplace_back(CScript{script.begin(), script.end()}, tree["leafVersion"].getInt<uint8_t>());
    }
}

} // namespace

BOOST_FIXTURE_TEST_SUITE(p2mr_tests, BasicTestingSetup)

BOOST_AUTO_TEST_CASE(vectors_of_bip360)
{
    UniValue tests;
    BOOST_REQUIRE(tests.read(json_tests::bip360_vectors));
    size_t trees{0};
    for (const UniValue& test : tests["test_vectors"].getValues()) {
        if (test["given"]["scriptTree"].isNull()) continue; // about the arguments of a function that makes a tree
        ++trees;
        BOOST_TEST_CONTEXT(test["id"].get_str()) {
            const uint256 merkle_root{ParseHex(test["intermediary"]["merkleRoot"].get_str())};
            BOOST_CHECK_EQUAL(HexStr(PayTo(merkle_root)), test["expected"]["scriptPubKey"].get_str());
            BOOST_CHECK_EQUAL(Address("bc", merkle_root), test["expected"]["bip350Address"].get_str());

            std::vector<std::pair<CScript, uint8_t>> leaves;
            GetLeaves(test["given"]["scriptTree"], leaves);
            BOOST_REQUIRE_EQUAL(leaves.size(), test["intermediary"]["leafHashes"].size());
            BOOST_REQUIRE_EQUAL(leaves.size(), test["expected"]["scriptPathControlBlocks"].size());
            for (size_t i{0}; i < leaves.size(); ++i) {
                const auto& [script, version]{leaves[i]};
                const uint256 leaf_hash{LeafHash(script, version)};
                const valtype control{ParseHex(test["expected"]["scriptPathControlBlocks"][i].get_str())};
                BOOST_CHECK_EQUAL(HexStr(leaf_hash), test["intermediary"]["leafHashes"][i].get_str());
                BOOST_CHECK_EQUAL(HexStr(ComputeP2MRMerkleRoot(control, leaf_hash)), HexStr(merkle_root));

                // The scripts that need no signature
                if (!script.IsPushOnly()) continue;
                Spend spend{PayTo(merkle_root)};
                if (script.empty()) spend.Stack().push_back({1});
                spend.Stack().push_back(ToByteVector(script));
                spend.Stack().push_back(control);
                CHECK_ERROR(spend.Verify(), SCRIPT_ERR_OK);
                spend.Stack().back()[0] ^= 2; // another version, so another tree
                CHECK_ERROR(spend.Verify(), SCRIPT_ERR_WITNESS_PROGRAM_MISMATCH);
            }
        }
    }
    BOOST_CHECK_EQUAL(trees, 8U);
}

/** Made by an implementation that shares no code with the one in src/script */
BOOST_AUTO_TEST_CASE(vectors)
{
    UniValue tests;
    BOOST_REQUIRE(tests.read(json_tests::p2mr_vectors));

    for (const UniValue& test : tests["keys"].getValues()) {
        const auto seed{ParseHex(test["seed"].get_str())};
        const TestPQKey key{seed[0]};
        BOOST_CHECK_EQUAL(HexStr(key.pubkey), test["publicKey"].get_str());
        BOOST_CHECK_EQUAL(HexStr(key.in_script), test["inScript"].get_str());
    }

    for (const UniValue& test : tests["trees"].getValues()) {
        const uint256 merkle_root{ParseHex(test["merkleRoot"].get_str())};
        BOOST_CHECK_EQUAL(HexStr(PayTo(merkle_root)), test["scriptPubKey"].get_str());
        BOOST_CHECK_EQUAL(Address("qkot", merkle_root), test["addresses"]["main"].get_str());
        BOOST_CHECK_EQUAL(Address("tqkot", merkle_root), test["addresses"]["test"].get_str());
        BOOST_CHECK_EQUAL(Address("qkotrt", merkle_root), test["addresses"]["regtest"].get_str());
        for (const UniValue& leaf : test["leaves"].getValues()) {
            const auto script{ParseHex(leaf["script"].get_str())};
            const uint256 leaf_hash{LeafHash(CScript{script.begin(), script.end()}, leaf["leafVersion"].getInt<uint8_t>())};
            BOOST_CHECK_EQUAL(HexStr(leaf_hash), leaf["leafHash"].get_str());
            BOOST_CHECK_EQUAL(HexStr(ComputeP2MRMerkleRoot(ParseHex(leaf["controlBlock"].get_str()), leaf_hash)), HexStr(merkle_root));
        }
    }

    for (const UniValue& test : tests["transactions"].getValues()) {
        BOOST_TEST_CONTEXT(test["comment"].get_str()) {
            CMutableTransaction mtx;
            DataStream{ParseHex(test["tx"].get_str())} >> TX_WITH_WITNESS(mtx);
            DataStream serialized;
            serialized << TX_WITH_WITNESS(mtx);
            BOOST_CHECK_EQUAL(HexStr(serialized), test["tx"].get_str());
            std::vector<CTxOut> coins;
            for (const UniValue& coin : test["spentCoins"].getValues()) {
                const auto script{ParseHex(coin["scriptPubKey"].get_str())};
                coins.emplace_back(coin["amount"].getInt<CAmount>(), CScript{script.begin(), script.end()});
            }
            BOOST_REQUIRE_EQUAL(coins.size(), mtx.vin.size());

            const auto verify{[&](unsigned int input) {
                const CTransaction tx{mtx};
                PrecomputedTransactionData txdata;
                txdata.Init(tx, std::vector<CTxOut>{coins});
                ScriptError error;
                VerifyScript(tx.vin[input].scriptSig, coins[input].scriptPubKey, &tx.vin[input].scriptWitness, BLOCK_FLAGS,
                             TransactionSignatureChecker{&tx, input, coins[input].nValue, txdata, MissingDataBehavior::FAIL}, &error);
                return error;
            }};

            for (unsigned int i{0}; i < mtx.vin.size(); ++i) {
                const UniValue& input{test["inputs"][i]};
                const UniValue& leaf{tests["trees"][input["tree"].getInt<int>()]["leaves"][input["leaf"].getInt<int>()]};
                const auto message{ParseHex(input["message"].get_str())};
                BOOST_CHECK_EQUAL(HexStr((HashWriter{TaggedHash("KotiaP2MRSighash")} << uint8_t{0} << Span{message}).GetSHA256()), input["signatureHash"].get_str());

                PrecomputedTransactionData txdata;
                txdata.Init(mtx, std::vector<CTxOut>{coins}, /*force=*/true);
                ScriptExecutionData execdata;
                execdata.m_annex_init = true;
                execdata.m_annex_present = !input["annex"].isNull();
                if (execdata.m_annex_present) execdata.m_annex_hash = (HashWriter{} << ParseHex(input["annex"].get_str())).GetSHA256();
                execdata.m_codeseparator_pos_init = true;
                execdata.m_codeseparator_pos = input["codeSeparator"].getInt<uint32_t>();
                execdata.m_tapleaf_hash_init = true;
                execdata.m_tapleaf_hash = uint256{ParseHex(leaf["leafHash"].get_str())};
                uint256 hash;
                BOOST_REQUIRE(SignatureHashSchnorr(hash, execdata, mtx, i, input["hashType"].getInt<int>(), SigVersion::P2MR, txdata, MissingDataBehavior::FAIL));
                BOOST_CHECK_EQUAL(HexStr(hash), input["signatureHash"].get_str());

                CHECK_ERROR(verify(i), SCRIPT_ERR_OK);
                // Every part of the witness counts
                for (valtype& element : mtx.vin[i].scriptWitness.stack) {
                    if (element.empty()) continue;
                    element[element.size() / 2] ^= 1;
                    BOOST_CHECK(verify(i) != SCRIPT_ERR_OK);
                    element[element.size() / 2] ^= 1;
                }
            }
        }
    }
}

BOOST_AUTO_TEST_CASE(one_key)
{
    const TestPQKey key{1};
    const CScript script{GetP2MRScriptForKey(key.pubkey)};
    BOOST_CHECK(script == CScript() << key.in_script << OP_CHECKSIG);
    BOOST_CHECK_EQUAL(script.size(), 35U);
    const WitnessV2P2MR dest{GetP2MRForKey(key.pubkey)};
    BOOST_CHECK(dest == WitnessV2P2MR{LeafHash(script)});
    const CScript output{GetScriptForDestination(dest)};
    BOOST_CHECK(output == PayTo(LeafHash(script)));

    // The wallet makes the same as the test
    FlatSigningProvider provider;
    const CPQKeyID id{GetPQKeyID(key.pubkey)};
    provider.pq_keys.emplace(id, key.key);
    provider.pq_pubkeys.emplace(id, key.pubkey);
    provider.p2mr_keys.emplace(dest, id);
    Spend spend{output};
    std::map<COutPoint, Coin> coins;
    for (size_t i = 0; i < spend.coins.size(); ++i) {
        coins[spend.tx.vin[i].prevout] = Coin{spend.coins[i], /*nHeightIn=*/1, /*fCoinBaseIn=*/false, /*fCoinStakeIn=*/false, /*nTimeIn=*/0};
    }
    std::map<int, bilingual_str> errors;
    BOOST_CHECK(SignTransaction(spend.tx, &provider, coins, SIGHASH_DEFAULT, errors));
    BOOST_CHECK(errors.empty());
    BOOST_REQUIRE_EQUAL(spend.Stack().size(), 3U);
    BOOST_CHECK_EQUAL(spend.Stack()[0].size(), P2MR_MLDSA44_SIG_SIZE);
    BOOST_CHECK(valtype(spend.Stack()[0].begin(), spend.Stack()[0].begin() + MLDSA44_PUBLIC_KEY_SIZE) == key.pubkey);
    BOOST_CHECK(spend.Stack()[1] == ToByteVector(script));
    BOOST_CHECK(spend.Stack()[2] == valtype{0xc1});
    BOOST_CHECK_EQUAL(GetSerializeSize(spend.Stack()), P2MR_MLDSA44_WITNESS_SIZE - 1); // The estimate has room for a hash type
    for (const unsigned int flags : {BLOCK_FLAGS, MANDATORY_SCRIPT_VERIFY_FLAGS, STANDARD_SCRIPT_VERIFY_FLAGS}) CHECK_ERROR(spend.Verify(flags), SCRIPT_ERR_OK);
    spend.Stack()[0] = spend.Sign(key, script);
    CHECK_ERROR(spend.Verify(), SCRIPT_ERR_OK);
    const Spend good{spend};

    // The signature covers the whole transaction with its time, and all coins it spends
    const auto changed = [&](const auto& change) {
        Spend other{good};
        change(other);
        return other.Verify();
    };
    CHECK_ERROR(changed([](Spend& s) { ++s.tx.nTime; }), SCRIPT_ERR_MLDSA44_SIG);
    CHECK_ERROR(changed([](Spend& s) { ++s.tx.version; }), SCRIPT_ERR_MLDSA44_SIG);
    CHECK_ERROR(changed([](Spend& s) { ++s.tx.nLockTime; }), SCRIPT_ERR_MLDSA44_SIG);
    CHECK_ERROR(changed([](Spend& s) { --s.tx.vout[1].nValue; }), SCRIPT_ERR_MLDSA44_SIG);
    CHECK_ERROR(changed([](Spend& s) { s.tx.vout.pop_back(); }), SCRIPT_ERR_MLDSA44_SIG);
    CHECK_ERROR(changed([](Spend& s) { ++s.tx.vin[1].prevout.n; }), SCRIPT_ERR_MLDSA44_SIG);
    CHECK_ERROR(changed([](Spend& s) { --s.tx.vin[1].nSequence; }), SCRIPT_ERR_MLDSA44_SIG);
    CHECK_ERROR(changed([](Spend& s) { ++s.coins[0].nValue; }), SCRIPT_ERR_MLDSA44_SIG);
    CHECK_ERROR(changed([](Spend& s) { ++s.coins[1].nValue; }), SCRIPT_ERR_MLDSA44_SIG);
    CHECK_ERROR(changed([](Spend& s) { s.coins[1].scriptPubKey << OP_2; }), SCRIPT_ERR_MLDSA44_SIG);

    // Public key and signature
    CHECK_ERROR(changed([](Spend& s) { s.Stack()[0][0] ^= 1; }), SCRIPT_ERR_MLDSA44_PUBKEY);
    CHECK_ERROR(changed([](Spend& s) { s.Stack()[0][MLDSA44_PUBLIC_KEY_SIZE - 1] ^= 1; }), SCRIPT_ERR_MLDSA44_PUBKEY);
    CHECK_ERROR(changed([](Spend& s) { s.Stack()[0][MLDSA44_PUBLIC_KEY_SIZE] ^= 1; }), SCRIPT_ERR_MLDSA44_SIG);
    CHECK_ERROR(changed([](Spend& s) { s.Stack()[0].back() ^= 1; }), SCRIPT_ERR_MLDSA44_SIG);
    CHECK_ERROR(changed([](Spend& s) { s.Stack()[0].pop_back(); }), SCRIPT_ERR_MLDSA44_SIG_SIZE);
    CHECK_ERROR(changed([](Spend& s) { s.Stack()[0].resize(64); }), SCRIPT_ERR_TAPSCRIPT_VALIDATION_WEIGHT); // The budget comes first
    CHECK_ERROR(changed([](Spend& s) { s.Stack()[0].push_back(0); }), SCRIPT_ERR_MLDSA44_SIG_HASHTYPE);
    CHECK_ERROR(changed([](Spend& s) { s.Stack()[0].push_back(4); }), SCRIPT_ERR_MLDSA44_SIG_HASHTYPE);
    CHECK_ERROR(changed([](Spend& s) { s.Stack()[0].push_back(SIGHASH_ALL); }), SCRIPT_ERR_MLDSA44_SIG);
    CHECK_ERROR(changed([](Spend& s) { s.Stack()[0].resize(MAX_P2MR_STACK_ELEMENT_SIZE + 1); }), SCRIPT_ERR_PUSH_SIZE);
    CHECK_ERROR(changed([](Spend& s) { s.Stack()[0].clear(); }), SCRIPT_ERR_EVAL_FALSE);
    const TestPQKey other_key{2};
    CHECK_ERROR(changed([&](Spend& s) { s.Stack()[0] = s.Sign(other_key, script); }), SCRIPT_ERR_MLDSA44_PUBKEY);

    // Script and control block
    CHECK_ERROR(changed([](Spend& s) { s.Stack().clear(); }), SCRIPT_ERR_WITNESS_PROGRAM_WITNESS_EMPTY);
    CHECK_ERROR(changed([](Spend& s) { s.Stack().resize(1); }), SCRIPT_ERR_WITNESS_PROGRAM_MISMATCH);
    CHECK_ERROR(changed([](Spend& s) { s.Stack().erase(s.Stack().begin()); }), SCRIPT_ERR_INVALID_STACK_OPERATION);
    CHECK_ERROR(changed([](Spend& s) { s.Stack().insert(s.Stack().begin(), valtype{1}); }), SCRIPT_ERR_CLEANSTACK);
    CHECK_ERROR(changed([](Spend& s) { s.Stack()[1].back() ^= 1; }), SCRIPT_ERR_WITNESS_PROGRAM_MISMATCH);
    CHECK_ERROR(changed([](Spend& s) { s.Stack()[2][0] = 0xc0; }), SCRIPT_ERR_P2MR_CONTROL_BLOCK);
    CHECK_ERROR(changed([](Spend& s) { s.Stack()[2][0] = 0xc3; }), SCRIPT_ERR_WITNESS_PROGRAM_MISMATCH);
    CHECK_ERROR(changed([](Spend& s) { s.Stack()[2].clear(); }), SCRIPT_ERR_P2MR_CONTROL_BLOCK);
    CHECK_ERROR(changed([](Spend& s) { s.Stack()[2].resize(2); }), SCRIPT_ERR_P2MR_CONTROL_BLOCK);
    CHECK_ERROR(changed([](Spend& s) { s.Stack()[2].resize(33); }), SCRIPT_ERR_WITNESS_PROGRAM_MISMATCH);
    CHECK_ERROR(changed([](Spend& s) { s.tx.vin[0].scriptSig << OP_1; }), SCRIPT_ERR_WITNESS_MALLEATED);

    // Programs that do not know the rule take anything
    Spend anyone{output};
    CHECK_ERROR(anyone.Verify(SCRIPT_VERIFY_P2SH), SCRIPT_ERR_OK);
    CHECK_ERROR(anyone.Verify(SCRIPT_VERIFY_P2SH | SCRIPT_VERIFY_WITNESS), SCRIPT_ERR_OK);
    CHECK_ERROR(anyone.Verify(), SCRIPT_ERR_WITNESS_PROGRAM_WITNESS_EMPTY);

    // The rule is not for P2SH, as with Taproot. Such an output is not standard.
    Spend wrapped{GetScriptForDestination(ScriptHash(output))};
    wrapped.tx.vin[0].scriptSig << ToByteVector(output);
    CHECK_ERROR(wrapped.Verify(), SCRIPT_ERR_OK);
    CHECK_ERROR(wrapped.Verify(STANDARD_SCRIPT_VERIFY_FLAGS), SCRIPT_ERR_DISCOURAGE_UPGRADABLE_WITNESS_PROGRAM);
}

BOOST_AUTO_TEST_CASE(hash_types)
{
    const TestPQKey key{1};
    const CScript script{GetP2MRScriptForKey(key.pubkey)};
    const auto good = [&](int hash_type) {
        Spend spend{PayTo(LeafHash(script))};
        spend.Stack() = {spend.Sign(key, script, {.hash_type = hash_type}), ToByteVector(script), {0xc1}};
        CHECK_ERROR(spend.Verify(), SCRIPT_ERR_OK);
        CHECK_ERROR(spend.Verify(STANDARD_SCRIPT_VERIFY_FLAGS), SCRIPT_ERR_OK);
        return spend;
    };
    for (const int base : {SIGHASH_ALL, SIGHASH_NONE, SIGHASH_SINGLE}) {
        for (const int anyone_can_pay : {0, int{SIGHASH_ANYONECANPAY}}) {
            const auto changed = [&](const auto& change) {
                Spend other{good(base | anyone_can_pay)};
                change(other);
                return other.Verify();
            };
            CHECK_ERROR(changed([](Spend& s) { ++s.tx.nTime; }), SCRIPT_ERR_MLDSA44_SIG); // in every case
            CHECK_ERROR(changed([](Spend& s) { ++s.coins[0].nValue; }), SCRIPT_ERR_MLDSA44_SIG);
            CHECK_ERROR(changed([](Spend& s) { ++s.tx.vout[0].nValue; }), base == SIGHASH_NONE ? SCRIPT_ERR_OK : SCRIPT_ERR_MLDSA44_SIG);
            CHECK_ERROR(changed([](Spend& s) { ++s.tx.vout[1].nValue; }), base == SIGHASH_ALL ? SCRIPT_ERR_MLDSA44_SIG : SCRIPT_ERR_OK);
            CHECK_ERROR(changed([](Spend& s) { ++s.coins[1].nValue; }), anyone_can_pay ? SCRIPT_ERR_OK : SCRIPT_ERR_MLDSA44_SIG);
            CHECK_ERROR(changed([](Spend& s) { s.Stack()[0].back() ^= SIGHASH_ANYONECANPAY; }), SCRIPT_ERR_MLDSA44_SIG);
        }
    }
    // The input has no output of its own
    Spend single{good(SIGHASH_SINGLE)};
    single.tx.vout.clear();
    CHECK_ERROR(single.Verify(), SCRIPT_ERR_MLDSA44_SIG_HASHTYPE);
}

BOOST_AUTO_TEST_CASE(annex_and_code_separator)
{
    const TestPQKey key{1};
    const CScript script{GetP2MRScriptForKey(key.pubkey)};
    const valtype annex{ANNEX_TAG, 1, 2, 3};
    Spend spend{PayTo(LeafHash(script))};
    spend.Stack() = {spend.Sign(key, script, {.annex = annex}), ToByteVector(script), {0xc1}, annex};
    CHECK_ERROR(spend.Verify(), SCRIPT_ERR_OK);
    spend.Stack().back().back() = 4;
    CHECK_ERROR(spend.Verify(), SCRIPT_ERR_MLDSA44_SIG);
    spend.Stack().pop_back();
    CHECK_ERROR(spend.Verify(), SCRIPT_ERR_MLDSA44_SIG);
    // One element that starts with 0x50 is not an annex, and the control block is missing
    spend.Stack() = {annex};
    CHECK_ERROR(spend.Verify(), SCRIPT_ERR_WITNESS_PROGRAM_MISMATCH);
    spend.Stack() = {{0xc1}, annex};
    CHECK_ERROR(spend.Verify(), SCRIPT_ERR_WITNESS_PROGRAM_MISMATCH);

    const CScript separated{CScript() << OP_CODESEPARATOR << key.in_script << OP_CHECKSIG};
    Spend other{PayTo(LeafHash(separated))};
    other.Stack() = {other.Sign(key, separated, {.code_separator = 0}), ToByteVector(separated), {0xc1}};
    CHECK_ERROR(other.Verify(), SCRIPT_ERR_OK);
    other.Stack()[0] = other.Sign(key, separated);
    CHECK_ERROR(other.Verify(), SCRIPT_ERR_MLDSA44_SIG);
}

BOOST_AUTO_TEST_CASE(trees)
{
    const std::vector<TestPQKey> keys{TestPQKey{1}, TestPQKey{2}, TestPQKey{3}};
    // Two of three ML-DSA-44 keys
    const CScript multisig{CScript() << keys[0].in_script << OP_CHECKSIG << keys[1].in_script << OP_CHECKSIGADD << keys[2].in_script << OP_CHECKSIGADD << OP_2 << OP_NUMEQUAL};
    // A key of the other kind together with one of the new kind
    CKey schnorr_key;
    const valtype secret(32, 1);
    schnorr_key.Set(secret.begin(), secret.end(), /*fCompressedIn=*/true);
    const XOnlyPubKey schnorr_pubkey{schnorr_key.GetPubKey()};
    const CScript both{CScript() << ToByteVector(schnorr_pubkey) << OP_CHECKSIGVERIFY << keys[0].in_script << OP_CHECKSIG};
    const CScript one{GetP2MRScriptForKey(keys[2].pubkey)};

    // ((multisig, both), one)
    const uint256 branch{ComputeTapbranchHash(LeafHash(multisig), LeafHash(both))};
    const uint256 root{ComputeTapbranchHash(LeafHash(one), branch)};
    const auto control_block = [](const std::vector<uint256>& path, unsigned char first = 0xc1) {
        valtype result{first};
        for (const uint256& node : path) result.insert(result.end(), node.begin(), node.end());
        return result;
    };
    const valtype for_multisig{control_block({LeafHash(both), LeafHash(one)})};
    const valtype for_both{control_block({LeafHash(multisig), LeafHash(one)})};
    const valtype for_one{control_block({branch})};

    Spend spend{PayTo(root)};
    // The last key is on top of the stack. An empty element stands for the signature that is missing.
    for (int missing = 0; missing < 3; ++missing) {
        std::vector<valtype> stack;
        for (int i = 2; i >= 0; --i) stack.push_back(i == missing ? valtype{} : spend.Sign(keys[i], multisig));
        spend.Stack() = Cat(stack, std::vector<valtype>{ToByteVector(multisig), for_multisig});
        CHECK_ERROR(spend.Verify(STANDARD_SCRIPT_VERIFY_FLAGS), SCRIPT_ERR_OK);
        spend.Stack()[(4 - missing) % 3].clear(); // Now a second one is missing
        CHECK_ERROR(spend.Verify(), SCRIPT_ERR_EVAL_FALSE);
    }
    std::vector<valtype> stack;
    for (int i = 2; i >= 0; --i) stack.push_back(spend.Sign(keys[i], multisig));
    spend.Stack() = Cat(stack, std::vector<valtype>{ToByteVector(multisig), for_multisig});
    CHECK_ERROR(spend.Verify(), SCRIPT_ERR_EVAL_FALSE); // Three are not two
    std::swap(spend.Stack()[0], spend.Stack()[1]);
    CHECK_ERROR(spend.Verify(), SCRIPT_ERR_MLDSA44_PUBKEY);

    valtype schnorr_signature(64);
    BOOST_REQUIRE(schnorr_key.SignSchnorr(spend.SignatureHash(both), schnorr_signature, /*merkle_root=*/nullptr, /*aux=*/{}));
    spend.Stack() = {spend.Sign(keys[0], both), schnorr_signature, ToByteVector(both), for_both};
    CHECK_ERROR(spend.Verify(STANDARD_SCRIPT_VERIFY_FLAGS), SCRIPT_ERR_OK);
    ++spend.tx.nTime;
    CHECK_ERROR(spend.Verify(), SCRIPT_ERR_SCHNORR_SIG);
    --spend.tx.nTime;
    spend.Stack()[0] = spend.Sign(keys[0], multisig); // A signature is for one script of the tree
    CHECK_ERROR(spend.Verify(), SCRIPT_ERR_MLDSA44_SIG);

    spend.Stack() = {spend.Sign(keys[2], one), ToByteVector(one), for_one};
    CHECK_ERROR(spend.Verify(), SCRIPT_ERR_OK);
    spend.Stack()[2] = for_both;
    CHECK_ERROR(spend.Verify(), SCRIPT_ERR_WITNESS_PROGRAM_MISMATCH);
    spend.Stack()[2] = for_one;
    spend.Stack()[2].pop_back();
    CHECK_ERROR(spend.Verify(), SCRIPT_ERR_P2MR_CONTROL_BLOCK);

    // The tree can be 128 levels deep
    std::vector<uint256> path;
    uint256 node{LeafHash(one)};
    for (int level = 1; level <= 129; ++level) {
        path.push_back(uint256{static_cast<uint8_t>(level)});
        node = ComputeTapbranchHash(node, path.back());
        if (level < 127) continue;
        Spend deep{PayTo(node)};
        deep.Stack() = {deep.Sign(keys[2], one), ToByteVector(one), control_block(path)};
        CHECK_ERROR(deep.Verify(), level <= 128 ? SCRIPT_ERR_OK : SCRIPT_ERR_P2MR_CONTROL_BLOCK);
    }

    // Leaves of another version are for later rules
    const CScript anything{CScript() << OP_RETURN};
    Spend later{PayTo(LeafHash(anything, 0xc2))};
    later.Stack() = {ToByteVector(anything), {0xc3}};
    CHECK_ERROR(later.Verify(), SCRIPT_ERR_OK);
    CHECK_ERROR(later.Verify(STANDARD_SCRIPT_VERIFY_FLAGS), SCRIPT_ERR_DISCOURAGE_UPGRADABLE_TAPROOT_VERSION);
}

BOOST_AUTO_TEST_CASE(other_keys)
{
    const TestPQKey key{1};
    const valtype big(P2MR_MLDSA44_SIG_SIZE, 1);
    // A key that no rule knows yet takes every signature but an empty one, as in BIP 342
    for (const size_t size : {1, 31, 34, 520}) {
        const CScript script{CScript() << valtype(size, 0x44) << OP_CHECKSIG};
        CHECK_ERROR(Run(script, {big}), SCRIPT_ERR_OK);
        CHECK_ERROR(Run(script, {big}, STANDARD_SCRIPT_VERIFY_FLAGS), SCRIPT_ERR_DISCOURAGE_UPGRADABLE_PUBKEYTYPE);
        CHECK_ERROR(Run(script, {{}}), SCRIPT_ERR_EVAL_FALSE);
    }
    for (const unsigned char prefix : {0x02, 0x03, 0x43, 0x45}) {
        valtype other{key.in_script};
        other[0] = prefix;
        CHECK_ERROR(Run(CScript() << other << OP_CHECKSIG, {big}), SCRIPT_ERR_OK);
        CHECK_ERROR(Run(CScript() << other << OP_CHECKSIG, {big}, STANDARD_SCRIPT_VERIFY_FLAGS), SCRIPT_ERR_DISCOURAGE_UPGRADABLE_PUBKEYTYPE);
    }
    CHECK_ERROR(Run(CScript() << OP_0 << OP_CHECKSIG, {big}), SCRIPT_ERR_PUBKEYTYPE);
    CHECK_ERROR(Run(CScript() << key.in_script << OP_CHECKSIG, {big}), SCRIPT_ERR_MLDSA44_PUBKEY);
    CHECK_ERROR(Run(CScript() << valtype(32, 1) << OP_CHECKSIG, {big}), SCRIPT_ERR_SCHNORR_SIG_SIZE);

    // The key is only known in a P2MR script
    const CScript script{GetP2MRScriptForKey(key.pubkey)};
    ScriptExecutionData execdata;
    execdata.m_validation_weight_left = 10000;
    execdata.m_validation_weight_left_init = true;
    execdata.m_codeseparator_pos_init = true;
    ScriptError error;
    std::vector<valtype> stack{valtype(100, 1)};
    BOOST_CHECK(EvalScript(stack, script, BLOCK_FLAGS, BaseSignatureChecker{}, SigVersion::TAPSCRIPT, execdata, &error));
    stack = {valtype(100, 1)};
    BOOST_CHECK(!EvalScript(stack, script, BLOCK_FLAGS, BaseSignatureChecker{}, SigVersion::P2MR, execdata, &error));
}

BOOST_AUTO_TEST_CASE(big_elements)
{
    const valtype big(MAX_P2MR_STACK_ELEMENT_SIZE, 1), too_big(MAX_P2MR_STACK_ELEMENT_SIZE + 1, 1), just_big(521, 1), small(520, 1);
    const auto test = [](opcodetype opcode) { return CScript() << opcode << OP_DROP << OP_1; };
    CHECK_ERROR(Run(CScript() << OP_DROP << OP_1, {too_big}), SCRIPT_ERR_PUSH_SIZE);
    // A script can move and compare them
    CHECK_ERROR(Run(CScript() << OP_SIZE << int64_t{MAX_P2MR_STACK_ELEMENT_SIZE} << OP_EQUAL << OP_NIP, {big}), SCRIPT_ERR_OK);
    CHECK_ERROR(Run(CScript() << OP_EQUAL, {big, big}), SCRIPT_ERR_OK);
    CHECK_ERROR(Run(CScript() << OP_TOALTSTACK << OP_1, {big}), SCRIPT_ERR_OK);
    const auto then_drop = [](CScript script, size_t elements) {
        for (size_t i{0}; i < elements; ++i) script << OP_DROP;
        return script << OP_1;
    };
    struct Move { CScript script; size_t before; size_t after; };
    for (const auto& [script, before, after] : std::vector<Move>{
             {CScript() << OP_DROP, 1, 0}, {CScript() << OP_2DROP, 2, 0}, {CScript() << OP_NIP, 2, 1}, {CScript() << OP_SWAP, 2, 2}, {CScript() << OP_ROT, 3, 3},
             {CScript() << OP_2SWAP, 4, 4}, {CScript() << OP_2ROT, 6, 6}, {CScript() << OP_2 << OP_ROLL, 3, 3}, {CScript() << OP_TOALTSTACK << OP_FROMALTSTACK, 1, 1}}) {
        CHECK_ERROR(Run(then_drop(script, after), std::vector<valtype>(before, big)), SCRIPT_ERR_OK);
    }
    // But not copy them: their own bytes in the witness pay for all the work with them
    struct Copy { CScript script; size_t elements; std::set<size_t> copied; };
    for (const auto& [script, elements, copied] : std::vector<Copy>{
             {CScript() << OP_DUP, 1, {0}}, {CScript() << OP_IFDUP, 1, {0}}, {CScript() << OP_2DUP, 2, {0, 1}}, {CScript() << OP_3DUP, 3, {0, 1, 2}},
             {CScript() << OP_OVER, 2, {0}}, {CScript() << OP_2OVER, 4, {0, 1}}, {CScript() << OP_TUCK, 2, {1}}, {CScript() << OP_1 << OP_PICK, 3, {1}}}) {
        for (size_t at{0}; at < elements; ++at) {
            for (const auto& element : {small, just_big, big}) {
                std::vector<valtype> stack(elements, valtype{1});
                stack[at] = element;
                CHECK_ERROR(Run(then_drop(script, elements + copied.size()), stack),
                            copied.contains(at) && element != small ? SCRIPT_ERR_P2MR_ELEMENT_SIZE : SCRIPT_ERR_OK);
            }
        }
    }
    // And it must not make a node work on all their bytes
    for (const opcodetype opcode : {OP_RIPEMD160, OP_SHA1, OP_SHA256, OP_HASH160, OP_HASH256}) {
        CHECK_ERROR(Run(test(opcode), {big}), SCRIPT_ERR_P2MR_ELEMENT_SIZE);
        CHECK_ERROR(Run(test(opcode), {just_big}), SCRIPT_ERR_P2MR_ELEMENT_SIZE);
        CHECK_ERROR(Run(test(opcode), {small}), SCRIPT_ERR_OK);
    }
    CHECK_ERROR(Run(CScript() << OP_VERIFY << OP_1, {just_big}), SCRIPT_ERR_P2MR_ELEMENT_SIZE);
    CHECK_ERROR(Run(CScript() << OP_VERIFY << OP_1, {small}), SCRIPT_ERR_OK);
    CHECK_ERROR(Run(CScript() << OP_IF << OP_1 << OP_ELSE << OP_1 << OP_ENDIF, {big}), SCRIPT_ERR_TAPSCRIPT_MINIMALIF);
    CHECK_ERROR(Run(CScript() << OP_NOTIF << OP_1 << OP_ELSE << OP_1 << OP_ENDIF, {big}), SCRIPT_ERR_TAPSCRIPT_MINIMALIF);
    CHECK_ERROR(Run(CScript() << OP_NOT, {big}), SCRIPT_ERR_UNKNOWN_ERROR); // Not a number
    // A script can not push more than 520 bytes itself
    CHECK_ERROR(Run(CScript() << just_big << OP_DROP << OP_1, {}), SCRIPT_ERR_PUSH_SIZE);
    // The other opcodes that Tapscript changed
    CHECK_ERROR(Run(CScript() << OP_0 << OP_0 << OP_0 << OP_CHECKMULTISIG, {}), SCRIPT_ERR_TAPSCRIPT_CHECKMULTISIG);
    CHECK_ERROR(Run(CScript() << OP_CAT << OP_RETURN, {}), SCRIPT_ERR_OK); // OP_SUCCESS126
    CHECK_ERROR(Run(CScript() << OP_CAT << OP_RETURN, {}, STANDARD_SCRIPT_VERIFY_FLAGS), SCRIPT_ERR_DISCOURAGE_OP_SUCCESS);

    // Everywhere else 520 bytes are the limit
    Spend v0{GetScriptForDestination(WitnessV0ScriptHash(CScript() << OP_DROP << OP_1))};
    v0.Stack() = {small, ToByteVector(CScript() << OP_DROP << OP_1)};
    CHECK_ERROR(v0.Verify(), SCRIPT_ERR_OK);
    v0.Stack()[0] = just_big;
    CHECK_ERROR(v0.Verify(), SCRIPT_ERR_PUSH_SIZE);
}

BOOST_AUTO_TEST_CASE(signature_checks_have_a_budget)
{
    const TestPQKey key{1};
    const auto check = [&](const CScript& script) {
        Spend spend{PayTo(LeafHash(script))};
        spend.Stack() = {spend.Sign(key, script), ToByteVector(script), {0xc1}};
        return spend.Verify();
    };
    // The bytes of a signature pay for its check
    CHECK_ERROR(check(CScript() << key.in_script << OP_CHECKSIG), SCRIPT_ERR_OK);
    // What is left of them pays for others, here with a key of an unknown kind: each one costs 50 and its two opcodes bring 2.
    // The witness has 3808 bytes and these opcodes, so there are 3808 + 50 - 2000 = 1858 for 48 each.
    const auto with_others = [&](int others) {
        CScript script{CScript() << key.in_script << OP_CHECKSIGVERIFY << OP_1 << valtype(33, 0x45)};
        for (int i{1}; i < others; ++i) script << OP_2DUP << OP_CHECKSIGVERIFY;
        return script << OP_CHECKSIG;
    };
    CHECK_ERROR(check(with_others(1858 / 48)), SCRIPT_ERR_OK);
    CHECK_ERROR(check(with_others(1858 / 48 + 1)), SCRIPT_ERR_TAPSCRIPT_VALIDATION_WEIGHT);
    // More bytes pay for more
    const CScript more{with_others(1858 / 48 + 1)};
    CScript paid{CScript() << valtype(20, 1) << OP_DROP};
    paid.insert(paid.end(), more.begin(), more.end());
    CHECK_ERROR(check(paid), SCRIPT_ERR_OK);

    // A check without a signature is free
    CScript many;
    for (int i = 0; i < 200; ++i) many << OP_0 << key.in_script << OP_CHECKSIG << OP_DROP;
    CHECK_ERROR(Run(many << OP_1, {}), SCRIPT_ERR_OK);
}

BOOST_AUTO_TEST_CASE(cached_signatures)
{
    const TestPQKey key{1};
    const CScript script{GetP2MRScriptForKey(key.pubkey)};
    Spend spend{PayTo(LeafHash(script))};
    spend.Stack() = {spend.Sign(key, script), ToByteVector(script), {0xc1}};
    const CTransaction tx{spend.tx};
    PrecomputedTransactionData txdata;
    txdata.Init(tx, std::vector<CTxOut>{spend.coins});
    SignatureCache cache{DEFAULT_SIGNATURE_CACHE_BYTES};
    const valtype signature(spend.Stack()[0].begin() + MLDSA44_PUBLIC_KEY_SIZE, spend.Stack()[0].end());
    uint256 entry;
    cache.ComputeEntryPQ(entry, spend.SignatureHash(script), signature, key.pubkey);
    BOOST_CHECK(!cache.Get(entry, /*erase=*/false));
    const CachingTransactionSignatureChecker checker{&tx, 0, spend.coins[0].nValue, /*storeIn=*/true, cache, txdata};
    for (int i = 0; i < 2; ++i) {
        BOOST_CHECK(VerifyScript(CScript{}, spend.coins[0].scriptPubKey, &tx.vin[0].scriptWitness, BLOCK_FLAGS, checker));
        BOOST_CHECK(cache.Get(entry, /*erase=*/false));
    }
    // A byte that moves from the key to the signature must not end in the same entry
    BOOST_CHECK(checker.VerifyPQSignature(signature, key.pubkey, spend.SignatureHash(script)));
    valtype longer{key.pubkey.back()}, shorter{key.pubkey};
    longer.insert(longer.end(), signature.begin(), signature.end());
    shorter.pop_back();
    BOOST_CHECK(!checker.VerifyPQSignature(longer, shorter, spend.SignatureHash(script)));
}

BOOST_AUTO_TEST_CASE(policy)
{
    const TestPQKey key{1};
    const CScript script{GetP2MRScriptForKey(key.pubkey)};
    const CScript output{PayTo(LeafHash(script))};
    TxoutType type;
    BOOST_CHECK(IsStandard(output, MAX_OP_RETURN_RELAY, type, /*witnessEnabled=*/true));
    BOOST_CHECK(type == TxoutType::WITNESS_V2_P2MR);
    BOOST_CHECK(!IsStandard(output, MAX_OP_RETURN_RELAY, type, /*witnessEnabled=*/false));
    BOOST_CHECK_EQUAL(GetDustThreshold(CTxOut{0, output}, CFeeRate{30000}), 30810); // 43 bytes for the output and 984 to spend it

    Spend spend{output};
    spend.tx.vin.resize(1);
    spend.coins.resize(1);
    CCoinsView base;
    CCoinsViewCache view{&base};
    view.AddCoin(spend.tx.vin[0].prevout, Coin{spend.coins[0], 1, false, false, 0}, false);
    const auto standard = [&](const std::vector<valtype>& stack) {
        spend.Stack() = stack;
        return AreInputsStandard(CTransaction{spend.tx}, view) && IsWitnessStandard(CTransaction{spend.tx}, view);
    };
    const valtype signature{spend.Sign(key, script)}, leaf{ToByteVector(script)}, control{0xc1};
    BOOST_CHECK(standard({signature, leaf, control}));
    BOOST_CHECK(standard({Cat(signature, valtype{SIGHASH_ALL}), leaf, control}));
    BOOST_CHECK(standard({valtype(80), leaf, control}));
    BOOST_CHECK(!standard({valtype(81), leaf, control}));
    BOOST_CHECK(!standard({valtype(P2MR_MLDSA44_SIG_SIZE - 1), leaf, control}));
    BOOST_CHECK(!standard({signature, leaf, control, {ANNEX_TAG}}));
    BOOST_CHECK(!standard({signature}));
}

BOOST_AUTO_TEST_CASE(descriptor)
{
    SelectParams(ChainType::REGTEST);
    const TestPQKey key{1};
    const std::string text{"mr(pqk(" + HexStr(key.pubkey) + "))"};
    FlatSigningProvider keys, provider;
    std::string error;
    const auto desc{Parse(text, keys, error)};
    BOOST_REQUIRE_MESSAGE(desc, error);
    BOOST_CHECK_EQUAL(desc->ToString(), text + "#" + GetDescriptorChecksum(text));
    BOOST_CHECK(!desc->IsRange());
    BOOST_CHECK(desc->IsSolvable());
    BOOST_CHECK(desc->IsAvailable());
    BOOST_CHECK(desc->GetOutputType() == OutputType::PQ_SEGWIT);
    BOOST_CHECK_EQUAL(*desc->MaxSatisfactionWeight(true), P2MR_MLDSA44_WITNESS_SIZE - 1);
    std::vector<CScript> scripts;
    BOOST_REQUIRE(desc->Expand(0, keys, scripts, provider));
    BOOST_REQUIRE_EQUAL(scripts.size(), 1U);
    BOOST_CHECK(scripts[0] == GetScriptForDestination(GetP2MRForKey(key.pubkey)));
    BOOST_CHECK_EQUAL(*desc->ScriptSize(), scripts[0].size());
    BOOST_CHECK_EQUAL(InferDescriptor(scripts[0], provider)->ToString(), desc->ToString());
    // Without the key it is just an address
    BOOST_CHECK(InferDescriptor(scripts[0], FlatSigningProvider{})->ToString().starts_with("addr(qkotrt1z"));
    // And as good as any other to watch its coins, like an address of Taproot
    const std::string raw{"raw(" + HexStr(scripts[0]) + ")"};
    BOOST_CHECK(Parse("addr(" + EncodeDestination(GetP2MRForKey(key.pubkey)) + ")", keys, error)->IsAvailable());
    BOOST_CHECK(Parse(raw, keys, error)->IsAvailable());
    const std::string taproot{"raw(5120" + HexStr(key.pubkey).substr(0, 64) + ")"};
    BOOST_CHECK(Parse(taproot, keys, error)->IsAvailable());

    for (const std::string wrong : {"mr()", "mr(pqk())", "mr(pqk(00))", "mr(pk(02a6063e4ec6d22365e30a4fce44d96d0d75667f9995efa5b80c7fa427cbaac513))"}) {
        BOOST_CHECK(!Parse(wrong, keys, error));
        BOOST_CHECK_EQUAL(error, "mr(): only pqk() with an ML-DSA-44 public key in hex is supported");
    }
    BOOST_CHECK(!Parse("sh(" + text + ")", keys, error));
    BOOST_CHECK_EQUAL(error, "Can only have mr() at top level");

    // The main chain has these rules too, even if they start later
    SelectParams(ChainType::MAIN);
    BOOST_CHECK(Parse(text, keys, error)->IsAvailable());
    BOOST_CHECK(Parse(raw, keys, error)->IsAvailable());
    BOOST_CHECK(Parse(taproot, keys, error)->IsAvailable());
}

BOOST_AUTO_TEST_SUITE_END()
