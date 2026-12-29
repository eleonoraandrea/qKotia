// Copyright (c) 2014-2023 The Blackcoin developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

// Staking start/stop algos by Qtum
// Copyright (c) 2016-2023 The Qtum developers

#ifndef BLACKCOIN_WALLET_STAKE_H
#define BLACKCOIN_WALLET_STAKE_H

#include <script/solver.h>
#include <wallet/spend.h>
#include <wallet/wallet.h>

namespace wallet {
/* Start staking */
void StartStake(CWallet& wallet);

/* Stop staking */
void StopStake(CWallet& wallet);

uint64_t GetStakeWeight(const CWallet& wallet);
// blackcoin: returns true if scriptPubKey is supported by CreateCoinStake(). A script address is if it stands for a SegWit key,
// which only a wallet that has its script can know.
bool IsStakingSupportedScript(const CScript& scriptPubKey, const CWallet* wallet = nullptr);
// The wallet's persistent legacy PKHash SignKey for users of the block template of checkkernel
util::Result<CTxDestination> GetOrCreateSignKey(CWallet& wallet) EXCLUSIVE_LOCKS_REQUIRED(wallet.cs_wallet);
void AvailableCoinsForStaking(const CWallet& wallet,
                           std::vector<std::pair<const CWalletTx*, unsigned int> >& vCoins,
                           const CCoinControl* coinControl = nullptr,
                           const CoinFilterParams& params = {}) EXCLUSIVE_LOCKS_REQUIRED(wallet.cs_wallet);
bool SelectCoinsForStaking(const CWallet& wallet, CAmount& nTargetValue, std::set<std::pair<const CWalletTx *, unsigned int> > &setCoinsRet, CAmount& nValueRet) EXCLUSIVE_LOCKS_REQUIRED(wallet.cs_wallet);
//! Makes a coinstake if a coin of the wallet is a kernel at the time of tx, and says which key has to sign the block.
bool CreateCoinStake(CWallet& wallet, unsigned int nBits, int64_t nSearchInterval, CMutableTransaction& tx, CAmount& nFees, CKey& block_key);

} // namespace wallet

#endif // BLACKCOIN_WALLET_STAKE_H
