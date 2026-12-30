// Copyright (c) 2026 The Kotia developers
// Distributed under the MIT software license, see COPYING.

#include <rpc/util.h>
#include <wallet/rpc/util.h>
#include <wallet/wallet.h>

namespace wallet {
RPCHelpMan createpqmultisigaddress()
{
    return RPCHelpMan{"createpqmultisigaddress",
        "Create an m-of-n ML-DSA-44 multisig address (P2MR) with new keys stored in this wallet. "
        "Requires an unlocked wallet and SegWit/P2MR activation. Make a new full backup.",
        {{"required", RPCArg::Type::NUM, RPCArg::Optional::NO, "Required signatures"},
         {"keys", RPCArg::Type::NUM, RPCArg::Optional::NO, "Total keys, 2 to 14"},
         {"label", RPCArg::Type::STR, RPCArg::Default{""}, "Address label"}},
        RPCResult{RPCResult::Type::OBJ, "", "", {
            {RPCResult::Type::STR, "address", "P2MR multisig address"},
            {RPCResult::Type::STR_HEX, "witnessScript", "ML-DSA-44 multisig leaf script"},
        }},
        RPCExamples{HelpExampleCli("createpqmultisigaddress", "2 3 \"team\"")},
        [](const RPCHelpMan&, const JSONRPCRequest& request) -> UniValue {
            auto wallet = GetWalletForJSONRPCRequest(request);
            if (!wallet) return UniValue::VNULL;
            wallet->BlockUntilSyncedToCurrentChain();
            auto result = wallet->GenerateNewPQMultisigAddress(
                request.params[0].getInt<int>(), request.params[1].getInt<int>(),
                request.params[2].isNull() ? "" : request.params[2].get_str());
            if (!result) throw JSONRPCError(RPC_WALLET_ERROR, util::ErrorString(result).original);
            UniValue out{UniValue::VOBJ};
            out.pushKV("address", result->first);
            out.pushKV("witnessScript", result->second);
            return out;
        }};
}
} // namespace wallet
