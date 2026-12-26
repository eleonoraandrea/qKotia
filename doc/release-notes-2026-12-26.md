# qKotia 2.0.27 — Features and Fixes (2026-12-26)

This document lists every feature and correctness fix included in the
multi-platform candidate build produced from base commit `d1f6ef4` and the
subsequent fixes committed on `main`.

## Consensus, PoW, PoS and mining

- **PoW subsidy calculation fixed**
  - `GetProofOfWorkReward()` previously read an uninitialized shadowed local
    variable, producing undefined block rewards.
  - Added height-aware `GetProofOfWorkSubsidy(int nBlockHeight)` and use it
    with the actual height in both `BlockAssembler::CreateNewBlock()` and
    `ConnectBlock()`.
  - Subsidy remains 100,000 KOT for block 1 and 100 KOT for all later blocks;
    added tests for heights 1, 2, 1,000,000 and 1,000,001.
- **PoS kernel validation hardened**
  - Added null checks for `pindexPrev` and transaction context.
  - Added prevout bounds and null-output checks.
  - Added compact-target checks (negative, overflow and zero targets).
  - Rejected non-positive input values.
  - Added stack-allocated coinstake/check contexts, removing heap leaks in
    `CheckKernel()`.
  - Added `CCoins::IsAvailable()` checks in `ConnectBlock()` and coinstake
    input bounds checks in `CheckProofOfStake()`.
  - Added missing `cs_main` locking in `CheckProofOfStake()`, `CheckKernel()`
    and `CacheKernel()`.
- **Staking and miner robustness**
  - `CreateCoinStake()` now reads `chainActive.Tip()` under `cs_main`, aborts
    if the tip changes during search, and keeps `cs_main` lock scopes bounded.
  - PoS block template timestamps are aligned to `nStakeTimestampMask`.
  - Mempool transactions with timestamps newer than the candidate block time
    are filtered in both priority and package selection.
  - `SignBlock()` rejects stale templates and templates containing
    transactions newer than the coinstake, preventing invalid blocks and
    inconsistent fee accounting.
  - `ThreadStakeMiner()` catches template exceptions and handles null
    templates without terminating the staking thread.
- **Q consensus rule**
  - ML-DSA-44 Q-address rule remains active from genesis on mainnet, testnet
    and regtest (no BIP9 activation delay).
  - `OP_NOP4` Q signature evaluation now hashes `scriptCode` through `pend`,
    matching `CHECKSIG` behavior.

## New wallet features and GUI

- **Immediate Q address creation**
  - Dedicated Quantum Q card in Receive with **Generate Q address** action,
    encrypted-wallet unlock prompt and QR/address dialog.
  - `File → Create Q Address Now...` menu action.
  - `New Q Address` button in the receiving address book.
  - Optional Q address creation directly in the new-wallet flow.
  - Q addresses can be created and used without waiting for synchronization.
- **BIP39 seed wallets**
  - Added `walletseed` module implementing BIP39 12- or 24-word mnemonic
    generation, normalization, checksum validation and PBKDF2-HMAC-SHA512 seed
    derivation.
  - Deterministic HD master-key import from recovery phrase, WIF master key or
    64-character hexadecimal key.
  - `File → New Wallet...` creates a standard HD wallet from a fresh recovery
    phrase or restores one from phrase/WIF/hex.
- **Multisig wallets and addresses**
  - New-wallet dialog supports m-of-n P2SH multisig wallets (2–7 keys)
    deterministically derived from the recovery phrase.
  - `File → Create Multisig Address...` and Receive → **New multisig address**
    create m-of-n P2SH addresses in the current wallet with copyable redeem
    script.
  - Stored multisig keys/scripts are loaded and spendable; tested by signing
    and verifying a P2SH multisig spend under standard script flags.
- **Wallet master seed and restart flow**
  - `File → Show Wallet Seed...` displays the HD master key in WIF and hex.
  - New-wallet result page shows recovery data, primary/multisig address,
    Q address and redeem script; requires backup confirmation before opening.
  - GUI restarts directly into the new wallet using a PID wait handshake so
    the old process releases locks and listening sockets first.
  - Q keys are independent ML-DSA-44 seeds and are not derived from BIP39/HD
    master keys; full `wallet.dat` backup is required to preserve them.
- **Qt6 GUI completion**
  - Build and GUI verified on Qt 6.10.2 with Qt 5.15.18 fallback.
  - `lrelease` is optional at configure/build time; if missing, translation
    resources are omitted instead of failing configuration.
  - Replaced/version-guarded Qt6-deprecated APIs and fixed GUI styling/layout.
  - P2P sockets are marked `FD_CLOEXEC` so restarted GUI processes do not
    inherit and hold listening ports.
  - Added Qt5/Qt6 GUI verification for overview, send, receive, transactions,
    CoinJoin, Q QR dialog, multisig dialogs, new-wallet dialog and restart.

## Wallet, Q key and CoinJoin fixes

- **Q key validation**
  - `CPQKey` validates ML-DSA-44 seed length and derived public keys.
  - `CWalletDB::WritePQKey()` verifies the public key matches the derived key
    from the seed before writing.
  - `IsKeyType()` recognizes `pqkey` and `pqcKey`.
  - Locked encrypted wallets reject Q key generation until unlocked.
- **Staking coin filtering**
  - `AvailableCoinsForStaking()` only accepts spendable P2PK/P2PKH outputs.
- **CoinJoin hardening**
  - CoinJoin input selection, progress, denomination suggestion and available
    balance exclude Q, P2SH and multisig outputs.
  - Fixed `AddToWallet()` persistence when called with a `NULL`
    `CWalletDB*` for a file-backed wallet; added reload regression test.
  - `AutoMix()` now handles wallet persistence failures and `SignAndBroadcast()`
    verifies signatures before broadcasting.
  - Protected `chainActive.Height()` reads with `cs_main`.
  - Updated Qt coin control estimated input size for Q inputs (3,799 bytes).
  - Fixed stealth payment signing to fail correctly if signing fails.
- **Tests added**
  - PoW subsidy/kernel bound tests.
  - BIP39 official test vector and mnemonic validation tests.
  - Standard/multisig wallet creation and restore from phrase, WIF and hex.
  - Multisig P2SH signing verification.
  - Invalid PQ key rejection and `AddToWallet` persistence tests.

## Verification summary

- Full Linux `test_bitcoin` suite: passed (`No errors detected`).
- Qt5 and Qt6 test suites: passed.
- `qa/rpc-tests/pq-payments.py`: passed.
- Live mainnet compatibility: reindexed snapshot matched historical tip at
  height 1,338,280 and synced live Kotia mainnet through height 1,566,255
  without consensus errors.
- Cross builds: Windows x86_64 (PE32+), macOS arm64 and x86_64 (Mach-O,
  minos 11.0) compiled and inspected with `file`, `objdump`/`llvm-otool`.
  Windows/macOS builds were not runtime-tested on those systems; macOS
  binaries are not code-signed or notarized.

## Multi-platform build output

Local release directory (ignored by Git):
`releases/2027-candidate-wallet-multiplatform/`

Published GitHub Release:
`https://github.com/eleonoraandrea/qKotia/releases/tag/v2.0.27-candidate-wallet-multiplatform`

Platform directories:
- `linux-x86_64-headless`
- `linux-x86_64-qt5`
- `linux-x86_64-qt6`
- `windows-x86_64-headless`
- `macos-arm64-headless`
- `macos-x86_64-headless`

Each directory contains `SHA256SUMS`. Windows/macOS graphical wallets are not
included because the available historical static Qt dependencies require
OpenSSL 1.0 and are incompatible with OpenSSL 3.5/ML-DSA-44; cross builds are
headless only.
