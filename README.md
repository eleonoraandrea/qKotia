# Kotia Cash (KOT) — v2.0.27 (Qt6)

**Kotia Cash** is a hybrid **PoW (scrypt) + PoS** blockchain with an
integrated Qt wallet and **client-side CoinJoin mixing** for transaction
privacy.

This 2.0.27 source tree is a Qt6-optimized wallet refresh based on the
powpos2027 codebase. It retains the existing PoS and PoW Scrypt rules and
enables the ML-DSA-44 Q-address rule immediately on every network. Older
nodes do not enforce this rule and cannot validate Q transactions safely.

Based on Bitcoin Core 0.13.2/0.14 code (Novacoin/PPC lineage for the
Proof-of-Stake part), with **cashaddr** encoding, **stealth addresses** and
a native CoinJoin engine built into the wallet.

---

## What it is and what it does

| Feature | Details |
|---|---|
| **Consensus** | Legacy Scrypt through block 1,000,000; beyond that height, PoS only until the parent chain's median time reaches `2027-01-01 00:01 UTC`, then Scrypt + PoS |
| **Rewards** | PoW: 100 KOT/block (block 1: 100,000 KOT) · PoS: 20 KOT/stake |
| **Block time** | 2-minute target per proof type; combined block cadence can increase with both active |
| **Maturity** | coinbase: 20 blocks · stake: min 12 hours |
| **Ports** | P2P `46174` · RPC `46173` (testnet `56174`/`56173`) |
| **Addresses** | cashaddr `kotia:…` (native prefix) + legacy base58 (46/45) |
| **WIF** | prefix 173 · standard BIP32 xprv/xpub |
| **Genesis** | `000008e4586479cd9dc5832b262414a60f152381e371cf7940ffe9f5aa4b80a0` |
| **DNS seeds** | `node1.kotia.cash`, `node2.kotia.cash`, `secondnode.kotia.cash` |

### Q addresses (enabled immediately)

This build enables the existing ML-DSA-44 Q-address rule **from genesis on
mainnet, testnet and regtest**. It does not wait for BIP9 signaling, lock-in
or a future timeout. The deployment metadata remains available so RPC and
mining clients can report it:

- `kotia-cli getblockchaininfo` reports `bip9_softforks.pq.status` as
  `active`.
- `getblocktemplate` lists `pq` in `rules`, and validation applies the Q rule
  to every block from the first one. Without a script flag the byte
  `OP_NOP4` remains a no-op; with this build's consensus flags it enforces the
  ML-DSA-44 rule.
- Every validating node, wallet, miner, pool and service must run this build
  (or another one enforcing exactly this Q consensus rule). Older nodes do not
  enforce it and can disagree with upgraded nodes or accept unprotected Q
  outputs.
- Every validating node must have OpenSSL **3.5 or later** with a working
  ML-DSA-44 provider. Startup checks randomness, key generation, signing and
  verification before starting the node. An OpenSSL configuration enabling
  only the `base` provider is rejected with an error.
- Q keys are not exported by the legacy `dumpwallet`/`dumpprivkey` format and
  are not recovered from a classical HD master key. Use `backupwallet` to back
  up the complete wallet database and test the restore with the same
  compatible wallet software.

**This is a consensus change, not a cosmetic switch.** Do not distribute or
use with real funds without an independent consensus/security review and a
coordinated upgrade of nodes, stakers, miners, pools and services. Enabling
the rule from genesis changes transaction validation for executed `OP_NOP4`
in all scripts, not only Q addresses; existing chain scripts must be checked
for compatibility before release. Already-built files in `releases/` are not
rebuilt automatically when the source changes; see the candidate folders for
their exact scope and test status.

### Privacy: CoinJoin

The wallet ships a **client-side** mixing engine (inspired by Dash
PrivateSend / Wasabi): it splits amounts into **randomly-sized** outputs
(the "denomination" is a cap, not a fixed amount), breaking the
"same amount = same owner" heuristic used by chain analysis.

- Denominations: 0.001 · 0.01 · 0.1 · 1 · 10 KOT
- Configurable remix rounds (default 4) — each round inherits the rounds
  of its inputs
- Per-outpoint rounds tracking, mixing statistics, mempool-chain limits
  with automatic confirmation waiting
- No coordinator required: the transaction is built, signed and
  broadcast entirely by the wallet

**Qt interface**: dedicated CoinJoin page (amount, max-tx cap, rounds,
per-denomination progress, live status, stop button). **RPC**:
`coinjoininfo`, `coinjoinmix <denom> [rounds] [amount]`,
`setcoinjoinenabled`.

### Other wallet features

- **Stealth addresses** (`sm…` prefix): one-time non-reusable addresses
- Integrated **staking** (checkbox + weight/expected time in the GUI)
- BIP32 (HD), multisig, coin control, message sign/verify
- DNS seeds + checkpoints for fast synchronization

### 2.0.27 wallet improvements

- **Qt6 GUI**: build/configure updated for Qt6 (`--with-gui=qt6`, auto-detect Qt6 first) with Qt5 fallback.
- **Refined desktop wallet**: dark Quantum Fusion theme with branded
  navigation bar, prominent balance card, Q status and staking cards,
  redesigned Receive/Send/Transactions/CoinJoin pages, readable empty and
  warning states, scrollable pages on small displays, custom checkbox/combo
  indicators, and synchronization details in a separate non-blocking window.
  Tested at 1000×660 and 850×550 with Qt5 (Qt 5.15.18) and Qt6 (Qt 6.10.2).
- **Explicit Q address creation in Receive**: a dedicated Quantum Q card with
  ML-DSA-44 badge and primary **Generate Q address** action creates a Q key in
  the wallet address book (prompting to unlock an encrypted wallet) and opens
  a redesigned QR/address dialog with monospace address, copy address/URI and
  save image actions, while **Create request** keeps the classic payment
  request. Q address creation was smoke-tested from the GUI on Qt5 and Qt6,
  and address-book persistence was verified on Qt5.
- **Critical startup and payment fixes**: OpenSSL/ML-DSA-44 validation before
  startup and before daemon fork, removal of OpenSSL calls before `main()`,
  overflow checks on totals in sending/RPC/BIP70, rechecks of Q activation at
  commit, and consistent refresh of balances, encryption status and staking.
- **CoinJoin hardening**: CSPRNG-based input/output shuffling, bounded output counts before allocation, validation of denominations/rounds, and a 1,000-transaction cap per mix request across all rounds. Existing round and mempool-chain tracking is preserved.
- **Versioning cleanup**: unified release version to 2.0.27 across configure/client metadata.
- **Build refresh**: cleaned stale generated Qt artifacts so Qt6 toolchain regenerates UI/moc/rcc files.

---

## Previous release packages and GitHub Releases

The binary packages are published as GitHub Releases in the repository
[`eleonoraandrea/qKotia`](https://github.com/eleonoraandrea/qKotia/releases).
They remain experimental candidates, not production releases.

| Release tag | Content |
|---|---|
| [`v2.0.27-candidate-q-immediate-wallet`](https://github.com/eleonoraandrea/qKotia/releases/tag/v2.0.27-candidate-q-immediate-wallet) | Newest candidate: Q rule active from genesis, redesigned wallet UI, explicit Q address creation in Receive; Linux Qt5/Qt6 and Windows/macOS headless cross builds |
| [`v2.0.27-candidate-q-immediate`](https://github.com/eleonoraandrea/qKotia/releases/tag/v2.0.27-candidate-q-immediate) | Previous candidate with Q active from genesis |
| [`v2.0.27-candidate-wallet`](https://github.com/eleonoraandrea/qKotia/releases/tag/v2.0.27-candidate-wallet) | Earlier wallet and critical-fix candidate (BIP9 scheduling) |
| [`v2.0.27-candidate`](https://github.com/eleonoraandrea/qKotia/releases/tag/v2.0.27-candidate) | First 2.0.27 experimental candidate |
| [`qKotia-2.027-linux-legacy`](https://github.com/eleonoraandrea/qKotia/releases/tag/qKotia-2.027-linux-legacy) | Historical qKotia 2.027 Linux x86_64 binaries |
| [`powpos2027`](https://github.com/eleonoraandrea/qKotia/releases/tag/powpos2027) | Historical powpos2027 packages for Windows, macOS and Linux |

Each release archive preserves the original binaries, checksums and
documentation. The local `releases/` folder remains as historical reference and
is not tracked directly in Git because binary files exceed the GitHub 100 MB
per-file limit. See the newest candidate's `BUILD-INFO.md` (inside its archive)
for exactly which tests and platforms were verified.

---

## Building

```bash
./autogen.sh
mkdir -p build && cd build
../configure --with-gui=auto
make -j$(nproc)
```

`--with-gui=auto` tries Qt6 first and falls back to Qt5; use `--with-gui=qt6`
to require Qt6 with no fallback. Other options: `--without-gui` (node only) ·
`--disable-tests` · `--with-incompatible-bdb` (BDB 5.3+) · `--disable-bench`

Native dependencies: C++17-capable compiler + Qt6 (Qt5 fallback), matching
Boost headers and libraries, **OpenSSL 3.5+ with ML-DSA-44**, libevent, Berkeley DB 5.3
(`libdb5.3++-dev`), miniupnpc (optional).

The historical `depends/` recipe uses OpenSSL 1.0.2u and is **not compatible**
with Q consensus. Cross-build dependencies must be updated and independently
verified before producing Windows, macOS or Linux cross-platform releases.
This source tree also contains an old generated
`src/secp256k1/src/libsecp256k1-config.h`. Its quoted includes can shadow
the configuration generated for an out-of-tree build. For a cross-build,
use a clean source staging copy without that generated header and verify
that the target-specific header generated in the build directory is used.
Using `--with-incompatible-bdb` may make wallet databases incompatible with
builds using another Berkeley DB version; back up wallets before testing.

### Tests

```bash
make -C src -j$(nproc) test/test_bitcoin
./src/test/test_bitcoin --run_test=coinjoin_tests   # CoinJoin suite
./src/test/test_bitcoin                             # full module
python3 qa/rpc-tests/scrypt-reactivation.py          # PoS/Scrypt transition on regtest
python3 qa/rpc-tests/pq-payments.py --srcdir=/path/to/build/src
```

---

## CoinJoin RPC — examples

```bash
# status and progress
kotia-cli coinjoininfo

# mix 10 KOT with transactions capped at 1 KOT, 4 rounds
kotia-cli coinjoinmix 1 4 10

# enable automatic mixing (persisted in the wallet)
kotia-cli setcoinjoinenabled true
```

---

## Repository layout

```
src/coinjoin.{h,cpp}        CoinJoin engine (sessions, AutoMix, splitter)
src/qt/coinjoinpage.*       CoinJoin GUI page
src/qt/coinjoinworker.*     background mixing worker (non-blocking UI)
src/wallet/, src/           wallet + node (Bitcoin Core 0.13/0.14 lineage)
src/test/coinjoin_tests.cpp CoinJoin test suite (unit + e2e on regtest)
contrib/fix_bloom_testdata.py  test-vector regeneration tool for forked chains
doc/coinjoin-audit-2026-08-22.md  full CoinJoin wallet audit report
releases/                   prebuilt binaries for Windows/Linux/macOS
```

## Technical changelog

### v2.4 (2026-08-22) — CoinJoin audit
- **RPC deadlock fix**: `coinjoinmix` no longer holds `cs_main`/`cs_wallet`
  for the whole mix (the node used to freeze for the duration of the run)
- **Data race fix**: status/flag/stats are now atomic and lock-guarded
  (GUI/RPC/worker thread safety)
- **Lock-order inversion fixed** in sign/broadcast and coin selection
- **Dust output fix**: minimum mixed output raised above the chain's dust
  threshold (minRelayTxFee = 10000 sat/kB)
- **Fee fix**: 200 B/input + 10% estimate (eliminates "insufficient
  priority" rejections for >1KB mixing transactions)
- **Splitter**: `SplitAmountsForMixing()` — pure and unit-tested; the last
  output can no longer exceed the denomination cap
- Fixed `chunkIndex` underflow on the mempool-chain retry; guards against
  division-by-zero and negative amounts; AutoMix re-entrancy guard
- The `amount` parameter of `coinjoinmix` is now honored; rounds validated 1–100
- CoinJoin settings persisted to and reloaded from the wallet DB
- In-memory wallet keypool no longer attempts to open BerkeleyDB
- Qt: removed dead status timer in the worker
- **New test suite** `coinjoin_tests` (9 cases: unit + full e2e on regtest
  with a real wallet) and repair of the chain's test infrastructure (scrypt
  PoW in the fixture, vectors regenerated for the chain formats) — see
  `doc/coinjoin-audit-2026-08-22.md`

### History (from the original fork)
- v2.13.2.x: fake-stake fix, mempool dust mitigation, BDB 6.2.38, OpenSSL 1.0.2u
- v2.13.2.1: Bitcoin Core 0.13.2 base + 0.14.x backports
- v2.3: CoinJoin engine (sessions, multi-round AutoMix, async worker)
- v2.2: mixing fee-calc fix

## License

MIT — see `COPYING`. Derived from Bitcoin Core (MIT), with Novacoin/PPC
components (MIT) for the Proof-of-Stake part.
