// Copyright (c) 2024 Kotia developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_STEALTH_H
#define BITCOIN_STEALTH_H

#include "key.h"
#include "pubkey.h"
#include "script/script.h"
#include "uint256.h"
#include "serialize.h"
#include "utilstrencodings.h"

class CTransaction;

#include <string>
#include <vector>

/** A stealth address consists of a scan public key and a spend public key */
class CStealthAddress
{
public:
    CPubKey scanPubKey;   // Used to detect incoming payments
    CPubKey spendPubKey;  // Used to derive one-time keys
    uint32_t nSpendOutputs; // Number of spend outputs (usually 1)
    uint32_t nScanOutputs;  // Number of scan outputs (usually 0)
    std::string label;

    CStealthAddress()
    {
        nSpendOutputs = 1;
        nScanOutputs = 0;
    }

    bool IsValid() const
    {
        return scanPubKey.IsCompressed() && spendPubKey.IsCompressed() &&
               scanPubKey.IsFullyValid() && spendPubKey.IsFullyValid();
    }

    /** Encode stealth address to base58 string */
    std::string Encode(bool fTestNet = false) const;

    /** Decode base58 string to stealth address */
    bool Decode(const std::string& encoded);

    ADD_SERIALIZE_METHODS;

    template <typename Stream, typename Operation>
    inline void SerializationOp(Stream& s, Operation ser_action, int nType, int nVersion) {
        READWRITE(scanPubKey);
        READWRITE(spendPubKey);
        READWRITE(nSpendOutputs);
        READWRITE(nScanOutputs);
        READWRITE(LIMITED_STRING(label, 256));
    }
};

bool GenerateStealthKeyPair(CKey& scanKey, CKey& spendKey);
CStealthAddress CreateStealthAddress(const CPubKey& scanPubKey, const CPubKey& spendPubKey);

/** Derive a payment key and generate the sender's ephemeral key. */
CPubKey DeriveOneTimePublicKey(const CStealthAddress& address, CKey& ephemeralKey);
/** Derive the payment public key using only the recipient's view key. */
CPubKey ScanStealthOutput(const CKey& scanKey, const CPubKey& spendPubKey, const CPubKey& ephemeral,
                        CPrivKey& tweak);
bool DeriveStealthSpendKey(const CKey& spendKey, const CPrivKey& tweak, CKey& oneTimeKey);
CScript CreateStealthOutputScript(const CPubKey& oneTimePubKey);
CScript CreateStealthMetadata(const CPubKey& ephemeral);
std::vector<CPubKey> ExtractStealthEphemeralKeys(const CTransaction& tx);

#endif // BITCOIN_STEALTH_H
