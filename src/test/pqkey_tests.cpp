// Copyright (c) 2026 The Kotia developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "base58.h"
#include "chainparams.h"
#include "consensus/validation.h"
#include "dstencode.h"
#include "keystore.h"
#include "main.h"
#include "pqkey.h"
#include "policy/policy.h"
#include "script/sign.h"
#include "script/standard.h"
#include "test/test_bitcoin.h"
#include "wallet/crypter.h"
#include "wallet/wallet.h"

#include <boost/test/unit_test.hpp>

namespace {

CPQKey MakeTestKey()
{
    CPQSeed seed(MLDSA44_SEED_SIZE);
    for (unsigned int i = 0; i < seed.size(); ++i)
        seed[i] = static_cast<unsigned char>(i);

    CPQKey key;
    key.SetSeed(seed);
    return key;
}

class TestPQCryptoKeyStore : public CCryptoKeyStore
{
public:
    using CCryptoKeyStore::EncryptKeys;
    using CCryptoKeyStore::Unlock;
};

} // namespace

BOOST_FIXTURE_TEST_SUITE(pqkey_tests, BasicTestingSetup)

BOOST_AUTO_TEST_CASE(mldsa44_seed_sign_and_verify)
{
    if (!MLDSA44Available()) {
        BOOST_TEST_MESSAGE("Skipping ML-DSA-44 tests: OpenSSL provider unavailable");
        return;
    }

    CPQKey key = MakeTestKey();
    BOOST_REQUIRE(key.IsValid());

    std::vector<unsigned char> pubkey;
    BOOST_REQUIRE(key.GetPubKey(pubkey));
    BOOST_CHECK_EQUAL(pubkey.size(), MLDSA44_PUBLIC_KEY_SIZE);

    CPQKey restored;
    BOOST_REQUIRE(restored.SetSeed(key.GetSeed()));
    std::vector<unsigned char> restoredPubkey;
    BOOST_REQUIRE(restored.GetPubKey(restoredPubkey));
    BOOST_CHECK(pubkey == restoredPubkey);

    const uint256 message = uint256S("0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef");
    std::vector<unsigned char> signature;
    BOOST_REQUIRE(key.Sign(message, signature));
    BOOST_CHECK_EQUAL(signature.size(), MLDSA44_SIGNATURE_SIZE);
    BOOST_CHECK(VerifyMLDSA44(pubkey, message, signature));

    signature.back() ^= 1;
    BOOST_CHECK(!VerifyMLDSA44(pubkey, message, signature));
}

BOOST_AUTO_TEST_CASE(q_address_and_output_script)
{
    if (!MLDSA44Available()) {
        BOOST_TEST_MESSAGE("Skipping ML-DSA-44 tests: OpenSSL provider unavailable");
        return;
    }

    CPQKey key = MakeTestKey();
    std::vector<unsigned char> pubkey;
    BOOST_REQUIRE(key.GetPubKey(pubkey));
    const CPQKeyID keyID = GetPQKeyID(pubkey);

    const std::string encoded = EncodeDestination(CTxDestination(keyID));
    BOOST_CHECK(!encoded.empty());
    const CTxDestination decoded = DecodeDestination(encoded);
    const CPQKeyID* decodedID = boost::get<CPQKeyID>(&decoded);
    BOOST_REQUIRE(decodedID != NULL);
    BOOST_CHECK(*decodedID == keyID);

    CBasicKeyStore keystore;
    BOOST_REQUIRE(keystore.AddPQKey(key, pubkey));
    const CScript scriptPubKey = GetScriptForDestination(keyID);
    txnouttype type;
    std::vector<std::vector<unsigned char> > solutions;
    BOOST_REQUIRE(Solver(scriptPubKey, type, solutions));
    BOOST_CHECK(type == TX_PQKEYHASH);
    BOOST_CHECK_EQUAL(solutions.size(), 1U);
    BOOST_CHECK_EQUAL(solutions[0].size(), 20U);

    CMutableTransaction prematurePayment;
    prematurePayment.vout.push_back(CTxOut(1, scriptPubKey));
    std::string reason;
    BOOST_CHECK(!IsStandardTx(CTransaction(prematurePayment), reason));
    BOOST_CHECK_EQUAL(reason, "pq-not-active");

    prematurePayment.vin.push_back(CTxIn());
    prematurePayment.vin[0].prevout.hash = uint256S("01");
    prematurePayment.vin[0].prevout.n = 0;
    {
        LOCK(cs_main);
        CValidationState state;
        BOOST_CHECK(!AcceptToMemoryPool(mempool, state, CTransaction(prematurePayment),
                                        false, NULL, true, 0));
        BOOST_CHECK_EQUAL(state.GetRejectReason(), "premature-q-output");
    }

    CMutableTransaction tx;
    tx.vin.push_back(CTxIn());
    tx.vout.push_back(CTxOut(1, CScript() << OP_1));
    BOOST_REQUIRE(SignSignature(keystore, scriptPubKey, tx, 0, 1, SIGHASH_ALL));

    const CTransaction signedTx(tx);
    TransactionSignatureChecker checker(&signedTx, 0, 1);
    BOOST_CHECK(VerifyScript(tx.vin[0].scriptSig, scriptPubKey,
                             SCRIPT_VERIFY_P2SH | SCRIPT_VERIFY_CHECKPQ |
                                 SCRIPT_VERIFY_CLEANSTACK,
                             checker));

    CMutableTransaction corruptedTx(tx);
    corruptedTx.vin[0].scriptSig[corruptedTx.vin[0].scriptSig.size() - 1] ^= 1;
    BOOST_CHECK(!VerifyScript(corruptedTx.vin[0].scriptSig, scriptPubKey,
                              SCRIPT_VERIFY_P2SH | SCRIPT_VERIFY_CHECKPQ |
                                  SCRIPT_VERIFY_CLEANSTACK,
                              checker));

    // Before activation, NOP4 retains its legacy no-op behavior. Q receive
    // issuance is separately gated until upgraded nodes enforce the rule.
    BOOST_CHECK(VerifyScript(CScript(), scriptPubKey, SCRIPT_VERIFY_NONE, checker));
    BOOST_CHECK(!VerifyScript(CScript(), scriptPubKey, SCRIPT_VERIFY_CHECKPQ, checker));
}

BOOST_AUTO_TEST_CASE(crypted_q_keys_survive_lock_and_unlock)
{
    if (!MLDSA44Available()) {
        BOOST_TEST_MESSAGE("Skipping ML-DSA-44 tests: OpenSSL provider unavailable");
        return;
    }

    CPQKey key = MakeTestKey();
    std::vector<unsigned char> pubkey;
    BOOST_REQUIRE(key.GetPubKey(pubkey));
    const CPQKeyID keyID = GetPQKeyID(pubkey);

    TestPQCryptoKeyStore keystore;
    BOOST_REQUIRE(keystore.AddPQKey(key, pubkey));

    CKeyingMaterial master(32, 0x42);
    BOOST_REQUIRE(keystore.EncryptKeys(master));
    BOOST_CHECK(keystore.IsCrypted());
    BOOST_CHECK(keystore.IsLocked());
    BOOST_CHECK(keystore.HavePQKey(keyID));
    BOOST_CHECK(!keystore.GetPQKey(keyID, key));

    CKeyingMaterial wrongMaster(32, 0x24);
    BOOST_CHECK(!keystore.Unlock(wrongMaster));
    BOOST_REQUIRE(keystore.Unlock(master));

    CPQKey recovered;
    BOOST_REQUIRE(keystore.GetPQKey(keyID, recovered));
    std::vector<unsigned char> recoveredPubkey;
    BOOST_REQUIRE(recovered.GetPubKey(recoveredPubkey));
    BOOST_CHECK(pubkey == recoveredPubkey);

    BOOST_REQUIRE(keystore.Lock());
    BOOST_CHECK(!keystore.GetPQKey(keyID, recovered));
}

BOOST_AUTO_TEST_CASE(q_address_generation_waits_for_activation)
{
    const Consensus::Params& params = Params().GetConsensus();
    BOOST_CHECK(VersionBitsTipState(params, Consensus::DEPLOYMENT_PQ) != THRESHOLD_ACTIVE);

    CWallet wallet;
    CPQKeyID keyID;
    BOOST_CHECK(!wallet.GenerateNewPQKey(keyID));

    std::set<CPQKeyID> keys;
    wallet.GetPQKeys(keys);
    BOOST_CHECK(keys.empty());
}

BOOST_AUTO_TEST_SUITE_END()
