// Copyright (c) 2026 The Kotia developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <pqkey.h>

#include <openssl/core_names.h>
#include <openssl/evp.h>
#include <openssl/opensslv.h>
#include <openssl/params.h>

#if OPENSSL_VERSION_NUMBER < 0x30500000L
#error "Kotia Q-address consensus support requires OpenSSL 3.5 or later"
#endif

bool VerifyMLDSA44(const std::vector<unsigned char>& pubkey,
                   const uint256& hash,
                   const std::vector<unsigned char>& signature)
{
    if (pubkey.size() != MLDSA44_PUBLIC_KEY_SIZE ||
        signature.size() != MLDSA44_SIGNATURE_SIZE)
        return false;

    EVP_PKEY_CTX* keyctx = EVP_PKEY_CTX_new_from_name(nullptr, "ML-DSA-44", nullptr);
    if (!keyctx)
        return false;

    EVP_PKEY* key = nullptr;
    OSSL_PARAM params[] = {
        OSSL_PARAM_construct_octet_string(OSSL_PKEY_PARAM_PUB_KEY,
            const_cast<unsigned char*>(pubkey.data()), pubkey.size()),
        OSSL_PARAM_END
    };
    const bool imported = EVP_PKEY_fromdata_init(keyctx) > 0 &&
        EVP_PKEY_fromdata(keyctx, &key, EVP_PKEY_PUBLIC_KEY, params) > 0;
    EVP_PKEY_CTX_free(keyctx);
    if (!imported) {
        EVP_PKEY_free(key);
        return false;
    }

    EVP_MD_CTX* ctx = EVP_MD_CTX_new();
    const unsigned char* message = reinterpret_cast<const unsigned char*>(hash.begin());
    const bool valid = ctx &&
        EVP_DigestVerifyInit(ctx, nullptr, nullptr, nullptr, key) > 0 &&
        EVP_DigestVerify(ctx, signature.data(), signature.size(),
                         message, hash.size()) == 1;
    EVP_MD_CTX_free(ctx);
    EVP_PKEY_free(key);
    return valid;
}
