// Copyright (c) 2026 The Kotia developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_PQKEY_H
#define BITCOIN_PQKEY_H

#include <support/allocators/secure.h>
#include <uint256.h>

#include <vector>

/** The hash of an ML-DSA-44 public key */
class CPQKeyID : public uint160
{
public:
    CPQKeyID() : uint160() {}
    explicit CPQKeyID(const uint160& in) : uint160(in) {}
};

typedef std::vector<unsigned char, secure_allocator<unsigned char>> CPQSeed;

static constexpr unsigned int MLDSA44_SEED_SIZE = 32;
static constexpr unsigned int MLDSA44_PUBLIC_KEY_SIZE = 1312;
static constexpr unsigned int MLDSA44_SIGNATURE_SIZE = 2420;
//! The scriptSig that spends from a Q address: public key and signature in eight pieces, each with an opcode and two bytes of length
static constexpr unsigned int PQ_SCRIPTSIG_SIZE = MLDSA44_PUBLIC_KEY_SIZE + MLDSA44_SIGNATURE_SIZE + 8 * 3;

/** A deterministic ML-DSA-44 private key represented by its 32-byte seed. */
class CPQKey
{
private:
    CPQSeed seed;
    bool fValid{false};

public:
    bool SetSeed(const unsigned char* begin, size_t size);
    bool SetSeed(const CPQSeed& seedIn) { return SetSeed(seedIn.data(), seedIn.size()); }
    bool MakeNewKey();
    bool IsValid() const { return fValid; }
    const CPQSeed& GetSeed() const { return seed; }
    bool GetPubKey(std::vector<unsigned char>& pubkey) const;
    bool Sign(const uint256& hash, std::vector<unsigned char>& signature) const;
};

/** Verify that OpenSSL can generate, sign and verify ML-DSA-44. */
bool MLDSA44SanityCheck();
bool VerifyMLDSA44(const std::vector<unsigned char>& pubkey,
                   const uint256& hash,
                   const std::vector<unsigned char>& signature);
CPQKeyID GetPQKeyID(const std::vector<unsigned char>& pubkey);

#endif // BITCOIN_PQKEY_H
