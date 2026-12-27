# Changelog
## v2.0.27 (2026-12-27 update)
- Fixed stealth address derivation, legacy/current metadata handling, live/rescan/locked-wallet scanning, encrypted migration, RPC/CLI conversion and Qt Receive workflow
- Improved CoinJoin AutoMix full-balance mixing, input randomization, dust/fee/statistics, watch-only exclusion, reactive stop/wait, settings persistence, RPC/CLI validation and Qt unlock/relock/thread-safe lifecycle
- Added stealth unit/functional tests and CoinJoin AutoMix integration coverage; verified full Linux unit suite, CoinJoin tests, functional tests and Qt5/Qt6 GUI smoke tests
- Added Windows Qt5 and macOS Qt5 GUI cross builds to the multi-platform release matrix (experimental, not runtime-tested on target systems)
- Added the post-quantum technical report (`doc/qkotia-post-quantum.pdf`)
- Full details: doc/release-notes-2026-12-27.md
## v2.0.27 (2026-12-26)
- Enabled ML-DSA-44 Q address rule immediately from genesis on mainnet, testnet and regtest
- Added immediate Q address creation actions in Receive, File menu, address book and new-wallet dialog
- Added BIP39 12/24-word seed wallet creation and deterministic restore from mnemonic, WIF or hex master key
- Added standard and m-of-n P2SH multisig wallet creation, multisig address creation and wallet seed display
- Fixed PoW subsidy height logic and uninitialized reward variable
- Hardened PoS kernel validation, coinstake checks, lock scopes, staking tip handling and miner template/exception handling
- Fixed Q OP_NOP4 scriptCode hashing and PQ key/seed validation
- Hardened wallet persistence, CoinJoin input filtering/persistence/signing and staking output selection
- Completed Qt6 support, optional lrelease, wallet-switch restart handshake and P2P socket close-on-exec
- Verified full unit suite, Qt5/Qt6 tests, pq-payments RPC test and cross-platform Linux/Windows/macOS builds
- Full details: doc/release-notes-2026-12-26.md
## v2.13.2.8 (2021-02-24)
- Immediately ban clients operating on forked chains older than nMaxReorganizationDepth
- Fixed IsDust() policy to allow atomic swaps
- Updated fixed seeds for mainnet and testnet
- Updated dependencies for MacOS

## v2.13.2.7 (2020-11-24)
- Dust mitigation in mempool (by JJ12880 from Radium Core) 
- Compile on MacOS Catalina
- Cross-compile MacOS with Xcode 11.3.1
- Updated dependencies for Windows x64, Linux x64, MacOS, ARM64, ARMv7
- Sign/verify compatibility with legacy clients 
- Increased dbcache to 450MB
- Disabled stake cache for now
- Updated fixed seeds for mainnet and testnet

## v2.13.2.6 (2020-07-21)
- Fix staking memory leak (by JJ12880 from Radium Core)
- Updated fixed seeds
- Added secondary kotia DNS seeder

## v2.13.2.5 (2020-04-28)
- Updated Berkeley DB to 6.2.38
- Updated OpenSSL to 1.0.2u
- Updated fixed seeds
- Changed default port on regtest to 35714

## v2.13.2.4 (2019-11-11)
- Updated fixed seeds
- Added burn RPC call
- Set default MAX_OP_RETURN_RELAY to 15000
- Removed unit selector from status bar

## v2.13.2.3 (2019-04-02)
- Updated fixed seeds
- Some small fixes and refactorings
- Fixed wrongly displayed balances in GUI and RPC
- Added header spam filter (fake stake vulnerability fix)
- Added total balance in RPC call getwalletinfo

## v2.13.2.2 (2019-03-13)
- Updated dependencies
- Updated fixed seeds
- Some small fixes and updates
- Fixed walletpassphrase RPC call (wallet now can be unlocked for staking only)
- Allowed connections from peers with protocol version 60016
- Disabled BIP 152

## v2.13.2.1 (2018-12-03)

- Updated to Bitcoin Core 0.13.2
- Some small fixes and updates from Bitcoin Core 0.14.x branch
- Fixed testnet and regtest
- Added Qt 5.9 support for cross-compile
- Added Qt support for ARMv7
- Added out-of-sync modal window (backport of Core's PR8371, PR8802, PR8805, PR8906, PR8985, PR9088, PR9461, PR9462)
- Added support for nested commands and simple value queries in RPC console (backport of Core's PR7783)
- Added abortrescan RPC call (backport of Core's PR10208)
- Added reservebalance RPC call
- Removed SegWit
- Removed replace-by-fee
- Removed address indexes
- Removed relaying of double-spends
- Removed drivechain support using OP_COUNT_ACKS
- Proof-of-stake related code optimized and refactored

## v2.12.1.1 (2018-10-01)

- Rebranded to kotia
- Some small fixes and updates from Bitcoin Core 0.13.x branch
- Added use available balance button in send coins dialog (backport of Core's PR11316)
- Added a button to open the config file in a text editor (backport of Core's PR9890)
- Added uptime RPC call (backport of Core's PR10400)
- Removed P2P alert system (backport of Core's PR7692)
