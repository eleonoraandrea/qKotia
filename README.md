# qKotia 2.027 — Post-Quantum Kotia Cash Wallet & Node

[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](COPYING)
[![Network: Kotia](https://img.shields.io/badge/network-Kotia%20Cash-0ea5e9.svg)](https://kotia.cash/)

**qKotia** is the post-quantum evolution of **Kotia Cash (KOT) 2.0.27**. It adds
optional **ML-DSA-44** addresses, called **Q addresses**, to the existing Kotia
PoW/PoS blockchain without replacing the classic ECDSA addresses. A Q address
starts with `Q`; classic Kotia addresses keep their existing formats and start
with `K` on mainnet (legacy Base58) or `kotia:` when CashAddr encoding is used.

Q addresses are an opt-in, consensus-gated feature. Classic addresses and
existing wallets continue to work unchanged, and classic funds can be sent to a
Q address — and later spent from Q back to a classic K address — on the same
chain.

> **Mainnet status:** the post-quantum deployment is intentionally **dormant**
> in this source tree (`nStartTime` is far in the future). Q-address generation
> and Q payment relay are disabled until the versionbits deployment is `active`
> on the network. Do **not** send real funds to Q addresses on mainnet before an
> agreed and coordinated activation. See [Activation](#activation-versionbits).

---

## Sintesi in italiano

- **Cosa fa:** estende Kotia Cash 2.0.27 con indirizzi opzionali **Q** protetti
  da firma post-quantum **ML-DSA-44** (FIPS 204), mantenendo compatibilità con
  gli indirizzi classici ECDSA (K mainnet / CashAddr) e con il consenso
  powpos2027 di Kotia.
- **Firme quantum:** ogni chiave Q nasce da un seed casuale di 32 byte; la
  chiave pubblica ML-DSA-44 è di 1312 byte e la firma di 2420 byte. L’output
  script è `OP_DATA_20 <Hash160(pubkey)> OP_NOP4`; `OP_NOP4` diventa la regola
  di spesa post-quantum solo quando la soft fork è attiva, mentre prima resta un
  NOP storico. Per questo la ricezione Q è bloccata prima dell’attivazione.
- **Pagamenti:** dopo l’attivazione si può inviare da K a Q e da Q a K sullo
  stesso wallet/chain. La GUI Qt include **Generate Q address**, il campo
  **From address** per vincolare la spesa agli UTXO di un singolo indirizzo
  (K o Q), e lo stato di attivazione/ML-DSA-44 nella schermata Receive.
- **Attivazione:** deployment versionbits `DEPLOYMENT_PQ` con bit `1`. Mainnet
  e testnet hanno start/timeout nel futuro (dormienti); regtest parte da `0`.
  La configurazione testnet attuale ha soglia 1512 su finestra 5 e non è
  utilizzabile per testare l’attivazione senza una modifica dedicata. Usare
  regtest per test funzionali.
- **Build:** `./autogen.sh`, poi `./configure --with-gui=qt6 --enable-tests
  --with-incompatible-bdb`, `make -j$(nproc)`. È richiesto **OpenSSL 3.5+** con
  provider ML-DSA-44 (testato con OpenSSL 3.5.5), Boost, Berkeley DB, Qt6 o
  Qt5, protobuf per la GUI BIP70. La build Qt6 richiede C++17 (configurato
  automaticamente).
- **Stato test:** 218 test core, suite Qt6 e Qt5, 28 casi `kotia-tx`, test
  crittografici/DB wallet e test GUI regtest bidirezionale K→Q/Q→K completati
  con esito positivo il 2026-12-19.

---

## Table of Contents

1. [What qKotia is](#what-qkotia-is)
2. [What qKotia 2.027 adds](#what-qkotia-2027-adds)
3. [How quantum signatures work](#how-quantum-signatures-work)
4. [Activation and versionbits](#activation-and-versionbits)
5. [Wallet, GUI and CLI usage](#wallet-gui-and-cli-usage)
6. [Wallet storage and encryption](#wallet-storage-and-encryption)
7. [Building from source](#building-from-source)
8. [Running and testing](#running-and-testing)
9. [Repository layout](#repository-layout)
10. [Verification record](#verification-record)
11. [Security notes and limitations](#security-notes-and-limitations)
12. [Kotia base features](#kotia-base-features)
13. [Contributors and license](#contributors-and-license)

---

## What qKotia is

qKotia is a full Kotia Cash node and desktop wallet built on the Kotia 2.0.27
codebase (Bitcoin Core 0.13/0.14 lineage, Blackcoin/Novacoin Proof-of-Stake
lineage, and Kotia's Qt wallet and CoinJoin engine):

- `kotiad` — full node daemon;
- `kotia-cli` — JSON-RPC command line client;
- `kotia-tx` — transaction creation/signing utility;
- `kotia-qt` — Qt desktop wallet and integrated node;
- `test_bitcoin` / `qt/test/test_bitcoin-qt` — unit and GUI test suites.

The chain remains Kotia Cash: Scrypt Proof-of-Work and Proof-of-Stake,
cashaddr `kotia:...` addresses, legacy Base58 addresses, stealth addresses, and
client-side CoinJoin mixing. qKotia does not create a separate token or a
separate chain; classic ECDSA outputs and Q ML-DSA-44 outputs live in the same
transaction and UTXO set.

### What qKotia 2.027 adds

| Area | qKotia change |
|---|---|
| Post-quantum keys | Deterministic ML-DSA-44 keys represented by a 32-byte seed, implemented with OpenSSL 3.5+ EVP APIs |
| Q addresses | Base58Check `CPQKeyID` addresses with network version byte `58`; mainnet addresses start with `Q` |
| Output type | `TX_PQKEYHASH` (`pqkeyhash`) script: `OP_DATA_20 <Hash160(ML-DSA-44 pubkey)> OP_NOP4` |
| Spend verification | `SCRIPT_VERIFY_CHECKPQ` / `OP_NOP4` consensus rule validates fragmented ML-DSA-44 public key and signature |
| Activation | BIP9-style `DEPLOYMENT_PQ` versionbits, bit `1` |
| Wallet safety | Q key generation and Q payment creation gated until `THRESHOLD_ACTIVE`; mempool rejects `premature-q-output`; policy rejects `pq-not-active` |
| Wallet DB | Plaintext `pqkey` and encrypted `pqcKey` records, checksum and reload validation, lock/unlock support |
| RPC | `getnewpqaddress`; `validateaddress` reports `ispq`, `algorithm: "ML-DSA-44"`, and wallet `pubkey` |
| Qt wallet | Startup version **2.027**, `ML-DSA-44 enabled` status, **Generate Q address** button, Send **From address** filter, Q URI round-trips |
| Build/UI compatibility | Qt6 support and Qt5 compatibility fixes, Qt6 C++17 build path, Qt6 `Kotia 2.027` splash/about/title |
| Shutdown | Qt wallet detaches wallet/client models and stops timers before core shutdown, avoiding use-after-free and Boost mutex assertions |

Classic keys, classic transaction signing, existing chain parameters, and the
Scrypt/PoS switchover logic are preserved. The post-quantum feature is opt-in
at the address/UTXO level: an existing K wallet does not need migration.

---

## How quantum signatures work

### Cryptographic parameters

qKotia uses **ML-DSA-44** from OpenSSL 3.5+ (`EVP_PKEY_CTX_new_from_name(NULL,
"ML-DSA-44", NULL)`).

| Parameter | Value |
|---|---|
| Algorithm | ML-DSA-44 (NIST FIPS 204) |
| Private key representation | 32-byte seed (`CPQSeed`), generated with `GetStrongRandBytes` |
| Public key size | **1312 bytes** |
| Signature size | **2420 bytes** |
| Key identifier | `Hash160(pubkey)` = RIPEMD-160(SHA-256(pubkey)), 20 bytes |
| Address encoding | Base58Check with version byte `58` (`PQ_ADDRESS`), 34 characters, prefix `Q` |
| Signing mode | OpenSSL `EVP_DigestSign` / `EVP_DigestVerify` with ML-DSA-44 and no extra prehash; the 32-byte transaction sighash is the signed message |
| Sighash for Q spends | `SIGHASH_ALL` (fixed by the Q signature creator/verifier) |

Implementation files:

- `src/pqkey.h`, `src/pqkey.cpp` — key derivation, signing, verification,
  `MLDSA44Available()`, `GetPQKeyID()`;
- `src/script/standard.h`, `src/script/standard.cpp` — `CPQKeyID`, `TX_PQKEYHASH`,
  script solver and `GetScriptForDestination`;
- `src/script/sign.cpp` — `TransactionSignatureCreator::CreatePQSig` and
  fragmented scriptSig construction;
- `src/script/interpreter.cpp`, `src/script/interpreter.h` — `OP_NOP4` handling,
  `SCRIPT_VERIFY_CHECKPQ`, `TransactionSignatureChecker::CheckPQSig`;
- `src/base58.cpp`, `src/base58.h`, `src/dstencode.cpp`, `src/cashaddrenc.cpp` —
  Q address encoding/decoding;
- `src/wallet/crypter.cpp`, `src/wallet/walletdb.cpp` — encrypted/plain wallet
  persistence.

### Q address encoding

A Q destination is a `CPQKeyID`, a 20-byte value obtained from the ML-DSA-44
public key with `Hash160`. `CBitcoinAddress` uses the chain parameter
`PQ_ADDRESS` (version byte `58` on mainnet, testnet and regtest in the current
configuration), so a mainnet Q address always begins with `Q`:

```text
Q + Base58Check(0x3a || Hash160(pubkey), checksum)
```

Q addresses are always encoded with legacy Base58Check, even when CashAddr
encoding is enabled in the Qt wallet. `EncodeDestination()` checks for
`CPQKeyID` before applying the CashAddr/legacy preference, while
`DecodeDestination()` tries CashAddr first and then legacy Base58
automatically. `getnewpqaddress`, `validateaddress`, `sendtoaddress`, raw
transaction helpers, the Qt send/receive pages, and `kotia:Q...` payment URIs
all understand Q addresses.

Example validation fields returned for a local Q address:

```json
{
  "isvalid": true,
  "address": "Q...",
  "scriptPubKey": "14<20-byte-hash>b3",
  "ismine": true,
  "isscript": false,
  "ispq": true,
  "algorithm": "ML-DSA-44",
  "pubkey": "<2624 hex characters = 1312 bytes>"
}
```

### Output script: `TX_PQKEYHASH`

`GetScriptForDestination(CPQKeyID)` produces a 22-byte script:

```text
OP_DATA_20 <20-byte Hash160(ML-DSA-44 pubkey)> OP_NOP4
```

In hex:

```text
14 <20-byte key hash> b3
```

`Solver()` recognizes exactly this 22-byte template as `TX_PQKEYHASH`
(`pqkeyhash`). `ExtractDestination()` converts the 20-byte payload back into a
`CPQKeyID`, and Base58 encoding turns it back into a `Q...` address.

### Spending a Q output

ML-DSA-44 keys and signatures are larger than Kotia's 520-byte script element
limit, so the scriptSig carries them as fixed-size `PUSHDATA2` fragments. The
signer pushes **three public-key fragments first**, then **five signature
fragments** (the stack top is the last signature fragment):

```text
<pubkey[0:520]>        520 bytes  (PUSHDATA2)
<pubkey[520:1040]>     520 bytes  (PUSHDATA2)
<pubkey[1040:1312]>    272 bytes  (PUSHDATA2)
<sig[0:520]>           520 bytes  (PUSHDATA2)
<sig[520:1040]>        520 bytes  (PUSHDATA2)
<sig[1040:1560]>       520 bytes  (PUSHDATA2)
<sig[1560:2080]>       520 bytes  (PUSHDATA2)
<sig[2080:2420]>       340 bytes  (PUSHDATA2)
```

The scriptPubKey then pushes the 20-byte commitment and executes `OP_NOP4`. At
execution time, `OP_NOP4` with `SCRIPT_VERIFY_CHECKPQ` requires:

1. exactly **9 stack items** (commitment + 5 signature pieces + 3 public-key
   pieces);
2. a 20-byte commitment at the top;
3. exact fragment sizes `520, 520, 520, 520, 340` for the five signature
   fragments and `520, 520, 272` for the three public-key fragments;
4. reassembled signature size exactly **2420 bytes** and public key size
   exactly **1312 bytes**;
5. `Hash160(pubkey) == commitment`;
6. `CheckPQSig(signature, pubkey, scriptCode)` succeeds, where the checker
   computes the legacy-compatible transaction sighash with `SIGHASH_ALL` over
   the Q output script context, input index and amount, and verifies the
   ML-DSA-44 signature over that 32-byte hash.

On success `OP_NOP4` pushes `true`; malformed stack fragments, wrong sizes,
wrong commitment, or an invalid/corrupted signature push `false`/fail script
verification. A `SIGHASH_ALL` signature is produced by
`TransactionSignatureCreator::CreatePQSig()` via the wallet's `CPQKey`.

`SCRIPT_VERIFY_CHECKPQ` is defined as `(1U << 15)`. Standard script flags
include it; `ConnectBlock()` adds it to consensus verification flags only when
the `DEPLOYMENT_PQ` versionbits state is `THRESHOLD_ACTIVE`. When the flag is
not present, `OP_NOP4` retains its historical NOP behavior. This is exactly why
Q outputs must **not** be created or accepted before activation: before the
soft fork, an unreserved Q output would be spendable by a legacy no-op script.
qKotia closes that gap with the preactivation gates listed below.

### Cost accounting and transaction size

- `GetTransactionSigOpCount()` adds **100 sigops per Q input** when
  `SCRIPT_VERIFY_CHECKPQ` is enabled, conservatively pricing ML-DSA-44
  verification relative to ECDSA.
- `AreInputsStandard()` validates the exact Q fragment stack shape for standard
  inputs.
- A Q input's scriptSig is roughly 3.8 kB because it carries the 1312-byte
  public key and 2420-byte signature on-chain on every spend. At the default
  relay fee this is approximately `0.00038810 KOT` for a typical one-Q-input
  transaction (as observed in the functional test). Wallet/coin-selection and
  fee estimates must account for this larger transaction size.

### Pre-activation safety gates

Before `DEPLOYMENT_PQ` is active, Q outputs are blocked at every layer:

| Layer | Behavior before activation |
|---|---|
| Wallet key generation | `CWallet::GenerateNewPQKey()` returns `false` unless deployment is `THRESHOLD_ACTIVE` and `MLDSA44Available()` |
| RPC | `getnewpqaddress` throws `Q-address rule is not active on this network` |
| Wallet transaction creation | `CreateTransaction()` rejects a Q recipient or Q change with `Q-address payments are disabled until the post-quantum rule activates` |
| Policy | `IsStandardTx()` rejects `TX_PQKEYHASH` outputs with reason `pq-not-active` |
| Mempool | `AcceptToMemoryPoolWorker()` rejects any Q output early with `premature-q-output` before missing-input handling |
| Qt UI | The `Generate Q address` button is hidden until activation and the receive page displays the current ML-DSA/activation status |
| Consensus | `SCRIPT_VERIFY_CHECKPQ` is added by `ConnectBlock()` only when the deployment state is `THRESHOLD_ACTIVE` |

After activation, the same wallet can spend classic K outputs and Q outputs,
and can send K→Q, Q→K, K→K, and Q→Q on the same chain. No migration of
existing classic funds is required.

---

## Activation and versionbits

The post-quantum rule uses `Consensus::DEPLOYMENT_PQ` (`bit = 1`), reported as
`bip9_softforks.pq` in `getblockchaininfo`. Block versions use the standard
versionbits top bits and set bit 1 while the deployment is `STARTED` or
`LOCKED_IN`.

Current `src/chainparams.cpp` values:

| Network | Bit | `nStartTime` | `nTimeout` | Window (`nMinerConfirmationWindow`) | Threshold |
|---|---:|---:|---:|---:|---:|
| mainnet | 1 | `999999999999` (dormant/future) | `9999999999999` | 5 | 5 |
| testnet | 1 | `999999999999` (dormant/future) | `9999999999999` | 5 | 1512 |
| regtest | 1 | `0` | `9999999999999` | 144 | 108 |

> Note: the testnet values in this source have threshold 1512 with a window of
> 5 blocks, so testnet cannot reach lock-in unless its parameters are
> explicitly corrected in a separate reviewed change. Use regtest or an agreed
> mainnet schedule for functional testing.

Regtest with the default parameters starts `STARTED` after the first completed
period and reaches `LOCKED_IN` → `ACTIVE` after signaling periods. Mining 431
blocks to a normal regtest wallet with the default project parameters produced
`active` in the verification environment. The exact state can be checked with:

```bash
kotia-cli getblockchaininfo | jq '.bip9_softforks.pq'
```

States are `defined`, `started`, `locked_in`, `active`, `failed`. `startTime`
and `timeout` are included in the RPC object. `getblocktemplate` exposes the
deployment through `vbavailable`/`rules` and requires explicit client support
when active because the deployment info has `gbt_force = true`.

### Mainnet activation policy

This repository intentionally does **not** choose a mainnet activation date.
Before any public Q activation:

1. agree on the activation window values (`nStartTime`/`nTimeout`) and deploy
   upgraded `kotiad`, `kotia-cli`, `kotia-qt`, pool, explorer and wallet
   software;
2. verify the new rules on regtest and on a test network;
3. announce the window so miners/stakers signal version bit 1 and users do not
   publish Q receiving addresses early;
4. confirm `bip9_softforks.pq.status == "active"` before distributing Q
   addresses on mainnet.

Never use a Q address on mainnet while the status is not `active`.

---

## Wallet, GUI and CLI usage

### Qt desktop wallet (version 2.027)

The Qt executable is `kotia-qt`. At startup:

- the splash screen displays **Kotia — Version 2.027**, a **ML-DSA-44 enabled**
  (or `ML-DSA-44 unavailable`) line, and the activation reminder
  `Q addresses require network activation.`; the main window title is
  `Kotia 2.027 - Wallet ...`;
- the About dialog includes the `Kotia 2.027` display version in addition to
  the underlying binary version `v2.0.27.0-powpos2027`;
- the Receive page continuously reflects `ML-DSA-44` availability and the
  wallet's Quantum On/Off policy.

#### Receive a payment to Q

1. Wait until the network deployment is active and the wallet is unlocked (if
   encrypted).
2. Open **Receive**.
3. Click **Generate Q address** (or use the `&Q` access key). The button is
   hidden before activation; when active it creates a new ML-DSA-44 key and
   opens the payment request dialog/QR code with a `Q...` address.
4. Copy the address or payment request URI. Q addresses use Base58 `Q...` even
   when CashAddr display is enabled; payment request URIs use `kotia:Q...` and
   round-trip correctly in both encoding modes.

#### Send from a classic K address to a Q address

1. Open **Send**.
2. In the optional **From address** field enter the old classic K address
   (mainnet legacy address starting with `K`; CashAddr equivalents are also
   accepted). Leaving **From address** empty keeps normal automatic/Coin
   Control coin selection.
3. Enter the Q address in **Pay To**, set the amount and optional label/message.
4. Press **Send**. The confirmation dialog shows the selected **From address**
   and amount/fee.

The **From address** filter uses `CCoinControl::destSource`: only UTXOs whose
scriptPubKey extracts to that exact destination are eligible. If the address is
invalid or not spendable by this wallet, the field is marked invalid with an
error; if its balance is insufficient, the error explicitly refers to the
**From address** balance rather than silently taking funds from other
addresses. **Use available balance** respects the selected source, and the
normal Inputs/Coin Control button is disabled while a source address is set to
avoid conflicting input selection.

#### Send from a Q address back to a classic K address

1. In **Send**, put the Q address in **From address** (it is spendable by the
   wallet because its ML-DSA-44 secret seed is stored encrypted/plaintext in
   the wallet).
2. Enter any valid classic K/Kotia CashAddr address in **Pay To**, set the
   amount and press **Send**.
3. The transaction is signed with ML-DSA-44, the curly `Q` input scriptSig
   contains the 3+5 fragments described above, and the output is a normal
   classic P2PKH/CashAddr output. Confirmation and history show the Q source
   and classic destination normally.

#### QR, URI and message signing

`GUIUtil::formatBitcoinURI()` emits the network scheme for Q addresses even
when CashAddr encoding is enabled for classic addresses, because Q addresses
are Base58. `parseBitcoinURI()` accepts `kotia:Q...` and `kotia://Q...` forms
and preserves the `Q...` address. Unit tests cover Base58, CashAddr, URI format,
scheme selection, and Q URI round-trip (`src/qt/test/uritests.cpp`).

### CLI / RPC examples

Start a node/wallet (regtest example; use your normal mainnet/testnet flags for
those networks):

```bash
./src/kotiad -regtest -server -daemon
./src/kotia-cli -regtest getblockchaininfo | jq '.bip9_softforks.pq'
```

Generate a Q address only after the deployment reaches `active`:

```bash
./src/kotia-cli -regtest getnewpqaddress
# "Q..."
./src/kotia-cli -regtest validateaddress "Q..."
```

Send classic → Q (after activation):

```bash
./src/kotia-cli -regtest sendtoaddress "Q..." 2.0
```

Send Q → classic: once the wallet owns the Q key, normal wallet spending
(including GUI **From address** set to the Q address) signs the Q input with
ML-DSA-44 and sends to any K/classic destination. Raw transaction tooling can
use `signrawtransaction` with the wallet keys; Q spends require `SIGHASH_ALL`.
For a Q-funded transaction, inspect the signed input to verify the fragment
layout:

```bash
./src/kotia-cli -regtest getrawtransaction "<txid>" 1
```

The `vin[].scriptSig.hex` decodes to eight `PUSHDATA2` pushes with lengths
`[520, 520, 272, 520, 520, 520, 520, 340]`; the first 1312 bytes are the
ML-DSA-44 public key and the remaining 2420 bytes are the signature.

### Regtest quick activation

On regtest with default parameters, the deployment starts at time 0. Paired
with a normal regtest mining setup, mining enough blocks for the versionbits
windows transitions the state to `locked_in` and then `active`. Example with a
running regtest node:

```bash
ADDR=$(./src/kotia-cli -regtest getnewaddress)
./src/kotia-cli -regtest generatetoaddress 431 "$ADDR"
./src/kotia-cli -regtest getblockchaininfo | jq '.bip9_softforks.pq.status'
# "active"
./src/kotia-cli -regtest getnewpqaddress
```

The local verification harness reduced only the regtest PoW target in a
temporary test daemon to mine these blocks quickly; project source parameters
and mainnet consensus were not changed. On ordinary regtest the same block
count is valid but scrypt mining is slower.

---

## Wallet storage and encryption

PQ keys are stored alongside classic keys in `wallet.dat` (Berkeley DB):

- **Plaintext record `pqkey`**: key is the 1312-byte public key; value is a
  pair `(CPQSeed seed[32], uint256 checkHash)` where `checkHash =
  Hash(pubkey || seed)`. On load, the seed is re-expanded and the derived
  public key and checksum are verified; corrupt size/derivation/hash records
  fail wallet load. Older records without the optional hash are still loaded
  when sizes and derived pubkey match.
- **Encrypted record `pqcKey`**: key is the public key; value is the encrypted
  32-byte seed. Encryption uses the same AES-256-CBC master-key scheme as
  classic wallet keys, with the IV derived from `Hash(pubkey)` (first 16 bytes
  as used by `EncryptSecret`). Writing an encrypted key erases the plaintext
  `pqkey` record. Unlock derives/checks the seed and verifies the recovered
  public key; a wrong master key fails unlock. Locking clears the master key
  and hides decrypted PQ keys; unlocking restores them.
- `CWallet::EncryptWallet` migrates existing plaintext PQ keys into encrypted
  records through `CCryptoKeyStore::EncryptKeys`.
- Wallet-backup practice is the same as for classic keys: back up the wallet
  file and passphrase securely. Q keys are independent random ML-DSA-44 seeds
  (not derived from the classic BIP32 chain).
- Classic `wallet.dat` keys remain compatible; Q records are new wallet
  database record types.

Tests covering these paths are in `src/test/pqkey_tests.cpp` and
`src/wallet/test/walletdb_tests.cpp`, including plaintext reload, encrypted
reload, wrong-master failure, lock/unlock, and key-generation activation gate.

---

## Building from source

### Requirements

- Linux/Unix build tools: `g++` (C++11-capable; C++17 for Qt6),
  `autoconf`, `automake`, `libtool`, `make`, `pkg-config`, Python 3;
- **OpenSSL 3.5 or newer with ML-DSA-44 provider support** — required at
  compile time by `src/pqkey.cpp` (`#error` for older headers) and at runtime
  by `MLDSA44Available()`;
- Boost (`system`, `filesystem`, `program_options`, `thread`, `chrono`, and
  `unit_test_framework` for tests); headers and shared libraries should be the
  same release (verified with Boost 1.78);
- Berkeley DB (`libdb++-dev`, use `--with-incompatible-bdb` for BDB 5.3+);
- `libevent` (RPC/network), optional `libminiupnpc`, `libzmq3`, `libqrencode`;
- For the Qt GUI: Qt6 (`qt6-base-dev`, `qt6-l10n-tools`) or Qt5
  (`qtbase5-dev`, `qttools5-dev-tools`); for BIP70 payment protocol handling:
  `libprotobuf-dev` and `protobuf-compiler`.

Ubuntu/Debian example (package names vary by release; install an OpenSSL 3.5+
build if the distribution default is older):

```bash
sudo apt-get update
sudo apt-get install -y build-essential autoconf automake libtool pkg-config python3 \
  libssl-dev libevent-dev libboost-system-dev libboost-filesystem-dev \
  libboost-program-options-dev libboost-thread-dev libboost-chrono-dev \
  libboost-test-dev libdb++-dev libminiupnpc-dev libzmq3-dev \
  libqrencode-dev libprotobuf-dev protobuf-compiler \
  qt6-base-dev qt6-l10n-tools
```

Confirm that the OpenSSL provider exposes ML-DSA-44:

```bash
openssl version
# Tested: OpenSSL 3.5.5 ...
openssl list -signature-algorithms | grep -F 'ML-DSA-44'
```

If OpenSSL 3.5+ is installed in a prefix instead of `/usr`, point pkg-config and
the compiler/linker/runtime paths at it, for example:

```bash
export PKG_CONFIG_PATH="/opt/openssl-3.5/lib/pkgconfig:$PKG_CONFIG_PATH"
export CPPFLAGS="-I/opt/openssl-3.5/include $CPPFLAGS"
export LDFLAGS="-L/opt/openssl-3.5/lib -Wl,-rpath,/opt/openssl-3.5/lib $LDFLAGS"
export LD_LIBRARY_PATH="/opt/openssl-3.5/lib:$LD_LIBRARY_PATH"
```

Do not accidentally load an older `libcrypto.so.3` via `LD_LIBRARY_PATH`; the
Qt startup indicator and `getnewpqaddress` will report ML-DSA-44 unavailable,
and `pqkey_tests` will skip provider tests.

### Standard out-of-tree build (Qt6 or Qt5)

```bash
git clone https://github.com/eleonoraandrea/qKotia.git
cd qKotia

./autogen.sh
mkdir -p build
cd build
../configure --with-gui=qt6 --enable-tests --with-incompatible-bdb
make -j"$(nproc)"
```

Use `--with-gui=qt5` to build the Qt5 wallet, or `--without-gui` for
daemon/CLI/utility binaries only. `--with-gui=auto` tries Qt6 and falls back
to Qt5 when available. `--disable-tests` skips building tests; `--enable-bench`
builds benchmarks.

Qt6 configure invokes C++17 mode internally. If using custom Boost or Qt
prefixes, pass matching paths (`--with-boost=...`, `--with-boost-libdir=...`,
`CPPFLAGS`, `LDFLAGS`, `PKG_CONFIG_PATH`) and keep headers/libraries of the
same Boost version. For example, a custom Boost layout can be supplied with:

```bash
../configure --with-gui=qt6 --enable-tests --with-incompatible-bdb \
  --with-boost=/path/to/boost --with-boost-libdir=/path/to/boost/stage/lib \
  CPPFLAGS="-I/path/to/boost" \
  LDFLAGS="-Wl,-rpath,/path/to/boost/stage/lib -Wl,-rpath,/path/to/openssl-3.5/lib"
```

The verification builds for this repository used Qt 6.10.2 and Qt 5.15.18,
Boost 1.78, and OpenSSL 3.5.5. A clean Qt6 tree was configured with
`qt6-base-dev`/`qt6-l10n-tools` and tested end-to-end.

> **Important for cross-builds / `depends`:** `depends/packages/openssl.mk` in
> the inherited Kotia tree still pins OpenSSL **1.0.2u**, while `src/pqkey.cpp`
> requires OpenSSL **3.5+** headers and runtime ML-DSA-44 support. Native
> builds against OpenSSL 3.5+ work; cross-builds using `depends/` must first
> update the OpenSSL package and dependency configuration to an OpenSSL 3.5+
> build (with ML-DSA-44) before linking qKotia.

Build outputs appear under the build directory:

```text
src/kotiad
src/kotia-cli
src/kotia-tx
src/qt/kotia-qt
src/test/test_bitcoin
src/qt/test/test_bitcoin-qt
```

---

## Running and testing

### Full test suites

From a build directory configured with `--enable-tests`:

```bash
# Core (includes pqkey_tests, walletdb_tests, wallet_tests, versionbits_tests,
# CoinJoin, miner/mempool/policy/RPC tests, Qt integration checks)
./src/test/test_bitcoin

# Qt unit test binary (Qt6 or Qt5 build)
./src/qt/test/test_bitcoin-qt

# All automake checks including the 28 kotia-tx utility cases
QT_QPA_PLATFORM=offscreen make check
```

Focused QQ/PQ suites used during development:

```bash
./src/test/test_bitcoin --run_test=pqkey_tests,walletdb_tests,dstencode_tests --log_level=message
./src/test/test_bitcoin --run_test=versionbits_tests --log_level=message
./src/test/test_bitcoin --run_test=wallet_tests/coin_selection_from_address --log_level=message
./src/test/test_bitcoin --run_test=walletdb_tests/pq_key_walletdb_round_trip --log_level=message
./src/test/test_bitcoin --run_test=walletdb_tests/crypted_pq_key_walletdb_round_trip --log_level=message
```

The `pqkey_tests` cases check:

- ML-DSA-44 seed determinism, 1312-byte public key, 2420-byte signature,
  verification and corruption rejection;
- Q address Base58 round-trip, `TX_PQKEYHASH` 20-byte solution, preactivation
  `pq-not-active` policy reason, mempool `premature-q-output` rejection, valid Q
  spend verification with `SCRIPT_VERIFY_CHECKPQ`, corrupted signature
  rejection, and legacy NOP behavior before activation;
- encrypted PQ key lock/unlock persistence;
- Q key generation denied when the deployment is not active.

`walletdb_tests` add plaintext and encrypted wallet DB write/reload round trips
with checksum and wrong-master/good-master behavior. `wallet_tests` add
`coin_selection_from_address` ensuring the Send **From address** filter only
selects outputs paying to that address and refuses insufficient-source spends
even when other wallet coins exist.

`versionbits_tests` include `pq_regtest_activation`, verifying `DEFINED →
STARTED → LOCKED_IN → ACTIVE` transitions at the exact regtest boundaries.

### Manual regtest functional flow (both payment directions)

1. Start regtest with `-server`, `-txindex`, `-allow...`/standard policies as
   desired; wait for `getblockchaininfo`.
2. Before activation verify `getnewpqaddress` fails with
   `Q-address rule is not active on this network`.
3. Mine through the regtest versionbits windows (431 blocks in the default
   configuration) and verify `bip9_softforks.pq.status == "active"`.
4. `getnewpqaddress` → validate with `validateaddress` (must report
   `ispq: true`, `algorithm: "ML-DSA-44"`, 1312-byte `pubkey`).
5. Send from a classic wallet address to the Q address; inspect the transaction:
   input is a classic UTXO, output scriptPubKey is the 22-byte
   `14<hash>b3` Q template, amount equals requested value, fee is positive.
6. Mine a block to confirm the funding transaction; verify `gettxout` for the
   Q output.
7. Send from the Q address to a fresh classic address (GUI **From address** =
   Q address, or wallet RPC raw/send flow). Inspect the Q input scriptSig:
   eight `PUSHDATA2` fragments with sizes
   `[520,520,272,520,520,520,520,340]`, matching the stored 1312-byte public
   key and 2420-byte signature; output goes to a classic P2PKH/CashAddr script.
8. Mine a block and verify confirmations and unspent output value.

The GUI verification was executed with the real Qt6 wallet on an activated
regtest datadir, using the **Generate Q address** button and the optional
**From address** field in both directions. It also verified clean wallet
shutdown (`exit code 0`, no assertions).

---

## Repository layout

```text
configure.ac, Makefile.am          Autotools build definition; client version 2.0.27; binaries kotiad/kotia-cli/kotia-tx/kotia-qt
src/pqkey.{h,cpp}                  ML-DSA-44 seed/keygen/sign/verify via OpenSSL 3.5+; CPQKeyID Hash160
src/script/standard.{h,cpp}        CTxDestination CPQKeyID, TX_PQKEYHASH solver and Q scriptPubKey builder
src/script/interpreter.{h,cpp}     OP_NOP4 CHECKPQ stack rule, SCRIPT_VERIFY_CHECKPQ, CheckPQSig
src/script/sign.{h,cpp}            CreatePQSig, Q scriptSig fragmentation, Q signing
src/script/script.h                OP_NOP4 constant; MAX_SCRIPT_ELEMENT_SIZE 520
src/main.cpp                       BIP9 PQ adapter in ConnectBlock, preactivation mempool gate, sigop cost 100
src/policy/policy.{h,cpp}          Standard/policy flags, pq-not-active output rejection, Q input shape check
src/chainparams.cpp                DEPLOYMENT_PQ start/timeout/threshold/window; PQ_ADDRESS prefix; Scrypt/PoS parameters
src/versionbits.cpp                Deployment name "pq" (gbt_force true)
src/rpc/blockchain.cpp             bip9_softforks pq reporting
src/rpc/misc.cpp                   validateaddress ispq/algorithm/pubkey fields
src/wallet/rpcwallet.cpp           getnewpqaddress RPC with activation/provider checks
src/wallet/wallet.{h,cpp}          GenerateNewPQKey, PQ key persistence, preactivation payment guard
src/wallet/crypter.{h,cpp}         Encrypted PQ key add/unlock/lock; AES-CBC with Hash(pubkey) IV
src/wallet/walletdb.{h,cpp}        pqkey/pqcKey records, checksum validation, wallet load
src/wallet/test/walletdb_tests.cpp Plaintext/encrypted PQ wallet DB tests
src/wallet/test/wallet_tests.cpp   coin_selection_from_address test
src/coincontrol.h                  destSource filter and MatchesSource(script)
src/base58.{h,cpp}, dstencode.cpp  Q Base58Check encode/decode and destination selection
src/cashaddrenc.cpp                Q destinations remain Base58 (CashAddr encoder returns empty)
src/qt/guiconstants.h              KOTIA_QT_DISPLAY_VERSION = "2.027"
src/qt/splashscreen.cpp            Version 2.027 + ML-DSA-44 enabled/unavailable startup status
src/qt/receivecoinsdialog.*        Generate Q address button gated on activation; PQ status text
src/qt/sendcoinsdialog.*           From address source filter, confirmation display, errors, available-balance behavior
src/qt/guiconstants.h, bitcoingui.cpp, utilitydialog.cpp
                                   Kotia 2.027 title/about/version presentation
src/qt/walletmodel.*               PQ availability tracking/signal; Q balance/status integration
src/qt/test/uritests.cpp           Base58/CashAddr/Q URI round-trip tests
src/qt/test/guiutiltests.cpp      Current encoding tests with Kotia addresses
src/qt/test/bitcoinaddressvalidatortests.cpp, paymentservertests.cpp, rpcnestedtests.cpp
                                   Qt5/Qt6-compatible GUI fixtures and regtest/mainnet tests
src/test/pqkey_tests.cpp           PQ key, script, activation, encryption tests
src/test/versionbits_tests.cpp     Versionbits transitions incl. pq_regtest_activation
src/test/miner_tests.cpp, txvalidationcache_tests.cpp, coinjoin_tests.cpp
                                   Refresh of inherited chain-dependent fixtures for real regtest/PoS/PoW behavior
src/test/data/                     kotia-tx fixtures and chain test vectors
src/qt/forms/                      Receive/Send .ui layouts including Generate Q address and From address
src/wallet/test/rpc_wallet_tests.cpp
                                   Accounting RPC test options for deprecated account RPCs
doc/                               Original Kotia/Bitcoin documentation; coinjoin audit report
contrib/, depends/, qa/, share/    Upstream-compatible build/package/functional-test support
COPYING                            MIT license
```

Historical binary archives from the previous powpos2027 build are intentionally
not committed; build and verify qKotia from source.

---

## Verification record

Verified on **2026-12-19** on Ubuntu 26.04 with GCC 15.2, OpenSSL 3.5.5,
Boost 1.78, Qt 6.10.2 and Qt 5.15.18:

- Core unit suite: **218 cases, 0 failures** (`src/test/test_bitcoin.log`,
  including all `pqkey_tests`, `walletdb_tests`, `versionbits_tests`,
  `wallet_tests`, CoinJoin, policy, RPC, miner/mempool and related suites).
- Qt test suites: **Qt6 pass, Qt5 pass** (URI, PaymentServer, RPCNested,
  Compat, GUIUtil, BitcoinAddressValidator totals all zero failures).
- `kotia-tx` utility suite: **28 cases pass**.
- Focused encrypted/plaintext PQ wallet DB reload tests pass.
- Real GUI functional test on activated regtest:
  - generated Q address `Q...` through the Qt **Generate Q address** action;
  - **K → Q** payment of 2 KOT with classic source input and Q output; confirmed
    at block height 432 in the test run; fee `0.00010000 KOT`;
  - **Q → K** payment of 1.5 KOT from the Q address to a classic destination;
    confirmed at height 433; fee `0.00038810 KOT`; ML-DSA fragment pubkey
    matched the generated key and signature length was 2420 bytes;
  - wallet shutdown exited with status `0` and no Boost assertion.

Verification uses temporary datadirs and temporary regtest-only lower PoW
difficulty for speed. No mainnet consensus values are changed by these tests.

---

## Security notes and limitations

- **Experimental post-quantum feature.** This code has unit and functional
  test coverage but has not been independently audited or deployed on mainnet
  with real value. Review before production activation.
- **Preactivation Q outputs are unsafe under old consensus.** `OP_NOP4` is a
  no-op before activation; the wallet/RPC/mempool/policy gates are defense in
  depth but upgraded nodes must enforce the deployment before Q receiving is
  advertised. Do not distribute Q addresses before activation.
- **Provider dependency.** ML-DSA-44 requires OpenSSL 3.5+ at build time and a
  runtime provider. Missing provider support makes `MLDSA44Available()` false;
  Q generation and tests report unavailable/skip rather than silently using a
  weak fallback. There is no classical fallback for a Q output.
- **Signature and transaction size.** Each Q spend embeds a 1312-byte public
  key and 2420-byte signature in `scriptSig`; transactions are ~3.8 kB and pay
  correspondingly higher fees. `SIGHASH_ALL` is the supported Q signature mode.
- **Scope of address type.** Q support is implemented for direct
  `TX_PQKEYHASH` outputs and wallet spends. There is no BIP32 HD derivation for
  Q keys (each Q key is a stored random 32-byte ML-DSA-44 seed), no hardware
  wallet support, and no dedicated Q multisig or Q P2SH address type.
- **Wallet backup.** Q private seeds live in `wallet.dat` (plaintext or
  encrypted `pqcKey` records). Back up wallet and passphrase; encrypted wallets
  must be unlocked to generate Q keys and sign Q spends.
- **Mixing / privacy.** Q addresses do not provide transaction privacy; the
  public key and signature are revealed when spent. CoinJoin remains a separate
  wallet feature and was not changed into a post-quantum protocol in this work.
- **Testnet activation config.** Current testnet threshold/window values are
  inactive/inconsistent; use regtest or a reviewed testnet parameter update.
- **Mainnet schedule.** Mainnet PQ activation is intentionally dormant pending
  an agreed versionbits schedule and network coordination.

---

## Kotia base features

qKotia preserves the Kotia Cash 2.0.27 base described in the inherited codebase:

| Feature | Details |
|---|---|
| Consensus | Hybrid Scrypt PoW + PoS; legacy Scrypt through block 1,000,000; beyond that PoS and Scrypt after median time reaches `2027-01-01 00:01:00 UTC` (or until activation depending on chain policy) |
| Rewards | PoW 100 KOT/block (block 1: 100,000 KOT), PoS 20 KOT/stake |
| Target spacing | 2 minutes per proof type |
| Maturity | Coinbase 20 blocks; stake minimum age 12 hours on mainnet |
| Mainnet P2P | `46174` |
| Addresses | CashAddr `kotia:...` and legacy Base58 prefixes `46`/`45`; Q addresses prefix byte `58` |
| Genesis | `000008e4586479cd9dc5832b262414a60f152381e371cf7940ffe9f5aa4b80a0` |
| DNS seeds | `node1.kotia.cash`, `node2.kotia.cash`, `secondnode.kotia.cash` |
| CoinJoin | Client-side denomination splitting/remixing with Qt CoinJoin page, `coinjoininfo`, `coinjoinmix`, `setcoinjoinenabled` |
| Other wallet features | Staking controls, BIP32 HD, multisig, coin control, message sign/verify, stealth addresses, QR/payment requests |

The base README history (Qt6 wallet refresh, CoinJoin hardening, test fixture
fixes, shutdown cleanup) is retained in the source history/changelog notes and
`doc/`.

---

## Contributors and license

Repository owner: **[@eleonoraandrea](https://github.com/eleonoraandrea)**  
Collaborators: **[@tbuuol](https://github.com/tbuuol)**,
**[@0xRickx](https://github.com/0xRickx)**

Contributions are welcome via pull requests. Because this repository changes
consensus-adjacent script behavior, please include unit tests and a regtest or
functional verification for any change touching `OP_NOP4`, activation,
scriptSig parsing, wallet key persistence, or Qt send/receive flows.

**License:** MIT — see [COPYING](COPYING). Derived from Kotia Cash / Bitcoin Core
(MIT) and Novacoin/Blackcoin/PPC Proof-of-Stake components (MIT).
