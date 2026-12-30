// Copyright (c) 2024-2026 Kotia developers
// Distributed under the MIT software license, see COPYING.
#include <wallet/wallet.h>
#include <wallet/walletdb.h>
#include <streams.h>

namespace wallet {
static bool DecodeLegacy(const CKeyID& id, const CPrivKey& record, CKey& scan, CKey& spend)
{
    DataStream stream{record};
    CKeyID spend_id;
    CPrivKey a, b;
    stream >> spend_id >> a >> b;
    return stream.empty() && scan.LoadCompressed(a, id) && spend.LoadCompressed(b, spend_id);
}

bool CWallet::LoadStealthRecord(const std::string& type, const CKeyID& id, DataStream& value)
{
    CStealthAddress address;
    CKey scan;
    if (type == "stealthkey") {
        CPrivKey record;
        value >> record;
        CKey spend;
        if (!DecodeLegacy(id, record, scan, spend)) return false;
        address = CreateStealthAddress(scan.GetPubKey(), spend.GetPubKey());
    } else {
        value >> address;
        if (type == "stealthview") {
            CPrivKey secret;
            value >> secret;
            if (!scan.Load(secret, address.scanPubKey, false)) return false;
        }
    }
    return LoadStealthView(id, address, scan, type == "stealthkey");
}

CStealthAddress CWallet::GenerateNewStealthAddress(const std::string& label)
{
    auto* man = GetLegacyScriptPubKeyMan();
    if (!man || IsLocked() || m_wallet_unlock_staking_only || IsWalletFlagSet(WALLET_FLAG_DISABLE_PRIVATE_KEYS))
        throw std::runtime_error("An unlocked legacy wallet with private keys is required");
    if (label.size() > 256) throw std::runtime_error("Label too long");
    CKey scan, spend;
    if (!GenerateStealthKeyPair(scan, spend)) throw std::runtime_error("Unable to generate stealth keys");
    auto address = CreateStealthAddress(scan.GetPubKey(), spend.GetPubKey());
    address.label = label;
    const auto id = address.scanPubKey.GetID();
    if (!man->AddKeyPubKey(spend, address.spendPubKey) ||
        !GetDatabase().MakeBatch()->Write(std::make_pair(std::string{"stealthview"}, id), std::make_pair(address, scan.GetPrivKey()), false) ||
        !LoadStealthView(id, address, scan, false)) throw std::runtime_error("Unable to save stealth address");
    return address;
}

bool CWallet::LoadStealthView(const CKeyID& scanID, const CStealthAddress& address, const CKey& scanKey, bool legacy)
{
    AssertLockHeld(cs_wallet);
    if (!address.IsValid() || address.scanPubKey.GetID() != scanID ||
        (scanKey.IsValid() && scanKey.GetPubKey() != address.scanPubKey))
        return false;

    StealthView& view = stealthViews[scanID];
    if (view.address.spendPubKey.IsValid() && view.address.spendPubKey != address.spendPubKey)
        return false;
    // The old key record did not store a label. Prefer address metadata when present.
    if (!legacy || !view.address.scanPubKey.IsValid())
        view.address = address;
    if (scanKey.IsValid())
        view.scanKey = scanKey;
    if (legacy)
        legacyStealthKeys.insert(scanID);
    MaybeUpdateBirthTime(1);
    return true;
}

bool CWallet::MigrateLegacyStealthKeys()
{
    auto* man = GetLegacyScriptPubKeyMan();
    while (!legacyStealthKeys.empty()) {
        if (!man || IsWalletFlagSet(WALLET_FLAG_DISABLE_PRIVATE_KEYS)) return false;
        const auto id = *legacyStealthKeys.begin();
        const auto& view = stealthViews.at(id);
        auto db = GetDatabase().MakeBatch();
        const auto key = std::make_pair(std::string{"stealthkey"}, id);
        CPrivKey record;
        CKey scan, spend;
        if (!db->Read(key, record) || !DecodeLegacy(id, record, scan, spend) ||
            spend.GetPubKey() != view.address.spendPubKey ||
            (!man->HaveKey(spend.GetPubKey().GetID()) && !man->AddKeyPubKey(spend, spend.GetPubKey()))) return false;
        if (!db->TxnBegin()) return false;
        if (!db->Write(std::make_pair(std::string{"stealthview"}, id), std::make_pair(view.address, scan.GetPrivKey())) || !db->Erase(key)) {
            db->TxnAbort();
            return false;
        }
        if (!db->TxnCommit()) return false;
        legacyStealthKeys.erase(id);
    }
    return true;
}

bool CWallet::ScanForStealthPayments(const CTransaction& tx, std::vector<unsigned int>& outputs, bool& pending)
{
    AssertLockHeld(cs_wallet);
    outputs.clear();
    pending = false;
    auto* man = GetLegacyScriptPubKeyMan();
    if (!man || stealthViews.empty() || IsWalletFlagSet(WALLET_FLAG_DISABLE_PRIVATE_KEYS))
        return false;

    const auto ephemeralKeys = ExtractStealthEphemeralKeys(tx);
    if (ephemeralKeys.empty())
        return false;

    std::multimap<CScript, unsigned int> paymentScripts;
    for (unsigned int i = 0; i < tx.vout.size(); ++i) {
        const CTxOut& output = tx.vout[i];
        if (output.nValue > 0)
            paymentScripts.emplace(output.scriptPubKey, i);
    }
    if (paymentScripts.empty())
        return false;

    std::set<unsigned int> matches;
    for (const CPubKey& ephemeral : ephemeralKeys) {
        for (const auto& entry : stealthViews) {
            const StealthView& view = entry.second;
            if (!view.scanKey.IsValid() ||
                (!man->HaveKey(view.address.spendPubKey.GetID()) && !legacyStealthKeys.count(entry.first)))
                continue;
            CPrivKey tweak;
            const CPubKey pubKey = ScanStealthOutput(view.scanKey, view.address.spendPubKey, ephemeral, tweak);
            if (!pubKey.IsValid())
                continue;
            const CScript script = CreateStealthOutputScript(pubKey);
            const auto range = paymentScripts.equal_range(script);
            if (range.first == range.second)
                continue;
            if (!man->HaveKey(pubKey.GetID())) {
                CKey spendKey, oneTimeKey;
                const bool imported = !m_wallet_unlock_staking_only && man->GetKey(view.address.spendPubKey.GetID(), spendKey) &&
                                      DeriveStealthSpendKey(spendKey, tweak, oneTimeKey) &&
                                      oneTimeKey.GetPubKey() == pubKey && man->AddKeyPubKey(oneTimeKey, pubKey);
                if (!imported) {
                    LOCK(man->cs_KeyStore);
                    if (!man->HaveWatchOnly(script) && !man->AddWatchOnly(script, 1))
                        LogPrintf("Could not persist watch-only stealth output in %s\n", tx.GetHash().ToString());
                    pending = true;
                }
            }
            for (auto it = range.first; it != range.second; ++it)
                matches.insert(it->second);
        }
    }
    outputs.assign(matches.begin(), matches.end());
    return !outputs.empty();
}

void CWallet::CompleteStealthPayments()
{
    AssertLockHeld(cs_wallet);
    if (stealthViews.empty()) return;
    for (auto& entry : mapWallet) {
        CWalletTx& wtx = entry.second;
        auto flag = wtx.mapValue.find("stealth_pending");
        if (flag == wtx.mapValue.end() || flag->second != "1")
            continue;

        std::vector<unsigned int> outputs;
        bool pending;
        if (!ScanForStealthPayments(*wtx.tx, outputs, pending) || pending)
            continue;

        flag->second = "0";
        if (!WalletBatch(GetDatabase()).WriteTx(wtx)) flag->second = "1";
        wtx.MarkDirty();
        NotifyTransactionChanged(wtx.GetHash(), CT_UPDATED);
    }
}
} // namespace wallet
