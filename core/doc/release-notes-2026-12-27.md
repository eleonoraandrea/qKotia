# qKotia 2.0.27 — Stealth, CoinJoin and Multi-Platform Update (2026-12-27)

This candidate updates the 2026-12-26 multi-platform build with the stealth
address and CoinJoin fixes/tests, and adds Windows/macOS Qt5 cross builds to
the existing Linux headless/Qt5/Qt6 and Windows/macOS headless matrix.

## Stealth addresses

- Fixed public/private stealth derivation and the SHA256d tweak computation.
- Support both legacy and current payment metadata; live scan, rescan and
  locked-wallet scanning are covered.
- Added encrypted migration of legacy stealth metadata and complete wallet
  loading/saving of stealth view keys.
- Completed stealth RPC support (`sendtostealthaddress`, `scanforstealthpayments`,
  `getstealthbalance`, and related wallet RPCs) and CLI parameter conversion.
- Added the Qt Receive workflow and the `Stealth addresses...` dialog for
  creating, listing and copying stealth addresses, including unlock/relock
  handling for encrypted wallets.
- Added unit and functional coverage (`src/test/stealth_tests.cpp`,
  `qa/rpc-tests/stealth-payments.py`). As with Q keys, stealth view keys are
  stored in the wallet database: keep a `wallet.dat`/`backupwallet` backup,
  since `dumpwallet` does not export them.

## CoinJoin

- `AutoMix` with `mixAmount=0` now mixes the full confirmed spendable balance
  minus the fee reserve; unconfirmed change is handled between chunks.
- Randomized input selection, corrected dust threshold, real fee/statistics
  reporting, exclusion of watch-only coins, and reactive stop/wait handling
  (500 ms poll interval).
- Persisted CoinJoin settings and added round validation.
- Extended RPC/CLI support: parameter conversions for `coinjoinmix` and
  `setcoinjoinenabled`, denomination validation, and richer `coinjoininfo`
  status/counters.
- Qt CoinJoin page improvements: checkbox/round synchronization with the
  wallet database, Max amount reserved for fees and transaction limits, exact
  amount parsing, confirmation showing fees/estimated transaction count, Start
  disabled until CoinJoin is enabled, RAII wallet unlock kept for the duration
  of mixing with automatic relock, and safe stop/thread shutdown.
- Added the `AutoMix(0)` integration test to the CoinJoin test suite.

## Tests and verification

- Full Linux C++ unit suite: 233 test cases passed.
- `coinjoin_tests`: 7 test cases passed.
- Functional tests passed: `stealth-payments.py`, `pq-payments.py`,
  `scrypt-reactivation.py`.
- Linux Qt5 CoinJoin smoke test (unlock/relock/persistence) and Qt6 startup
  smoke test passed.
- Manual CLI/RPC CoinJoin checks passed (parameter conversion, invalid
  denomination rejection, empty-wallet status).

## Multi-platform build matrix

- Linux x86_64: headless, Qt5, Qt6.
- Windows x86_64: headless, Qt5 GUI (static Qt 5.9.9 + OpenSSL 3.5.5
  compatibility shim).
- macOS x86_64 and arm64: headless, Qt5 GUI (static Qt 5.9.9 + OpenSSL 3.5.5
  compatibility shim; minimum macOS 11.0).

Windows and macOS deliverables were cross-compiled and verified for format,
architecture and linked dependencies, but were not executed on those systems.
macOS binaries are unsigned and not notarized. The Windows/macOS Qt5 GUI builds
are experimental: they link cleanly, but GUI/TLS paths have not been
runtime-tested on the target systems. Each release directory contains
`SHA256SUMS`; toolchain and dependency details are in `BUILD-INFO.md`.

## Documentation

- Added the technical report `doc/qkotia-post-quantum.pdf` (LaTeX source in
  `doc/qkotia-post-quantum.tex`) describing ML-DSA-44 Q addresses, transaction
  authorization, consensus compatibility and verification scope.
- Published the compiled wallets on the GitHub Release:
  https://github.com/eleonoraandrea/qKotia/releases/tag/v2.0.27-candidate-stealth-coinjoin-multiplatform
