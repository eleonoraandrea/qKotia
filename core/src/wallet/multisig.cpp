// Copyright (c) 2026 The Kotia developers
// Distributed under the MIT software license, see COPYING.

#include <wallet/wallet.h>
#include <wallet/pqscriptpubkeyman.h>
#include <key_io.h>
#include <script/descriptor.h>
#include <script/solver.h>
#include <tinyformat.h>

namespace wallet {

util::Result<std::pair<std::string, std::string>> CWallet::GenerateNewPQMultisigAddress(int required, int total, const std::string& label)
{
    LOCK(cs_wallet);
    if (total < 2 || total > 14 || required < 1 || required > total) {
        return util::Error{_("P2MR multisig needs 2 to 14 ML-DSA-44 keys and a threshold between 1 and the number of keys")};
    }
    if (IsWalletFlagSet(WALLET_FLAG_DISABLE_PRIVATE_KEYS)) {
        return util::Error{_("Private keys are disabled for this wallet")};
    }
    if (IsLocked()) {
        return util::Error{_("Unlock the wallet to create a P2MR multisig address")};
    }
    if (const auto usable{CheckOutputType(OutputType::PQ_SEGWIT)}; !usable) {
        return util::Error{util::ErrorString(usable)};
    }

    std::vector<std::vector<unsigned char>> pubkeys;
    pubkeys.reserve(total);
    CTxDestination dest;

    if (LegacyScriptPubKeyMan* legacy = GetLegacyScriptPubKeyMan()) {
        for (int i = 0; i < total; ++i) {
            auto generated = legacy->GetNewPQDestination(OutputType::PQ_SEGWIT);
            if (!generated) return util::Error{util::ErrorString(generated)};
            const auto* output = std::get_if<WitnessV2P2MR>(&*generated);
            CPQKeyID id;
            std::vector<unsigned char> pubkey;
            if (!output || !legacy->GetP2MRKeyID(*output, id) || !legacy->GetPQPubKey(id, pubkey)) {
                return util::Error{_("Unable to generate an ML-DSA-44 multisig key")};
            }
            pubkeys.push_back(std::move(pubkey));
        }
        const CScript script = GetP2MRMultiAScript(static_cast<unsigned>(required), pubkeys);
        if (script.empty() || !legacy->AddCScript(script)) {
            return util::Error{_("Unable to save the P2MR multisig script")};
        }
        dest = GetP2MRForScript(script);
        SetAddressBook(dest, label.empty() ? strprintf("%d-of-%d P2MR multisig", required, total) : label, AddressPurpose::RECEIVE);
        return std::make_pair(EncodeDestination(dest), HexStr(script));
    }

    ScriptPubKeyMan* pq = GetScriptPubKeyMan(OutputType::PQ_SEGWIT, /*internal=*/false);
    if (!pq || !pq->HavePrivateKeys()) {
        return util::Error{_("This wallet can not create ML-DSA-44 keys; use a legacy wallet or a wallet with words")};
    }
    for (int i = 0; i < total; ++i) {
        auto generated = pq->GetNewDestination(OutputType::PQ_SEGWIT);
        if (!generated) return util::Error{util::ErrorString(generated)};
        const auto* output = std::get_if<WitnessV2P2MR>(&*generated);
        auto provider = pq->GetSolvingProvider(GetScriptForDestination(*generated));
        CPQKeyID id;
        std::vector<unsigned char> pubkey;
        if (!output || !provider || !provider->GetP2MRKeyID(*output, id) || !provider->GetPQPubKey(id, pubkey)) {
            return util::Error{_("Unable to derive an ML-DSA-44 multisig key")};
        }
        pubkeys.push_back(std::move(pubkey));
    }
    const CScript script = GetP2MRMultiAScript(static_cast<unsigned>(required), pubkeys);
    if (script.empty()) return util::Error{_("Unable to make the P2MR multisig script")};
    std::string desc_str = "mr(pqmulti_a(" + std::to_string(required);
    for (const auto& pubkey : pubkeys) desc_str += "," + HexStr(pubkey);
    desc_str += "))";
    FlatSigningProvider keys;
    std::string desc_error;
    std::unique_ptr<Descriptor> parsed = Parse(desc_str, keys, desc_error, /*require_checksum=*/false);
    if (!parsed) return util::Error{Untranslated(desc_error)};
    WalletDescriptor wallet_desc(std::move(parsed), GetTime(), 0, 0, 0);
    const std::string address_label = label.empty() ? strprintf("%d-of-%d P2MR multisig", required, total) : label;
    if (!AddWalletDescriptor(wallet_desc, FlatSigningProvider{}, address_label, /*internal=*/false)) {
        return util::Error{_("Unable to save the P2MR multisig descriptor")};
    }
    dest = GetP2MRForScript(script);
    return std::make_pair(EncodeDestination(dest), HexStr(script));
}

} // namespace wallet
