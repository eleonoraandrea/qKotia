// Copyright (c) 2026 Kotia developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "stealth.h"

#include "key.h"
#include "primitives/transaction.h"
#include "script/script.h"
#include "test/test_bitcoin.h"
#include "uint256.h"
#include "utilstrencodings.h"

#include <boost/test/unit_test.hpp>

namespace {

CKey ScalarKey(unsigned char value)
{
    std::vector<unsigned char> bytes(32, 0);
    bytes.back() = value;
    CKey key;
    key.Set(bytes.begin(), bytes.end(), true);
    BOOST_REQUIRE(key.IsValid());
    return key;
}

} // namespace

BOOST_FIXTURE_TEST_SUITE(stealth_tests, BasicTestingSetup)

BOOST_AUTO_TEST_CASE(shared_point_tweak_and_private_derivation)
{
    const CKey one = ScalarKey(1);
    const CPubKey generator = one.GetPubKey();

    CPrivKey tweak;
    const CPubKey paymentPubKey = ScanStealthOutput(one, generator, generator, tweak);
    BOOST_REQUIRE(paymentPubKey.IsValid());
    // SHA256d of the compressed generator preserves the legacy Kotia tweak.
    BOOST_CHECK_EQUAL(HexStr(tweak),
        "b1cd0a4eb6d1cea5eb288fb4474ac403eab044004cc48f12bcb4ca8346d487e1");

    CKey paymentKey;
    BOOST_REQUIRE(DeriveStealthSpendKey(one, tweak, paymentKey));
    BOOST_CHECK(paymentKey.GetPubKey() == paymentPubKey);
    BOOST_CHECK_EQUAL(HexStr(paymentKey.begin(), paymentKey.end()),
        "b1cd0a4eb6d1cea5eb288fb4474ac403eab044004cc48f12bcb4ca8346d487e2");
}

BOOST_AUTO_TEST_CASE(address_roundtrip_and_payment_detection)
{
    CKey scanKey, spendKey;
    BOOST_REQUIRE(GenerateStealthKeyPair(scanKey, spendKey));
    CStealthAddress address = CreateStealthAddress(scanKey.GetPubKey(), spendKey.GetPubKey());
    address.label = "receive";
    BOOST_REQUIRE(address.IsValid());

    const std::string encoded = address.Encode();
    CStealthAddress decoded;
    BOOST_REQUIRE(decoded.Decode(encoded));
    BOOST_CHECK(decoded.scanPubKey == address.scanPubKey);
    BOOST_CHECK(decoded.spendPubKey == address.spendPubKey);
    BOOST_CHECK(decoded.label.empty());

    std::string tampered = encoded;
    tampered[tampered.size() - 1] = tampered[tampered.size() - 1] == '1' ? '2' : '1';
    BOOST_CHECK(!decoded.Decode(tampered));
    BOOST_CHECK(!decoded.Decode(encoded + '\0'));

    CKey ephemeral;
    const CPubKey paymentPubKey = DeriveOneTimePublicKey(decoded, ephemeral);
    BOOST_REQUIRE(paymentPubKey.IsValid());
    BOOST_CHECK(paymentPubKey != address.spendPubKey);

    CMutableTransaction mtx;
    mtx.vout.push_back(CTxOut(COIN, CreateStealthOutputScript(paymentPubKey)));
    const CPubKey ephemeralPub = ephemeral.GetPubKey();
    std::vector<unsigned char> metadata(ephemeralPub.begin(), ephemeralPub.end());
    mtx.vout.push_back(CTxOut(0, CScript() << OP_RETURN << metadata));
    const CTransaction tx(mtx);
    BOOST_REQUIRE_EQUAL(ExtractStealthEphemeralKeys(tx).size(), 1U);

    CPrivKey tweak;
    BOOST_CHECK(ScanStealthOutput(scanKey, address.spendPubKey, ephemeralPub, tweak) == paymentPubKey);
    CKey oneTimeKey;
    BOOST_REQUIRE(DeriveStealthSpendKey(spendKey, tweak, oneTimeKey));
    BOOST_CHECK(oneTimeKey.GetPubKey() == paymentPubKey);

    // A different scan key must not identify the payment.
    CKey otherScan, otherSpend;
    BOOST_REQUIRE(GenerateStealthKeyPair(otherScan, otherSpend));
    BOOST_CHECK(ScanStealthOutput(otherScan, address.spendPubKey, ephemeralPub, tweak) != paymentPubKey);
}

BOOST_AUTO_TEST_CASE(legacy_metadata_and_malformed_records)
{
    CKey scanKey, spendKey;
    BOOST_REQUIRE(GenerateStealthKeyPair(scanKey, spendKey));
    const CStealthAddress address = CreateStealthAddress(scanKey.GetPubKey(), spendKey.GetPubKey());
    CKey ephemeral;
    const CPubKey paymentPubKey = DeriveOneTimePublicKey(address, ephemeral);
    BOOST_REQUIRE(paymentPubKey.IsValid());

    // The original sender's format contained only the ephemeral pubkey.
    const CPubKey ephemeralPub = ephemeral.GetPubKey();
    std::vector<unsigned char> legacy(ephemeralPub.begin(), ephemeralPub.end());
    CMutableTransaction mtx;
    mtx.vout.push_back(CTxOut(COIN, CreateStealthOutputScript(paymentPubKey)));
    mtx.vout.push_back(CTxOut(0, CScript() << OP_RETURN << legacy));
    const CTransaction tx(mtx);
    std::vector<CPubKey> keys = ExtractStealthEphemeralKeys(tx);
    BOOST_REQUIRE_EQUAL(keys.size(), 1U);
    BOOST_CHECK(keys[0] == ephemeralPub);

    CPrivKey tweak;
    BOOST_CHECK(ScanStealthOutput(scanKey, address.spendPubKey, keys[0], tweak) == paymentPubKey);

    // The current 8-byte nonce + ephemeral pubkey payload is also accepted,
    // while malformed lengths and non-metadata outputs are ignored.
    std::vector<unsigned char> noncePayload(8, 0x11);
    noncePayload.insert(noncePayload.end(), legacy.begin(), legacy.end());
    CMutableTransaction current;
    current.vout.push_back(CTxOut(0, CScript() << OP_RETURN << noncePayload));
    BOOST_REQUIRE_EQUAL(ExtractStealthEphemeralKeys(CTransaction(current)).size(), 1U);

    CMutableTransaction malformed;
    std::vector<unsigned char> shortPayload(legacy.begin(), legacy.end() - 1);
    malformed.vout.push_back(CTxOut(0, CScript() << OP_RETURN << shortPayload));
    malformed.vout.push_back(CTxOut(0, CScript() << OP_RETURN << legacy << OP_0));
    malformed.vout.push_back(CTxOut(1, CScript() << OP_RETURN << legacy));
    BOOST_CHECK(ExtractStealthEphemeralKeys(CTransaction(malformed)).empty());
}

BOOST_AUTO_TEST_SUITE_END()
