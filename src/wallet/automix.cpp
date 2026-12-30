// Distributed under the MIT software license, see COPYING.
#include <wallet/automix.h>
#include <wallet/coincontrol.h>
#include <wallet/spend.h>
#include <wallet/wallet.h>
#include <util/strencodings.h>
#include <random.h>

namespace wallet {
namespace {
auto Setting(const std::string& name) { return std::make_pair(std::string{"cjconfig"}, name); }
constexpr CAmount MIN_OUTPUT{10000};
struct Chunk {
    CAmount amount;
    std::vector<COutPoint> outputs;
};
} // namespace

void AutoMix::Load(CWallet& wallet)
{
    LOCK(wallet.cs_wallet);
    auto db = wallet.GetDatabase().MakeBatch();
    std::string value;
    enabled = db->Read(Setting("enabled"), value) && (value == "1" || value == "true");
    if (db->Read(Setting("rounds"), value)) {
        const auto n = ToIntegral<int>(value);
        if (n && *n >= 1 && *n <= 100) rounds = *n;
    }
}

bool AutoMix::Enable(CWallet& wallet, bool enable)
{
    LOCK(wallet.cs_wallet);
    if (!wallet.GetDatabase().MakeBatch()->Write(Setting("enabled"), std::string{enable ? "1" : "0"})) return false;
    enabled = enable;
    if (!enabled) stop = true;
    return true;
}

// Historical AutoMix is a wallet-local self-transfer. Keep each chunk's
// outputs together across rounds and never add unrelated inputs to a repeat.
AutoMix AutoMix::Run(CWallet& wallet, CAmount cap, int count, CAmount amount)
{
    std::vector<Chunk> chunks;
    {
        LOCK(wallet.cs_wallet);
        if (running || !enabled) throw std::runtime_error("AutoMix already running or disabled");
        if (count < 1 || count > 100 || std::find(CAPS.begin(), CAPS.end(), cap) == CAPS.end())
            throw std::runtime_error("Invalid AutoMix rounds or denomination");
        CCoinControl confirmed;
        confirmed.m_min_depth = 1;
        const auto available = AvailableCoins(wallet, &confirmed).GetTotalAmount();
        if (amount == 0) amount = available;
        if (amount > available || amount < 2 * MIN_OUTPUT) throw std::runtime_error("Invalid or unavailable AutoMix amount");
        const auto n = 1 + (amount - 1) / cap;
        if (n > 1000 / count) throw std::runtime_error("AutoMix request exceeds 1000 transactions");
        for (int i = 0; i < n; ++i) chunks.push_back({amount / n + (i < amount % n), {}});
        requested = count;
        transactions = n * count;
        completed = created = 0;
        fees = mixed = 0;
        running = true;
        stop = false;
        status = "Running";
    }
    try {
        FastRandomContext rng;
        int height{-1}, unconfirmed{0};
        for (int round = 0; round < count; ++round) {
            for (auto& chunk : chunks) {
                LOCK(wallet.cs_wallet);
                if (stop || !enabled) throw std::runtime_error("Stopped");
                if (wallet.IsLocked() || wallet.m_wallet_unlock_staking_only || !wallet.GetBroadcastTransactions() ||
                    wallet.IsWalletFlagSet(WALLET_FLAG_DISABLE_PRIVATE_KEYS)) throw std::runtime_error("Unlocked spending wallet with relay required");
                if (height != wallet.GetLastBlockHeight()) {
                    height = wallet.GetLastBlockHeight();
                    unconfirmed = 0;
                }
                if (unconfirmed >= 20) throw std::runtime_error("Stopped at chain limit; wait for confirmation");
                CCoinControl control;
                if (created == 0) control.m_min_depth = 1;
                if (round > 0) {
                    control.m_allow_other_inputs = false;
                    for (const auto& out : chunk.outputs) {
                        if (wallet.IsSpent(out) || wallet.IsLockedCoin(out)) throw std::runtime_error("Previous output unavailable");
                        control.Select(out);
                    }
                }
                if (chunk.amount < 2 * MIN_OUTPUT) throw std::runtime_error("AutoMix amount too small after fees");
                const auto part = MIN_OUTPUT + rng.randrange(chunk.amount - 2 * MIN_OUTPUT + 1);
                std::vector<CRecipient> recipients;
                for (auto value : {part, chunk.amount - part}) {
                    auto dest = wallet.GetNewDestination(wallet.m_default_address_type, "");
                    if (!dest) throw std::runtime_error(util::ErrorString(dest).original);
                    recipients.push_back({*dest, value, true});
                }
                auto result = CreateTransaction(wallet, recipients, std::nullopt, control, true);
                if (!result) throw std::runtime_error(util::ErrorString(result).original);
                const auto& tx = result->tx;
                if (tx->vin.size() > 20 || result->fee > chunk.amount / 20) throw std::runtime_error("AutoMix input or fee limit exceeded");
                chunk.outputs.clear();
                chunk.amount = 0;
                for (unsigned int i = 0; i < tx->vout.size(); ++i) {
                    if (result->change_pos == i) continue;
                    const auto& out = tx->vout[i];
                    if (out.nValue < MIN_OUTPUT || !(wallet.IsMine(out) & ISMINE_SPENDABLE)) throw std::runtime_error("Invalid AutoMix output");
                    chunk.outputs.emplace_back(tx->GetHash(), i);
                    chunk.amount += out.nValue;
                }
                if (chunk.outputs.size() != 2) throw std::runtime_error("Unexpected AutoMix output count");
                wallet.CommitTransaction(tx, {{"automix", "1"}, {"automix_round", std::to_string(round + 1)}}, {});
                if (!wallet.GetWalletTx(tx->GetHash())->InMempool()) throw std::runtime_error("Transaction recorded but relay failed");
                ++created;
                ++unconfirmed;
                fees += result->fee;
                mixed += chunk.amount;
            }
            LOCK(wallet.cs_wallet);
            ++completed;
        }
        LOCK(wallet.cs_wallet);
        status = "Complete";
    } catch (const std::exception& e) {
        LOCK(wallet.cs_wallet);
        status = e.what();
    }
    LOCK(wallet.cs_wallet);
    running = false;
    return *this;
}
} // namespace wallet
