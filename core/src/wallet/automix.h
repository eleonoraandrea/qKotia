// Distributed under the MIT software license, see COPYING.
#ifndef BITCOIN_WALLET_AUTOMIX_H
#define BITCOIN_WALLET_AUTOMIX_H

#include <consensus/amount.h>
#include <array>
#include <string>

namespace wallet {
class CWallet;
// Access under the owning wallet's cs_wallet. Never shared between wallets.
struct AutoMix {
    static constexpr CAmount MIN_OUTPUT{10000};
    static constexpr std::array<CAmount, 5> CAPS{COIN / 1000, COIN / 100, COIN / 10, COIN, 10 * COIN};
    bool enabled{false};
    bool running{false};
    bool stop{false};
    int rounds{4};
    int requested{0};
    int completed{0};
    int transactions{0};
    int created{0};
    CAmount mixed{0};
    CAmount fees{0};
    std::string status{"Idle"};

    void Load(CWallet& wallet);
    bool Enable(CWallet& wallet, bool enable);
    AutoMix Run(CWallet& wallet, CAmount cap, int count, CAmount amount);
};
} // namespace wallet
#endif
