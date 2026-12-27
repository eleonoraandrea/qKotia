// Copyright (c) 2024 Kotia developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "stealth.h"

#include "base58.h"
#include "crypto/sha256.h"
#include "primitives/transaction.h"
#include "random.h"
#include "script/standard.h"
#include "secp256k1.h"

#include <memory>
#include <openssl/bn.h>
#include <openssl/ec.h>
#include <openssl/obj_mac.h>

namespace {
constexpr size_t STEALTH_NONCE_SIZE = 8;
constexpr size_t STEALTH_PUBKEY_SIZE = 33;

const secp256k1_context* StealthContext()
{
    static const std::unique_ptr<secp256k1_context, decltype(&secp256k1_context_destroy)> context(
        secp256k1_context_create(SECP256K1_CONTEXT_VERIFY), secp256k1_context_destroy);
    return context.get();
}

// Preserve the original Kotia tweak: SHA256d of the compressed ECDH point.
bool GetStealthTweak(const CKey& secret, const CPubKey& peer, CPrivKey& tweak)
{
    if (!secret.IsValid() || !peer.IsCompressed())
        return false;

    const std::unique_ptr<EC_GROUP, decltype(&EC_GROUP_free)> group(
        EC_GROUP_new_by_curve_name(NID_secp256k1), EC_GROUP_free);
    if (!group)
        return false;

    const std::unique_ptr<EC_POINT, decltype(&EC_POINT_clear_free)> point(EC_POINT_new(group.get()), EC_POINT_clear_free);
    const std::unique_ptr<BN_CTX, decltype(&BN_CTX_free)> context(BN_CTX_secure_new(), BN_CTX_free);
    const std::unique_ptr<BIGNUM, decltype(&BN_clear_free)> scalar(BN_secure_new(), BN_clear_free);
    if (!point || !context || !scalar || !BN_bin2bn(secret.begin(), secret.size(), scalar.get()))
        return false;

    BN_set_flags(scalar.get(), BN_FLG_CONSTTIME);
    if (EC_POINT_oct2point(group.get(), point.get(), peer.begin(), peer.size(), context.get()) != 1 ||
        EC_POINT_mul(group.get(), point.get(), nullptr, point.get(), scalar.get(), context.get()) != 1)
        return false;

    CPrivKey sharedPoint(STEALTH_PUBKEY_SIZE);
    if (EC_POINT_point2oct(group.get(), point.get(), POINT_CONVERSION_COMPRESSED,
                          sharedPoint.data(), sharedPoint.size(), context.get()) != sharedPoint.size())
        return false;

    CPrivKey firstHash(CSHA256::OUTPUT_SIZE);
    CSHA256().Write(sharedPoint.data(), sharedPoint.size()).Finalize(firstHash.data());
    tweak.resize(CSHA256::OUTPUT_SIZE);
    CSHA256().Write(firstHash.data(), firstHash.size()).Finalize(tweak.data());
    return true;
}

CPubKey TweakStealthPublicKey(const CPubKey& spendPubKey, const CPrivKey& tweak)
{
    const secp256k1_context* context = StealthContext();
    secp256k1_pubkey key;
    if (!context || !spendPubKey.IsCompressed() ||
        secp256k1_ec_pubkey_parse(context, &key, spendPubKey.begin(), spendPubKey.size()) != 1 ||
        secp256k1_ec_pubkey_tweak_add(context, &key, tweak.data()) != 1)
        return CPubKey();

    unsigned char encoded[STEALTH_PUBKEY_SIZE];
    size_t size = sizeof(encoded);
    if (secp256k1_ec_pubkey_serialize(context, encoded, &size, &key, SECP256K1_EC_COMPRESSED) != 1)
        return CPubKey();
    return CPubKey(encoded, encoded + size);
}
} // namespace

bool GenerateStealthKeyPair(CKey& scanKey, CKey& spendKey)
{
    scanKey.MakeNewKey(true);
    spendKey.MakeNewKey(true);
    return scanKey.IsValid() && spendKey.IsValid();
}

CStealthAddress CreateStealthAddress(const CPubKey& scanPubKey, const CPubKey& spendPubKey)
{
    CStealthAddress sa;
    sa.scanPubKey = scanPubKey;
    sa.spendPubKey = spendPubKey;
    sa.nSpendOutputs = 1;
    sa.nScanOutputs = 0;
    return sa;
}

std::string CStealthAddress::Encode(bool fTestNet) const
{
    if (!IsValid())
        return {};

    std::vector<unsigned char> data{static_cast<unsigned char>(fTestNet ? 0x2d : 0x2a)};
    data.insert(data.end(), scanPubKey.begin(), scanPubKey.end());
    data.insert(data.end(), spendPubKey.begin(), spendPubKey.end());
    return EncodeBase58Check(data);
}

bool CStealthAddress::Decode(const std::string& encoded)
{
    constexpr size_t keySize = STEALTH_PUBKEY_SIZE;
    std::vector<unsigned char> data;
    if (encoded.size() > 100 || encoded.find('\0') != std::string::npos ||
        !DecodeBase58Check(encoded, data) || data.size() != 1 + 2 * keySize ||
        (data[0] != 0x2a && data[0] != 0x2d))
        return false;

    CStealthAddress decoded = CreateStealthAddress(CPubKey(data.begin() + 1, data.begin() + 1 + keySize),
                                                  CPubKey(data.begin() + 1 + keySize, data.end()));
    if (!decoded.IsValid())
        return false;
    *this = decoded;
    return true;
}

CPubKey DeriveOneTimePublicKey(const CStealthAddress& address, CKey& ephemeralKey)
{
    if (!address.IsValid())
        return CPubKey();
    ephemeralKey.MakeNewKey(true);
    CPrivKey tweak;
    if (!GetStealthTweak(ephemeralKey, address.scanPubKey, tweak))
        return CPubKey();
    return TweakStealthPublicKey(address.spendPubKey, tweak);
}

CPubKey ScanStealthOutput(const CKey& scanKey, const CPubKey& spendPubKey, const CPubKey& ephemeral,
                        CPrivKey& tweak)
{
    if (!GetStealthTweak(scanKey, ephemeral, tweak))
        return CPubKey();
    return TweakStealthPublicKey(spendPubKey, tweak);
}

bool DeriveStealthSpendKey(const CKey& spendKey, const CPrivKey& tweak, CKey& oneTimeKey)
{
    const secp256k1_context* context = StealthContext();
    if (!context || !spendKey.IsValid() || tweak.size() != 32)
        return false;
    CPrivKey secret(spendKey.begin(), spendKey.end());
    if (secp256k1_ec_privkey_tweak_add(context, secret.data(), tweak.data()) != 1)
        return false;
    oneTimeKey.Set(secret.begin(), secret.end(), true);
    return oneTimeKey.IsValid();
}

CScript CreateStealthOutputScript(const CPubKey& oneTimePubKey)
{
    return GetScriptForDestination(oneTimePubKey.GetID());
}

CScript CreateStealthMetadata(const CPubKey& ephemeral)
{
    std::vector<unsigned char> data(STEALTH_NONCE_SIZE);
    GetRandBytes(data.data(), data.size());
    data.insert(data.end(), ephemeral.begin(), ephemeral.end());
    return CScript() << OP_RETURN << data;
}

std::vector<CPubKey> ExtractStealthEphemeralKeys(const CTransaction& tx)
{
    constexpr size_t keySize = STEALTH_PUBKEY_SIZE;
    std::vector<CPubKey> keys;
    for (const CTxOut& out : tx.vout) {
        if (out.nValue != 0 || (out.scriptPubKey.size() != 2 + keySize &&
                                out.scriptPubKey.size() != 2 + STEALTH_NONCE_SIZE + keySize))
            continue;
        CScript::const_iterator it = out.scriptPubKey.begin();
        opcodetype opcode;
        std::vector<unsigned char> data;
        if (!out.scriptPubKey.GetOp(it, opcode) || opcode != OP_RETURN ||
            !out.scriptPubKey.GetOp(it, opcode, data) || it != out.scriptPubKey.end() ||
            (data.size() != keySize && data.size() != STEALTH_NONCE_SIZE + keySize))
            continue;

        CPubKey key(data.end() - keySize, data.end());
        if (key.IsCompressed() && key.IsFullyValid())
            keys.push_back(key);
    }
    return keys;
}
