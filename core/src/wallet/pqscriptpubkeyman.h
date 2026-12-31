// Copyright (c) 2026 The Kotia developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_WALLET_PQSCRIPTPUBKEYMAN_H
#define BITCOIN_WALLET_PQSCRIPTPUBKEYMAN_H

#include <pqkey.h>
#include <wallet/scriptpubkeyman.h>
#include <wallet/walletdb.h>

#include <map>
#include <memory>
#include <vector>

namespace wallet {
//! Q addresses that are kept ready in each chain. More than for other addresses would only bloat
//! the wallet file: a public key has 1312 bytes.
static constexpr int64_t DEFAULT_PQ_KEYPOOL_SIZE{100};

/**
 * One chain of Q addresses in a descriptor wallet with words, for example m/204'/10'/0'/0'/0',
 * m/204'/10'/0'/0'/1' and so on (see wallet/mnemonic.h).
 *
 * It does for ML-DSA-44 keys what DescriptorScriptPubKeyMan does for the others. There are two
 * differences, both because all steps to these keys are hardened. New addresses can only be made
 * while the wallet is unlocked, so some are kept ready. And the parent of the keys is known by the
 * hash of its secp256k1 public key: the public key itself must not be in the wallet file, as a
 * quantum computer could derive all keys of the chain from it, past the encryption of the wallet.
 */
class PQScriptPubKeyMan final : public ScriptPubKeyMan
{
private:
    //! Private key and chain code of the parent
    static constexpr size_t SECRET_SIZE{64};

    PQKeyChain m_chain GUARDED_BY(cs_pq_man);
    const uint256 m_id;
    const int64_t m_keypool_size;

    // The secret of the chain, in one of the two
    CKeyingMaterial m_secret GUARDED_BY(cs_pq_man);
    std::vector<unsigned char> m_crypted_secret GUARDED_BY(cs_pq_man);
    //! keeps track of whether Unlock has run a thorough check before
    bool m_decryption_thoroughly_checked GUARDED_BY(cs_pq_man){false};

    std::vector<std::vector<unsigned char>> m_pubkeys GUARDED_BY(cs_pq_man); //!< by index
    std::map<CScript, uint32_t> m_map_script_pub_keys GUARDED_BY(cs_pq_man); //!< to the index

    static bool ReadSecret(const CKeyingMaterial& secret, const CKeyID& id, CExtKey& chain_key);
    //! False if the wallet is locked
    bool GetChainKey(CExtKey& chain_key) const EXCLUSIVE_LOCKS_REQUIRED(cs_pq_man);
    CTxDestination GetDestination(uint32_t index) const EXCLUSIVE_LOCKS_REQUIRED(cs_pq_man);
    CScript AddPubKey(std::vector<unsigned char> pubkey) EXCLUSIVE_LOCKS_REQUIRED(cs_pq_man);
    bool TopUpWithDB(WalletBatch& batch, unsigned int size) EXCLUSIVE_LOCKS_REQUIRED(cs_pq_man);
    bool WriteNextIndex(uint32_t next_index) EXCLUSIVE_LOCKS_REQUIRED(cs_pq_man);
    std::unique_ptr<FlatSigningProvider> GetSigningProvider(const CScript& script, bool include_private) const;

public:
    mutable RecursiveMutex cs_pq_man;

    PQScriptPubKeyMan(WalletStorage& storage, const PQKeyChain& chain, int64_t keypool_size)
        : ScriptPubKeyMan(storage), m_chain(chain), m_id(chain.GetID()), m_keypool_size(keypool_size) {}

    //! Stores this new chain and its secret in the wallet file and prepares the first addresses
    bool Setup(WalletBatch& batch, const CExtKey& chain_key);

    // Used by LoadWallet, in this order
    bool LoadSecret(const CKeyingMaterial& secret);
    bool LoadCryptedSecret(const std::vector<unsigned char>& crypted_secret);
    //! Takes the public keys up to the first gap. The others are made again when the wallet is unlocked.
    void LoadPubKeys(std::map<uint32_t, std::vector<unsigned char>> pubkeys);

    util::Result<CTxDestination> GetNewDestination(OutputType type) override;
    isminetype IsMine(const CScript& script) const override;

    bool CheckDecryptionKey(const CKeyingMaterial& master_key) override;
    bool Encrypt(const CKeyingMaterial& master_key, WalletBatch* batch) override;

    util::Result<CTxDestination> GetReservedDestination(OutputType type, bool internal, int64_t& index, CKeyPool& keypool) override;
    void ReturnDestination(int64_t index, bool internal, const CTxDestination& addr) override;

    bool TopUp(unsigned int size = 0) override;
    std::vector<WalletDestination> MarkUnusedAddresses(const CScript& script) override;

    bool IsHDEnabled() const override { return true; }
    bool CanGetAddresses(bool internal = false) const override { return true; }
    bool HavePrivateKeys() const override { return true; }

    std::optional<int64_t> GetOldestKeyPoolTime() const override { return std::nullopt; } //!< as in DescriptorScriptPubKeyMan
    unsigned int GetKeyPoolSize() const override;
    int64_t GetTimeFirstKey() const override;
    std::unique_ptr<CKeyMetadata> GetMetadata(const CTxDestination& dest) const override;

    std::unique_ptr<SigningProvider> GetSolvingProvider(const CScript& script) const override;
    bool GetPQKey(const CPQKeyID& keyid, CPQKey& key) const override;
    bool CanProvide(const CScript& script, SignatureData& sigdata) override;
    bool SignTransaction(CMutableTransaction& tx, const std::map<COutPoint, Coin>& coins, int sighash, std::map<int, bilingual_str>& input_errors) const override;
    std::optional<common::PSBTError> FillPSBT(PartiallySignedTransaction& psbt, const PrecomputedTransactionData& txdata, int sighash_type = SIGHASH_DEFAULT, bool sign = true, bool bip32derivs = false, int* n_signed = nullptr, bool finalize = true) const override;

    uint256 GetID() const override { return m_id; }
    PQKeyChain GetChain() const;
    std::unordered_set<CScript, SaltedSipHasher> GetScriptPubKeys() const override { return GetScriptPubKeys(0); }
    std::unordered_set<CScript, SaltedSipHasher> GetScriptPubKeys(int32_t minimum_index) const override;
    int32_t GetEndRange() const override;
};
} // namespace wallet

#endif // BITCOIN_WALLET_PQSCRIPTPUBKEYMAN_H
