// Copyright (c) 2026 The Kotia developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "pqkey.h"

#include "hash.h"
#include "random.h"

#include <openssl/evp.h>
#include <openssl/opensslv.h>

#if OPENSSL_VERSION_NUMBER < 0x30500000L
#error "Kotia Q-address consensus support requires OpenSSL 3.5 or later"
#endif

#if OPENSSL_VERSION_NUMBER >= 0x30500000L
#include <openssl/core_names.h>
#include <openssl/params.h>
#endif

namespace
{

#if OPENSSL_VERSION_NUMBER >= 0x30500000L
EVP_PKEY* CreateMLDSA44Key(const unsigned char* seed, size_t seedSize)
{
    if (!seed || seedSize != MLDSA44_SEED_SIZE)
        return NULL;

    EVP_PKEY_CTX* ctx = EVP_PKEY_CTX_new_from_name(NULL, "ML-DSA-44", NULL);
    if (!ctx)
        return NULL;

    EVP_PKEY* key = NULL;
    OSSL_PARAM params[] = {
        OSSL_PARAM_construct_octet_string(OSSL_PKEY_PARAM_ML_DSA_SEED,
            const_cast<unsigned char*>(seed), seedSize),
        OSSL_PARAM_END
    };

    if (EVP_PKEY_keygen_init(ctx) <= 0 ||
        EVP_PKEY_CTX_set_params(ctx, params) <= 0 ||
        EVP_PKEY_generate(ctx, &key) <= 0) {
        EVP_PKEY_free(key);
        key = NULL;
    }
    EVP_PKEY_CTX_free(ctx);
    return key;
}

#endif

}

bool MLDSA44Available()
{
#if OPENSSL_VERSION_NUMBER >= 0x30500000L
    EVP_PKEY_CTX* ctx = EVP_PKEY_CTX_new_from_name(NULL, "ML-DSA-44", NULL);
    if (!ctx)
        return false;
    EVP_PKEY_CTX_free(ctx);
    return true;
#else
    return false;
#endif
}

bool CPQKey::SetSeed(const unsigned char* begin, size_t size)
{
    fValid = false;
    seed.clear();
    if (!begin || size != MLDSA44_SEED_SIZE || !MLDSA44Available())
        return false;

    seed.assign(begin, begin + size);
    std::vector<unsigned char> pubkey;
    if (!GetPubKey(pubkey)) {
        seed.clear();
        return false;
    }
    fValid = true;
    return true;
}

bool CPQKey::MakeNewKey()
{
    CPQSeed newSeed(MLDSA44_SEED_SIZE);
    GetStrongRandBytes(newSeed.data(), MLDSA44_SEED_SIZE);
    return SetSeed(newSeed);
}

bool CPQKey::GetPubKey(std::vector<unsigned char>& pubkey) const
{
    pubkey.clear();
#if OPENSSL_VERSION_NUMBER >= 0x30500000L
    if (!fValid && seed.size() != MLDSA44_SEED_SIZE)
        return false;

    EVP_PKEY* key = CreateMLDSA44Key(seed.data(), seed.size());
    if (!key)
        return false;

    pubkey.resize(MLDSA44_PUBLIC_KEY_SIZE);
    size_t publicKeySize = 0;
    const bool ok = EVP_PKEY_get_octet_string_param(key, OSSL_PKEY_PARAM_PUB_KEY,
        pubkey.data(), pubkey.size(), &publicKeySize) > 0 &&
        publicKeySize == MLDSA44_PUBLIC_KEY_SIZE;
    EVP_PKEY_free(key);
    if (!ok)
        pubkey.clear();
    return ok;
#else
    return false;
#endif
}

bool CPQKey::Sign(const uint256& hash, std::vector<unsigned char>& signature) const
{
    signature.clear();
#if OPENSSL_VERSION_NUMBER >= 0x30500000L
    if (!fValid || seed.size() != MLDSA44_SEED_SIZE)
        return false;

    EVP_PKEY* key = CreateMLDSA44Key(seed.data(), seed.size());
    EVP_MD_CTX* ctx = EVP_MD_CTX_new();
    if (!key || !ctx) {
        EVP_PKEY_free(key);
        EVP_MD_CTX_free(ctx);
        return false;
    }

    size_t signatureSize = 0;
    const unsigned char* message = reinterpret_cast<const unsigned char*>(hash.begin());
    bool ok = EVP_DigestSignInit(ctx, NULL, NULL, NULL, key) > 0 &&
        EVP_DigestSign(ctx, NULL, &signatureSize, message, hash.size()) > 0 &&
        signatureSize == MLDSA44_SIGNATURE_SIZE;
    if (ok) {
        signature.resize(signatureSize);
        ok = EVP_DigestSign(ctx, signature.data(), &signatureSize,
                            message, hash.size()) > 0 &&
             signatureSize == MLDSA44_SIGNATURE_SIZE;
    }
    EVP_MD_CTX_free(ctx);
    EVP_PKEY_free(key);
    if (!ok)
        signature.clear();
    return ok;
#else
    return false;
#endif
}

bool MLDSA44SanityCheck()
{
    // This is a public test seed, never a wallet key.
    const CPQSeed seed(MLDSA44_SEED_SIZE, 0);
    CPQKey key;
    std::vector<unsigned char> pubkey;
    std::vector<unsigned char> signature;
    const uint256 message;
    if (!key.SetSeed(seed) || !key.GetPubKey(pubkey) ||
        !key.Sign(message, signature) || !VerifyMLDSA44(pubkey, message, signature))
        return false;

    signature[0] ^= 1;
    return !VerifyMLDSA44(pubkey, message, signature);
}

CPQKeyID GetPQKeyID(const std::vector<unsigned char>& pubkey)
{
    return CPQKeyID(Hash160(pubkey.begin(), pubkey.end()));
}
