// Copyright (c) 2024-2026 Kotia developers
// Distributed under the MIT software license, see COPYING.
#include <core_io.h>
#include <rpc/util.h>
#include <wallet/coincontrol.h>
#include <wallet/rpc/util.h>
#include <wallet/spend.h>
#include <wallet/wallet.h>
#include <sstream>

namespace wallet {
UniValue SendMoney(CWallet&, const CCoinControl&, std::vector<CRecipient>&, mapValue_t, bool);

RPCHelpMan getnewstealthaddress()
{
    return RPCHelpMan{"getnewstealthaddress",
        "Create a reusable stealth address in a legacy wallet. Make a new backupwallet backup. "
        "The scan key remains readable while locked; the spend key follows wallet encryption.",
        {{"label", RPCArg::Type::STR, RPCArg::Default{""}, "Address label"}},
        RPCResult{RPCResult::Type::OBJ, "", "", {{RPCResult::Type::STR, "stealth_address", "Reusable address"}}},
        RPCExamples{HelpExampleCli("getnewstealthaddress", "")},
        [](const RPCHelpMan&, const JSONRPCRequest& request) -> UniValue {
            auto wallet = GetWalletForJSONRPCRequest(request);
            if (!wallet) return UniValue::VNULL;
            LOCK(wallet->cs_wallet);
            EnsureWalletIsUnlocked(*wallet);
            UniValue result{UniValue::VOBJ};
            const auto label = request.params[0].isNull() ? "" : request.params[0].get_str();
            result.pushKV("stealth_address", wallet->GenerateNewStealthAddress(label).Encode());
            return result;
        }};
}

RPCHelpMan liststealthaddresses()
{
    return RPCHelpMan{"liststealthaddresses", "List reusable receiving addresses.", {},
        RPCResult{RPCResult::Type::ARR, "", "", {{RPCResult::Type::OBJ, "", "", {
            {RPCResult::Type::STR, "address", "Stealth address"},
            {RPCResult::Type::STR, "label", "Address label"}}}}},
        RPCExamples{HelpExampleCli("liststealthaddresses", "")},
        [](const RPCHelpMan&, const JSONRPCRequest& request) -> UniValue {
            auto wallet = GetWalletForJSONRPCRequest(request);
            if (!wallet) return UniValue::VNULL;
            LOCK(wallet->cs_wallet);
            UniValue result{UniValue::VARR};
            for (const auto& [id, view] : wallet->stealthViews) {
                if (!view.scanKey.IsValid()) continue;
                UniValue item{UniValue::VOBJ};
                item.pushKV("address", view.address.Encode());
                item.pushKV("label", view.address.label);
                result.push_back(item);
            }
            return result;
        }};
}

RPCHelpMan sendtostealthaddress()
{
    return RPCHelpMan{"sendtostealthaddress", "Send to a fresh destination derived from a stealth address.",
        {{"stealthaddress", RPCArg::Type::STR, RPCArg::Optional::NO, "Stealth address"},
         {"amount", RPCArg::Type::AMOUNT, RPCArg::Optional::NO, "Amount in KOT"},
         {"comment", RPCArg::Type::STR, RPCArg::Default{""}, "Private wallet comment"}},
        RPCResult{RPCResult::Type::STR_HEX, "", "Transaction id"},
        RPCExamples{HelpExampleCli("sendtostealthaddress", "\"address\" 1")},
        [](const RPCHelpMan&, const JSONRPCRequest& request) -> UniValue {
            auto wallet = GetWalletForJSONRPCRequest(request);
            if (!wallet) return UniValue::VNULL;
            wallet->BlockUntilSyncedToCurrentChain();
            LOCK(wallet->cs_wallet);
            CStealthAddress address;
            if (!address.Decode(request.params[0].get_str())) throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Invalid stealth address");
            auto amount = AmountFromValue(request.params[1]);
            if (amount <= 0) throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid amount");
            CKey ephemeral;
            const auto key = DeriveOneTimePublicKey(address, ephemeral);
            if (!key.IsValid()) throw JSONRPCError(RPC_WALLET_ERROR, "Unable to derive stealth payment");
            std::vector<CRecipient> recipients{{PKHash(key), amount, false},
                {CNoDestination(CreateStealthMetadata(ephemeral.GetPubKey())), 0, false}};
            mapValue_t metadata{{"stealth_sent", "1"}};
            if (!request.params[2].isNull()) metadata["comment"] = request.params[2].get_str();
            return SendMoney(*wallet, CCoinControl{}, recipients, std::move(metadata), false);
        }};
}

RPCHelpMan scanforstealthpayments()
{
    return RPCHelpMan{"scanforstealthpayments", "Check a wallet transaction for stealth payments.",
        {{"txid", RPCArg::Type::STR_HEX, RPCArg::Optional::NO, "Wallet transaction id"}},
        RPCResult{RPCResult::Type::OBJ, "", "", {
            {RPCResult::Type::BOOL, "found", "Whether any output matched"},
            {RPCResult::Type::ARR, "outputs", "Matching outputs", {{RPCResult::Type::NUM, "", "Output index"}}}}},
        RPCExamples{HelpExampleCli("scanforstealthpayments", "\"txid\"")},
        [](const RPCHelpMan&, const JSONRPCRequest& request) -> UniValue {
            auto wallet = GetWalletForJSONRPCRequest(request);
            if (!wallet) return UniValue::VNULL;
            LOCK(wallet->cs_wallet);
            auto tx = wallet->GetWalletTx(ParseHashV(request.params[0], "txid"));
            if (!tx) throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Unknown wallet transaction");
            std::vector<unsigned int> indices;
            bool pending;
            UniValue result{UniValue::VOBJ}, outputs{UniValue::VARR};
            result.pushKV("found", wallet->ScanForStealthPayments(*tx->tx, indices, pending));
            for (auto index : indices) outputs.push_back(index);
            result.pushKV("outputs", outputs);
            return result;
        }};
}

RPCHelpMan getstealthbalance()
{
    return RPCHelpMan{"getstealthbalance", "Confirmed unspent stealth payments with spending keys.", {},
        RPCResult{RPCResult::Type::STR_AMOUNT, "", "Amount in KOT"},
        RPCExamples{HelpExampleCli("getstealthbalance", "")},
        [](const RPCHelpMan&, const JSONRPCRequest& request) -> UniValue {
            auto wallet = GetWalletForJSONRPCRequest(request);
            if (!wallet) return UniValue::VNULL;
            wallet->BlockUntilSyncedToCurrentChain();
            LOCK(wallet->cs_wallet);
            CAmount total{0};
            for (const auto& [hash, record] : wallet->mapWallet) {
                const auto it = record.mapValue.find("stealth_received");
                if (it == record.mapValue.end() || wallet->GetTxDepthInMainChain(record) < 1) continue;
                std::istringstream stream{it->second};
                std::set<unsigned int> seen;
                for (unsigned int i; stream >> i;) {
                    if (i >= record.tx->vout.size() || !seen.insert(i).second || wallet->IsSpent(COutPoint{record.GetHash(), i})) continue;
                    const auto& out = record.tx->vout[i];
                    if (!(wallet->IsMine(out) & ISMINE_SPENDABLE)) continue;
                    if (!MoneyRange(out.nValue) || out.nValue > MAX_MONEY - total) throw JSONRPCError(RPC_WALLET_ERROR, "Amount out of range");
                    total += out.nValue;
                }
            }
            return ValueFromAmount(total);
        }};
}
} // namespace wallet
