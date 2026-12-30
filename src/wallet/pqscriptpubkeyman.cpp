// Copyright (c) 2026 The Kotia developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <wallet/pqscriptpubkeyman.h>

#include <key_io.h>
#include <psbt.h>
#include <script/sign.h>
#include <tinyformat.h>
#include <util/bip32.h>
#include <util/strencodings.h>
#include <util/translation.h>
#include <wallet/mnemonic.h>

#include <algorithm>
#include <set>
#include <stdexcept>

using common::PSBTError;

namespace wallet {
bool PQScriptPubKeyMan::ReadSecret(const CKeyingMaterial& secret, const CKeyID& id, CExtKey& chain_key)
{
    if (secret.size() != SECRET_SIZE) return false;
    chain_key = {};
    chain_key.key.Set(secret.begin(), secret.begin() + 32, /*fCompressedIn=*/true);
    chain_key.chaincode = ChainCode{Span{secret}.subspan(32)};
    return chain_key.key.IsValid() && chain_key.key.GetPubKey().GetID() == id;
}

bool PQScriptPubKeyMan::GetChainKey(CExtKey& chain_key) const
{
    AssertLockHeld(cs_pq_man);
    if (!m_secret.empty()) return ReadSecret(m_secret, m_chain.key_id, chain_key);
    if (m_storage.IsLocked()) return false;
    CKeyingMaterial secret;
    return m_storage.WithEncryptionKey([&](const CKeyingMaterial& encryption_key) {
        return DecryptSecret(encryption_key, m_crypted_secret, m_id, secret);
    }) && ReadSecret(secret, m_chain.key_id, chain_key);
}

CTxDestination PQScriptPubKeyMan::GetDestination(uint32_t index) const
{
    AssertLockHeld(cs_pq_man);
    const std::vector<unsigned char>& pubkey{m_pubkeys.at(index)};
    if (m_chain.type == OutputType::PQ_SEGWIT) return GetP2MRForKey(pubkey);
    return PQKeyHash(GetPQKeyID(pubkey));
}

CScript PQScriptPubKeyMan::AddPubKey(std::vector<unsigned char> pubkey)
{
    AssertLockHeld(cs_pq_man);
    const uint32_t index{static_cast<uint32_t>(m_pubkeys.size())};
    m_pubkeys.push_back(std::move(pubkey));
    const CScript script{GetScriptForDestination(GetDestination(index))};
    m_map_script_pub_keys.emplace(script, index);
    return script;
}

bool PQScriptPubKeyMan::Setup(WalletBatch& batch, const CExtKey& chain_key)
{
    LOCK(cs_pq_man);
    if (!IsPQOutputType(m_chain.type) || !chain_key.key.IsValid() || chain_key.key.GetPubKey().GetID() != m_chain.key_id) return false;

    CKeyingMaterial secret{UCharCast(chain_key.key.begin()), UCharCast(chain_key.key.end())};
    secret.insert(secret.end(), chain_key.chaincode.begin(), chain_key.chaincode.end());

    if (!batch.WritePQChain(m_id, m_chain)) return false;
    if (m_storage.HasEncryptionKeys()) {
        if (m_storage.IsLocked() || !m_storage.WithEncryptionKey([&](const CKeyingMaterial& encryption_key) {
                return EncryptSecret(encryption_key, secret, m_id, m_crypted_secret);
            }) || !batch.WriteCryptedPQChainKey(m_id, m_crypted_secret)) {
            return false;
        }
    } else {
        m_secret = secret;
        if (!batch.WritePQChainKey(m_id, secret)) return false;
    }
    return TopUpWithDB(batch, /*size=*/0);
}

bool PQScriptPubKeyMan::LoadSecret(const CKeyingMaterial& secret)
{
    LOCK(cs_pq_man);
    CExtKey chain_key;
    if (!m_secret.empty() || !m_crypted_secret.empty() || !ReadSecret(secret, m_chain.key_id, chain_key)) return false;
    m_secret = secret;
    return true;
}

bool PQScriptPubKeyMan::LoadCryptedSecret(const std::vector<unsigned char>& crypted_secret)
{
    LOCK(cs_pq_man);
    if (!m_secret.empty() || !m_crypted_secret.empty() || crypted_secret.empty()) return false;
    m_crypted_secret = crypted_secret;
    return true;
}

void PQScriptPubKeyMan::LoadPubKeys(std::map<uint32_t, std::vector<unsigned char>> pubkeys)
{
    LOCK(cs_pq_man);
    std::set<CScript> scripts;
    for (auto& [index, pubkey] : pubkeys) {
        if (index != m_pubkeys.size()) break;
        scripts.insert(AddPubKey(std::move(pubkey)));
    }
    if (m_pubkeys.size() < std::max<size_t>(pubkeys.size(), m_chain.next_index)) {
        WalletLogPrintf("Q addresses are missing in the wallet file from index %u on. They are made again when the wallet is unlocked.\n", m_pubkeys.size());
    }
    m_storage.TopUpCallback(scripts, this);
}

bool PQScriptPubKeyMan::WriteNextIndex(uint32_t next_index)
{
    AssertLockHeld(cs_pq_man);
    PQKeyChain chain{m_chain};
    chain.next_index = next_index;
    if (!WalletBatch(m_storage.GetDatabase()).WritePQChain(m_id, chain)) return false;
    m_chain = chain;
    return true;
}

util::Result<CTxDestination> PQScriptPubKeyMan::GetNewDestination(OutputType type)
{
    LOCK(cs_pq_man);
    if (type != m_chain.type) {
        throw std::runtime_error(std::string(__func__) + ": Types are inconsistent. Stored type does not match type of newly generated address");
    }
    TopUp();
    if (m_chain.next_index >= m_pubkeys.size()) {
        return util::Error{_("Error: All prepared Q addresses are used. Unlock the wallet to make new ones.")};
    }
    const CTxDestination dest{GetDestination(m_chain.next_index)};
    if (!WriteNextIndex(m_chain.next_index + 1)) {
        return util::Error{_("Error: Unable to create a Q address")};
    }
    return dest;
}

isminetype PQScriptPubKeyMan::IsMine(const CScript& script) const
{
    LOCK(cs_pq_man);
    return m_map_script_pub_keys.contains(script) ? ISMINE_SPENDABLE : ISMINE_NO;
}

bool PQScriptPubKeyMan::CheckDecryptionKey(const CKeyingMaterial& master_key)
{
    LOCK(cs_pq_man);
    if (m_crypted_secret.empty()) return false;
    if (m_decryption_thoroughly_checked) return true;
    CKeyingMaterial secret;
    CExtKey chain_key;
    m_decryption_thoroughly_checked = DecryptSecret(master_key, m_crypted_secret, m_id, secret) && ReadSecret(secret, m_chain.key_id, chain_key);
    return m_decryption_thoroughly_checked;
}

bool PQScriptPubKeyMan::Encrypt(const CKeyingMaterial& master_key, WalletBatch* batch)
{
    LOCK(cs_pq_man);
    if (!m_crypted_secret.empty()) return false;
    std::vector<unsigned char> crypted_secret;
    if (!EncryptSecret(master_key, m_secret, m_id, crypted_secret) || !batch->WriteCryptedPQChainKey(m_id, crypted_secret)) return false;
    m_crypted_secret = std::move(crypted_secret);
    CKeyingMaterial{}.swap(m_secret);
    return true;
}

util::Result<CTxDestination> PQScriptPubKeyMan::GetReservedDestination(OutputType type, bool internal, int64_t& index, CKeyPool& keypool)
{
    LOCK(cs_pq_man);
    auto op_dest{GetNewDestination(type)};
    index = int64_t{m_chain.next_index} - 1;
    return op_dest;
}

void PQScriptPubKeyMan::ReturnDestination(int64_t index, bool internal, const CTxDestination& addr)
{
    LOCK(cs_pq_man);
    // Only the most recent one can be returned
    if (int64_t{m_chain.next_index} - 1 == index) WriteNextIndex(index);
    NotifyCanGetAddressesChanged();
}

bool PQScriptPubKeyMan::TopUp(unsigned int size)
{
    LOCK(cs_pq_man);
    WalletBatch batch(m_storage.GetDatabase());
    if (!batch.TxnBegin()) return false;
    const bool res{TopUpWithDB(batch, size)};
    if (!batch.TxnCommit()) throw std::runtime_error(strprintf("Error during the top up of Q addresses. Cannot commit changes for wallet %s", m_storage.GetDisplayName()));
    return res;
}

bool PQScriptPubKeyMan::TopUpWithDB(WalletBatch& batch, unsigned int size)
{
    AssertLockHeld(cs_pq_man);
    const size_t target{m_chain.next_index + (size > 0 ? size : static_cast<size_t>(m_keypool_size))};
    if (m_pubkeys.size() >= target) return true;
    CExtKey chain_key;
    if (!GetChainKey(chain_key)) return false;

    std::set<CScript> scripts;
    while (m_pubkeys.size() < target) {
        const uint32_t index{static_cast<uint32_t>(m_pubkeys.size())};
        CPQKey key;
        std::vector<unsigned char> pubkey;
        if (!mnemonic::DerivePQKey(chain_key, index, key) || !key.GetPubKey(pubkey)) {
            throw std::runtime_error(std::string(__func__) + ": deriving a Q key failed");
        }
        if (!batch.WritePQChainPubKey(m_id, index, pubkey)) {
            throw std::runtime_error(std::string(__func__) + ": writing a Q address failed");
        }
        scripts.insert(AddPubKey(std::move(pubkey)));
    }
    m_storage.TopUpCallback(scripts, this);
    NotifyCanGetAddressesChanged();
    return true;
}

std::vector<WalletDestination> PQScriptPubKeyMan::MarkUnusedAddresses(const CScript& script)
{
    LOCK(cs_pq_man);
    std::vector<WalletDestination> result;
    const auto it{m_map_script_pub_keys.find(script)};
    if (it == m_map_script_pub_keys.end()) return result;
    if (it->second >= m_chain.next_index) {
        WalletLogPrintf("%s: Detected a used Q address at index %u, mark all Q addresses up to this one as used\n", __func__, it->second);
        for (uint32_t index{m_chain.next_index}; index <= it->second; ++index) {
            result.push_back({GetDestination(index), m_chain.internal});
        }
        if (!WriteNextIndex(it->second + 1)) throw std::runtime_error(std::string(__func__) + ": writing the state of the Q addresses failed");
    }
    if (!TopUp()) {
        WalletLogPrintf("%s: Making new Q addresses failed (locked wallet)\n", __func__);
    }
    return result;
}

unsigned int PQScriptPubKeyMan::GetKeyPoolSize() const
{
    LOCK(cs_pq_man);
    return m_pubkeys.size() - std::min<size_t>(m_chain.next_index, m_pubkeys.size());
}

int64_t PQScriptPubKeyMan::GetTimeFirstKey() const
{
    LOCK(cs_pq_man);
    return m_chain.creation_time;
}

PQKeyChain PQScriptPubKeyMan::GetChain() const
{
    LOCK(cs_pq_man);
    return m_chain;
}

std::unique_ptr<CKeyMetadata> PQScriptPubKeyMan::GetMetadata(const CTxDestination& dest) const
{
    LOCK(cs_pq_man);
    const auto it{m_map_script_pub_keys.find(GetScriptForDestination(dest))};
    if (it == m_map_script_pub_keys.end()) return nullptr;
    auto meta{std::make_unique<CKeyMetadata>(m_chain.creation_time)};
    meta->key_origin = m_chain.origin;
    meta->key_origin.path.push_back(it->second | 0x80000000U);
    meta->has_key_origin = true;
    return meta;
}

std::unique_ptr<FlatSigningProvider> PQScriptPubKeyMan::GetSigningProvider(const CScript& script, bool include_private) const
{
    LOCK(cs_pq_man);
    const auto it{m_map_script_pub_keys.find(script)};
    if (it == m_map_script_pub_keys.end()) return nullptr;
    const std::vector<unsigned char>& pubkey{m_pubkeys.at(it->second)};
    const CPQKeyID id{GetPQKeyID(pubkey)};

    auto provider{std::make_unique<FlatSigningProvider>()};
    provider->pq_pubkeys.emplace(id, pubkey);
    if (m_chain.type == OutputType::PQ_SEGWIT) provider->p2mr_keys.emplace(GetP2MRForKey(pubkey), id);
    CExtKey chain_key;
    CPQKey key;
    if (include_private && GetChainKey(chain_key) && mnemonic::DerivePQKey(chain_key, it->second, key)) provider->pq_keys.emplace(id, key);
    return provider;
}

std::unique_ptr<SigningProvider> PQScriptPubKeyMan::GetSolvingProvider(const CScript& script) const
{
    return GetSigningProvider(script, /*include_private=*/false);
}

bool PQScriptPubKeyMan::GetPQKey(const CPQKeyID& keyid, CPQKey& key) const
{
    LOCK(cs_pq_man);
    for (uint32_t index = 0; index < m_pubkeys.size(); ++index) {
        if (GetPQKeyID(m_pubkeys[index]) != keyid) continue;
        CExtKey chain_key;
        return GetChainKey(chain_key) && mnemonic::DerivePQKey(chain_key, index, key);
    }
    return false;
}

bool PQScriptPubKeyMan::CanProvide(const CScript& script, SignatureData& sigdata)
{
    return IsMine(script) != ISMINE_NO;
}

bool PQScriptPubKeyMan::SignTransaction(CMutableTransaction& tx, const std::map<COutPoint, Coin>& coins, int sighash, std::map<int, bilingual_str>& input_errors) const
{
    FlatSigningProvider keys;
    for (const auto& [_, coin] : coins) {
        if (auto coin_keys{GetSigningProvider(coin.out.scriptPubKey, /*include_private=*/true)}) keys.Merge(std::move(*coin_keys));
    }
    return ::SignTransaction(tx, &keys, coins, sighash, input_errors);
}

std::optional<PSBTError> PQScriptPubKeyMan::FillPSBT(PartiallySignedTransaction& psbtx, const PrecomputedTransactionData& txdata, int sighash_type, bool sign, bool bip32derivs, int* n_signed, bool finalize) const
{
    if (n_signed) {
        *n_signed = 0;
    }
    for (unsigned int i = 0; i < psbtx.tx->vin.size(); ++i) {
        const PSBTInput& input{psbtx.inputs.at(i)};
        if (PSBTInputSigned(input)) continue;

        // Get the Sighash type
        if (sign && input.sighash_type != std::nullopt && *input.sighash_type != sighash_type) {
            return PSBTError::SIGHASH_MISMATCH;
        }

        CTxOut utxo;
        if (!psbtx.GetInputUTXO(utxo, i)) {
            // There is no UTXO, or not the one this input spends
            if (input.non_witness_utxo && psbtx.tx->vin[i].prevout.n >= input.non_witness_utxo->vout.size()) return PSBTError::MISSING_INPUTS;
            continue;
        }
        const auto keys{GetSigningProvider(utxo.scriptPubKey, /*include_private=*/sign)};
        if (!keys) continue;
        SignPSBTInput(HidingSigningProvider(keys.get(), /*hide_secret=*/!sign, /*hide_origin=*/!bip32derivs), psbtx, i, &txdata, sighash_type, nullptr, finalize);

        // As in DescriptorScriptPubKeyMan: without signing, inputs count that this could sign
        if (n_signed && (PSBTInputSigned(input) || !sign)) ++*n_signed;
    }

    for (unsigned int i = 0; i < psbtx.tx->vout.size(); ++i) {
        if (const auto keys{GetSolvingProvider(psbtx.tx->vout.at(i).scriptPubKey)}) {
            UpdatePSBTOutput(HidingSigningProvider(keys.get(), /*hide_secret=*/true, /*hide_origin=*/!bip32derivs), psbtx, i);
        }
    }
    return {};
}

std::unordered_set<CScript, SaltedSipHasher> PQScriptPubKeyMan::GetScriptPubKeys(int32_t minimum_index) const
{
    LOCK(cs_pq_man);
    std::unordered_set<CScript, SaltedSipHasher> scripts;
    for (const auto& [script, index] : m_map_script_pub_keys) {
        if (static_cast<int32_t>(index) >= minimum_index) scripts.insert(script);
    }
    return scripts;
}

int32_t PQScriptPubKeyMan::GetEndRange() const
{
    LOCK(cs_pq_man);
    return m_pubkeys.size();
}
} // namespace wallet
