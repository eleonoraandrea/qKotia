// Copyright (c) 2014-2023 The Blackcoin developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

// Staking start/stop algos by Qtum
// Copyright (c) 2016-2023 The Qtum developers

#include <common/args.h>
#include <wallet/coincontrol.h>
#include <wallet/receive.h>
#include <wallet/staking.h>
#include <node/miner.h>

#include <mutex>

namespace wallet {

static int64_t GetStakeCombineThreshold() { return 500 * COIN; }
static int64_t GetStakeSplitThreshold() { return 2 * GetStakeCombineThreshold(); }

void StakeCoins(CWallet& wallet, bool fStake) {
    node::StakeCoins(fStake, &wallet, wallet.threadStakeMinerGroup);
}

void StartStake(CWallet& wallet) {
    LOCK(wallet.m_stake_thread_mutex);
    if (wallet.m_enabled_staking && wallet.threadStakeMinerGroup) {
        return;
    }
    if (wallet.IsWalletFlagSet(WALLET_FLAG_DISABLE_PRIVATE_KEYS)) {
        wallet.WalletLogPrintf("Wallet can't contain any private keys - staking disabled\n");
        wallet.m_enabled_staking = false;
    }
    else if (wallet.IsWalletFlagSet(WALLET_FLAG_BLANK_WALLET)) {
        wallet.WalletLogPrintf("Wallet is blank - staking disabled\n");
        wallet.m_enabled_staking = false;
    }
    else if (!WITH_LOCK(wallet.cs_wallet, return wallet.GetKeyPoolSize())) {
        wallet.WalletLogPrintf("Error: Keypool is empty, please make sure the wallet contains keys, call keypoolrefill and restart the staking thread\n");
        wallet.m_enabled_staking = false;
    }
    else {
        wallet.m_enabled_staking = true;
    }
    StakeCoins(wallet, wallet.m_enabled_staking);
}

void StopStake(CWallet& wallet) {
    LOCK(wallet.m_stake_thread_mutex);
    if (!wallet.threadStakeMinerGroup) {
        if (wallet.m_enabled_staking)
            wallet.m_enabled_staking = false;
    }
    else {
        {
            std::lock_guard<std::mutex> lock(wallet.cv_block_mutex);
            wallet.m_stop_staking_thread = true;
            wallet.m_enabled_staking = false;
        }
        wallet.cv_new_block.notify_one();
        StakeCoins(wallet, false);
        wallet.threadStakeMinerGroup = 0;
        wallet.m_stop_staking_thread = false;
    }
}

bool IsStakingSupportedKernelType(TxoutType whichType)
{
    // blackcoin: single source of truth for PoS kernel script types supported by CreateCoinStake()
    return whichType == TxoutType::PUBKEY ||
           whichType == TxoutType::PUBKEYHASH ||
           whichType == TxoutType::PQKEYHASH ||
           whichType == TxoutType::WITNESS_V0_KEYHASH ||
           whichType == TxoutType::WITNESS_V1_TAPROOT;
}

bool IsStakingSupportedScript(const CScript& scriptPubKey)
{
    std::vector<std::vector<unsigned char>> vSolutions;
    return IsStakingSupportedKernelType(Solver(scriptPubKey, vSolutions));
}

util::Result<CTxDestination> GetOrCreateSignKey(CWallet& wallet)
{
    AssertLockHeld(wallet.cs_wallet);
    // The key that a program which uses the block template of checkkernel can sign the block with.
    // It has to be a legacy PKHash; untag any stale non-PKHash SIGNKEY entries back to
    // RECEIVE instead of reusing or leaving them behind.
    const std::string label = "SignKey";
    CTxDestination dest;
    bool found = false;
    std::vector<CTxDestination> stale_signkeys;
    wallet.ForEachAddrBookEntry([&](const CTxDestination& _dest, const std::string& _label, bool _is_change, const std::optional<AddressPurpose>& _purpose) {
        if (_is_change) return;
        if (_label == label && _purpose && *_purpose == AddressPurpose::SIGNKEY) {
            if (std::holds_alternative<PKHash>(_dest)) {
                if (!found) {
                    dest = _dest;
                    found = true;
                }
            } else {
                stale_signkeys.push_back(_dest);
            }
        }
    });

    for (const CTxDestination& stale_dest : stale_signkeys) {
        wallet.SetAddressBook(stale_dest, "", AddressPurpose::RECEIVE);
    }

    if (found) {
        return dest;
    }

    if (!wallet.IsLocked()) {
        wallet.TopUpKeyPool();
    }

    auto op_dest = wallet.GetNewDestination(OutputType::LEGACY, label);
    if (!op_dest) {
        return op_dest;
    }
    wallet.SetAddressBook(*op_dest, label, AddressPurpose::SIGNKEY);
    return *op_dest;
}

uint64_t GetStakeWeight(const CWallet& wallet)
{
    LOCK(wallet.cs_wallet);
    // Choose coins to use
    const auto bal = GetBalance(wallet);
    CAmount nBalance = bal.m_mine_trusted;
    if (wallet.IsWalletFlagSet(WALLET_FLAG_DISABLE_PRIVATE_KEYS))
        nBalance += bal.m_watchonly_trusted;

    if (nBalance <= wallet.m_reserve_balance)
        return 0;

    std::set<std::pair<const CWalletTx*, unsigned int> > setCoins;
    CAmount nValueIn = 0;

    CAmount nTargetValue = nBalance - wallet.m_reserve_balance;
    if (!SelectCoinsForStaking(wallet, nTargetValue, setCoins, nValueIn))
        return 0;

    if (setCoins.empty())
        return 0;

    uint64_t nWeight = 0;

    for (std::pair<const CWalletTx*,unsigned int> pcoin : setCoins)
    {
        if (wallet.GetTxDepthInMainChain(*pcoin.first) >= Params().GetConsensus().nCoinbaseMaturity)
        {
            nWeight += pcoin.first->tx->vout[pcoin.second].nValue;
        }
    }

    return nWeight;
}

void AvailableCoinsForStaking(const CWallet& wallet,
                           std::vector<std::pair<const CWalletTx*, unsigned int> >& vCoins,
                           const CCoinControl* coinControl,
                           const CoinFilterParams& params)
{
    AssertLockHeld(wallet.cs_wallet);

    vCoins.clear();
    CAmount nTotal = 0;
    // Staking always allows used addresses, because staking inherently spends from and
    // sends rewards back to the same address. The avoid_reuse privacy feature from Bitcoin
    // is not applicable to staking.
    bool allow_used_addresses = true;
    const int min_depth = std::max(DEFAULT_MIN_DEPTH, Params().GetConsensus().nCoinbaseMaturity);
    const int max_depth = DEFAULT_MAX_DEPTH;
    const bool only_safe = true;

    std::set<uint256> trusted_parents;
    for (const auto& entry : wallet.mapWallet)
    {
        const uint256& wtxid = entry.first;
        const CWalletTx& wtx = entry.second;

        if (wallet.IsTxImmature(wtx))
            continue;

        int nDepth = wallet.GetTxDepthInMainChain(wtx);
        if (nDepth < 0)
            continue;

        // We should not consider coins which aren't at least in our mempool
        // It's possible for these to be conflicted via ancestors which we may never be able to detect
        if (nDepth == 0 && !wtx.InMempool())
            continue;

        bool safeTx = CachedTxIsTrusted(wallet, wtx, trusted_parents);

        if (only_safe && !safeTx) {
            continue;
        }

        if (nDepth < min_depth || nDepth > max_depth) {
            continue;
        }

        for (unsigned int i = 0; i < wtx.tx->vout.size(); i++) {
            const CTxOut& output = wtx.tx->vout[i];
            const COutPoint outpoint(Txid::FromUint256(wtxid), i);

            if (output.nValue < wallet.m_min_staking_amount)
                continue;

            if (output.nValue < params.min_amount || output.nValue > params.max_amount)
                continue;

            if (wallet.IsLockedCoin(outpoint) && params.skip_locked)
                continue;

            if (wallet.IsSpent(outpoint))
                continue;

            // blackcoin: exclude script types that CreateCoinStake() cannot use as PoS kernels
            if (!IsStakingSupportedScript(output.scriptPubKey))
                continue;

            isminetype mine = wallet.IsMine(output);

            if (mine == ISMINE_NO) {
                continue;
            }

            if (!allow_used_addresses && wallet.IsSpentKey(output.scriptPubKey)) {
                continue;
            }

            bool spendable = ((mine & ISMINE_SPENDABLE) != ISMINE_NO);
            if (!spendable && ((mine & ISMINE_WATCH_ONLY) != ISMINE_NO) && coinControl && coinControl->fAllowWatchOnly) {
                std::unique_ptr<SigningProvider> provider = wallet.GetSolvingProvider(output.scriptPubKey);
                bool solvable = provider ? InferDescriptor(output.scriptPubKey, *provider)->IsSolvable() : false;
                spendable = solvable;
            }

            // Filter by spendable outputs only
            if (!spendable && params.only_spendable) continue;

            if (spendable)
                vCoins.push_back(std::make_pair(&wtx, i));

            // Cache total amount as we go
            nTotal += output.nValue;
            // Checks the sum amount of all UTXO's.
            if (params.min_sum_amount != MAX_MONEY) {
                if (nTotal >= params.min_sum_amount) {
                    return;
                }
            }

            // Checks the maximum number of UTXO's.
            if (params.max_count > 0 && vCoins.size() >= params.max_count) {
                return;
            }
        }
    }
}

// Select some coins without random shuffle or best subset approximation
bool SelectCoinsForStaking(const CWallet& wallet, CAmount& nTargetValue, std::set<std::pair<const CWalletTx *, unsigned int> > &setCoinsRet, CAmount& nValueRet)
{
    AssertLockHeld(wallet.cs_wallet);
    std::vector<std::pair<const CWalletTx*, unsigned int> > vCoins;
    CCoinControl coincontrol;
    AvailableCoinsForStaking(wallet, vCoins, &coincontrol);

    setCoinsRet.clear();
    nValueRet = 0;

    for (const std::pair<const CWalletTx*, unsigned int> &output : vCoins)
    {

        const CWalletTx *pcoin = output.first;
        int i = output.second;

        // Stop if we've chosen enough inputs
        if (nValueRet >= nTargetValue)
            break;

        int64_t n = pcoin->tx->vout[i].nValue;

        std::pair<int64_t,std::pair<const CWalletTx*,unsigned int> > coin = std::make_pair(n,std::make_pair(pcoin, i));

        if (n >= nTargetValue)
        {
            // If input value is greater or equal to target then simply insert
            // it into the current subset and exit
            setCoinsRet.insert(coin.second);
            nValueRet += coin.first;
            break;
        }
        else if (n < nTargetValue + CENT)
        {
            setCoinsRet.insert(coin.second);
            nValueRet += coin.first;
        }
    }

    return true;
}

// peercoin: create coin stake transaction
typedef std::vector<unsigned char> valtype;
bool CreateCoinStake(CWallet& wallet, unsigned int nBits, int64_t nSearchInterval, CMutableTransaction& txNew, CAmount& nFees, CKey& block_key)
{
    bool fAllowWatchOnly = wallet.IsWalletFlagSet(WALLET_FLAG_DISABLE_PRIVATE_KEYS);
    arith_uint256 bnTargetPerCoinDay;
    bnTargetPerCoinDay.SetCompact(nBits);

    // Acquire cs_wallet before cs_main to match Bitcoin Core / PoSMiner lock order
    LOCK2(wallet.cs_wallet, cs_main);
    CBlockIndex* pindexPrev = wallet.chain().getTip();
    txNew.vin.clear();
    txNew.vout.clear();

    // Mark coin stake transaction
    txNew.vout.push_back(CTxOut(0, CScript()));

    // Choose coins to use
    const auto bal = GetBalance(wallet);
    CAmount nBalance = bal.m_mine_trusted;
    if (fAllowWatchOnly)
        nBalance += bal.m_watchonly_trusted;

    if (nBalance <= wallet.m_reserve_balance)
        return false;

    std::set<std::pair<const CWalletTx*, unsigned int> > setCoins;
    std::vector<CTransactionRef> vwtxPrev;
    CAmount nAllowedBalance = nBalance - wallet.m_reserve_balance;

    // Select coins with suitable depth
    CAmount nValueInUnused = 0;
    if (!SelectCoinsForStaking(wallet, nAllowedBalance, setCoins, nValueInUnused))
        return false;

    if (setCoins.empty())
        return false;

    if (wallet.stakeCache.size() > setCoins.size() + 100) {
        wallet.stakeCache.clear();
    }
    if (gArgs.GetBoolArg("-stakecache", node::DEFAULT_STAKE_CACHE)) {
        for (const auto& pcoin : setCoins) {
            COutPoint prevoutStake = COutPoint(pcoin.first->GetHash(), pcoin.second);
            CacheKernel(wallet.stakeCache, prevoutStake, pindexPrev, wallet.chain().getCoinsTip());
        }
    } // blackcoin: stakecache

    CAmount nCredit = 0;
    bool fKernelFound = false;
    CScript scriptPubKeyKernel, scriptPubKeyOut;

    if (!wallet.stakeCache.empty()) {
        LogPrint(BCLog::COINSTAKE, "[%s] CheckKernel: cache active, size=%zu\n", wallet.GetName(), wallet.stakeCache.size());
    } // blackcoin: stakecache

    for (const std::pair<const CWalletTx*, unsigned int> &pcoin : setCoins)
    {
        // blackcoin: Optimization
        // We use the cached transaction data in CWalletTx instead of hitting disk with g_txindex->FindTx
        // This reduces block creation time from ~100s to <100ms
        static int nMaxStakeSearchInterval = 60;
        for (unsigned int n=0; n<std::min(nSearchInterval,(int64_t)nMaxStakeSearchInterval) && !fKernelFound; n++)
        {
            // Search backward in time from the given txNew timestamp
            // Search nSearchInterval seconds back up to nMaxStakeSearchInterval
            COutPoint prevoutStake = COutPoint(pcoin.first->GetHash(), pcoin.second);
            if (CheckKernel(pindexPrev, nBits, txNew.nTime - n, prevoutStake,
                            wallet.chain().getCoinsTip(), wallet.stakeCache))
            {
                // Found a kernel
                LogPrint(BCLog::COINSTAKE, "[%s] CreateCoinStake: kernel found\n", wallet.GetName());
                std::vector<valtype> vSolutions;
                scriptPubKeyKernel = pcoin.first->tx->vout[pcoin.second].scriptPubKey;
                const TxoutType whichType{Solver(scriptPubKeyKernel, vSolutions)};

                if (!IsStakingSupportedKernelType(whichType))
                {
                    LogPrint(BCLog::COINSTAKE, "[%s] CreateCoinStake: no support for kernel type=%s\n", wallet.GetName(), GetTxnOutputType(whichType));
                    break;  // only support pay to public key and pay to address and pay to witness keyhash
                }

                CScript block_key_script;
                if (wallet.IsLegacy() && (whichType == TxoutType::PUBKEY || whichType == TxoutType::PUBKEYHASH)) {
                    // The coins go to the public key of their address. The same key signs the block.
                    const CKeyID keyid{whichType == TxoutType::PUBKEY ? CPubKey(vSolutions[0]).GetID() : CKeyID(uint160(vSolutions[0]))};
                    if (!wallet.GetLegacyScriptPubKeyMan()->GetKey(keyid, block_key)) {
                        LogPrint(BCLog::COINSTAKE, "[%s] CreateCoinStake: failed to get key for kernel type=%s\n", wallet.GetName(), GetTxnOutputType(whichType));
                        break;
                    }
                    scriptPubKeyOut = GetScriptForRawPubKey(block_key.GetPubKey());
                } else {
                    // Blocks have an ECDSA signature, a Q key can not make one. So sign the block
                    // with a new key that is only used once and name it in an output that can not
                    // be spent. The signature of the coinstake covers this output too: nobody can
                    // put in another key, and the coins stay in their address.
                    block_key.MakeNewKey(/*fCompressed=*/true);
                    block_key_script = CScript() << OP_RETURN << ToByteVector(block_key.GetPubKey());
                    scriptPubKeyOut = scriptPubKeyKernel;
                }

                txNew.nTime -= n;
                txNew.vin.push_back(CTxIn(pcoin.first->GetHash(), pcoin.second));
                nCredit += pcoin.first->tx->vout[pcoin.second].nValue;
                vwtxPrev.push_back(pcoin.first->tx);
                if (!block_key_script.empty()) txNew.vout.push_back(CTxOut(0, block_key_script));
                txNew.vout.push_back(CTxOut(0, scriptPubKeyOut));
                LogPrint(BCLog::COINSTAKE, "[%s] CreateCoinStake: added kernel type=%d\n", wallet.GetName(), (int)whichType);
                fKernelFound = true;

                if (txNew.nTime < pindexPrev->GetMedianTimePast() + 1) {
                    LogPrint(BCLog::COINSTAKE, "[%s] CreateCoinStake: kernel timestamp %d <= MTP %d, aborting\n",
                             wallet.GetName(), txNew.nTime, pindexPrev->GetMedianTimePast());
                    return false;
                }
                break;
            }
        }
        if (fKernelFound)
            break; // if kernel is found stop searching
    }
    if (!fKernelFound)
        return false;
    if (nCredit == 0 || nCredit > nAllowedBalance)
        return false;

    // The first output that gets coins
    const size_t out{txNew.vout.size() - 1};

    for (const std::pair<const CWalletTx*, unsigned int> &pcoin : setCoins)
    {
        // Attempt to add more inputs
        // Only add coins of the same key/address as kernel
        const CTxOut& coin{pcoin.first->tx->vout[pcoin.second]};
        if ((coin.scriptPubKey == scriptPubKeyKernel || coin.scriptPubKey == scriptPubKeyOut)
            && COutPoint(pcoin.first->GetHash(), pcoin.second) != txNew.vin[0].prevout)
        {
            // Stop adding more inputs if already too many inputs
            if (txNew.vin.size() >= MAX_COINSTAKE_INPUTS)
                break;
            // Stop adding inputs if reached reserve limit
            if (nCredit + coin.nValue > nAllowedBalance)
                break;
            // Do not add additional significant input
            if (coin.nValue >= GetStakeCombineThreshold())
                continue;
            // Do not add input with timestamp later than coinstake (bad-txns-time-earlier-than-input)
            if (pcoin.first->tx->nTime > txNew.nTime)
                continue;

            txNew.vin.push_back(CTxIn(pcoin.first->GetHash(), pcoin.second));
            nCredit += pcoin.first->tx->vout[pcoin.second].nValue;
            vwtxPrev.push_back(pcoin.first->tx);
        }
    }

    // Calculate reward
    CAmount nReward = nFees + GetProofOfStakeSubsidy();
    if (nReward < 0)
        return false;

    nCredit += nReward;

    // Split stake
    if (nCredit >= GetStakeSplitThreshold())
        txNew.vout.push_back(CTxOut(0, scriptPubKeyOut));

    // Set output amount
    if (txNew.vout.size() == out + 2) {
        txNew.vout[out].nValue = (nCredit / 2 / CENT) * CENT;
        txNew.vout[out + 1].nValue = nCredit - txNew.vout[out].nValue;
    } else {
        txNew.vout[out].nValue = nCredit;
    }

    // Sign
    int nIn = 0;

    if (wallet.IsLegacy()) {
        for (const auto &pcoin : vwtxPrev) {
            SignatureData empty;
            if (!SignSignature(*wallet.GetLegacyScriptPubKeyMan(), *pcoin, txNew, nIn++, SIGHASH_ALL, empty)) {
                LogError("%s: failed to sign coinstake\n", __func__);
                return false;
            }
        }
    }
    else
    {
        // Fetch previous transactions (inputs):
        std::map<COutPoint, Coin> coins;
        for (const CTxIn& txin : txNew.vin) {
            coins[txin.prevout]; // Create empty map entry keyed by prevout.
        }
        wallet.chain().findCoins(coins);
        // Script verification errors
        std::map<int, bilingual_str> input_errors;
        if (!wallet.SignTransaction(txNew, coins, SIGHASH_ALL, input_errors)) {
            for (const auto& [idx, err] : input_errors) {
                LogError("%s: failed to sign coinstake input %d: %s\n", __func__, idx, err.original);
            }
            return false;
        }
    }

    // Limit size
    unsigned int nBytes = ::GetSerializeSize(TX_WITH_WITNESS(txNew));
    if (nBytes >= 1000000/5) {
        LogError("%s: exceeded coinstake size limit\n", __func__);
        return false;
    }

    // Successfully generated coinstake
    return true;
}
} // namespace wallet
