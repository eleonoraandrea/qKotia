// Distributed under the MIT software license, see COPYING.
#include <core_io.h>
#include <rpc/util.h>
#include <wallet/rpc/util.h>
#include <wallet/wallet.h>

namespace wallet {
static RPCResult MixResult()
{
    return RPCResult{RPCResult::Type::OBJ, "", "Local AutoMix status", {
        {RPCResult::Type::BOOL, "enabled", "Enabled for this wallet"},
        {RPCResult::Type::BOOL, "mixing", "Running"},
        {RPCResult::Type::NUM, "rounds", "Default rounds"},
        {RPCResult::Type::NUM, "total_sessions", "Compatibility field; always 0 for local AutoMix"},
        {RPCResult::Type::NUM, "last_rounds_requested", "Requested rounds"},
        {RPCResult::Type::NUM, "rounds_completed", "Completed rounds"},
        {RPCResult::Type::NUM, "transactions_requested", "Planned transactions"},
        {RPCResult::Type::NUM, "transactions_created", "Relayed transactions"},
        {RPCResult::Type::STR_AMOUNT, "total_mixed", "Output volume across rounds of this request"},
        {RPCResult::Type::STR_AMOUNT, "total_fees", "Fees for this request"},
        {RPCResult::Type::STR, "last_status", "Latest status or stop reason"},
        {RPCResult::Type::ARR, "denominations", "Supported per-transaction caps", {
            {RPCResult::Type::OBJ, "", "", {
                {RPCResult::Type::STR_AMOUNT, "denomination", "Cap in KOT"},
                {RPCResult::Type::NUM, "progress", "Compatibility field; always 0"},
            }},
        }},
    }};
}

static UniValue MixStatus(const AutoMix& mix)
{
    UniValue out{UniValue::VOBJ};
    out.pushKV("enabled", mix.enabled);
    out.pushKV("mixing", mix.running);
    out.pushKV("rounds", mix.rounds);
    out.pushKV("total_sessions", 0);
    out.pushKV("last_rounds_requested", mix.requested);
    out.pushKV("rounds_completed", mix.completed);
    out.pushKV("transactions_requested", mix.transactions);
    out.pushKV("transactions_created", mix.created);
    out.pushKV("total_mixed", ValueFromAmount(mix.mixed));
    out.pushKV("total_fees", ValueFromAmount(mix.fees));
    out.pushKV("last_status", mix.status);
    UniValue denoms(UniValue::VARR);
    for (auto cap : AutoMix::CAPS) {
        UniValue entry(UniValue::VOBJ);
        entry.pushKV("denomination", ValueFromAmount(cap));
        entry.pushKV("progress", 0);
        denoms.push_back(entry);
    }
    out.pushKV("denominations", denoms);
    return out;
}

RPCHelpMan coinjoininfo()
{
    return RPCHelpMan{"coinjoininfo", "Show local AutoMix status. No external participants.", {}, MixResult(),
        RPCExamples{HelpExampleCli("coinjoininfo", "")},
        [](const RPCHelpMan&, const JSONRPCRequest& request) -> UniValue {
            auto wallet = GetWalletForJSONRPCRequest(request);
            if (!wallet) return UniValue::VNULL;
            LOCK(wallet->cs_wallet);
            return MixStatus(wallet->automix);
        }};
}

RPCHelpMan setcoinjoinenabled()
{
    return RPCHelpMan{"setcoinjoinenabled", "Enable local AutoMix or stop and disable it.",
        {{"enabled", RPCArg::Type::BOOL, RPCArg::Optional::NO, "Enable AutoMix"}},
        RPCResult{RPCResult::Type::OBJ, "", "", {{RPCResult::Type::BOOL, "enabled", "Current setting"}}},
        RPCExamples{HelpExampleCli("setcoinjoinenabled", "true")},
        [](const RPCHelpMan&, const JSONRPCRequest& request) -> UniValue {
            auto wallet = GetWalletForJSONRPCRequest(request);
            if (!wallet) return UniValue::VNULL;
            LOCK(wallet->cs_wallet);
            if (!wallet->automix.Enable(*wallet, request.params[0].get_bool())) throw JSONRPCError(RPC_DATABASE_ERROR, "Cannot store AutoMix setting");
            UniValue out{UniValue::VOBJ};
            out.pushKV("enabled", wallet->automix.enabled);
            return out;
        }};
}

RPCHelpMan coinjoinmix()
{
    return RPCHelpMan{"coinjoinmix", "Local AutoMix splits funds between fresh wallet addresses. "
        "It incurs fees and provides no multi-party anonymity. Check last_status for partial completion.",
        {{"denomination", RPCArg::Type::AMOUNT, RPCArg::Optional::NO, "Maximum amount per transaction in KOT (any value of at least 0.0002, for example 0.001, 0.01, 0.1, 1, 10 or 0.25)"},
         {"rounds", RPCArg::Type::NUM, RPCArg::DefaultHint{"wallet setting"}, "1 to 100"},
         {"amount", RPCArg::Type::AMOUNT, RPCArg::DefaultHint{"all confirmed funds"}, "Amount including fees"}},
        MixResult(), RPCExamples{HelpExampleCli("coinjoinmix", "1 2 0.5")},
        [](const RPCHelpMan&, const JSONRPCRequest& request) -> UniValue {
            auto wallet = GetWalletForJSONRPCRequest(request);
            if (!wallet) return UniValue::VNULL;
            wallet->BlockUntilSyncedToCurrentChain();
            const auto cap = AmountFromValue(request.params[0]);
            const auto count = request.params[1].isNull() ? wallet->automix.rounds : request.params[1].getInt<int>();
            const auto amount = request.params[2].isNull() ? 0 : AmountFromValue(request.params[2]);
            if (!request.params[2].isNull() && amount <= 0) throw JSONRPCError(RPC_INVALID_PARAMETER, "Amount must be positive");
            EnsureWalletIsUnlocked(*wallet);
            try {
                return MixStatus(wallet->automix.Run(*wallet, cap, count, amount));
            } catch (const std::runtime_error& e) {
                throw JSONRPCError(RPC_WALLET_ERROR, e.what());
            }
        }};
}
} // namespace wallet
