// Copyright (c) 2026 The Kotia developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_PQKEY_H
#define BITCOIN_PQKEY_H

#include "support/allocators/secure.h"
#include "uint256.h"

#include <vector>

class CPQKeyID : public uint160
{
public:
    CPQKeyID() : uint160() {}
    CPQKeyID(const uint160& in) : uint160(in) {}
};

typedef std::vector<unsigned char, secure_allocator<unsigned char> > CPQSeed;

static const unsigned int MLDSA44_SEED_SIZE = 32;
static const unsigned int MLDSA44_PUBLIC_KEY_SIZE = 1312;
static const unsigned int MLDSA44_SIGNATURE_SIZE = 2420;

/** A deterministic ML-DSA-44 private key represented by its 32-byte seed. */
class CPQKey
{
private:
    CPQSeed seed;
    bool fValid;

public:
    CPQKey() : fValid(false) {}
    CPQKey(const CPQKey& other) : seed(other.seed), fValid(other.fValid) {}

    bool SetSeed(const unsigned char* begin, size_t size);
    bool SetSeed(const CPQSeed& seedIn) { return SetSeed(seedIn.data(), seedIn.size()); }
    bool MakeNewKey();
    bool IsValid() const { return fValid; }
    const CPQSeed& GetSeed() const { return seed; }
    bool GetPubKey(std::vector<unsigned char>& pubkey) const;
    bool Sign(const uint256& hash, std::vector<unsigned char>& signature) const;
};

bool MLDSA44Available();
/** Verify that the configured provider can generate, sign and verify ML-DSA-44. */
bool MLDSA44SanityCheck();
bool VerifyMLDSA44(const std::vector<unsigned char>& pubkey,
                   const uint256& hash,
                   const std::vector<unsigned char>& signature);
CPQKeyID GetPQKeyID(const std::vector<unsigned char>& pubkey);

#endif // BITCOIN_PQKEY_H
